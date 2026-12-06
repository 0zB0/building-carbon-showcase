import type { Base, InventoryRt, WholeLife } from '@building-carbon/contracts';
import { parseTransportJSON } from '@building-carbon/contracts';
import { validateContract } from '../api/client';
import { canonicalJson, hashRecord, sha256, wholeLifeRecordHash } from './canonical';
import { ref } from './inventory';

export const inventoryFormat = 'building-carbon-inventory-declaration-v1';
export const inventoryMedia = 'application/vnd.building-carbon.inventory+json';
export const inventoryLimit = 4 * 1024 * 1024;
export const categoryLabels: Record<string, string> = {
  site_substructure: 'Teren in podzemni deli',
  structure: 'Nosilna konstrukcija',
  envelope: 'Ovoj stavbe',
  finishes: 'Zaključni sloji',
  heating_cooling_ventilation_dhw: 'Ogrevanje, hlajenje, prezračevanje in topla voda',
  water_drainage_fire: 'Voda, odvodnjavanje in požarna zaščita',
  electrical_controls: 'Elektrika in krmiljenje',
  vertical_transport: 'Vertikalni transport',
  onsite_generation_storage: 'Lokalna proizvodnja in hranilniki',
  external_temporary_works: 'Zunanja ureditev in začasna dela',
};
export const inventoryStates = {
  expected: 'Pričakovano; še ni popisano',
  present: 'Prisotno; naveden je celoten popis skupine',
  missing: 'Manjkajo podatki',
  not_applicable: 'Se ne uporablja; zahteva pravilo in dokazilo',
  excluded: 'Izključeno; zahteva pravilo in dokazilo',
} as const;
type JsonObject = Record<string, unknown>;
const object = (v: unknown): v is JsonObject => !!v && typeof v === 'object' && !Array.isArray(v);
const strings = (v: unknown): v is string[] =>
  Array.isArray(v) && v.length > 0 && v.every((x) => typeof x === 'string' && !!x);
const samePin = (a: Base.RevisionRef, b: Base.RevisionRef) =>
  a.id === b.id && a.content_hash === b.content_hash;
const uuid = (v: string) => /^[a-f\d]{8}-[a-f\d]{4}-[a-f\d]{4}-[a-f\d]{4}-[a-f\d]{12}$/iu.test(v);

