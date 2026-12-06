import { lazy, Suspense, useEffect, useState } from 'react';
import { useQueries, useQuery } from '@tanstack/react-query';
import { Link, useSearchParams } from 'react-router';
import { OrganizerResults } from './OrganizerResults';
import {
  Box,
  Boxes,
  BrickWall,
  Circle,
  DoorOpen,
  Download,
  Eye,
  EyeOff,
  FileSpreadsheet,
  FileText,
  Frame,
  Layers,
  Leaf,
  MousePointer2,
  Palette,
  Square,
  Warehouse,
  Save,
  Calculator,
  ListTree,
  ShieldCheck,
  CircleHelp,
} from 'lucide-react';
import { useApp } from '../auth';
import { t, useLocale } from '../i18n';
import { Button, Busy, ErrorNotice, Notice, PageTitle, Panel } from '../components/ui';
import { DataTable } from '../components/DataTable';
import { IconSelect } from '../components/IconSelect';
import { OrganizerAssemblyEditor } from '../components/OrganizerAssemblyEditor';
import { OrganizerAssessmentEditor } from '../components/OrganizerAssessmentEditor';
import { BuildingUse } from './BuildingUse';
import { OrganizerDemoStatics } from '../components/OrganizerDemoStatics';
import {
  assemblyQuantities,
  assemblyReadiness,
  assemblyTemplates,
  createAssembly,
  mergeAssemblies,
} from '../domain/organizerAssemblies';
import type { AssemblyEdit, SourceUnits } from '../domain/organizerAssemblies';
import { readOrganizerIfcEvidence } from '../domain/organizerIfcEvidence';
import type { OrganizerIfcEvidence } from '../domain/organizerIfcEvidence';
import { organizerLoadPathScope } from '../domain/organizerLoadPaths';
import { ModelHelp, ModelHelpVisibility } from '../components/ModelHelp';
import {
  LayerQuantities,
  materialLockExplanation,
  SourceRow,
  MaterialSymbol,
  OrganizerChangesView,
} from '../components/OrganizerModelDetails';
import { useWorkbenchSession } from '../components/WorkbenchSession';
import { organizerMaterialChoices, mergeOrganizerEdits } from '../domain/organizerScenario';
import type { ModelOverride, ModelScenario } from '../domain/modelScenarios';
import type { StudyModelElement } from '../domain/ifcStudyModel';
import type { VariantLayer } from '../domain/quarryStudy';
import { readOrganizerPackage } from '../domain/organizerPackage';
import type { OrganizerPackage, OrganizerVariant } from '../domain/organizerPackage';
import type { WorkbenchArtifact } from '../domain/workbenchPersistence';
import { downloadBlob, hashRecord } from '../domain/canonical';
import { GeometryCache } from '../viewers/geometryCache';
import { elementColors, otherElementColor } from '../viewers/elementColors';
import './OrganizerProject.css';

const Canvas = lazy(() => import('../viewers/StudyModelCanvas'));

export function OrganizerProject({
  projectId,
  source,
  view,
  readOnly = false,
}: {
  projectId: string;
  source: WorkbenchArtifact;
  view: string;
  readOnly?: boolean;
}) {
  useLocale();
  const { api } = useApp();
  const data = useQuery({
    queryKey: ['organizer-package', projectId, source.content_hash],
    queryFn: async ({ signal }) =>
      readOrganizerPackage(
        await (
          await api.artifact(source.artifact_id, source.content_hash, {
            signal,
            maxBytes: 8 * 1024 * 1024,
          })
        ).text(),
        projectId,
      ),
  });
  if (data.isPending) return <Busy>{t('Nalagam izvirnike organizatorja …')}</Busy>;
  if (data.error || !data.data) return <ErrorNotice error={data.error} />;
  if (view === 'results')
    return <OrganizerResults data={data.data} packageHash={source.content_hash} />;
  return (
    <SourcePackage
      key={source.content_hash}
      data={data.data}
      view={view}
      sourceHash={source.content_hash}
      readOnly={readOnly}
    />
  );
}

