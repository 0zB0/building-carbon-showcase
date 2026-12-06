import {
  useInfiniteQuery,
  useMutation,
  useQueries,
  useQuery,
  useQueryClient,
} from '@tanstack/react-query';
import type { Base, Ui } from '@building-carbon/contracts';
import { ApiError } from './api/client';
import { useApp } from './auth';

export const coreResourceTypes: readonly Base.ResourceType[] = [
  'assessment_scope',
  'application_requirements',
  'quantity_selections',
  'manual_catalog',
  'transport_plan',
  'lifecycle_plan',
  'energy_inputs',
  'water_inputs',
  'biogenic_stocks',
  'recommendation_revisions',
];
export const resourceLabels: Record<Base.ResourceType, string> = {
  assessment_scope: 'Obseg ocene',
  application_requirements: 'Aplikacijske zahteve',
  quantity_selections: 'Izbrane količine',
  manual_catalog: 'Ročni katalog proizvodov in EPD',
  transport_plan: 'Prevoz',
  lifecycle_plan: 'Življenjski scenarij',
  energy_inputs: 'Energija',
  water_inputs: 'Voda',
  biogenic_stocks: 'Biogeni ogljik',
  recommendation_revisions: 'Predlogi izboljšav',
};
export function useResources(projectId: string, projectHash: string) {
  const { api } = useApp();
  const results = useQueries({
    queries: coreResourceTypes.map((resource_type) => ({
      queryKey: ['resources', projectId, projectHash, resource_type],
      queryFn: async ({ signal }: { signal: AbortSignal }) => {
        try {
          return (
            await api.call('getProjectResource', { path: { id: projectId, resource_type }, signal })
          ).data;
        } catch (error) {
          if (error instanceof ApiError && error.status === 404) return null;
          throw error;
        }
      },
    })),
  });
  return {
    resources: results.flatMap((x) => (x.data ? [x.data] : [])),
    isPending: results.some((x) => x.isPending),
    error: results.find((x) => x.error)?.error,
    refresh: () => Promise.all(results.map((x) => x.refetch())),
  };
}
export function useDatasets(project: Base.Project) {
  const { api } = useApp();
  return useQueries({
    queries: project.active_dataset_revision_refs.map((revision) => ({
      queryKey: ['dataset', revision.id],
      queryFn: async ({ signal }: { signal: AbortSignal }) => {
        const manifest = (
          await api.call('getDatasetManifest', { path: { id: revision.id }, signal })
        ).data;
        if (manifest.id !== revision.id || manifest.content_hash !== revision.content_hash)
          throw new ApiError(
            502,
            'DATASET_PIN_MISMATCH',
            'Vrnjena zbirka se ne ujema s pripeto revizijo.',
          );
        return manifest;
      },
    })),
  });
}
export function useDatasetRecords(project: Base.Project, kind: Base.DatasetRecordKind) {
  const { api } = useApp(),
    cache = useQueryClient();
  async function read(revision: Base.RevisionRef, cursor?: string, signal?: AbortSignal) {
    if (!cursor) {
      const manifest = await cache.fetchQuery({
        queryKey: ['dataset', revision.id],
        staleTime: 60000,
        queryFn: async ({ signal: manifestSignal }) =>
          (
            await api.call('getDatasetManifest', {
              path: { id: revision.id },
              signal: manifestSignal,
            })
          ).data,
      });
      signal?.throwIfAborted();
      if (manifest.id !== revision.id || manifest.content_hash !== revision.content_hash)
        throw new ApiError(
          502,
          'DATASET_PIN_MISMATCH',
          'Vrnjena zbirka se ne ujema s pripeto revizijo.',
        );
      // A source-only dataset has no material/quantity section. Absence is read
      // from its real manifest; do not issue a nonexistent section request or
      // manufacture an empty transport DTO.
      if (!manifest.sections.some((section) => section.kind === kind)) return null;
    }
    const page = (
      await api.call('listDatasetRecords', {
        path: { id: revision.id },
        query: { kind, limit: 200, ...(cursor ? { cursor } : {}) },
        signal,
      })
    ).data;
    if (
      page.kind !== kind ||
      page.dataset_revision_ref.id !== revision.id ||
      page.dataset_revision_ref.content_hash !== revision.content_hash
    )
      throw new ApiError(
        502,
        'DATASET_RECORD_PIN_MISMATCH',
        'Zapisi se ne ujemajo s pripeto zbirko in vrsto.',
      );
    return page;
  }
  const next = useMutation({
    mutationFn: async ({ revision, cursor }: { revision: Base.RevisionRef; cursor: string }) => ({
      revision,
      page: await read(revision, cursor),
    }),
    onSuccess: ({ revision, page }) => {
      if (!page) return;
      cache.setQueryData<Base.DatasetRecordsPage>(['records', revision.id, kind], (previous) => {
        if (!previous) return page;
        if (previous.section_hash !== page.section_hash || previous.kind !== page.kind)
          throw new ApiError(
            409,
            'DATASET_PAGE_CHANGED',
            'Pripeta stran zapisov se je spremenila.',
          );
        return { ...page, items: [...previous.items, ...page.items] } as Base.DatasetRecordsPage;
      });
    },
  });
  const queries = useQueries({
    queries: project.active_dataset_revision_refs.map((revision) => ({
      queryKey: ['records', revision.id, kind],
      queryFn: ({ signal }: { signal: AbortSignal }) => read(revision, undefined, signal),
    })),
  });
  return queries.map((query, i) => ({
    ...query,
    error:
      query.error ??
      (next.variables?.revision.id === project.active_dataset_revision_refs[i].id
        ? next.error
        : null),
    isLoadingMore:
      next.isPending && next.variables?.revision.id === project.active_dataset_revision_refs[i].id,
    loadNext: () =>
      query.data?.next_cursor
        ? next.mutateAsync({
            revision: project.active_dataset_revision_refs[i],
            cursor: query.data.next_cursor,
          })
        : Promise.resolve(),
  }));
}
export function useCoreScenarios(projectId: string) {
  const { api } = useApp();
  const query = useInfiniteQuery({
    queryKey: ['scenarios', projectId],
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ signal, pageParam }) => {
      const page = (
        await api.call('listScenarioSummaries', {
          path: { id: projectId },
          query: { limit: 200, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data;
      if (
        page.items.some((item) => item.project_id !== projectId) ||
        (page.next_cursor && page.next_cursor === pageParam)
      )
        throw new ApiError(
          502,
          'SCENARIO_PAGE_MISMATCH',
          'Stran scenarijev ne pripada projektu ali ponavlja isti kazalec.',
        );
      return page;
    },
    getNextPageParam: (page) => page.next_cursor ?? undefined,
  });
  const pages = query.data?.pages ?? [];
  const changed = pages.some((p) => p.list_snapshot_token !== pages[0].list_snapshot_token);
  return {
    ...query,
    data:
      changed || !pages.length
        ? undefined
        : { ...pages.at(-1)!, items: pages.flatMap((p) => p.items) },
    error:
      query.error ??
      (changed
        ? new ApiError(
            409,
            'SCENARIO_LIST_CHANGED',
            'Seznam scenarijev se je spremenil. Osveži ga pred nadaljevanjem.',
          )
        : null),
    isLoadingMore: query.isFetchingNextPage,
    loadNext: () => {
      if (query.hasNextPage) void query.fetchNextPage();
    },
  };
}

export type CoverageKind = Ui.CalculationCoveragePage['kind'];
export function useCalculationLines(snapshot: Ui.CalculationSummary) {
  const { api } = useApp();
  return useInfiniteQuery({
    queryKey: ['calculation-lines', snapshot.id, snapshot.result_hash],
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ signal, pageParam }) => {
      const page = (
        await api.call('listCalculationLines', {
          path: { id: snapshot.id },
          query: { limit: 200, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data;
      if (page.snapshot_id !== snapshot.id || page.result_hash !== snapshot.result_hash)
        throw new ApiError(
          502,
          'CALCULATION_PAGE_PIN_MISMATCH',
          'Računske vrstice ne pripadajo izbranemu posnetku.',
        );
      if (page.items.length > 200)
        throw new ApiError(
          502,
          'CALCULATION_PAGE_LIMIT',
          'Stran računskih vrstic presega zahtevano omejitev.',
        );
      if (page.next_cursor && page.next_cursor === pageParam)
        throw new ApiError(
          502,
          'CALCULATION_CURSOR_REPEATED',
          'Strežnik je ponovil isto stran računskih vrstic.',
        );
      return page;
    },
    getNextPageParam: (page) => page.next_cursor ?? undefined,
  });
}
export function useCalculationCoverage(snapshot: Ui.CalculationSummary, kind: CoverageKind) {
  const { api } = useApp();
  return useInfiniteQuery({
    queryKey: ['calculation-coverage', snapshot.id, snapshot.result_hash, kind],
    initialPageParam: undefined as string | undefined,
    queryFn: async ({ signal, pageParam }) => {
      const page = (
        await api.call('getCalculationCoveragePage', {
          path: { id: snapshot.id, kind },
          query: { limit: 200, ...(pageParam ? { cursor: pageParam } : {}) },
          signal,
        })
      ).data;
      if (
        page.snapshot_id !== snapshot.id ||
        page.result_hash !== snapshot.result_hash ||
        page.kind !== kind
      )
        throw new ApiError(
          502,
          'COVERAGE_PAGE_PIN_MISMATCH',
          'Pokritost ne pripada izbranemu posnetku in vrsti.',
        );
      const expectedCount =
        kind === 'cells'
          ? snapshot.coverage.coverage_cell_count
          : kind === 'limitations'
            ? snapshot.coverage.limitation_count
            : snapshot.coverage.excluded_scope_count;
      if (
        page.total_items !== expectedCount ||
        (page.next_cursor && page.next_cursor === pageParam)
      )
        throw new ApiError(
          502,
          'COVERAGE_PAGE_COUNT_MISMATCH',
          'Število ali nadaljevanje pokritosti se ne ujema s pripetim povzetkom.',
        );
      return page;
    },
    getNextPageParam: (page) => page.next_cursor ?? undefined,
  });
}
export function useHistory(
  projectId: string,
  kind: 'jobs' | 'calculations' | 'reports' | 'imports',
) {
  const { api } = useApp(),
    cache = useQueryClient();
  async function read(cursor?: string, signal?: AbortSignal) {
    const name = (
      {
        jobs: 'listWholeLifeProjectJobs',
        calculations: 'listWholeLifeProjectCalculations',
        reports: 'listWholeLifeProjectReports',
        imports: 'listWholeLifeProjectImports',
      } as const
    )[kind];
    return (
      await api.call(name, {
        path: { project_id: projectId },
        query: { limit: 200, namespace: 'all', ...(cursor ? { cursor } : {}) },
        signal,
      })
    ).data;
  }
  const query = useQuery({
    queryKey: ['history', projectId, kind],
    queryFn: ({ signal }) => read(undefined, signal),
    refetchInterval: kind === 'jobs' ? 5000 : false,
  });
  const next = useMutation({
    mutationFn: (cursor: string) => read(cursor),
    onSuccess: (page) => {
      cache.setQueryData<typeof page>(['history', projectId, kind], (previous) => {
        if (!previous) return page;
        if (previous.history_snapshot_token !== page.history_snapshot_token)
          throw new ApiError(
            409,
            'HISTORY_PAGE_CHANGED',
            'Zgodovina se je spremenila. Osveži seznam pred nadaljevanjem.',
          );
        return { ...page, items: [...previous.items, ...page.items] };
      });
    },
  });
  return {
    ...query,
    error: query.error ?? next.error,
    isLoadingMore: next.isPending,
    loadNext: () => {
      if (query.data?.next_cursor) next.mutate(query.data.next_cursor);
    },
  };
}
