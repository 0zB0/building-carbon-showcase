import {
  ArrowRight,
  Box,
  BrickWall,
  FileSpreadsheet,
  Layers,
  Leaf,
  ListTree,
  PaintRoller,
  Ruler,
  Undo2,
  Warehouse,
  Weight,
} from 'lucide-react';
import { t } from '../i18n';
import type { VariantLayer } from '../domain/quarryStudy';
import type { OrganizerPackage, OrganizerVariant } from '../domain/organizerPackage';
import type { ModelOverride, ModelScenario } from '../domain/modelScenarios';
import { organizerChanges } from '../domain/organizerScenario';
import type { MaterialLockReason } from '../domain/organizerScenario';
import { Button } from './ui';
import { ModelHelp } from './ModelHelp';

export function MaterialSymbol({ data, material }: { data: OrganizerPackage; material: string }) {
  const variant = data.variants.find((v) => v.rows.some((r) => r.material === material));
  const row = variant?.rows.find((r) => r.material === material);
  const category = variant?.model.elements
    .flatMap((e) => e.layers)
    .find((l) => l.rowId === row?.id)?.category;
  const Icon =
    material === 'Križno lepljen les (CLT)'
      ? Leaf
      : category === 'concrete'
        ? Warehouse
        : category === 'brick'
          ? BrickWall
          : category === 'plaster'
            ? PaintRoller
            : category === 'insulation'
              ? Layers
              : category === 'wood'
                ? Leaf
                : Box;
  return <Icon size={16} aria-hidden="true" />;
}

export function SourceRow({ row }: { row: VariantLayer }) {
  return (
    <span className="organizer-source-row">
      <FileSpreadsheet size={13} aria-hidden="true" />
      {t('Vrstica Excel')}: {row.sourceRow}
    </span>
  );
}

export function materialLockExplanation(
  variant: OrganizerVariant,
  row: VariantLayer,
  reason: MaterialLockReason,
): string[] {
  const element = variant.model.elements.find((e) => e.globalId === row.globalId);
  const reasons = {
    bearing_nonstructural: t(
      'Ta element je v IFC označen kot nosilen; izbrani sloj je konstrukcijski ali armaturni. Za ciljni material tukaj ni izkazane nosilne vloge.',
    ),
    wrong_layer_role: t(
      'Material ne ustreza vlogi izbranega sloja. Nosilno jedro, izolacija in zaključni sloji niso zamenljive vloge.',
    ),
    unverified_source_match: t(
      'V izvornih variantah ni potrjene uporabe tega materiala na tem elementu in položaju sloja.',
    ),
    unknown_layer: t('Povezava elementa s slojem ali njegova materialna vloga ni znana.'),
  };
  return [
    reasons[reason],
    t('Obseg preverjanja: {0} · {1} · sloj {2} ({3}).', {
      0: element?.tag ?? row.tag,
      1: row.storey,
      2: row.layer,
      3: row.material,
    }),
    ...(reason === 'bearing_nonstructural'
      ? [
          t(
            'Za drugačno nosilno rešitev uporabi predlog celotne sestave in podatke za statični pregled.',
          ),
        ]
      : []),
  ];
}

export function LayerQuantities({
  row,
  showSource = true,
}: {
  row: VariantLayer;
  showSource?: boolean;
}) {
  return (
    <div className="organizer-layer-facts">
      <div className="organizer-fact" data-tone="blue">
        <ModelHelp kind="volume" label={t('Prostornina (m³)')} />
        <Box size={14} aria-hidden="true" />
        <span>{t('Prostornina (m³)')}</span>
        <strong>{row.volume ?? '—'}</strong>
      </div>
      <div className="organizer-fact" data-tone="amber">
        <ModelHelp kind="mass" label={t('Izvorna masa (kg)')} />
        <Weight size={14} aria-hidden="true" />
        <span>{t('Izvorna masa (kg)')}</span>
        <strong>{row.mass ?? '—'}</strong>
      </div>
      <div className="organizer-fact" data-tone="green">
        <ModelHelp kind="area" label={t('Površina (m²)')} />
        <Ruler size={14} aria-hidden="true" />
        <span>{t('Površina (m²)')}</span>
        <strong>{row.area ?? '—'}</strong>
      </div>
      {showSource && <SourceRow row={row} />}
    </div>
  );
}

export function OrganizerChangesView({
  data,
  saved,
  edits,
  onSelect,
  onDiscard,
  disabled,
}: {
  data: OrganizerPackage;
  saved: ModelScenario | undefined;
  edits: ModelOverride[];
  onSelect: (variantId: string, globalId: string) => void;
  onDiscard: () => void;
  disabled: boolean;
}) {
  const changes = organizerChanges(data, saved, edits);
  if (!changes.length) return null;
  const groups = new Map<string, typeof changes>();
  for (const change of changes) {
    const key = `${change.variant.id}:${change.element.globalId}`;
    groups.set(key, [...(groups.get(key) ?? []), change]);
  }
  return (
    <details className="organizer-changes panel" open>
      <summary>
        <ListTree size={17} aria-hidden="true" />
        {t('Spremembe materialov')}
        <span className="organizer-change-count">{changes.length}</span>
      </summary>
      <div className="organizer-change-list">
        {[...groups].map(([key, group]) => {
          const { variant, element } = group[0];
          return (
            <article key={key} className="organizer-change-element">
              <button
                type="button"
                className="organizer-change-link"
                onClick={() => onSelect(variant.id, element.globalId)}
              >
                <Box size={15} aria-hidden="true" />
                {variant.name} · {element.tag} · {element.name}
                <span>{element.storey}</span>
              </button>
              {group.map(({ row, override, unsaved, from }) => (
                <div key={row.id} className="organizer-change-row">
                  <div className="organizer-material-transition">
                    <MaterialSymbol data={data} material={from} />
                    <span>
                      {row.layer}. {from}
                    </span>
                    <ArrowRight size={14} aria-label={t('Zamenjava v')} />
                    <MaterialSymbol data={data} material={override.material} />
                    <strong>{override.material}</strong>
                    <span className={`organizer-save-state${unsaved ? ' is-unsaved' : ''}`}>
                      {unsaved ? t('Neshranjeno') : t('Shranjeno')}
                    </span>
                  </div>
                  <LayerQuantities row={row} />
                </div>
              ))}
            </article>
          );
        })}
        {!!edits.length && (
          <Button variant="quiet" disabled={disabled} onClick={onDiscard}>
            <Undo2 size={15} aria-hidden="true" />
            {t('Zavrzi neshranjene spremembe')}
          </Button>
        )}
      </div>
    </details>
  );
}