function SourcePackage({
  data,
  view,
  sourceHash,
  readOnly,
}: {
  data: OrganizerPackage;
  view: string;
  sourceHash: string;
  readOnly: boolean;
}) {
  useLocale();
  const { api } = useApp();
  const [search] = useSearchParams();
  const [variantId, setVariantId] = useState(
    data.variants.find((v) => v.id === search.get('variant'))?.id ?? data.variants[0].id,
  );
  const [error, setError] = useState<unknown>(null);
  const session = useWorkbenchSession();
  const [selected, setSelected] = useState<string | null>(null);
  const [edits, setEdits] = useState<ModelOverride[]>([]);
  const [assemblyEdits, setAssemblyEdits] = useState<AssemblyEdit[]>([]);
  const [saving, setSaving] = useState(false);
  const [savedElement, setSavedElement] = useState<string | null>(null);
  const [calculationBlocked, setCalculationBlocked] = useState(false);
  const [helpEnabled, setHelpEnabled] = useState(true);
  const [demoRun, setDemoRun] = useState(0);
  const [demoRunning, setDemoRunning] = useState(false);
  useEffect(() => {
    if (!edits.length && !assemblyEdits.length) return;
    const warn = (event: BeforeUnloadEvent) => {
      event.preventDefault();
      event.returnValue = '';
    };
    window.addEventListener('beforeunload', warn);
    return () => window.removeEventListener('beforeunload', warn);
  }, [edits.length, assemblyEdits.length]);
  const scenario = session.journey.organizerScenario;
  const assemblies = session.journey.organizerAssemblies;
  const unitQueries = useQueries({
    queries: data.variants.map((v) => ({
      queryKey: ['organizer-ifc-evidence', v.ifc.content_hash],
      queryFn: async ({ signal }: { signal: AbortSignal }) =>
        readOrganizerIfcEvidence(
          await (
            await api.artifact(v.ifc.artifact_id, v.ifc.content_hash, {
              signal,
              maxBytes: 16 * 1024 * 1024,
            })
          ).text(),
          v.model,
        ),
      staleTime: Infinity,
    })),
  });
  const units: SourceUnits = Object.fromEntries(
    data.variants.map((v, i) => [v.id, unitQueries[i].data?.lengthUnit?.factorM ?? null]),
  );
  const unitsLoading = unitQueries.some((q) => q.isPending);
  const sourceEvidence = Object.fromEntries(
    data.variants.map((v, i) => [v.id, unitQueries[i].data]),
  );
  const assemblyMap = new Map(
    (assemblies?.elements ?? []).map((e) => [`${e.variantId}:${e.globalId}`, e]),
  );
  for (const edit of assemblyEdits) assemblyMap.set(`${edit.variantId}:${edit.globalId}`, edit);
  const activeAssemblies = [...assemblyMap.values()].filter((e) => e.proposal !== null);
  const changeAssembly = (edit: AssemblyEdit) => {
    if (saving) return;
    setAssemblyEdits((previous) => {
      const remaining = previous.filter(
        (e) => e.variantId !== edit.variantId || e.globalId !== edit.globalId,
      );
      const persisted = assemblies?.elements.find(
        (e) => e.variantId === edit.variantId && e.globalId === edit.globalId,
      );
      return JSON.stringify(persisted) === JSON.stringify(edit) ? remaining : [...remaining, edit];
    });
    setError(null);
    setSavedElement(null);
    setCalculationBlocked(false);
  };
  let scenarioError: unknown = null;
  try {
    mergeOrganizerEdits(data, sourceHash, scenario, edits);
    mergeAssemblies(data, sourceHash, assemblies, []);
  } catch (failure) {
    scenarioError = failure;
  }
  const changeMaterial = (row: VariantLayer, material: string) => {
    if (saving || scenarioError) return;
    const element = variant.model.elements.find((e) => e.globalId === row.globalId)!;
    const edit = createAssembly(
      data,
      variant,
      element,
      variant.id,
      units,
      mergeOrganizerEdits(data, sourceHash, scenario, edits),
    );
    const donor = assemblyTemplates(data, variant, element)
      .flatMap((a) =>
        a.element.layers.map((l) => ({
          variant: a.variant,
          row: a.variant.rows.find((r) => r.id === l.rowId)!,
        })),
      )
      .find((s) => s.row.layer === row.layer && s.row.material === material);
    if (!donor || !edit.proposal) return;
    edit.proposal.layers = edit.proposal.layers.map((l) =>
      l.templateRowId === row.id
        ? { ...l, materialVariantId: donor.variant.id, materialRowId: donor.row.id, density: null }
        : l,
    );
    changeAssembly(edit);
  };
  const save = async (element?: StudyModelElement) => {
    if (saving || scenarioError) return false;
    const chosen = element
      ? edits.filter(
          (o) =>
            o.variantId === variantId &&
            variant.rows.some((r) => r.id === o.rowId && r.globalId === element.globalId),
        )
      : edits;
    const chosenAssemblies = element
      ? assemblyEdits.filter((e) => e.variantId === variantId && e.globalId === element.globalId)
      : assemblyEdits;
    setSaving(true);
    setError(null);
    try {
      const nextAssemblies = mergeAssemblies(data, sourceHash, assemblies, chosenAssemblies);
      const next = mergeOrganizerEdits(data, sourceHash, scenario, chosen);
      next.overrides = next.overrides.filter(
        (o) =>
          !chosenAssemblies.some(
            (a) =>
              a.variantId === o.variantId &&
              data.variants
                .find((v) => v.id === o.variantId)
                ?.rows.some((r) => r.id === o.rowId && r.globalId === a.globalId),
          ),
      );
      await session.saveJourney({
        ...session.journey,
        organizerScenario: next,
        organizerAssemblies: nextAssemblies,
      });
      setAssemblyEdits((current) =>
        current.filter(
          (e) => !chosenAssemblies.some((a) => JSON.stringify(a) === JSON.stringify(e)),
        ),
      );
      setEdits((current) =>
        current.filter(
          (o) =>
            !chosen.some(
              (c) =>
                c.variantId === o.variantId && c.rowId === o.rowId && c.material === o.material,
            ),
        ),
      );
      if (element) setSavedElement(`${variantId}:${element.globalId}`);
      else setCalculationBlocked(true);
      return true;
    } catch (failure) {
      setError(failure);
      return false;
    } finally {
      setSaving(false);
    }
  };
  const variant = data.variants.find((v) => v.id === variantId)!;
  const exportReview = async () => {
    try {
      const draft = mergeAssemblies(data, sourceHash, assemblies, assemblyEdits);
      const payload = {
        format: 'building-carbon.structural-review-draft/1',
        sourceHash,
        projectId: data.projectId,
        sourceArchiveHash: data.archiveHash,
        quantityAlgorithm: 'source-area-thickness-density/1; decimal-half-up-6',
        status: 'unverified',
        solver: null,
        units,
        sources: data.variants.map((v) => ({ variantId: v.id, ifc: v.ifc, workbook: v.workbook })),
        assemblies: draft.elements.map((e) => ({
          ...e,
          readiness: assemblyReadiness(e),
          proposedLoadScope: organizerLoadPathScope(
            data.variants.find((v) => v.id === e.variantId)!,
            e.globalId,
            draft.elements,
          ),
          templateIfcEvidence:
            sourceEvidence[e.proposal!.templateVariantId]?.elements.find(
              (source) => source.globalId === e.proposal!.templateGlobalId,
            ) ?? null,
          quantities: assemblyQuantities(data, e, units).map((q) => ({
            templateRowId: q.layer.templateRowId,
            material: q.material.row.material,
            materialVariantId: q.material.variant.id,
            materialSourceHash: q.material.variant.ifc.content_hash,
            materialIfcEvidence:
              sourceEvidence[q.material.variant.id]?.materials.filter(
                (m) =>
                  m.name === q.material.row.material &&
                  sourceEvidence[q.material.variant.id]?.elements
                    .find((e) => e.globalId === q.material.row.globalId)
                    ?.materials.some((link) => link.materialRef === m.materialRef),
              ) ?? [],
            materialRowId: q.material.row.id,
            sourceRow: q.material.row.sourceRow,
            thicknessM: q.layer.thicknessM,
            densityKgM3: q.density,
            densityOrigin: q.densityOrigin,
            densityEvidence: q.layer.density?.evidence ?? null,
            densitySourceMassKg: q.material.row.mass,
            densitySourceVolumeM3: q.material.row.volume,
            templateSourceVolumeM3: q.base.row.volume,
            volumeM3: q.volume,
            massKg: q.mass,
            areaM2: q.area,
          })),
        })),
      };
      const fingerprint = (await hashRecord(payload)).content_hash;
      downloadBlob(
        new Blob([JSON.stringify({ ...payload, fingerprint }, null, 2)], {
          type: 'application/json',
        }),
        'structural-review-draft.json',
      );
    } catch (failure) {
      setError(failure);
    }
  };
  const titles: Record<string, string> = {
    overview: 'Izvirniki organizatorja',
    workflow: 'Izvorne datoteke',
    inventory: 'Izvorni popis',
    model: 'Izvorni 3D-model',
    scope: 'Podatki za LCA še niso določeni',
    imports: 'Uvoz',
    sources: 'Viri in dokazila',
    matching: 'Povezave materialov',
    lifecycle: 'Prevoz in življenjski scenarij',
    'average-replacements': 'Povprečne zamenjave',
    energy: 'Energija in voda',
    'building-use': 'Uporaba stavbe',
    results: 'Izračun',
    alternatives: 'Alternative',
    compare: 'Primerjava',
    reports: 'Poročilo in pregled',
    jobs: 'Opravila',
  };
  const download = async (source: WorkbenchArtifact, name: string) => {
    try {
      setError(null);
      downloadBlob(await api.artifact(source.artifact_id, source.content_hash), name);
    } catch (failure) {
      setError(failure);
    }
  };
  const originalFiles = data.variants.flatMap((v) => [
    { variant: v.name, name: v.ifcName, source: v.ifc, type: 'IFC' },
    { variant: v.name, name: v.workbookName, source: v.workbook, type: 'Excel' },
  ]);
  return (
    <ModelHelpVisibility.Provider value={helpEnabled}>
      <div className="organizer-project" data-model-help={helpEnabled ? 'on' : 'off'}>
        <div className={view === 'model' ? 'organizer-model-title' : undefined}>
          {view === 'model' && (
            <span className="organizer-title-symbol">
              <Box size={24} aria-hidden="true" />
            </span>
          )}
          <PageTitle
            title={t(titles[view] ?? 'Podatki za LCA še niso določeni')}
            action={
              view === 'model' ? (
                <Button
                  disabled={saving || demoRunning || !!scenarioError}
                  onClick={() =>
                    void (async () => {
                      if (await save()) setDemoRun((n) => n + 1);
                    })()
                  }
                >
                  <Calculator size={16} aria-hidden="true" />
                  {saving ? t('Shranjujem …') : t('Shrani vse in preračunaj')}
                </Button>
              ) : undefined
            }
            description={
              view === 'model'
                ? undefined
                : t('Vsebina prejetega paketa: modeli IFC in pripadajoči Excelovi popisi.')
            }
          />
        </div>
        <ErrorNotice error={error} />
        {view === 'model' && (
          <>
            <ErrorNotice error={scenarioError} />
            {!!scenarioError && (
              <Button
                variant="outline"
                onClick={() => {
                  session.setJourney((journey) => ({
                    ...journey,
                    organizerScenario: undefined,
                    organizerAssemblies: undefined,
                  }));
                  setEdits([]);
                  setAssemblyEdits([]);
                }}
              >
                {t('Odstrani zastareli delovni scenarij')}
              </Button>
            )}
            {!scenarioError && (
              <OrganizerChangesView
                data={data}
                saved={
                  scenario && {
                    ...scenario,
                    overrides: scenario.overrides.filter(
                      (o) =>
                        !activeAssemblies.some(
                          (a) =>
                            a.variantId === o.variantId &&
                            data.variants
                              .find((v) => v.id === o.variantId)
                              ?.rows.some((r) => r.id === o.rowId && r.globalId === a.globalId),
                        ),
                    ),
                  }
                }
                edits={edits}
                disabled={saving}
                onDiscard={() => {
                  setEdits([]);
                  setError(null);
                  setCalculationBlocked(false);
                }}
                onSelect={(id, guid) => {
                  setVariantId(id);
                  setSelected(guid);
                }}
              />
            )}
            {!scenarioError && (activeAssemblies.length > 0 || assemblyEdits.length > 0) && (
              <Panel className="assembly-review">
                <h2>
                  <Layers size={18} aria-hidden="true" />
                  {t('Predlogi sestav')} · {activeAssemblies.length}
                </h2>
                <div className="assembly-review-list">
                  {[...assemblyMap.values()].map((edit) => {
                    const v = data.variants.find((v) => v.id === edit.variantId)!;
                    const e = v.model.elements.find((e) => e.globalId === edit.globalId)!;
                    const from = v.rows.filter((r) => r.globalId === e.globalId);
                    return (
                      <details key={`${edit.variantId}:${edit.globalId}`}>
                        <summary>
                          <button
                            type="button"
                            onClick={(event) => {
                              event.preventDefault();
                              setVariantId(v.id);
                              setSelected(e.globalId);
                            }}
                          >
                            {v.name} · {e.tag} · {e.storey}
                          </button>
                          <span>
                            {assemblyEdits.some(
                              (a) => a.variantId === v.id && a.globalId === e.globalId,
                            )
                              ? t('Neshranjeno')
                              : t('Shranjeno')}
                          </span>
                        </summary>
                        <p>
                          {from.map((r) => r.material).join(' · ')} →{' '}
                          {edit.proposal
                            ? edit.proposal.layers
                                .map((l) => {
                                  const donor = data.variants.find(
                                    (v) => v.id === l.materialVariantId,
                                  )!;
                                  return `${donor.rows.find((r) => r.id === l.materialRowId)!.material}${l.thicknessM ? ` (${l.thicknessM} m)` : ''}`;
                                })
                                .join(' · ')
                            : t('Izvorna sestava')}
                        </p>
                        <p>{t('Statika ni preverjena')}</p>
                      </details>
                    );
                  })}
                </div>
                <div className="actions">
                  <Button
                    variant="outline"
                    disabled={saving || !activeAssemblies.length}
                    onClick={() => void exportReview()}
                  >
                    <Download size={15} />
                    {t('Prenesi predlog za statični pregled')}
                  </Button>
                  {!!assemblyEdits.length && (
                    <Button
                      variant="quiet"
                      disabled={saving}
                      onClick={() => {
                        setAssemblyEdits([]);
                        setError(null);
                      }}
                    >
                      {t('Zavrzi neshranjene sestave')}
                    </Button>
                  )}
                </div>
              </Panel>
            )}
            {calculationBlocked && (
              <Panel className="organizer-calculation-blocked" role="status">
                <h2>
                  <Calculator size={18} aria-hidden="true" />
                  {t(
                    'Spremembe so shranjene. Količine predlogov so osvežene; CO₂ še ni izračunan.',
                  )}
                </h2>
                <p>{t('Za preračun tega izvornega projekta manjkajo:')}</p>
                <ul>
                  <li>{t('EPD-ji, emisijski faktorji in potrjene povezave')}</li>
                  <li>{t('Metodologija in vključene faze')}</li>
                  <li>{t('Pregledane količine za nadomestne materiale')}</li>
                </ul>
              </Panel>
            )}
            {!scenarioError && (
              <OrganizerDemoStatics
                projectId={data.projectId}
                packageHash={sourceHash}
                sourceHash={variant.ifc.content_hash}
                dirty={!!edits.length || !!assemblyEdits.length || saving}
                runSequence={demoRun}
                onRunning={setDemoRunning}
                onSelect={(guid) => setSelected(guid)}
              />
            )}
          </>
        )}
        {view === 'overview' && (
          <>
            <div className="model-metrics">
              <div>
                <small>{t('Izvorne datoteke')}</small>
                <strong>{originalFiles.length}</strong>
                <span>{t('IFC in Excel')}</span>
              </div>
              <div>
                <small>{t('Ločene variante')}</small>
                <strong>{data.variants.length}</strong>
                <span>{t('Alternativ se ne sešteva')}</span>
              </div>
              <div>
                <small>{t('GWP')}</small>
                <strong>—</strong>
                <span>{t('EPD-ji in faktorji niso priloženi')}</span>
              </div>
            </div>
            <Panel>
              <h2>{t('Kaj je v projektu')}</h2>
              <p>
                {t(
                  'Geometrija, elementi, materialni sloji in količine so prebrani iz izvirnikov. Prazne vrednosti ostajajo neznane.',
                )}
              </p>
              <div className="actions">
                <Button asChild>
                  <Link to={`/projects/${data.projectId}/model`}>
                    <Box size={16} />
                    {t('Odpri izvorni 3D-model')}
                  </Link>
                </Button>
                <Button asChild variant="outline">
                  <Link to={`/projects/${data.projectId}/inventory`}>
                    <FileSpreadsheet size={16} />
                    {t('Preglej izvorni popis')}
                  </Link>
                </Button>
              </div>
            </Panel>
          </>
        )}
        {(view === 'overview' || view === 'workflow') && (
          <Panel className="flush">
            <div className="panel-padding">
              <h2>{t('Datoteke iz prejetega ZIP-a')}</h2>
              <p className="muted">{data.archiveName}</p>
            </div>
            <DataTable
              data={originalFiles}
              minTableWidth={760}
              caption={t('Izvorne datoteke organizatorja')}
              mobileRow={(file) => (
                <div className="organizer-file-card">
                  <strong>{file.name}</strong>
                  <span className="muted">
                    {file.variant} · {file.type}
                  </span>
                  <Button variant="outline" onClick={() => void download(file.source, file.name)}>
                    <Download size={16} aria-hidden="true" />
                    {t('Prenesi izvirnik')}
                  </Button>
                </div>
              )}
              columns={[
                { key: 'variant', title: t('Varianta'), value: (r) => r.variant },
                { key: 'name', title: t('Datoteka'), value: (r) => r.name },
                { key: 'type', title: t('Vrsta'), value: (r) => r.type },
                {
                  key: 'action',
                  title: t('Izvirnik'),
                  value: () => '',
                  render: (r) => (
                    <Button variant="outline" onClick={() => void download(r.source, r.name)}>
                      <Download size={16} />
                      {t('Prenesi izvirnik')}
                    </Button>
                  ),
                },
              ]}
            />
            <details className="technical panel-padding">
              <summary>{t('Kontrolne vsote izvirnikov')}</summary>
              <p>
                {data.archiveName}
                <br />
                <code>{data.archiveHash}</code>
              </p>
              {originalFiles.map((file) => (
                <p key={file.source.artifact_id}>
                  {file.name}
                  <br />
                  <code>{file.source.content_hash}</code>
                </p>
              ))}
            </details>
          </Panel>
        )}
        {(view === 'model' || view === 'inventory') && (
          <>
            <Panel className="organizer-variant-bar">
              <span className="organizer-inline-label">
                <Layers size={16} aria-hidden="true" />
                {t('Izvorna varianta')}
              </span>
              <IconSelect
                label={t('Izvorna varianta')}
                hint={
                  helpEnabled
                    ? t(
                        'Izbereš izvorni IFC in popis: A – beton, B – opeka ali C – les. S tem preklopiš celoten model. Material posameznega sloja spremeniš v desnem pregledu elementa.',
                      )
                    : undefined
                }
                value={variantId}
                onChange={(id) => {
                  setVariantId(id);
                  setSelected(null);
                }}
                options={data.variants.map((v) => {
                  const Icon =
                    v.id === 'A' ? Warehouse : v.id === 'B' ? BrickWall : v.id === 'C' ? Leaf : Box;
                  return {
                    value: v.id,
                    label: v.name,
                    icon: <Icon size={16} aria-hidden="true" />,
                  };
                })}
              />
              <span className="organizer-count organizer-count-first">
                <Boxes size={16} aria-hidden="true" />
                {variant.elementCount}
                {t(' elementov')}
              </span>
              <span className="organizer-count">
                <Layers size={16} aria-hidden="true" />
                {variant.rows.length}
                {t(' materialnih slojev')}
              </span>
              {view === 'model' && (
                <button
                  type="button"
                  role="switch"
                  aria-checked={helpEnabled}
                  aria-label={t('Prikaži pojasnila')}
                  className="organizer-help-toggle"
                  onClick={() => setHelpEnabled((value) => !value)}
                >
                  <CircleHelp size={16} aria-hidden="true" />
                  <span className="organizer-help-toggle-track" aria-hidden="true" />
                </button>
              )}
            </Panel>
            {view === 'model' ? (
              <OriginalModel
                key={variant.id}
                variant={variant}
                data={data}
                selected={selected}
                onSelect={setSelected}
                scenario={scenario}
                edits={edits}
                onChange={changeMaterial}
                onSave={(element) => void save(element)}
                saving={saving}
                disabled={!!scenarioError || session.persistence === 'error' || unitsLoading}
                assembly={!scenarioError ? assemblyMap.get(`${variant.id}:${selected}`) : undefined}
                assemblyDirty={assemblyEdits.some(
                  (e) => e.variantId === variant.id && e.globalId === selected,
                )}
                onAssemblyChange={changeAssembly}
                onBeginAssembly={(element) =>
                  changeAssembly(
                    createAssembly(
                      data,
                      variant,
                      element,
                      variant.id,
                      units,
                      mergeOrganizerEdits(data, sourceHash, scenario, edits),
                    ),
                  )
                }
                units={units}
                sourceEvidence={sourceEvidence}
                allAssemblies={!scenarioError ? activeAssemblies : []}
                unitsLoading={unitsLoading}
                savedElement={savedElement === `${variantId}:${selected}`}
              />
            ) : (
              <Panel className="flush">
                <div className="panel-padding">
                  <h2>{variant.workbookName}</h2>
                  <p>
                    {t('Vsaka vrstica ostane povezana z izvirno vrstico Excela in elementom IFC.')}
                  </p>
                </div>
                <DataTable
                  data={variant.rows}
                  minTableWidth={880}
                  caption={t('Izvorni materialni sloji')}
                  columns={[
                    { key: 'tag', title: t('Element'), value: (r) => r.tag },
                    { key: 'storey', title: t('Etaža'), value: (r) => r.storey },
                    { key: 'layer', title: t('Sloj'), value: (r) => r.layer },
                    { key: 'material', title: t('Material'), value: (r) => r.material },
                    { key: 'area', title: t('Površina (m²)'), value: (r) => r.area ?? '—' },
                    { key: 'volume', title: t('Prostornina (m³)'), value: (r) => r.volume ?? '—' },
                    { key: 'mass', title: t('Masa (kg)'), value: (r) => r.mass ?? '—' },
                    { key: 'source', title: t('Vrstica Excel'), value: (r) => r.sourceRow },
                  ]}
                />
              </Panel>
            )}
          </>
        )}
        {view === 'lifecycle' && (
          <OrganizerAssessmentEditor sourceHash={sourceHash} readOnly={readOnly} data={data} />
        )}
        {view === 'building-use' && (
          <BuildingUse
            sourceOnly
            embedded
            energyContext={{
              data,
              packageHash: sourceHash,
              variantId,
              onVariantChange: setVariantId,
              assemblies,
              legacy: scenario,
              readOnly,
            }}
          />
        )}
        {!['overview', 'workflow', 'model', 'inventory', 'lifecycle', 'building-use'].includes(
          view,
        ) && (
          <Panel>
            <h2>{t('Paket ne določa podatkov za oceno ogljičnega odtisa')}</h2>
            <DataTable
              data={[
                t('Lokacija stavbe'),
                t('Leto začetka ocene'),
                t('Referenčno obdobje'),
                t('Funkcionalna enakovrednost variant'),
                t('Metodologija in vključene faze'),
                t('EPD-ji, emisijski faktorji in potrjene povezave'),
              ]}
              caption={t('Manjkajoči podatki za LCA')}
              columns={[
                { key: 'name', title: t('Podatek'), value: (r) => r },
                { key: 'status', title: t('Stanje'), value: () => t('Ni določeno v paketu') },
              ]}
            />
            <Notice>
              {t(
                'Projekt je namenjen pregledu izvirnikov. Za GWP je treba posebej določiti obseg in pregledati okoljske podatke. Tehnične privzete nastavitve aplikacije niso podatki organizatorjev.',
              )}
            </Notice>
          </Panel>
        )}
        {view !== 'model' && (
          <p className="muted organizer-origin-note">
            <FileText size={14} aria-hidden="true" />{' '}
            {t('Izvorni paket · brez dodatnih EPD-jev, faktorjev in scenarijev zamenjav')}
          </p>
        )}
      </div>
    </ModelHelpVisibility.Provider>
  );
}

