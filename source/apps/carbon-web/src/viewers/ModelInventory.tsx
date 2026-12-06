import { t, useLocale } from '../i18n';
import { lazy, Suspense, useState } from 'react';
import { Link } from 'react-router';
import type { Base } from '@building-carbon/contracts';
import { useProject } from '../App';
import { useDatasetRecords, useDatasets } from '../data';
import { DataTable } from '../components/DataTable';
import {
  Busy,
  Button,
  ErrorNotice,
  Field,
  Hash,
  JsonDetails,
  Notice,
  Panel,
} from '../components/ui';
import { modelArtifacts, modelSource } from './ifcIdentity';
import { IfcInterpretation } from './IfcInterpretation';
import { IfcQuantityInterpretation } from './IfcQuantityInterpretation';
import type { IfcInterpretationContext } from '../domain/ifcInterpretation';
const FragmentsViewer = lazy(() => import('./FragmentsViewer'));
const IfcModelViewer = lazy(() => import('./IfcModelViewer'));

export function ModelInventorySection() {
  useLocale();
  const [expanded, setExpanded] = useState(false);
  return (
    <Panel>
      <details onToggle={(event) => setExpanded(event.currentTarget.open)}>
        <summary>{t('Model IFC in povezane količine')}</summary>
        {expanded && <ModelInventory />}
      </details>
    </Panel>
  );
}
function ModelInventory() {
  useLocale();
  const { project, profile } = useProject(),
    datasets = useDatasets(project);
  const ifcProject: Base.Project = {
    ...project,
    active_dataset_revision_refs: project.active_dataset_revision_refs.filter((pin) =>
      datasets.some(
        (dataset) =>
          dataset.data?.id === pin.id &&
          dataset.data.sections.some(
            (section) => section.kind === 'model_revision' && section.record_count > 0,
          ),
      ),
    ),
  };
  const modelPages = useDatasetRecords(ifcProject, 'model_revision'),
    elementPages = useDatasetRecords(ifcProject, 'element_revision'),
    materialPages = useDatasetRecords(ifcProject, 'material_use'),
    quantityPages = useDatasetRecords(ifcProject, 'quantity');
  const [opened, setOpened] = useState(false),
    [selectedElementId, setSelectedElementId] = useState<string | null>(null),
    [interpretation, setInterpretation] = useState<IfcInterpretationContext | null>(null);
  const models = modelPages.flatMap((page) =>
    page.data?.kind === 'model_revision' ? page.data.items : [],
  );
  const elements = elementPages.flatMap((page) =>
    page.data?.kind === 'element_revision' ? page.data.items : [],
  );
  const materials = materialPages.flatMap((page) =>
    page.data?.kind === 'material_use' ? page.data.items : [],
  );
  const quantities = quantityPages.flatMap((page) =>
    page.data?.kind === 'quantity' ? page.data.items : [],
  );
  const pairs = datasets.flatMap((dataset) => {
    if (!dataset.data) return [];
    const page = modelPages.find(
      (result) => result.data?.dataset_revision_ref.id === dataset.data!.id,
    );
    const result =
      page?.data?.kind === 'model_revision'
        ? modelArtifacts(dataset.data, page.data.items, page.data.next_cursor === null)
        : null;
    return result ? [result] : [];
  });
  const pair =
    pairs.length === 1 &&
    models.length === 1 &&
    modelPages.every((page) => page.data?.next_cursor === null)
      ? pairs[0]
      : null;
  const sourcePairs = datasets.flatMap((dataset) => {
    if (!dataset.data) return [];
    const page = modelPages.find(
      (result) => result.data?.dataset_revision_ref.id === dataset.data!.id,
    );
    const result =
      page?.data?.kind === 'model_revision'
        ? modelSource(dataset.data, page.data.items, page.data.next_cursor === null)
        : null;
    return result ? [result] : [];
  });
  const sourcePair =
    sourcePairs.length === 1 &&
    models.length === 1 &&
    modelPages.every((page) => page.data?.next_cursor === null)
      ? sourcePairs[0]
      : null;
  const selectedElement = elements.find((element) => element.id === selectedElementId);
  const linked = materials.filter((material) => material.element_revision_id === selectedElementId);
  const allPages = [...modelPages, ...elementPages, ...materialPages, ...quantityPages];
  const loading =
    datasets.some((query) => query.isPending) || allPages.some((query) => query.isPending);
  return (
    <div className="model-inventory">
      <h3>{t('Model iste sprejete revizije')}</h3>
      <ErrorNotice
        error={
          datasets.find((query) => query.error)?.error ??
          allPages.find((query) => query.error)?.error
        }
      />
      {loading && <Busy>{t('Nalagam modelne reference in količine …')}</Busy>}
      {!loading && !models.length && (
        <p>
          {t(
            'Projekt nima sprejetega modela IFC. Ročni inventar in CSV ostaneta uporabna; modelne identitete niso bile ustvarjene.',
          )}
        </p>
      )}
      {!!models.length && !pair && !sourcePair && (
        <Notice tone="warning">
          {t(
            'Ni enoličnega para modelne revizije, izvirnika in artefakta geometry_fragments. Preberi preostale strani ali pripravi manjkajočo strežniško pretvorbo. Geometrija ni bila nadomeščena z izmišljenim modelom.',
          )}
        </Notice>
      )}
      {!pair && sourcePair && (
        <>
          <p>
            {sourcePair.revision.schema_id}
            {t(' · Modelna revizija')} <Hash value={sourcePair.revision.content_hash} />
          </p>
          {!opened && (
            <Button
              variant="outline"
              disabled={!['IFC2X3', 'IFC4'].includes(sourcePair.revision.schema_id)}
              onClick={() => setOpened(true)}
            >
              {t('Odpri 3D model iz izvirnika')}
            </Button>
          )}
          {opened && (
            <Suspense fallback={<Busy>{t('Nalagam lokalni pregledovalnik IFC …')}</Busy>}>
              <IfcModelViewer
                key={sourcePair.source.artifact_id + sourcePair.source.content_hash}
                artifact={sourcePair.source}
                revision={sourcePair.revision}
                elements={elements}
                selectedElementId={selectedElementId}
                onSelectElement={setSelectedElementId}
                onClose={() => setOpened(false)}
              />
            </Suspense>
          )}
        </>
      )}
      {pair && (
        <>
          <p>
            {pair.revision.schema_id}
            {t(' · Modelna revizija ')}
            <Hash value={pair.revision.content_hash} />
          </p>
          {!opened && (
            <Button variant="outline" onClick={() => setOpened(true)}>
              {t('Odpri 3D model')}
            </Button>
          )}
          {opened && (
            <Suspense fallback={<Busy>{t('Nalagam pregledovalnik modela …')}</Busy>}>
              <FragmentsViewer
                key={pair.geometry.artifact_id + pair.geometry.content_hash}
                artifact={pair.geometry}
                revision={pair.revision}
                elements={elements}
                selectedElementId={selectedElementId}
                onSelectElement={setSelectedElementId}
                onClose={() => setOpened(false)}
              />
            </Suspense>
          )}
        </>
      )}
      {!!elements.length && (
        <Field label={t('Izbrani element iste modelne revizije')} name="ifc-element-choice">
          <select
            id="ifc-element-choice"
            value={selectedElementId ?? ''}
            onChange={(event) => setSelectedElementId(event.target.value || null)}
          >
            <option value="">{t('Izberi element iz naloženega obsega')}</option>
            {elements
              .filter(
                (element) =>
                  !pair ||
                  (element.model_revision.id === pair.revision.id &&
                    element.model_revision.content_hash === pair.revision.content_hash),
              )
              .map((element) => (
                <option key={element.id} value={element.id}>
                  {element.ifc_class} · #{element.ifc_step_id} ·{' '}
                  {element.global_id ?? t('GlobalId ni znan')}
                </option>
              ))}
          </select>
        </Field>
      )}
      {selectedElement && (
        <div className="selected-element">
          <h3>
            {t('Izbrani element · ')}
            {selectedElement.ifc_class} #{selectedElement.ifc_step_id}
          </h3>
          <p>
            {t('GlobalId: ')}
            <code>{selectedElement.global_id ?? 'Ni znan'}</code>
            {t(' · Element:')} <code>{selectedElement.id}</code>
          </p>
          {!linked.length && (
            <p>
              {t(
                'V naloženem obsegu ni količinske postavke, povezane s tem elementom. Geometrijska prostornina ni bila uporabljena kot potrjena količina.',
              )}
            </p>
          )}
          {linked.map((material) => {
            const quantity = quantities.find(
              (record) => record.id === material.quantity_observation_id,
            );
            const sourceDatasets = datasets
              .flatMap((query) => (query.data ? [query.data] : []))
              .filter((dataset) =>
                dataset.sections.some(
                  (section) =>
                    section.kind === 'material_use' &&
                    section.record_refs.some(
                      (pin) => pin.id === material.id && pin.content_hash === material.content_hash,
                    ),
                ),
              );
            const sourceModel = models.find(
              (model) =>
                model.id === selectedElement.model_revision.id &&
                model.content_hash === selectedElement.model_revision.content_hash,
            );
            return (
              <div key={material.id} className="viewer-quantity">
                <strong>
                  {t('Postavka ')}
                  {material.id}
                </strong>
                <p>
                  {quantity
                    ? `${quantity.value_state === 'known' ? quantity.value : quantity.value_state} ${quantity.unit?.unit_id ?? quantity.raw_unit} · ${quantity.measurement_basis}`
                    : t('Pripeta količina še ni razrešena.')}
                </p>
                {quantity && (
                  <>
                    <p>
                      {t('Izvor: ')}
                      <code>{quantity.source_path}</code>
                      {t(' · Metoda: ')}
                      {quantity.method}
                    </p>
                    <ul>
                      {quantity.evidence_ids.map((id) => (
                        <li key={id}>
                          <Link
                            to={`/projects/${project.project_id}/sources?evidence=${encodeURIComponent(id)}`}
                          >
                            {t('Odpri dokazilo ')}
                            {id.slice(0, 8)}
                          </Link>
                        </li>
                      ))}
                    </ul>
                    <JsonDetails title={t('Točna količinska revizija')} value={quantity} />
                  </>
                )}
                {material.inclusion === 'unresolved' &&
                  sourceDatasets.length === 1 &&
                  sourceModel &&
                  profile && (
                    <Button
                      variant="outline"
                      onClick={() =>
                        setInterpretation({
                          project,
                          dataset: sourceDatasets[0],
                          model: sourceModel,
                          element: selectedElement,
                          material,
                          profile,
                        })
                      }
                    >
                      {t('Preglej vključitev in izberi količino')}
                    </Button>
                  )}
              </div>
            );
          })}
        </div>
      )}
      {interpretation &&
        (interpretation.model.processing_settings.adapter_revision ===
        'carbon.ifc.quantitative-candidates/1.0.0' ? (
          <IfcQuantityInterpretation
            key={interpretation.material.id}
            source={interpretation}
            quantities={quantities}
            onClose={() => setInterpretation(null)}
          />
        ) : (
          <IfcInterpretation
            key={interpretation.material.id}
            source={interpretation}
            quantities={quantities}
            onClose={() => setInterpretation(null)}
          />
        ))}
      {!!materials.length && (
        <DataTable
          caption={t('IFC količine iz sprejetih zbirk')}
          data={materials.filter((material) => material.element_revision_id)}
          columns={[
            {
              key: 'element',
              title: 'Element',
              value: (material) =>
                elements.find((element) => element.id === material.element_revision_id)
                  ?.ifc_class ??
                material.element_revision_id ??
                '',
              render: (material) => (
                <button
                  className="text-link"
                  onClick={() => setSelectedElementId(material.element_revision_id!)}
                >
                  {elements.find((element) => element.id === material.element_revision_id)
                    ?.ifc_class ?? t('Element')}{' '}
                  · {material.id.slice(0, 8)}
                </button>
              ),
            },
            {
              key: 'quantity',
              title: 'Količina',
              value: (material) => {
                const quantity = quantities.find(
                  (record) => record.id === material.quantity_observation_id,
                );
                return quantity?.value_state === 'known'
                  ? `${quantity.value} ${quantity.unit?.unit_id ?? quantity.raw_unit}`
                  : (quantity?.value_state ?? 'Nerazrešena');
              },
            },
            {
              key: 'basis',
              title: 'Količinska osnova',
              value: (material) =>
                quantities.find((record) => record.id === material.quantity_observation_id)
                  ?.measurement_basis ?? 'Nerazrešena',
            },
            { key: 'scope', title: 'Vključitev', value: (material) => material.inclusion },
          ]}
        />
      )}
      {allPages.some((page) => page.data?.next_cursor) && (
        <Button
          variant="outline"
          disabled={allPages.some((page) => page.isLoadingMore)}
          onClick={() => {
            void Promise.allSettled(allPages.map((page) => page.loadNext()));
          }}
        >
          {t('Naloži naslednje modelne zapise')}
        </Button>
      )}
    </div>
  );
}
