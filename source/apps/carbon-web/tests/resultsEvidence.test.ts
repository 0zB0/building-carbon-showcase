import { Blob as NodeBlob } from 'node:buffer';
import { expect, it, vi } from 'vitest';
import type { ApiClient } from '../src/api/client';
import {
  quantitySummary,
  sameStudySources,
  relatedQuarryStudies,
} from '../src/domain/resultsEvidence';
import { assemblyPackage } from './fixtures/organizerAssembly';
import { evidenceStudy, quarryProjectId } from './fixtures/resultsEvidence';

it('sums decimal source quantities exactly, retaining missing values and explicit zeros', () => {
  const rows = assemblyPackage().variants[0].rows.slice(0, 4);
  [rows[0].mass, rows[1].mass, rows[2].mass, rows[3].mass] = ['0.1', '0.2', null, '0'];
  expect(quantitySummary(rows, 'mass')).toEqual({ total: '0.3', known: 3, missing: 1 });
  expect(
    quantitySummary(
      rows.map((row) => ({ ...row, mass: null })),
      'mass',
    ),
  ).toEqual({ total: null, known: 0, missing: 4 });
});

it('requires all variant IFC and workbook hashes rather than a name or a partial match', () => {
  const source = assemblyPackage();
  const study = evidenceStudy();
  expect(sameStudySources(source, study)).toBe(true);
  study.variants.reverse();
  expect(sameStudySources(source, study)).toBe(true);
  study.variants[0].workbook = { ...study.variants[0].workbook, content_hash: 'e'.repeat(64) };
  expect(sameStudySources(source, study)).toBe(false);
  study.variants.pop();
  expect(sameStudySources(source, study)).toBe(false);
});

it('discovers a matching study across pages without writes and reports inaccessible projects', async () => {
  const source = assemblyPackage();
  const study = evidenceStudy();
  const artifact = { ...study.evidence, artifact_id: crypto.randomUUID() };
  const state = {
    version: 1,
    projectId: quarryProjectId,
    documents: [],
    schedules: [],
    selectedLines: [],
    mappingAck: false,
    requirementsId: '',
    scope: '',
    scopeAck: false,
    publishCheckpoint: {
      createKey: crypto.randomUUID(),
      prepareKey: crypto.randomUUID(),
      commitKey: crypto.randomUUID(),
    },
    journey: { step: 'documents', quarryStudy: { source: artifact, choices: {} } },
  };
  const call = vi
    .fn()
    .mockResolvedValueOnce({
      data: {
        items: [
          { project_id: source.projectId, workspace_id: 'workspace' },
          { project_id: 'other-workspace', workspace_id: 'other' },
        ],
        next_cursor: 'page2',
      },
    })
    .mockResolvedValueOnce({
      data: {
        items: [
          { project_id: quarryProjectId, workspace_id: 'workspace', name: 'Renamed project' },
          { project_id: 'unavailable', workspace_id: 'workspace' },
        ],
        next_cursor: null,
      },
    });
  const getWorkbenchState = vi.fn().mockImplementation(async (id) => {
    if (id === 'unavailable') throw new Error('Access denied');
    return { state_artifact: study.evidence };
  });
  const api = {
    call,
    getWorkbenchState,
    artifact: vi
      .fn()
      .mockImplementation(
        async (id) => new NodeBlob([JSON.stringify(id === artifact.artifact_id ? study : state)]),
      ),
    saveWorkbenchState: vi.fn(),
    uploadWorkbenchSource: vi.fn(),
  };
  const result = await relatedQuarryStudies(
    api as unknown as ApiClient,
    source,
    'workspace',
    new AbortController().signal,
  );
  expect(result.studies).toHaveLength(1);
  expect(result.studies[0].name).toBe('Renamed project');
  expect(result.studies[0].choices).toEqual({});
  expect(result.unavailable).toBe(1);
  expect(getWorkbenchState.mock.calls.map((args) => args[0])).toEqual([
    quarryProjectId,
    'unavailable',
  ]);
  expect(call.mock.calls.every((args) => args[0] === 'listProjects')).toBe(true);
  expect(api.saveWorkbenchState).not.toHaveBeenCalled();
  expect(api.uploadWorkbenchSource).not.toHaveBeenCalled();
});
