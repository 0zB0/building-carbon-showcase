import { useState } from 'react';
import { ArrowRight, ClipboardList, Layers, Plus, RotateCcw, Trash2 } from 'lucide-react';
import { t, useLocale } from '../i18n';
import type { OrganizerPackage, OrganizerVariant } from '../domain/organizerPackage';
import type { StudyModelElement } from '../domain/ifcStudyModel';
import {
  assemblyQuantities,
  assemblyReadiness,
  assemblySource,
  assemblyTemplates,
  assemblyTotals,
  createAssembly,
  sourceThickness,
} from '../domain/organizerAssemblies';
import type {
  AssemblyEdit,
  AssemblyLayer,
  EngineeringField,
  SourceUnits,
} from '../domain/organizerAssemblies';
import { organizerMaterialChoices } from '../domain/organizerScenario';
import type { OrganizerIfcEvidence } from '../domain/organizerIfcEvidence';
import {
  OrganizerSourceElementEvidence,
  OrganizerSourceMaterialEvidence,
} from './OrganizerSourceEvidence';
import { OrganizerLoadPathView } from './OrganizerLoadPathView';
import { IconSelect } from './IconSelect';
import { Button } from './ui';
import {
  LayerQuantities,
  MaterialSymbol,
  SourceRow,
  materialLockExplanation,
} from './OrganizerModelDetails';