export type InventoryCategoryRule = Readonly<{
  id: string;
  moduleIds: readonly string[];
  reportIds: readonly string[];
  exclusionRuleIds: readonly string[];
}>;
export type InventoryPolicy = Readonly<{
  authorityRuleId: string;
  wholeLife: boolean;
  categories: readonly InventoryCategoryRule[];
}>;
export function readInventoryPolicy(
  profile: Base.MethodologyProfileRevision,
): InventoryPolicy | null {
  const authorities = profile.rules.filter(
    (r) => r.strategy_id === 'reviewed_inventory_coverage_v1',
  );
  if (!authorities.length) return null;
  const authority = authorities[0],
    parameters = authority.parameters as JsonObject;
  const supported = (rule: Base.ProfileRule, strategy: string) =>
    rule.rule_kind === 'scope' &&
    rule.strategy_id === strategy &&
    rule.strategy_revision === '1' &&
    rule.verification_status !== 'not_verified';
  if (
    authorities.length !== 1 ||
    !supported(authority, 'reviewed_inventory_coverage_v1') ||
    Object.keys(parameters).some(
      (k) => !['category_rule_ids', 'whole_life_scope_allowed'].includes(k),
    ) ||
    !strings(parameters.category_rule_ids) ||
    typeof parameters.whole_life_scope_allowed !== 'boolean'
  )
    throw new Error('Profil nima podprtega pregledanega pravila za popolnost inventarja.');
  const categories = parameters.category_rule_ids.map((id) => {
    const matches = profile.rules.filter((r) => r.rule_id === id),
      rule = matches[0],
      p = rule?.parameters as JsonObject | undefined;
    if (
      matches.length !== 1 ||
      !supported(rule, 'inventory_category_modules_v1') ||
      !p ||
      Object.keys(p).some(
        (k) =>
          ![
            'category_id',
            'required_module_ids',
            'required_report_set_ids',
            'allowed_exclusion_rule_ids',
          ].includes(k),
      ) ||
      !object(p.category_id) ||
      Object.keys(p.category_id).join() !== 'literal' ||
      typeof p.category_id.literal !== 'string' ||
      !p.category_id.literal ||
      !strings(p.required_module_ids) ||
      !strings(p.required_report_set_ids) ||
      !Array.isArray(p.allowed_exclusion_rule_ids) ||
      !p.allowed_exclusion_rule_ids.every(
        (key) =>
          typeof key === 'string' &&
          profile.rules.some(
            (r) =>
              r.rule_id === key &&
              r.strategy_id === 'reasoned_rule_or_missing' &&
              r.strategy_revision === '1' &&
              r.verification_status !== 'not_verified',
          ),
      ) ||
      !p.required_module_ids.every((key) =>
        profile.module_registry.modules.some((m) => m.module_id === key),
      ) ||
      !p.required_report_set_ids.every((key) =>
        profile.report_sets.some((r) => r.report_set_id === key),
      )
    )
      throw new Error('Zahteve skupin ali dovoljena pravila izključitev v profilu niso razrešena.');
    return {
      id: p.category_id.literal,
      moduleIds: p.required_module_ids,
      reportIds: p.required_report_set_ids,
      exclusionRuleIds: p.allowed_exclusion_rule_ids as string[],
    };
  });
  if (categories.length > 128 || new Set(categories.map((c) => c.id)).size !== categories.length)
    throw new Error('Profil podvaja skupino ali presega podprto število skupin.');
  return {
    authorityRuleId: authority.rule_id,
    wholeLife: parameters.whole_life_scope_allowed,
    categories,
  };
}