const elementIcons = {
  IFCWALL: BrickWall,
  IFCSLAB: Layers,
  IFCFOOTING: Warehouse,
  IFCWINDOW: Frame,
  IFCDOOR: DoorOpen,
};

function OriginalModel({
  variant,
  data,
  selected,
  onSelect,
  scenario,
  edits,
  onChange,
  onSave,
  saving,
  disabled,
  savedElement,
  assembly,
  assemblyDirty,
  onAssemblyChange,
  onBeginAssembly,
  units,
  unitsLoading,
  sourceEvidence,
  allAssemblies,
}: {
  variant: OrganizerVariant;
  data: OrganizerPackage;
  selected: string | null;
  onSelect: (id: string | null) => void;
  scenario: ModelScenario | undefined;
  edits: ModelOverride[];
  onChange: (row: VariantLayer, material: string) => void;
  onSave: (element: StudyModelElement) => void;
  saving: boolean;
  disabled: boolean;
  savedElement: boolean;
  assembly: AssemblyEdit | undefined;
  assemblyDirty: boolean;
  onAssemblyChange: (edit: AssemblyEdit) => void;
  onBeginAssembly: (element: StudyModelElement) => void;
  units: SourceUnits;
  unitsLoading: boolean;
  sourceEvidence: Record<string, OrganizerIfcEvidence | undefined>;
  allAssemblies: AssemblyEdit[];
}) {
  useLocale();
  const session = useWorkbenchSession();
  const [enabled, setEnabled] = useState(true);
  const [colorMode, setColorMode] = useState('types');
  const [loadPathVisible, setLoadPathVisible] = useState(false);
  useEffect(() => setLoadPathVisible(false), [selected]);
  const loadScope = selected ? organizerLoadPathScope(variant, selected, allAssemblies) : null;
  const [cache] = useState(() => new GeometryCache());
  useEffect(() => () => cache.clear(), [cache]);
  const element = variant.model.elements.find((e) => e.globalId === selected);
  const elementEdits = edits.filter(
    (o) =>
      o.variantId === variant.id &&
      variant.rows.some((r) => r.id === o.rowId && r.globalId === selected),
  );
  const legend = [
    ...elementColors.filter((entry) =>
      variant.model.elements.some((e) => e.kind.toUpperCase() === entry.kind),
    ),
    ...(variant.model.elements.some(
      (e) => !elementColors.some((entry) => entry.kind === e.kind.toUpperCase()),
    )
      ? [{ kind: 'OTHER', label: 'Drugi elementi', color: otherElementColor }]
      : []),
  ];
  const colors =
    colorMode === 'types'
      ? legend.map((entry) => ({
          color: entry.color,
          guids: variant.model.elements
            .filter((e) =>
              entry.kind === 'OTHER'
                ? !elementColors.some((known) => known.kind === e.kind.toUpperCase())
                : e.kind.toUpperCase() === entry.kind,
            )
            .map((e) => e.globalId),
        }))
      : [];
  const toolbar = (
    <>
      <div className="model-help-control">
        <IconSelect
          label={t('Barvni prikaz')}
          value={colorMode}
          onChange={setColorMode}
          options={[
            {
              value: 'types',
              label: t('Vrste elementov'),
              icon: <Palette size={16} aria-hidden="true" />,
            },
            {
              value: 'neutral',
              label: t('Nevtralni prikaz'),
              icon: <Circle size={16} aria-hidden="true" />,
            },
          ]}
        />
        <ModelHelp kind="colors" label={t('Barvni prikaz')} />
      </div>
      <div className="model-help-control">
        <Button variant="outline" onClick={() => setEnabled(!enabled)}>
          {enabled ? <EyeOff size={16} aria-hidden="true" /> : <Eye size={16} aria-hidden="true" />}
          {enabled ? t('Izklopi 3D') : t('Vklopi 3D')}
        </Button>
        <ModelHelp kind="display" label={enabled ? t('Izklopi 3D') : t('Vklopi 3D')} />
      </div>
    </>
  );
  return (
    <div className="model-split">
      <section className="model-stage">
        {enabled ? (
          <Suspense fallback={<Busy>{t('Pripravljam 3D-model …')}</Busy>}>
            <Canvas
              variant={variant}
              selected={selected}
              visible={
                loadPathVisible && loadScope?.edges.length
                  ? loadScope.nodes.map((n) => n.element.globalId)
                  : null
              }
              colors={colors}
              onPick={onSelect}
              cache={cache}
              toolbar={toolbar}
            />
          </Suspense>
        ) : (
          <>
            <div className="study-view-tools">
              <div className="study-display-tools">{toolbar}</div>
            </div>
            <p className="panel-padding">
              {t('3D je izklopljen. Seznam elementov ostaja dosegljiv.')}
            </p>
          </>
        )}
        <div className="panel-padding organizer-color-key">
          <ul aria-label={t('Legenda barv')}>
            {(colorMode === 'types' ? legend : []).map((entry) => {
              const Icon = elementIcons[entry.kind as keyof typeof elementIcons] ?? Square;
              return (
                <li key={entry.kind}>
                  <Icon
                    size={16}
                    style={{ color: `#${entry.color.toString(16).padStart(6, '0')}` }}
                    aria-hidden="true"
                  />
                  {t(entry.label)}
                </li>
              );
            })}
            <li>
              <MousePointer2 size={16} style={{ color: '#256aab' }} aria-hidden="true" />
              {t('Izbrani element')}
            </li>
          </ul>
        </div>
        <details className="model-inventory">
          <summary>
            <ListTree size={16} aria-hidden="true" />
            {t('Seznam elementov')} · {variant.elementCount}
          </summary>
          <div className="model-element-list">
            {variant.model.elements.map((e) => (
              <button
                key={e.globalId}
                type="button"
                aria-pressed={selected === e.globalId}
                onClick={() => onSelect(e.globalId)}
              >
                <strong>{e.tag}</strong>
                <span>{e.name}</span>
                <small>{e.storey}</small>
              </button>
            ))}
          </div>
        </details>
      </section>
      <aside className="model-inspector">
        <ErrorNotice error={session.persistenceError} />
        {session.persistence === 'error' && (
          <Button variant="outline" onClick={() => void session.flush().catch(() => undefined)}>
            {t('Ponovno shrani zamenjave')}
          </Button>
        )}
        {element ? (
          <>
            <h2>
              {element.tag} · {element.name}
            </h2>
            <div className="organizer-element-facts">
              <div className="organizer-fact" data-tone="blue">
                <ModelHelp kind="storey" label={t('Etaža')} />
                <Layers size={14} aria-hidden="true" />
                <span>{t('Etaža')}</span>
                <strong>{element.storey}</strong>
              </div>
              <div className="organizer-fact organizer-load-bearing-fact" data-tone="amber">
                <ModelHelp kind="bearing" label={t('Nosilnost')} />
                <ShieldCheck size={14} aria-hidden="true" />
                <span>{t('Nosilnost')}</span>
                <strong>
                  {element.loadBearing === null
                    ? t('Nosilnost v izvirniku ni določena')
                    : element.loadBearing
                      ? t('Nosilni element')
                      : t('Nenosilni element')}
                </strong>
              </div>
              <div className="organizer-fact" data-tone="green">
                <ModelHelp kind="elementType" label={t('Vrsta elementa')} />
                <Box size={14} aria-hidden="true" />
                <span>{t('Vrsta elementa')}</span>
                <strong>{element.kind}</strong>
              </div>
              {element.bearingSource && (
                <div className="organizer-fact organizer-bearing-fact" data-tone="neutral">
                  <ModelHelp kind="bearingSource" label={t('Vir nosilnosti')} />
                  <FileText size={14} aria-hidden="true" />
                  <span>{t('Vir nosilnosti')}</span>
                  <strong>{element.bearingSource}</strong>
                </div>
              )}
            </div>
            {assembly?.proposal ? (
              <OrganizerAssemblyEditor
                key={`${element.globalId}:${assembly.proposal.templateVariantId}`}
                data={data}
                variant={variant}
                element={element}
                edit={assembly}
                units={units}
                sourceEvidence={sourceEvidence}
                allAssemblies={allAssemblies}
                loadPathVisible={loadPathVisible}
                onShowLoadPath={() => setLoadPathVisible((v) => !v)}
                disabled={disabled || saving}
                onChange={onAssemblyChange}
                onReset={() => onAssemblyChange({ ...assembly, proposal: null })}
              />
            ) : (
              <>
                <div className="assembly-start">
                  <Button
                    variant="outline"
                    disabled={disabled || saving || unitsLoading}
                    onClick={() => onBeginAssembly(element)}
                  >
                    <Layers size={16} />
                    {t('Uredi celotno sestavo in debeline')}
                  </Button>
                  <p>{t('Ločen predlog z novimi količinami in podatki za statični pregled.')}</p>
                </div>
                <div className="model-layer-list">
                  {variant.rows
                    .filter((r) => r.globalId === selected)
                    .map((r) => (
                      <div key={r.id} className="organizer-layer-card">
                        <div className="organizer-layer-header">
                          <span className="organizer-layer-heading">
                            <MaterialSymbol data={data} material={r.material} />
                            {r.layer}. {r.material}
                          </span>
                          <SourceRow row={r} />
                        </div>
                        <LayerQuantities row={r} showSource={false} />
                        <div className="field organizer-material-field">
                          <span className="field-label">
                            {t('Material sloja {0}', { 0: r.layer })}
                          </span>
                          <div className="model-help-control">
                            <IconSelect
                              label={t('Material sloja {0}', { 0: r.layer })}
                              disabled={disabled || saving}
                              value={
                                edits.find((o) => o.variantId === variant.id && o.rowId === r.id)
                                  ?.material ??
                                scenario?.overrides.find(
                                  (o) => o.variantId === variant.id && o.rowId === r.id,
                                )?.material ??
                                r.material
                              }
                              onChange={(material) => onChange(r, material)}
                              options={organizerMaterialChoices(data, variant, r).map((choice) => ({
                                value: choice.material,
                                label: choice.material,
                                icon: <MaterialSymbol data={data} material={choice.material} />,
                                disabledReason: choice.reason
                                  ? materialLockExplanation(variant, r, choice.reason)
                                  : undefined,
                              }))}
                            />
                            <ModelHelp
                              kind="material"
                              label={t('Material sloja {0}', { 0: r.layer })}
                            />
                          </div>
                        </div>
                        {(elementEdits.some((o) => o.rowId === r.id) ||
                          scenario?.overrides.some(
                            (o) => o.variantId === variant.id && o.rowId === r.id,
                          )) && (
                          <small className="organizer-proposal">
                            {elementEdits.some((o) => o.rowId === r.id)
                              ? t('Neshranjeno')
                              : t('Shranjeno')}
                          </small>
                        )}
                      </div>
                    ))}
                </div>
              </>
            )}
            <div className="organizer-element-save">
              <Button
                disabled={saving || disabled || (!elementEdits.length && !assemblyDirty)}
                onClick={() => onSave(element)}
              >
                <Save size={16} aria-hidden="true" />
                {saving ? t('Shranjujem …') : t('Shrani element')}
              </Button>
              {savedElement && (
                <span role="status">{t('Element je shranjen · brez preračuna')}</span>
              )}
            </div>
          </>
        ) : (
          <div className="model-pick-hint">
            <Box size={36} />
            <h2>{t('Izberi element izvirnega modela')}</h2>
            <p>
              {t(
                'Klikni model ali izberi element na seznamu za pregled izvornih slojev in količin.',
              )}
            </p>
          </div>
        )}
      </aside>
    </div>
  );
}