const engineeringLabels: Record<EngineeringField, string> = {
  supports: 'Podpore in robni pogoji',
  connections: 'Stiki in pritrdila',
  loads: 'Obtežbe in kombinacije',
  mechanics: 'Mehanske lastnosti sestave',
};
const engineeringHints: Record<EngineeringField, string> = {
  supports: 'Kje je element podprt in kateri pomiki ali zasuki so omejeni?',
  connections: 'Način povezave s ploščami, stenami ali profili; razmiki in pritrdila.',
  loads: 'Velikost, enota, smer in območje delovanja; vir stalnih in spremenljivih obtežb.',
  mechanics:
    'Materialni razredi in projektne vrednosti; pri lahki sestavi še profili, razmiki in obloge.',
};
export function OrganizerAssemblyEditor({
  data,
  variant,
  element,
  edit,
  units,
  disabled,
  onChange,
  onReset,
  sourceEvidence,
  allAssemblies,
  loadPathVisible,
  onShowLoadPath,
}: {
  data: OrganizerPackage;
  variant: OrganizerVariant;
  element: StudyModelElement;
  edit: AssemblyEdit;
  units: SourceUnits;
  disabled: boolean;
  onChange: (edit: AssemblyEdit) => void;
  onReset: () => void;
  sourceEvidence: Record<string, OrganizerIfcEvidence | undefined>;
  allAssemblies: AssemblyEdit[];
  loadPathVisible: boolean;
  onShowLoadPath: () => void;
}) {
  useLocale();
  const [from, setFrom] = useState(''),
    [pathEvidence, setPathEvidence] = useState('');
  const p = edit.proposal!;
  const template = data.variants.find((v) => v.id === p.templateVariantId)!;
  const quantities = assemblyQuantities(data, edit, units);
  const totals = assemblyTotals(quantities);
  const readiness = assemblyReadiness(edit);
  const patchLayer = (index: number, patch: Partial<AssemblyLayer>) =>
    onChange({
      ...edit,
      proposal: { ...p, layers: p.layers.map((l, i) => (i === index ? { ...l, ...patch } : l)) },
    });
  const availableFrom = variant.model.elements.filter(
    (e) =>
      e.globalId !== element.globalId &&
      !p.loadPaths.some((path) => path.fromGlobalId === e.globalId),
  );
  return (
    <section className="assembly-editor" aria-label={t('Predlog sestave elementa')}>
      <div className="assembly-heading">
        <Layers size={17} aria-hidden="true" />
        <h3>{t('Predlog sestave')}</h3>
        <span className="assembly-status">{t('Statika ni preverjena')}</span>
      </div>
      <label className="field">
        <span className="field-label">{t('Celotna izvorna sestava')}</span>
        <IconSelect
          label={t('Celotna izvorna sestava')}
          value={p.templateVariantId}
          disabled={disabled}
          options={assemblyTemplates(data, variant, element).map((a) => ({
            value: a.variant.id,
            label: `${a.variant.name} · ${a.element.layers.length} ${t('slojev')}`,
            icon: <Layers size={16} aria-hidden="true" />,
          }))}
          onChange={(id) => onChange(createAssembly(data, variant, element, id, units))}
        />
      </label>
      <p className="assembly-caption">
        {t(
          'Izbira prenese vse sloje izvorne sestave. Geometrija 3D še vedno prikazuje izvorni IFC.',
        )}
      </p>
      <div className="assembly-total">
        <span>{t('Masa predloga (kg)')}</span>
        <strong>{totals.mass ?? '—'}</strong>
      </div>
      <small className="assembly-caption">
        {t('Predlog količin · zaokroženo na 6 decimalnih mest · brez potrditve za izvedbo')}
      </small>
      <details className="assembly-provenance">
        <summary>{t('Izvorne količine izbranega elementa')}</summary>
        {variant.rows
          .filter((r) => r.globalId === element.globalId)
          .map((row) => (
            <div key={row.id}>
              <p>
                {row.layer}. {row.material}
              </p>
              <LayerQuantities row={row} />
            </div>
          ))}
      </details>
      <OrganizerSourceElementEvidence
        evidence={sourceEvidence[p.templateVariantId]}
        globalId={p.templateGlobalId}
        filename={template.ifcName}
      />
      <div className="model-layer-list">
        {quantities.map((q, index) => (
          <article className="organizer-layer-card" key={q.layer.templateRowId}>
            <div className="organizer-layer-header">
              <span className="organizer-layer-heading">
                <MaterialSymbol data={data} material={q.material.row.material} />
                {q.base.row.layer}. {q.material.row.material}
              </span>
              <SourceRow row={q.material.row} />
            </div>
            <div className="field organizer-material-field">
              <span className="field-label">
                {t('Material sloja {0}', { 0: q.base.row.layer })}
              </span>
              <IconSelect
                label={t('Material sloja {0}', { 0: q.base.row.layer })}
                disabled={disabled}
                value={q.material.row.material}
                options={organizerMaterialChoices(data, template, q.base.row).map((choice) => ({
                  value: choice.material,
                  label: choice.material,
                  icon: <MaterialSymbol data={data} material={choice.material} />,
                  disabledReason: choice.reason
                    ? materialLockExplanation(template, q.base.row, choice.reason)
                    : undefined,
                }))}
                onChange={(material) => {
                  const donor = assemblyTemplates(
                    data,
                    template,
                    template.model.elements.find((e) => e.globalId === p.templateGlobalId)!,
                  )
                    .flatMap((a) =>
                      a.element.layers.map((l) => assemblySource(data, a.variant.id, l.rowId)),
                    )
                    .find((s) => s.row.layer === q.base.row.layer && s.row.material === material);
                  if (donor)
                    patchLayer(index, {
                      materialVariantId: donor.variant.id,
                      materialRowId: donor.row.id,
                      density: null,
                    });
                }}
              />
            </div>
            <div className="assembly-dimensions">
              {q.base.layer.thickness !== null && (
                <label className="field">
                  <span className="field-label">{t('Debelina (m)')}</span>
                  <input
                    aria-label={t('Debelina sloja {0} (m)', { 0: q.base.row.layer })}
                    type="text"
                    inputMode="decimal"
                    disabled={disabled}
                    value={q.layer.thicknessM ?? ''}
                    onChange={(e) =>
                      patchLayer(index, { thicknessM: e.target.value.replace(',', '.') || null })
                    }
                  />
                  <small>
                    {t('Izvorna debelina (m)')}:{' '}
                    {sourceThickness(data, template.id, q.base.row.id, units) ??
                      t('Enota IFC ni potrjena')}
                  </small>
                </label>
              )}
              <div className="assembly-density">
                <span>{t('Gostota (kg/m³)')}</span>
                <strong>{q.density ?? '—'}</strong>
                <small>
                  {q.densityOrigin === 'manual'
                    ? t('Ročni podatek · potreben pregled')
                    : t('Izpeljano iz izvorne mase / prostornine')}
                </small>
              </div>
            </div>
            <details className="assembly-density-input">
              <summary>{t('Vnesi gostoto z dokazilom')}</summary>
              <label className="field">
                <span className="field-label">{t('Gostota (kg/m³)')}</span>
                <input
                  type="text"
                  inputMode="decimal"
                  disabled={disabled}
                  value={q.layer.density?.value ?? ''}
                  onChange={(e) =>
                    patchLayer(index, {
                      density: {
                        value: e.target.value.replace(',', '.'),
                        evidence: q.layer.density?.evidence ?? '',
                      },
                    })
                  }
                />
              </label>
              <label className="field">
                <span className="field-label">{t('Vir gostote')}</span>
                <input
                  type="text"
                  disabled={disabled}
                  value={q.layer.density?.evidence ?? ''}
                  onChange={(e) =>
                    patchLayer(index, {
                      density: { value: q.layer.density?.value ?? '', evidence: e.target.value },
                    })
                  }
                />
              </label>
              <Button
                variant="quiet"
                disabled={disabled || !q.layer.density}
                onClick={() => patchLayer(index, { density: null })}
              >
                {t('Uporabi gostoto iz popisa')}
              </Button>
            </details>
            <OrganizerSourceMaterialEvidence
              evidence={sourceEvidence[q.material.variant.id]}
              globalId={q.material.row.globalId}
              material={q.material.row.material}
              filename={q.material.variant.ifcName}
              disabled={disabled}
              onUseDensity={(value, evidence) =>
                patchLayer(index, { density: { value, evidence } })
              }
            />
            <div
              className="assembly-quantity-preview"
              aria-label={t('Predlagane količine sloja {0}', { 0: q.base.row.layer })}
            >
              <div>
                <span>{t('Prostornina predloga (m³)')}</span>
                <strong>{q.volume ?? '—'}</strong>
              </div>
              <div>
                <span>{t('Masa predloga (kg)')}</span>
                <strong>{q.mass ?? '—'}</strong>
              </div>
            </div>
            <details className="assembly-provenance">
              <summary>{t('Izvor in metoda količin')}</summary>
              <p>
                {q.material.variant.ifcName} · {q.material.variant.workbookName} ·{' '}
                {t('Vrstica Excel')}: {q.material.row.sourceRow}
              </p>
              <p>
                {t(
                  'Prostornina = prostornina sestave × razmerje površin × razmerje debelin. Masa = nova prostornina × gostota. Gostota iz popisa je izpeljan podatek, ne potrjena lastnost izdelka.',
                )}
              </p>
              <p>
                {t(
                  'Pri manjkajočih ali neusklajenih površinah količina ostane neznana. Armatura se ob spremembi debeline jedra ne preračuna samodejno.',
                )}
              </p>
              <LayerQuantities row={q.material.row} />
            </details>
          </article>
        ))}
      </div>
      <details className="assembly-engineering" open>
        <summary>
          <ClipboardList size={16} aria-hidden="true" />
          {t('Podatki za statični pregled')}
        </summary>
        <p className="assembly-caption">
          {t(
            'Vnos podatkov še ni statična potrditev. Vsak podatek potrebuje strokovni pregled; računski model ni povezan.',
          )}
        </p>
        {readiness.fields.map(({ key, state }) => (
          <details key={key} className="assembly-observation">
            <summary>
              {t(engineeringLabels[key])}
              <span className="assembly-status">
                {state === 'missing' ? t('Manjkajo podatki') : t('Potreben pregled')}
              </span>
            </summary>
            <label className="field">
              <span className="field-label">{t('Opis / vrednosti z enotami')}</span>
              <textarea
                disabled={disabled}
                rows={3}
                placeholder={t(engineeringHints[key])}
                value={p.engineering[key].value}
                onChange={(e) =>
                  onChange({
                    ...edit,
                    proposal: {
                      ...p,
                      engineering: {
                        ...p.engineering,
                        [key]: { ...p.engineering[key], value: e.target.value },
                      },
                    },
                  })
                }
              />
            </label>
            <label className="field">
              <span className="field-label">{t('Vir / dokument in mesto v njem')}</span>
              <input
                disabled={disabled}
                value={p.engineering[key].evidence}
                onChange={(e) =>
                  onChange({
                    ...edit,
                    proposal: {
                      ...p,
                      engineering: {
                        ...p.engineering,
                        [key]: { ...p.engineering[key], evidence: e.target.value },
                      },
                    },
                  })
                }
              />
            </label>
          </details>
        ))}
        <details className="assembly-observation">
          <summary>
            {t('Predlog prenosa obtežb')}
            <span className="assembly-status">
              {readiness.loadPath === 'missing' ? t('Manjkajo podatki') : t('Potreben pregled')}
            </span>
          </summary>
          <p className="assembly-caption">
            {t(
              'Izberi element, ki naj bi obremenjeval izbrani element. Povezava je ročni predlog; prispevno območje in sile še niso izračunani.',
            )}
          </p>
          {p.loadPaths.map((path) => {
            const source = variant.model.elements.find((e) => e.globalId === path.fromGlobalId)!;
            return (
              <div className="assembly-load-path" key={path.fromGlobalId}>
                <span>
                  {source.tag} · {source.storey}
                  <ArrowRight size={13} aria-hidden="true" />
                  {element.tag}
                  <small>{path.evidence}</small>
                </span>
                <Button
                  aria-label={t('Odstrani povezavo iz {0}', { 0: source.tag })}
                  variant="quiet"
                  disabled={disabled}
                  onClick={() =>
                    onChange({
                      ...edit,
                      proposal: { ...p, loadPaths: p.loadPaths.filter((x) => x !== path) },
                    })
                  }
                >
                  <Trash2 size={14} />
                </Button>
              </div>
            );
          })}
          <label className="field">
            <span className="field-label">{t('Element, ki obremenjuje izbrani element')}</span>
            <select disabled={disabled} value={from} onChange={(e) => setFrom(e.target.value)}>
              <option value="">{t('Izberi element')}</option>
              {availableFrom.map((e) => (
                <option value={e.globalId} key={e.globalId}>
                  {e.tag} · {e.storey} · {e.name}
                </option>
              ))}
            </select>
          </label>
          <label className="field">
            <span className="field-label">{t('Dokazilo o prenosu obtežbe')}</span>
            <input
              disabled={disabled}
              value={pathEvidence}
              onChange={(e) => setPathEvidence(e.target.value)}
            />
          </label>
          <Button
            variant="outline"
            disabled={
              disabled || !availableFrom.some((e) => e.globalId === from) || !pathEvidence.trim()
            }
            onClick={() => {
              onChange({
                ...edit,
                proposal: {
                  ...p,
                  loadPaths: [
                    ...p.loadPaths,
                    { fromGlobalId: from, evidence: pathEvidence.trim() },
                  ],
                },
              });
              setFrom('');
              setPathEvidence('');
            }}
          >
            <Plus size={14} />
            {t('Dodaj predlog povezave')}
          </Button>
        </details>
      </details>
      <OrganizerLoadPathView
        variant={variant}
        selected={element.globalId}
        assemblies={allAssemblies}
        visible={loadPathVisible}
        onShow={onShowLoadPath}
      />
      <Button variant="quiet" disabled={disabled} onClick={onReset}>
        <RotateCcw size={15} />
        {t('Obnovi izvorno sestavo elementa')}
      </Button>
    </section>
  );
}