export type InventoryFact = Readonly<{
  token: string;
  scopeId: string;
  source: InventoryRt.SourcePin;
  label: string;
  eligible: boolean;
}>;
const factLabels: Record<string, string> = {
  MaterialUseRevision: 'Materialna postavka',
  EquipmentInstance: 'Oprema',
  ConstructionActivity: 'Gradbena aktivnost',
  DeliveredEnergy: 'Končna energija',
  WaterInputExtension: 'Voda',
  TreatmentFlow: 'Ravnanje z odpadkom',
  RefrigerantMovement: 'Hladivo',
  TransportLegExtension: 'Prevoz',
};
export async function inventoryFacts(
  materials: readonly Base.MaterialUseRevision[],
  resources: readonly WholeLife.ExtensionResourceRevision[],
): Promise<readonly InventoryFact[]> {
  const rows: InventoryFact[] = [],
    identities = new Map<string, string>(),
    tokens = new Set<string>();
  const values = resources.flatMap((r) =>
    Object.entries(r.payload).flatMap(([key, items]) =>
      Array.isArray(items)
        ? items.map((value: unknown) => ({ key, value: value as JsonObject }))
        : [],
    ),
  );
  const find = (key: string, id: unknown) =>
    values.find((v) => v.key === key && v.value.id === id)?.value;
  const add = async (
    namespace: InventoryRt.SourcePin['namespace'],
    definition: InventoryRt.SourcePin['definition'],
    value: JsonObject,
    scopes: unknown[],
    eligible: boolean,
  ) => {
    validateContract(namespace === 'base' ? 'base' : 'whole_life', definition, value);
    const hash =
        namespace === 'base'
          ? (await hashRecord(value)).content_hash
          : await wholeLifeRecordHash(value),
      id = String(value.id);
    if (namespace === 'base' && hash !== value.content_hash)
      throw new Error('Postavka nima svojega točnega zgoščenega zapisa.');
    const identity = `${namespace}:${definition}:${id}`,
      previous = identities.get(identity);
    if (previous && previous !== hash)
      throw new Error('Ista identiteta vira ima različni vsebini.');
    identities.set(identity, hash);
    for (const scope of [...new Set(scopes.filter((x): x is string => typeof x === 'string'))]) {
      const token = `${identity}:${hash}:${scope}`;
      if (!tokens.has(token))
        rows.push({
          token,
          scopeId: scope,
          source: { namespace, definition, revision: { id, content_hash: hash } },
          label: `${factLabels[definition]} ${id.slice(0, 8)} · obseg ${scope}`,
          eligible: eligible && uuid(scope),
        });
      tokens.add(token);
    }
  };
  for (const material of materials)
    await add(
      'base',
      'MaterialUseRevision',
      material as unknown as JsonObject,
      [material.physical_scope_id],
      material.inclusion === 'included',
    );
  const bindings: Record<string, InventoryRt.SourcePin['definition']> = {
    equipment: 'EquipmentInstance',
    construction_activities: 'ConstructionActivity',
    delivered: 'DeliveredEnergy',
    water_inputs: 'WaterInputExtension',
    treatment_flows: 'TreatmentFlow',
    refrigerant_movements: 'RefrigerantMovement',
    legs: 'TransportLegExtension',
  };
  for (const { key, value } of values) {
    const definition = bindings[key];
    if (!definition) continue;
    let scopes: unknown[] = [value.physical_scope_id ?? value.scope_id];
    if (key === 'delivered' && object(value.coverage)) {
      const coverage = value.coverage;
      scopes = [
        ...(Array.isArray(coverage.zone_ids) ? coverage.zone_ids : []),
        ...(Array.isArray(coverage.system_ids)
          ? coverage.system_ids.flatMap((id) => find('systems', id)?.served_scope_ids ?? [])
          : []),
      ];
    } else if (key === 'legs')
      scopes = object(value.shipment_ref)
        ? ((find('shipments', value.shipment_ref.id)?.physical_scope_ids as unknown[]) ?? [])
        : [];
    else if (key === 'refrigerant_movements')
      scopes = values
        .filter(
          (v) =>
            v.key === 'refrigerant_inventories' &&
            Array.isArray(v.value.movements) &&
            v.value.movements.some((m) => object(m) && m.id === value.id),
        )
        .map((v) =>
          object(v.value.equipment_ref)
            ? find('equipment', v.value.equipment_ref.id)?.physical_scope_id
            : undefined,
        );
    await add('extension', definition, value, scopes, value.review_state === 'accepted');
  }
  return rows;
}

