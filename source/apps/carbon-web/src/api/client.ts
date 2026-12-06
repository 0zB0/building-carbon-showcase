import { mutationFeedback } from '../components/notifications';
import { aiCapabilities, aiResult } from '../domain/epdAi';
import type { EpdAiRequest } from '../domain/epdAi';
import { workbenchArtifact, workbenchHead } from '../domain/workbenchPersistence';
import type { WorkbenchArtifact } from '../domain/workbenchPersistence';
import { workbenchJobs } from '../domain/workbenchJobs';
import { parseTransportJSON } from '@building-carbon/contracts';
import type { Base, ContractFamily } from '@building-carbon/contracts';
import { operations } from './operations';
import type { OperationId, Operations } from './operations';
import { ApiError } from './errors';
import { BrowserContractRegistry } from './registry';
import { parseGeneratedTransportJSON } from './transport';
export { ApiError } from './errors';

export const registry = new BrowserContractRegistry();
export type ApiResult<T> = Readonly<{ data: T; etag: string | null; requestId: string | null }>;
export type RequestOptions<K extends OperationId> = {
  path?: Operations[K]['path'];
  query?: Operations[K]['query'];
  signal?: AbortSignal;
  ifMatch?: string;
  idempotencyKey?: string;
} & ([Operations[K]['body']] extends [never]
  ? { body?: never }
  : { body: Operations[K]['body'] | FormData });
export type TokenProvider = () => Promise<string>;
export type GuestSelection = Readonly<{
  project_id: string | null;
  can_manage: boolean;
  project_limited: boolean;
}>;
export type ArtifactReadOptions = Readonly<{
  signal?: AbortSignal;
  maxBytes?: number;
  onProgress?: (loaded: number, total: number | null) => void;
}>;
export const MAX_ARTIFACT_BYTES = 256 * 1024 * 1024;

async function responseText(
  response: Response,
  limit: number,
  signal?: AbortSignal,
): Promise<string> {
  const declared = response.headers.get('Content-Length');
  if (declared && (!/^\d+$/u.test(declared) || Number(declared) > limit)) {
    await response.body?.cancel();
    throw new ApiError(502, 'RESPONSE_TOO_LARGE', 'Strežniški odgovor presega omejitev prikaza.');
  }
  if (!response.body) return '';
  try {
    return new TextDecoder('utf-8', { fatal: true }).decode(
      await readBoundedBytes(response.body, limit, signal),
    );
  } catch (error) {
    if (error instanceof ApiError && error.code === 'ARTIFACT_TOO_LARGE')
      throw new ApiError(502, 'RESPONSE_TOO_LARGE', 'Strežniški odgovor presega omejitev prikaza.');
    throw error;
  }
}

/** Count the decoded response stream, including responses without Content-Length. */
export async function readBoundedBytes(
  stream: ReadableStream<Uint8Array>,
  maxBytes: number,
  signal?: AbortSignal,
  onProgress?: (loaded: number) => void,
): Promise<Uint8Array<ArrayBuffer>> {
  if (!Number.isSafeInteger(maxBytes) || maxBytes < 1 || maxBytes > MAX_ARTIFACT_BYTES)
    throw new Error('Neveljavna omejitev velikosti artefakta.');
  const reader = stream.getReader();
  const abort = () => {
    void reader.cancel(signal?.reason).catch(() => {});
  };
  signal?.addEventListener('abort', abort, { once: true });
  const chunks: Uint8Array[] = [];
  let length = 0;
  try {
    signal?.throwIfAborted();
    while (true) {
      const next = await reader.read();
      signal?.throwIfAborted();
      if (next.done) break;
      length += next.value.byteLength;
      if (length > maxBytes)
        throw new ApiError(
          413,
          'ARTIFACT_TOO_LARGE',
          `Vir presega omejitev ogleda ${Math.floor(maxBytes / 1024 / 1024)} MiB.`,
        );
      chunks.push(next.value);
      onProgress?.(length);
    }
    const bytes = new Uint8Array(length);
    let offset = 0;
    for (const chunk of chunks) {
      bytes.set(chunk, offset);
      offset += chunk.length;
    }
    return bytes;
  } catch (error) {
    await reader.cancel(error).catch(() => {});
    throw error;
  } finally {
    signal?.removeEventListener('abort', abort);
    reader.releaseLock();
  }
}

