import { useState } from 'react';
import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query';
import type { Base } from '@building-carbon/contracts';
import { useApp } from '../auth';
import { t, useLocale } from '../i18n';
import { Button, ErrorNotice, Field, Notice, Panel } from './ui';

export function useGuestSelection() {
  const { api } = useApp();
  return useQuery({
    queryKey: ['guest-selection'],
    queryFn: ({ signal }) => api.guestSelection(signal),
  });
}

export function GuestProjectAccess({ projects }: { projects: Base.Project[] }) {
  useLocale();
  const { api } = useApp();
  const query = useGuestSelection();
  const client = useQueryClient();
  const [chosen, setChosen] = useState<string | null>(null);
  const save = useMutation({
    mutationFn: (project: string) => api.guestSelection(undefined, {
      project_id: project, previous_project_id: query.data?.project_id ?? null,
    }),
    onSuccess: (data) => {
      client.setQueryData(['guest-selection'], data);
      setChosen(null);
    },
    onError: () => { void client.invalidateQueries({ queryKey: ['guest-selection'] }); },
  });
  if (query.data?.project_limited)
    return <Notice>{t('Gost: samo bralni dostop do izbranega projekta.')}</Notice>;
  if (!query.data?.can_manage) return null;
  const selected = chosen ?? query.data.project_id ?? '';
  return (
    <Panel className="guest-project-access">
      <h2>{t('Projekt za goste')}</h2>
      <p>{t('Vsak obiskovalec s QR kodo lahko bere samo ta projekt in njegove datoteke. Sprememba takoj zapre dostop do prejšnjega projekta.')}</p>
      <Field label={t('Javno dostopen projekt')} name="guest-project">
        <select id="guest-project" value={selected} onChange={(event) => setChosen(event.target.value)} disabled={save.isPending}>
          <option value="" disabled>{t('Izberi projekt')}</option>
          {projects.map((project) => <option key={project.project_id} value={project.project_id}>{project.name}</option>)}
          {query.data.project_id && !projects.some((p) => p.project_id === query.data?.project_id) &&
            <option value={query.data.project_id}>{t('Trenutno izbrani projekt')}</option>}
        </select>
      </Field>
      <Button disabled={!chosen || chosen === query.data.project_id || save.isPending}
        onClick={() => { if (chosen) save.mutate(chosen); }}>
        {save.isPending ? t('Shranjujem …') : t('Potrdi projekt za goste')}
      </Button>
      <ErrorNotice error={save.error} />
      {save.isSuccess && <Notice>{t('Dostop gostov je posodobljen.')}</Notice>}
    </Panel>
  );
}