export type CategoryDraft = {
  id: string;
  logicalScopeId: string;
  state: InventoryRt.Declaration['categories'][number]['state'];
  reason: string;
  ruleId: string;
  evidenceIds: string[];
  members: string[];
  treatments: NonNullable<
    InventoryRt.Declaration['categories'][number]['module_treatments']
  >[number][];
};
export type InventoryAuthoringBase = Readonly<{
  project: Base.Project;
  etag: string;
  profile: Base.MethodologyProfileRevision;
  scope: Base.AssessmentScope;
  policy: InventoryPolicy;
  facts: readonly InventoryFact[];
  evidence: readonly Base.Evidence[];
}>;
export function newInventoryDraft(policy: InventoryPolicy): CategoryDraft[] {
  return policy.categories.map((c) => ({
    id: c.id,
    logicalScopeId: crypto.randomUUID(),
    state: 'expected',
    reason: '',
    ruleId: '',
    evidenceIds: [],
    members: [],
    treatments: [],
  }));
}
export async function inventoryInput(
  base: InventoryAuthoringBase,
  drafts: readonly CategoryDraft[],
  reason: string,
): Promise<InventoryRt.Input> {
  if (
    base.project.status !== 'active' ||
    base.project.methodology_profile_revision_id !== base.profile.id ||
    base.scope.project_id !== base.project.project_id ||
    base.scope.workspace_id !== base.project.workspace_id ||
    (await hashRecord(base.profile)).content_hash !== base.profile.content_hash ||
    (await hashRecord(base.scope)).content_hash !== base.scope.content_hash
  )
    throw new Error('Projekt, profil in obseg ne pripadajo isti točni reviziji.');
  for (const id of new Set(
    drafts.flatMap((d) => [
      ...d.evidenceIds,
      ...d.treatments.flatMap((t) => t.evidence_refs.map((r) => r.id)),
    ]),
  )) {
    const e = base.evidence.find((e) => e.id === id);
    if (
      !e ||
      e.workspace_id !== base.project.workspace_id ||
      (await hashRecord(e)).content_hash !== e.content_hash
    )
      throw new Error('Izbrano dokazilo nima točne vsebine ali pripada drugemu prostoru.');
  }
  const categories = base.policy.categories.map((rule) => {
    const draft = drafts.find((d) => d.id === rule.id);
    if (!draft || !draft.reason.trim())
      throw new Error(`Dopolni razlog za skupino ${categoryLabels[rule.id] ?? rule.id}.`);
    const excluded = draft.state === 'excluded' || draft.state === 'not_applicable';
    if (excluded && (!rule.exclusionRuleIds.includes(draft.ruleId) || !draft.evidenceIds.length))
      throw new Error('Izključitev zahteva dovoljeno pravilo in dejansko dokazilo.');
    const members = new Map<string, InventoryRt.SourcePin[]>();
    if (!excluded)
      for (const token of draft.members) {
        const fact = base.facts.find((f) => f.token === token);
        if (!fact?.eligible)
          throw new Error('Izbrani vir ni sprejet ali nima podprtega fizičnega obsega.');
        const existing = members.get(fact.scopeId) ?? [];
        existing.push(fact.source);
        members.set(fact.scopeId, existing);
      }
    if (draft.state === 'present' && !members.size)
      throw new Error('Prisotna skupina zahteva dejansko izbrane postavke.');
    const evidence = draft.evidenceIds.map((id) => {
      const found = base.evidence.find((e) => e.id === id);
      if (!found) throw new Error('Dokazilo ni razrešeno v pripetih virih.');
      return ref(found);
    });
    for (const treatment of draft.treatments) {
      if (
        !rule.exclusionRuleIds.includes(treatment.rule_id) ||
        !treatment.reason.trim() ||
        !treatment.evidence_refs.length ||
        !rule.reportIds.includes(treatment.report_set_id) ||
        !base.profile.module_registry.modules.some((m) => m.module_id === treatment.module_id) ||
        !(
          members.has(treatment.scope_id) ||
          (draft.state !== 'present' && draft.logicalScopeId === treatment.scope_id)
        ) ||
        !treatment.evidence_refs.every((pin) => base.evidence.some((e) => samePin(ref(e), pin)))
      )
        throw new Error('Obravnava modula zahteva dovoljeno pravilo, razlog in pripeta dokazila.');
    }
    return {
      category_id: rule.id,
      category_scope_id: draft.logicalScopeId,
      state: draft.state,
      reason: draft.reason,
      rule_id: excluded ? draft.ruleId : null,
      evidence_refs: evidence,
      members: [...members].map(([scope_id, source_refs]) => ({ scope_id, source_refs })),
      ...(draft.treatments.length ? { module_treatments: draft.treatments } : {}),
    };
  });
  const declaration: InventoryRt.Declaration = {
    format: inventoryFormat,
    workspace_id: base.project.workspace_id,
    project_id: base.project.project_id,
    profile_revision: ref(base.profile),
    assessment_scope_revision: ref(base.scope),
    categories,
  };
  const scopes = new Set<string>();
  for (const category of categories)
    for (const member of category.members) {
      if (scopes.has(member.scope_id))
        throw new Error('Isti fizični obseg je razvrščen v več skupin.');
      scopes.add(member.scope_id);
    }
  for (const fact of base.facts.filter((f) => f.eligible && f.source.namespace === 'base'))
    if (
      !categories.some((c) =>
        c.members.some((m) =>
          m.source_refs.some(
            (s) =>
              s.namespace === fact.source.namespace &&
              s.definition === fact.source.definition &&
              samePin(s.revision, fact.source.revision),
          ),
        ),
      )
    )
      throw new Error(
        'Vključena materialna postavka manjka v popisu. Razvrsti vse vključene postavke.',
      );
  const bytes = new TextEncoder().encode(canonicalJson(declaration));
  if (bytes.length > inventoryLimit)
    throw new Error('Izvirni popis presega podprto omejitev 4 MiB.');
  const input: InventoryRt.Input = {
    expected_project_revision: ref(base.project),
    declaration,
    reason,
  };
  validateContract('inventory_rt', 'Input', input);
  return input;
}
export async function verifyInventoryReceipt(
  input: InventoryRt.Input,
  project: Base.Project,
  receipt: InventoryRt.Receipt,
): Promise<void> {
  validateContract('inventory_rt', 'Receipt', receipt);
  const bytes = canonicalJson(input.declaration);
  if (
    receipt.workspace_id !== project.workspace_id ||
    receipt.project_id !== project.project_id ||
    !samePin(receipt.source_project_revision, input.expected_project_revision) ||
    receipt.reason !== input.reason ||
    receipt.source.content_hash !== (await sha256(bytes)) ||
    receipt.source.byte_length !== new TextEncoder().encode(bytes).length ||
    receipt.source.media_type !== inventoryMedia ||
    (await hashRecord(receipt)).content_hash !== receipt.content_hash ||
    samePin(receipt.project_revision, input.expected_project_revision)
  )
    throw new Error('Potrdilo ne veže točnega poslanega popisa, izvirnika in revizije projekta.');
}
export async function inventoryFromEvidence(
  evidence: Base.Evidence,
  blob?: Blob,
): Promise<InventoryRt.Declaration> {
  if (
    evidence.locator.kind !== 'json' ||
    evidence.locator.pointer !== '' ||
    new TextEncoder().encode(evidence.source_text).length > inventoryLimit ||
    (await hashRecord(evidence)).content_hash !== evidence.content_hash ||
    (blob &&
      (blob.type.split(';')[0].trim().toLowerCase() !== inventoryMedia ||
        blob.size > inventoryLimit ||
        (await blob.text()) !== evidence.source_text)) ||
    (await sha256(evidence.source_text)) !== evidence.source_content_hash
  )
    throw new Error('Izvirni popis, lokator in SHA-256 dokazila se ne ujemajo.');
  const declaration = parseTransportJSON(evidence.source_text);
  validateContract('inventory_rt', 'Declaration', declaration);
  if (canonicalJson(declaration) !== evidence.source_text)
    throw new Error('Izvirni popis nima kanonične vsebine JSON.');
  return declaration as InventoryRt.Declaration;
}