export function validateContract(family: string, definition: string, value: unknown): void {
  const check = registry.validate(family, definition, value);
  if (!check.ok)
    throw new ApiError(
      422,
      'CLIENT_CONTRACT_INVALID',
      `Vnos ne ustreza pogodbi: ${check.errors.map((e) => `${e.path || '/'} (${e.code})`).join(', ')}`,
    );
}
export function quotedEtag(value: string): string {
  return /^"[a-f0-9]{64}"$/u.test(value) ? value : `"${value}"`;
}

export class ApiClient {
  readonly baseUrl: string;
  private retryAfterUntil = 0;
  constructor(
    baseUrl: string,
    private readonly token: TokenProvider,
    private readonly fetcher: typeof fetch = fetch,
    private readonly onUnauthorized: () => void = () => {},
  ) {
    const url = new URL(baseUrl, window.location.origin);
    if (
      url.origin !== window.location.origin ||
      url.search ||
      url.hash ||
      !url.pathname.endsWith('/api/v1')
    ) {
      throw new Error('apiBaseUrl mora biti isti origin in se končati z /api/v1.');
    }
    this.baseUrl = url.href.replace(/\/$/u, '');
  }
  url<K extends OperationId>(
    name: K,
    path?: Operations[K]['path'],
    query?: Operations[K]['query'],
  ): string {
    const meta = operations[name];
    const route = meta.path.replace(/\{([^}]+)\}/gu, (_, key: string) => {
      const value = (path as Record<string, string> | undefined)?.[key];
      if (!value) throw new Error(`Manjka parameter ${key}.`);
      return encodeURIComponent(value);
    });
    const url = new URL(this.baseUrl + route);
    for (const [key, value] of Object.entries(query ?? {}))
      if (value !== undefined) url.searchParams.set(key, String(value));
    return url.href;
  }
  private async headers(ifMatch?: string, idempotencyKey?: string): Promise<Headers> {
    const token = await this.token();
    if (!token)
      throw new ApiError(401, 'AUTHENTICATION_REQUIRED', 'Za nadaljevanje je potrebna prijava.');
    const headers = new Headers({ Accept: 'application/json', Authorization: `Bearer ${token}` });
    if (ifMatch) headers.set('If-Match', quotedEtag(ifMatch));
    if (idempotencyKey) headers.set('Idempotency-Key', idempotencyKey);
    return headers;
  }
  private checkRateLimit() {
    if (Date.now() < this.retryAfterUntil) {
      const seconds = Math.ceil((this.retryAfterUntil - Date.now()) / 1000);
      throw new ApiError(
        429,
        'RETRY_LATER',
        `Strežnik omejuje zahteve. Poskusi čez ${seconds} s.`,
        undefined,
        seconds,
      );
    }
  }
  async call<K extends OperationId>(
    name: K,
    options: RequestOptions<K>,
  ): Promise<ApiResult<Operations[K]['response']>> {
    this.checkRateLimit();
    const meta = operations[name];
    const headers = await this.headers(options.ifMatch, options.idempotencyKey);
    for (const required of meta.requiredHeaders)
      if (!headers.has(required)) throw new Error(`Manjka ${required}.`);
    const body = 'body' in options ? options.body : undefined;
    let originalSourceBody: Blob | undefined;
    if (
      name === 'uploadOperationalEnergySource' ||
      name === 'uploadWaterCycleSource' ||
      name === 'uploadPvNumericSource'
    ) {
      const water = name === 'uploadWaterCycleSource';
      if (
        !ArrayBuffer.isView(body) ||
        Object.prototype.toString.call(body) !== '[object Uint8Array]' ||
        body.byteLength === 0 ||
        body.byteLength > 262144
      )
        throw new Error(
          `${water ? 'Vodni' : 'PV'} vir mora vsebovati od 1 do 262144 izvornih bajtov.`,
        );
      const mediaType =
        name === 'uploadPvNumericSource'
          ? 'application/vnd.building-carbon.pv-net-delivery+json;version=0.2.0'
          : water
            ? 'application/vnd.building-carbon.water-cycle+json;version=0.1.0'
            : 'application/vnd.building-carbon.pv-source-balance+json;version=0.1.0';
      // Blob owns an exact copy; transport must not parse, reserialize or mutate the source.
      originalSourceBody = new Blob([Uint8Array.from(body as Uint8Array)], { type: mediaType });
      headers.set('Content-Type', mediaType);
    } else if (body !== undefined && !(body instanceof FormData)) {
      const selectors: ReadonlyArray<readonly [string, string]> = meta.body;
      if (
        !selectors.some(([family, definition]) => registry.validate(family, definition, body).ok)
      ) {
        const selector = selectors[0];
        if (selector) validateContract(selector[0], selector[1], body);
        throw new Error('Operacija ne sprejme tega telesa.');
      }
      headers.set('Content-Type', 'application/json');
    } else if (body instanceof FormData && !meta.multipart)
      throw new Error('Operacija ne sprejme datoteke.');
    const response = await this.fetcher.call(
      globalThis,
      this.url(name, options.path, options.query),
      {
        method: meta.method,
        headers,
        body:
          originalSourceBody ??
          (body === undefined ? undefined : body instanceof FormData ? body : JSON.stringify(body)),
        signal: options.signal,
        credentials: 'same-origin',
        redirect: 'error',
        cache: 'no-store',
      },
    );
    if (!response.ok) throw await this.failure(response);
    const selector: readonly [string, string] | null = meta.response;
    if (!selector) {
      const declared = response.headers.get('Content-Length');
      if (declared && (!/^\d+$/u.test(declared) || Number(declared) > meta.maxResponseBytes)) {
        await response.body?.cancel();
        throw new ApiError(
          502,
          'RESPONSE_TOO_LARGE',
          'Strežniški odgovor presega omejitev prenosa.',
        );
      }
      const bytes = response.body
        ? await readBoundedBytes(response.body, meta.maxResponseBytes, options.signal)
        : new Uint8Array();
      return {
        data: new Blob([bytes], {
          type: response.headers.get('Content-Type') ?? 'application/octet-stream',
        }) as Operations[K]['response'],
        etag: response.headers.get('ETag'),
        requestId: response.headers.get('X-Request-ID'),
      };
    }
    if (!(response.headers.get('Content-Type') ?? '').includes('application/json'))
      throw new ApiError(502, 'INVALID_RESPONSE_TYPE', 'Strežnik ni vrnil pričakovanih podatkov.');
    const text = await responseText(response, meta.maxResponseBytes, options.signal);
    const data =
      meta.maxResponseBytes > 16 * 1024 * 1024
        ? parseGeneratedTransportJSON(text)
        : parseTransportJSON(text);
    const check = registry.validate(selector[0] as ContractFamily, selector[1], data);
    if (!check.ok)
      throw new ApiError(
        502,
        'RESPONSE_CONTRACT_INVALID',
        `Strežniški odgovor ne ustreza pogodbi ${selector[0]}.${selector[1]}.`,
      );
    mutationFeedback(name, response.status);
    return {
      data: data as Operations[K]['response'],
      etag: response.headers.get('ETag'),
      requestId: response.headers.get('X-Request-ID'),
    };
  }
  async failure(response: Response): Promise<ApiError> {
    if (response.status === 401) this.onUnauthorized();
    let problem: Base.Problem | undefined;
    try {
      const decoded = registry.decode(
        'base',
        'Problem',
        parseTransportJSON(await responseText(response, 1024 * 1024)),
      );
      if (decoded.ok) problem = decoded.value;
    } catch {
      /* Transport error is reported without exposing raw server output. */
    }
    const hidden = response.status === 401 || response.status === 403;
    const detail = hidden
      ? response.status === 401
        ? 'Seja je potekla. Znova se prijavi.'
        : 'Za to dejanje nimaš dovoljenja.'
      : problem?.code === 'WORKSPACE_HEAVY_OPERATION_BUSY'
        ? 'V delovnem prostoru poteka obsežno opravilo. Počakaj na zaključek in ponovi isto dejanje; lokalni vnos je ohranjen.'
        : (problem?.detail ?? `Strežnik je vrnil napako ${response.status}.`);
    const retry = response.headers.get('Retry-After');
    const parsed = retry
      ? /^\d+$/u.test(retry)
        ? Number(retry)
        : Math.ceil((Date.parse(retry) - Date.now()) / 1000)
      : undefined;
    const seconds =
      parsed !== undefined && Number.isFinite(parsed) ? Math.max(0, parsed) : undefined;
    if (response.status === 429 && seconds !== undefined)
      this.retryAfterUntil = Date.now() + seconds * 1000;
    return new ApiError(
      response.status,
      problem?.code ?? `HTTP_${response.status}`,
      detail,
      hidden ? undefined : problem,
      seconds,
    );
  }
  /** Preparatory runtime extension; never bypasses immutable review/calculation APIs. */
  private async epdAiRuntime(
    path: string,
    signal: AbortSignal,
    body?: EpdAiRequest,
    ifMatch?: string,
  ) {
    this.checkRateLimit();
    const headers = await this.headers(ifMatch, body ? crypto.randomUUID() : undefined);
    if (body) headers.set('Content-Type', 'application/json');
    const response = await this.fetcher.call(
      globalThis,
      this.baseUrl + '/runtime/epd-ai/0.1.0/' + path,
      {
        method: body ? 'POST' : 'GET',
        headers,
        body: body ? JSON.stringify(body) : undefined,
        signal,
        credentials: 'same-origin',
        redirect: 'error',
        cache: 'no-store',
      },
    );
    if (!response.ok) throw await this.failure(response);
    if (!(response.headers.get('Content-Type') ?? '').includes('application/json'))
      throw new ApiError(502, 'AI_RESPONSE_TYPE', 'Strežnik ni vrnil JSON.');
    return parseTransportJSON(await responseText(response, 2 * 1024 * 1024, signal));
  }
  async epdAiCapabilities(signal: AbortSignal) {
    return aiCapabilities(await this.epdAiRuntime('capabilities', signal));
  }
  async guestSelection(
    signal?: AbortSignal,
    selection?: { project_id: string; previous_project_id: string | null },
  ): Promise<GuestSelection> {
    this.checkRateLimit();
    const headers = await this.headers();
    if (selection) headers.set('Content-Type', 'application/json');
    const response = await this.fetcher.call(
      globalThis, `${this.baseUrl}/runtime/public-guest/0.1.0/selection`,
      {
        method: selection ? 'PUT' : 'GET', headers, signal,
        body: selection ? JSON.stringify(selection) : undefined,
        credentials: 'same-origin', redirect: 'error', cache: 'no-store',
      },
    );
    if (!response.ok) throw await this.failure(response);
    const value = parseTransportJSON(await responseText(response, 4096, signal)) as Partial<GuestSelection> | null;
    if (!value || typeof value !== 'object' ||
        !(value.project_id === null || (typeof value.project_id === 'string' &&
          /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/u.test(value.project_id))) ||
        typeof value.can_manage !== 'boolean' || typeof value.project_limited !== 'boolean')
      throw new ApiError(502, 'GUEST_SELECTION_RESPONSE_INVALID', 'Neveljaven odgovor o dostopu gosta.');
    return value as GuestSelection;
  }
  private async workbenchRuntime(
    project: string,
    path: 'state' | 'sources' | 'processing',
    signal: AbortSignal,
    options?: { body: Blob | object; key: string },
  ) {
    this.checkRateLimit();
    const headers = await this.headers(undefined, options?.key);
    if (options)
      headers.set(
        'Content-Type',
        options.body instanceof Blob ? options.body.type : 'application/json',
      );
    const response = await this.fetcher.call(
      globalThis,
      `${this.baseUrl}/runtime/workbench/0.1.0/projects/${encodeURIComponent(project)}/${path}`,
      {
        method: options ? (path === 'state' ? 'PUT' : 'POST') : 'GET',
        headers,
        body: options
          ? options.body instanceof Blob
            ? options.body
            : JSON.stringify(options.body)
          : undefined,
        signal,
        credentials: 'same-origin',
        redirect: 'error',
        cache: 'no-store',
      },
    );
    if (!response.ok) throw await this.failure(response);
    if (!(response.headers.get('Content-Type') ?? '').includes('application/json'))
      throw new Error('Strežnik ni vrnil shranjenega pregleda.');
    return parseTransportJSON(await responseText(response, 256 * 1024, signal));
  }
  async getWorkbenchState(project: string, signal: AbortSignal) {
    return workbenchHead(await this.workbenchRuntime(project, 'state', signal), project);
  }
  async demoStatics(
    project: string,
    signal: AbortSignal,
    options: { jobId?: string; result?: boolean; body?: object } = {},
  ) {
    if (
      !/^[a-f0-9-]{36}$/u.test(project) ||
      (options.jobId && !/^[a-f0-9]{64}$/u.test(options.jobId))
    )
      throw new Error('Neveljavna pot demo računa.');
    const headers = await this.headers();
    if (options.body) headers.set('Content-Type', 'application/json');
    const path = `/runtime/demo-statics/1/projects/${project}/jobs${options.jobId ? `/${options.jobId}${options.result ? '/result' : ''}` : ''}`;
    const response = await this.fetcher.call(globalThis, this.baseUrl + path, {
      method: options.body ? 'POST' : 'GET',
      headers,
      body: options.body ? JSON.stringify(options.body) : undefined,
      signal,
      credentials: 'same-origin',
      redirect: 'error',
      cache: 'no-store',
    });
    if (!response.ok) {
      const raw = await responseText(response, 16384, signal);
      let message = 'Demo računska storitev ni na voljo.';
      try {
        message = (JSON.parse(raw) as { error?: string }).error ?? message;
      } catch {
        /* Non-JSON upstream errors retain the bounded generic message. */
      }
      throw new ApiError(response.status, 'DEMO_STATICS_FAILED', message);
    }
    return responseText(response, 3 * 1024 * 1024, signal);
  }
  async getWorkbenchProcessing(project: string, signal: AbortSignal) {
    return workbenchJobs(await this.workbenchRuntime(project, 'processing', signal), project);
  }
  async startWorkbenchProcessing(
    project: string,
    artifact: WorkbenchArtifact,
    key: string,
    signal: AbortSignal,
  ) {
    return workbenchJobs(
      await this.workbenchRuntime(project, 'processing', signal, { body: { artifact }, key }),
      project,
    );
  }
  async saveWorkbenchState(
    project: string,
    body: {
      previous: { id: string; content_hash: string } | null;
      state_artifact: WorkbenchArtifact;
      artifacts: WorkbenchArtifact[];
    },
    key: string,
    signal: AbortSignal,
  ) {
    return workbenchHead(
      await this.workbenchRuntime(project, 'state', signal, { body, key }),
      project,
    );
  }
  async uploadWorkbenchSource(project: string, file: Blob, key: string, signal: AbortSignal) {
    const v = (await this.workbenchRuntime(project, 'sources', signal, { body: file, key })) as {
      project_id?: unknown;
      artifacts?: unknown[];
    };
    if (v.project_id !== project || !Array.isArray(v.artifacts) || v.artifacts.length !== 1)
      throw new Error('Nalaganje ni vrnilo ustreznega izvirnika.');
    return workbenchArtifact(v.artifacts[0]);
  }
  async extractEpdAi(project: string, body: EpdAiRequest, signal: AbortSignal, ifMatch: string) {
    return aiResult(
      await this.epdAiRuntime(
        'projects/' + encodeURIComponent(project) + '/extractions',
        signal,
        body,
        ifMatch,
      ),
    );
  }
  async eventStream(jobId: string, signal: AbortSignal, cursor?: string): Promise<Response> {
    const headers = await this.headers();
    headers.set('Accept', 'text/event-stream');
    if (cursor) headers.set('Last-Event-ID', cursor);
    const response = await this.fetcher.call(
      globalThis,
      this.url('streamJobEvents', { id: jobId }),
      { headers, signal, credentials: 'same-origin', redirect: 'error', cache: 'no-store' },
    );
    if (!response.ok) throw await this.failure(response);
    if (
      !(response.headers.get('Content-Type') ?? '').toLowerCase().startsWith('text/event-stream')
    ) {
      await response.body?.cancel();
      throw new ApiError(502, 'INVALID_EVENT_RESPONSE_TYPE', 'Strežnik ni vrnil toka dogodkov.');
    }
    return response;
  }
  /** Explicit audit download; never parse or insert the full generated DAG into the DOM. */
  async calculationFile(id: string, expectedHash: string, signal: AbortSignal): Promise<Blob> {
    this.checkRateLimit();
    const response = await this.fetcher.call(
      globalThis,
      this.url('getCalculationSnapshot', { id }),
      {
        headers: await this.headers(),
        signal,
        credentials: 'same-origin',
        redirect: 'error',
        cache: 'no-store',
      },
    );
    if (!response.ok) throw await this.failure(response);
    if (
      response.headers.get('ETag') !== quotedEtag(expectedHash) ||
      !(response.headers.get('Content-Type') ?? '').includes('application/json')
    ) {
      await response.body?.cancel();
      throw new ApiError(
        502,
        'SNAPSHOT_DOWNLOAD_PIN_MISMATCH',
        'Prenos se ne ujema z izbranim posnetkom.',
      );
    }
    const declared = response.headers.get('Content-Length');
    if (declared && (!/^\d+$/u.test(declared) || Number(declared) > MAX_ARTIFACT_BYTES)) {
      await response.body?.cancel();
      throw new ApiError(
        413,
        'SNAPSHOT_DOWNLOAD_LIMIT',
        'Polni posnetek presega omejitev prenosa 256 MiB.',
      );
    }
    if (!response.body)
      throw new ApiError(502, 'SNAPSHOT_DOWNLOAD_EMPTY', 'Strežnik ni vrnil posnetka.');
    return new Blob([await readBoundedBytes(response.body, MAX_ARTIFACT_BYTES, signal)], {
      type: 'application/json',
    });
  }
  async artifact(
    id: string,
    expectedHash?: string,
    options: ArtifactReadOptions = {},
  ): Promise<Blob> {
    this.checkRateLimit();
    const maxBytes = options.maxBytes ?? MAX_ARTIFACT_BYTES;
    if (!Number.isSafeInteger(maxBytes) || maxBytes < 1 || maxBytes > MAX_ARTIFACT_BYTES)
      throw new Error('Neveljavna omejitev velikosti artefakta.');
    options.signal?.throwIfAborted();
    const headers = await this.headers();
    headers.set('Accept', 'application/octet-stream');
    options.signal?.throwIfAborted();
    const response = await this.fetcher.call(globalThis, this.url('getArtifactContent', { id }), {
      headers,
      signal: options.signal,
      credentials: 'same-origin',
      redirect: 'error',
      cache: 'no-store',
    });
    if (!response.ok) throw await this.failure(response);
    const length = response.headers.get('Content-Length');
    const total =
      length && /^\d+$/u.test(length) && Number.isSafeInteger(Number(length))
        ? Number(length)
        : null;
    if (total !== null && total > maxBytes) {
      await response.body?.cancel();
      throw new ApiError(
        413,
        'ARTIFACT_TOO_LARGE',
        `Vir presega omejitev ogleda ${Math.floor(maxBytes / 1024 / 1024)} MiB.`,
      );
    }
    if (!response.body) throw new ApiError(502, 'EMPTY_ARTIFACT', 'Izvirnik nima vsebine.');
    const bytes = await readBoundedBytes(response.body, maxBytes, options.signal, (loaded) =>
      options.onProgress?.(loaded, total),
    );
    options.signal?.throwIfAborted();
    if (expectedHash) {
      const digest = await crypto.subtle.digest('SHA-256', bytes);
      const actual = Array.from(new Uint8Array(digest), (x) =>
        x.toString(16).padStart(2, '0'),
      ).join('');
      if (actual !== expectedHash)
        throw new ApiError(
          502,
          'ARTIFACT_HASH_MISMATCH',
          'Preneseni artefakt nima pričakovanega hasha.',
        );
    }
    options.signal?.throwIfAborted();
    return new Blob([bytes], {
      type: response.headers.get('Content-Type') ?? 'application/octet-stream',
    });
  }
}
