import { t, useLocale } from '../i18n';
import { useQuery } from '@tanstack/react-query';
import type { Base, Quantity } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { useProject } from '../App';
import type { ReviewArtifact, ReviewSource } from '../domain/review';
import { ReviewBatch } from './ReviewBatch';
import { InventoryBatchReview } from './InventoryBatchReview';
import { Busy, ErrorNotice, Panel } from './ui';

export function WorkbenchReview({
  evidence,
  records,
  artifacts,
}: {
  evidence: Base.Evidence[];
  records: ReviewSource[];
  artifacts: ReviewArtifact[];
}) {
  useLocale();
  const { api } = useApp(),
    { project, refresh } = useProject();
  const inventories = useQuery({
    queryKey: ['workbench-review-inventories', project.project_id, project.content_hash],
    queryFn: async ({ signal }) => {
      const result: Quantity.InventoryRevision[] = [];
      let cursor: string | undefined;
      const cursors = new Set<string>();
      do {
        const page = (
          await api.call('listQuantityInventories', {
            path: { project_id: project.project_id },
            query: { limit: 100, ...(cursor ? { cursor } : {}) },
            signal,
          })
        ).data;
        for (const slot of page.items) {
          const pin = slot.current_inventory_revision_ref;
          if (!pin) continue;
          const revision = (
            await api.call('getQuantityInventoryRevision', { path: { id: pin.id }, signal })
          ).data;
          if (
            revision.id !== pin.id ||
            revision.content_hash !== pin.content_hash ||
            revision.project_id !== project.project_id
          )
            throw new Error('Popis ni vezan na trenutni projekt.');
          result.push(revision);
          if (result.length > 100) throw new Error('Skupni pregled je omejen na 100 popisov.');
        }
        cursor = page.next_cursor ?? undefined;
        if (cursor && cursors.has(cursor)) throw new Error('Ponovljena stran popisov.');
        if (cursor) cursors.add(cursor);
      } while (cursor);
      return result;
    },
  });
  return (
    <>
      <Panel>
        <h2>{t('Skupni pregled dokazil')}</h2>
        <p>
          {t(
            'Izberi samo preverjene zapise. Potrditev shrani tvojo odločitev za točne revizije; dvoumne zapise pusti neizbrane.',
          )}
        </p>
        <ReviewBatch
          subjects={evidence.map((record) => ({ definition: 'Evidence', record }))}
          records={records}
          artifacts={artifacts}
          onReviewed={() => void refresh()}
        />
      </Panel>
      <Panel>
        <h2>{t('Količine po popisih')}</h2>
        <p>
          {t(
            'Znane, nespremenjene količine lahko pregledaš skupaj. Neznana osnova in sestavljene postavke zahtevajo posamičen pregled.',
          )}
        </p>
        {inventories.isPending && <Busy>{t('Nalagam pripete popise.')}</Busy>}
        <ErrorNotice error={inventories.error} />
        {inventories.data?.map((inventory) => (
          <InventoryBatchReview key={inventory.id} inventory={inventory} automatic strict />
        ))}
        {inventories.data?.length === 0 && (
          <p>{t('Najprej vključi izbrani popis med dokumenti.')}</p>
        )}
      </Panel>
    </>
  );
}