export type InventoryContextFields = Readonly<{
  previousContextId: string;
  intervention: WholeLife.ProjectContext['intervention_type'] | '';
  boundary: string;
  use: string;
  country: string;
  location: string;
}>;

export function baseMaterialPlanOwners(
  base: Pick<Base.CalculationInputBundle, 'material_uses'>,
  lines: readonly Base.CalculationLine[],
): WholeLife.CalculationPlan['process_owners'] {
  const owners = new Map<string, WholeLife.CalculationPlan['process_owners'][number]>();
  const materials = new Map(base.material_uses.map((item) => [item.id, item]));
  if (materials.size !== base.material_uses.length)
    throw new Error('Osnovni izvor podvaja identiteto materialne postavke.');
  for (const line of lines) {
    const material = materials.get(line.material_use_id ?? '');
    if (
      !material ||
      material.inclusion !== 'included' ||
      material.physical_scope_id !== line.scope_id
    )
      throw new Error(
        'Računska vrstica nima svoje točne vključene materialne postavke in fizičnega obsega.',
      );
    const previous = owners.get(line.coverage_key);
    if (
      previous &&
      (previous.owner.namespace !== 'base' ||
        !samePin(previous.owner.target.revision, ref(material)))
    )
      throw new Error('Ista celica osnovnega računa ima različni materialni postavki.');
    owners.set(line.coverage_key, {
      coverage_key: line.coverage_key,
      owner: {
        namespace: 'base',
        target: { definition: 'MaterialUseRevision', revision: ref(material) },
      },
    });
  }
  return [...owners.values()];
}

