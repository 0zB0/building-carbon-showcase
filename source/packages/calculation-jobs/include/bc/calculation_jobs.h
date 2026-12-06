#ifndef BC_CALCULATION_JOBS_H
#define BC_CALCULATION_JOBS_H
#include "bc/calculation.h"
#include "bc/jobs.h"
/* Generated, application-private FS input/result bytes only. Public request and
 * generic foundation limits are unchanged. */
#define BC_CALCULATION_JOB_ARTIFACT_BYTES (256u * 1024u * 1024u)
typedef struct {
    const char *job_id, *snapshot_id, *assessment_id, *assessment_revision_id;
    const char *created_at, *created_by;
} BcCalculationJobMetadata;
/* Caller owns authorized Editor transaction and the project head lock. Bundle
 * was assembled from exact authorized Scenario sources, never HTTP JSON. Caller
 * reserves/replays enqueueCalculation before stale CAS and finishes its exact
 * method/path/If-Match request idempotency with the returned AsyncOperation. */
BcStatus bc_calculation_jobs_enqueue(BcStore *, BcSchemaRegistry *, const BcJobsConfig *,
                                     const char *project_id, const char *idempotency_key, yyjson_val *request,
                                     yyjson_val *frozen_bundle, const BcCalculationJobMetadata *,
                                     BcJson *async_operation, BcError *);
typedef struct BcAverageV2EnqueueContext BcAverageV2EnqueueContext;
/* Same enqueue protocol with an internal same-transaction V2 capability.
 * All public requests, queue bytes and independent worker guards are unchanged. */
BcStatus bc_calculation_jobs_enqueue_prepared(BcStore *, BcSchemaRegistry *, const BcJobsConfig *,
                                              const char *project_id, const char *idempotency_key,
                                              yyjson_val *request, yyjson_val *frozen_bundle,
                                              const BcCalculationJobMetadata *, BcAverageV2EnqueueContext *,
                                              BcJson *async_operation, BcError *);
/* Same workspace heavy-job advisory lock as QI/mapping; separate heartbeat
 * connection; current actor/source ACL and owner/generation fence before publish. */
BcStatus bc_calculation_worker_once(const BcWorkerConfig *, bool *worked, BcError *);
/* Exact supported family dispatch. Public BASE wrapper retains its behavior.
 * Namespaces are only base or whole_life_inputs_0_3. */
BcStatus bc_calculation_worker_once_for(const BcWorkerConfig *, const char *namespace_name, bool *,
                                        BcError *);
BcStatus bc_calculation_snapshot_require_namespace(BcStore *, const char *snapshot_id,
                                                   const char *namespace_name, BcError *);
BcStatus bc_calculation_snapshot_lines_for(BcStore *, BcSchemaRegistry *, const char *snapshot_id,
                                           const char *namespace_name, const char *cursor, size_t limit,
                                           const char *report_set_id, const char *scope_id,
                                           const char *module_id, BcJson *, BcError *);
/* Every reader requires a fresh authorized transaction. No file descriptor is
 * opened before current source grants are checked. Caller closes returned FD. */
BcStatus bc_calculation_snapshot_access(BcStore *, const char *snapshot_id, char project_id[37], BcError *);
BcStatus bc_calculation_snapshot_open(BcStore *, BcArtifactStore *, const char *snapshot_id, int *fd,
                                      uint64_t *length, char result_hash[65], char project_id[37], BcError *);
BcStatus bc_calculation_snapshot_summary(BcStore *, const char *snapshot_id, BcJson *, BcError *);
BcStatus bc_calculation_snapshot_lines(BcStore *, BcSchemaRegistry *, const char *snapshot_id,
                                       const char *cursor, size_t limit, const char *report_set_id,
                                       const char *scope_id, const char *module_id, BcJson *, BcError *);
/* kind is exactly cells, excluded_scope_ids or limitations. Actual persisted
 * items only, <=200 and <=4MiB; cursor binds snapshot/result and exact kind. */
BcStatus bc_calculation_snapshot_coverage(BcStore *, BcSchemaRegistry *, const char *snapshot_id,
                                          const char *kind, const char *cursor, size_t limit, BcJson *,
                                          BcError *);
BcStatus bc_calculation_assessment_require_namespace(BcStore *, const char *assessment_revision_id,
                                                     const char *namespace_name, BcError *);
BcStatus bc_calculation_assessment_read(BcStore *, BcSchemaRegistry *, const char *assessment_revision_id,
                                        BcJson *, char project_id[37], BcError *);
/* Protect Job read/cancel/events/replay through the same exact source pins. */
BcStatus bc_calculation_job_access(BcStore *, const char *job_id, BcError *);
#endif
