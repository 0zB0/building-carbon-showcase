import { toast } from 'sonner';
import { t } from '../i18n';

const messages: Readonly<Record<string, string>> = {
  createProject: 'Projekt je ustvarjen.',
  patchProject: 'Projekt je posodobljen.',
  putProjectResource: 'Revizija podatkov je shranjena.',
  commitMappingPreview: 'Odločitev o povezavi je shranjena.',
  commitQuantityInventoryImport: 'Uvoz popisa je potrjen.',
  enqueueReport: 'Priprava osnutka je zahtevana.',
  enqueueCalculation: 'Izračun je zahtevan.',
  compareSnapshots: 'Primerjava je shranjena.',
};
export function mutationFeedback(operation: string, status: number) {
  const message = messages[operation];
  if (!message) return;
  if (status === 202) toast.info(t('Zahteva sprejeta. Obdelava še poteka.'));
  else toast.success(t(message));
}