export function inventoryContextRequest(
  declaration: InventoryRt.Declaration,
  evidence: Base.Evidence,
  slot: WholeLife.ResourceSlot,
  previous: Extract<
    WholeLife.ExtensionResourceRevision,
    { resource_type: 'project_context' }
  > | null,
  policy: InventoryPolicy,
  fields: InventoryContextFields,
  state: 'candidate' | 'accepted',
  reason: string,
  contextId: string,
  previousInventoryEvidenceIds: readonly string[] = [],
): WholeLife.ResourceWriteRequest {
  if (
    !fields.intervention ||
    !fields.boundary.trim() ||
    !fields.use.trim() ||
    !fields.country.trim() ||
    !fields.location.trim() ||
    !reason.trim()
  )
    throw new Error(
      'Dopolni vrsto posega, lokacijo, fizično mejo, funkcionalni namen in razlog pregleda.',
    );
  const old = previous?.payload.contexts.find((c) => c.id === fields.previousContextId);
  if (fields.previousContextId && !old)
    throw new Error('Izbrani izhodiščni Context ni v pripeti reviziji.');
  if (
    old &&
    (old.site_location.country !== fields.country || old.site_location.label !== fields.location)
  )
    throw new Error('Lokacijo obstoječega Contexta najprej uredi v obrazcu razširjenih vhodov.');
  const context: WholeLife.ProjectContext = {
    ...(old ?? {
      construction_period: null,
      commissioning_year: null,
      areas: [],
      retained_items: [],
      existing_asset_policy_id: null,
    }),
    id: contextId,
    evidence_refs: [
      ...(old?.evidence_refs.filter(
        (e) =>
          !samePin(e.revision, ref(evidence)) &&
          !previousInventoryEvidenceIds.includes(e.revision.id),
      ) ?? []),
      { definition: 'Evidence', revision: ref(evidence) },
    ],
    review_state: state,
    data_nature: old?.data_nature ?? 'declared',
    intervention_type: fields.intervention,
    site_location: old?.site_location ?? {
      country: fields.country,
      precision: 'country',
      label: fields.location,
    },
    functional_equivalent: {
      ...(old?.functional_equivalent ?? {
        capacity: {
          state: 'missing',
          quantity_kind: 'count',
          reason: 'Kapaciteta v tem popisu ni določena.',
        },
        performance_requirements: [],
      }),
      use: fields.use,
    },
    physical_boundary: fields.boundary,
    category_statuses: declaration.categories.map(
      ({ category_id, state: status, reason: why, rule_id }) => ({
        category_id,
        state: status,
        reason: why,
        rule_id,
      }),
    ),
    cutoff_rule_id: old?.cutoff_rule_id ?? policy.authorityRuleId,
  };
  const request: WholeLife.ResourceWriteRequest = {
    expected_slot_etag: slot.slot_etag,
    expected_current_revision: slot.current_revision?.revision ?? null,
    replacement: {
      resource_type: 'project_context',
      payload: {
        ...(previous?.payload ?? {
          areas: [],
          factors: [],
          conversions: [],
          construction_activities: [],
        }),
        contexts: [...(previous?.payload.contexts.filter((c) => c.id !== old?.id) ?? []), context],
      },
    },
    reason,
  };
  validateContract('whole_life', 'ResourceWriteRequest', request);
  return request;
}

/** Planning only. Actual numeric construction and current reviews are server
 * gates. Missing owners remain explicit missing coverage; no zero is created. */
