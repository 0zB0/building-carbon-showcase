import type { Base } from '@building-carbon/contracts';
export class ApiError extends Error {
  constructor(
    readonly status: number,
    readonly code: string,
    message: string,
    readonly problem?: Base.Problem,
    readonly retryAfter?: number,
  ) {
    super(message);
    this.name = 'ApiError';
  }
}