export type InventoryPlanBase = Pick<
  Base.CalculationInputBundle,
  'assessment_scope' | 'evidence'
> & {
  readonly source_artifacts: readonly Pick<
    Base.CalculationInputBundle['source_artifacts'][number],
    'artifact_id' | 'content_hash' | 'media_type'
  >[];
};
export async function inventoryCoveragePlan(
  profile: Base.MethodologyProfileRevision,
  base: InventoryPlanBase,
  resources: readonly WholeLife.ExtensionResourceRevision[],
  plan: WholeLife.CalculationPlan,
): Promise<WholeLife.CalculationPlan> {
  const policy = readInventoryPolicy(profile);
  if (!policy) return plan;
  const selected: Array<{
    context: WholeLife.ProjectContext;
    declaration: InventoryRt.Declaration;
  }> = [];
  for (const resource of resources)
    if (resource.resource_type === 'project_context')
      for (const context of resource.payload.contexts) {
        for (const reference of context.evidence_refs) {
          const evidence = base.evidence.find((e) => samePin(reference.revision, ref(e)));
          if (
            !evidence ||
            !base.source_artifacts.some(
              (a) =>
                a.artifact_id === evidence.source_document_id &&
                a.content_hash === evidence.source_content_hash &&
                a.media_type === inventoryMedia,
            )
          )
            continue;
          selected.push({ context, declaration: await inventoryFromEvidence(evidence) });
        }
      }
  if (selected.length !== 1)
    throw new Error(
      'Izbrani osnovni račun še ne vsebuje točnega popisa iz Contexta. Najprej ustvari nov osnovni scenarij in račun po objavi vira.',
    );
  const { context, declaration } = selected[0];
  if (
    context.review_state !== 'accepted' ||
    !samePin(declaration.profile_revision, ref(profile)) ||
    !samePin(declaration.assessment_scope_revision, ref(base.assessment_scope)) ||
    declaration.categories.length !== context.category_statuses.length ||
    !declaration.categories.every((c) =>
      context.category_statuses.some(
        (s) =>
          s.category_id === c.category_id &&
          s.state === c.state &&
          s.reason === c.reason &&
          s.rule_id === c.rule_id,
      ),
    )
  )
    throw new Error(
      'Context, njegov pregled in pripeti popis ne vsebujejo enakih kategorij, razlogov in pravil.',
    );
  const modules = profile.module_registry.modules;
  const atoms = (id: string) => modules.find((m) => m.module_id === id)?.atomic_module_ids ?? [];
  const cells = [...plan.required_coverage];
  for (const category of declaration.categories) {
    const rule = policy.categories.find((r) => r.id === category.category_id);
    if (!rule) throw new Error('Skupina ni v pripetem profilu.');
    const scopes = [
      ...category.members.map((m) => m.scope_id),
      ...(category.state !== 'present' ? [category.category_scope_id] : []),
    ];
    for (const scope of scopes)
      for (const report of rule.reportIds)
        for (const module of rule.moduleIds) {
          const remaining = atoms(module).filter(
            (atom) =>
              !cells.some(
                (c) =>
                  c.scope_id === scope &&
                  c.report_set_id === report &&
                  atoms(c.reporting_module.module_id).includes(atom),
              ),
          );
          if (!remaining.length) continue;
          const ids = remaining.length === atoms(module).length ? [module] : remaining;
          for (const id of ids) {
            if (!modules.some((m) => m.module_id === id))
              throw new Error('Posamezni manjkajoči modul ni razrešen v metodološkem registru.');
            cells.push({
              scope_id: scope,
              report_set_id: report,
              reporting_module: { registry_revision_id: profile.module_registry.id, module_id: id },
              coverage_key: `inventory.${(await sha256(canonicalJson([category.category_id, scope, report, id]))).slice(0, 48)}`,
            });
          }
        }
  }
  return { ...plan, required_coverage: cells };
}
