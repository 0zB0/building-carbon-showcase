#ifndef BC_JOBS_H
#define BC_JOBS_H
#include "bc/artifact.h"
#include "bc/persistence.h"
#include "bc/quantity_import.h"
#include <stdatomic.h>

typedef enum { BC_JOB_READ, BC_JOB_EVENTS, BC_JOB_CANCEL } BcJobsOperation;
typedef struct {
    BcJobsOperation operation;
    const char *job_id, *idempotency_key, *last_event_id;
    yyjson_val *body;
    size_t event_limit;
} BcJobsRequest;
typedef struct {
    unsigned status;
    BcJson body;
    BcString event_stream;
    bool terminal;
    char etag[65], location[128], last_event_id[32];
} BcJobsResponse;
/* Caller owns a current authorized transaction. Each event batch needs a fresh
 * ACL check; the HTTP transport owns stream lifetime, token expiry and framing. */
BcStatus bc_jobs_handle(BcStore *store, BcSchemaRegistry *schemas, const BcJobsRequest *, BcJobsResponse *,
                        BcError *);
void bc_jobs_response_free(BcJobsResponse *);

typedef struct {
    const char *database_connection, *workspace_id;
    BcArtifactStore *artifacts;
    unsigned lease_seconds, heartbeat_seconds, max_attempts, retry_base_ms, retry_max_ms;
} BcJobsConfig;
typedef enum {
    BC_WORKER_CLAIMED,
    BC_WORKER_PREPARED,
    BC_WORKER_ARTIFACT_DURABLE,
    BC_WORKER_BEFORE_COMMIT,
    BC_WORKER_COMMITTED
} BcWorkerPhase;
typedef void (*BcWorkerObserve)(void *context, BcWorkerPhase phase);
typedef struct {
    BcJobsConfig jobs;
    const char *owner_id;
    atomic_bool *stop;
    BcWorkerObserve observe;
    void *observe_context;
    BcAllocator *allocator;                 /* NULL selects the system allocator. */
    const char *report_spool_root;          /* Dedicated nonsecret renderer IPC. */
    const char *public_base_url;            /* Fixed owner config, never a request Host. */
    const char *document_parser_spool_root; /* Dedicated nonsecret isolated parser IPC. */
} BcWorkerConfig;
/* Concurrency is exactly one prepare per process. Publication always rechecks
 * the claimed actor and generation; metadata is frozen before enqueue. */
BcStatus bc_worker_once(const BcWorkerConfig *, bool *worked, BcError *);
BcStatus bc_worker_loop(const BcWorkerConfig *, BcError *);

BcStatus bc_jobs_inventory_slot(BcStore *, BcSchemaRegistry *, const char *project_id,
                                const char *inventory_id, BcJson *, BcError *);
typedef struct {
    BcArtifact source;
    yyjson_val *options, *inventory_slot, *support_context;
    yyjson_val *previous_inventory, *previous_publication_ref, *dependency_diagnostics;
    BcQuantityMetadata metadata; /* row_ids callback is assigned by the worker. */
} BcQuantityJobInput;
/* Pure builder only. Enqueue performs the current authorized scope/ACL checks. */
BcStatus bc_jobs_quantity_bundle(BcAllocator *, const BcQuantityJobInput *, BcJson *, BcError *);
/* Both outputs are explicit JSON null for an empty inventory. Otherwise reads
 * the exact committed immutable inventory and its private FS descriptor. */
BcStatus bc_jobs_quantity_previous(BcStore *, const char *project_id, yyjson_val *inventory_ref,
                                   BcJson *inventory, BcJson *publication_ref, BcError *);
BcStatus bc_jobs_quantity_dependencies(BcStore *, const char *project_id, yyjson_val *previous_inventory,
                                       yyjson_val *uploaded_rows, const char *import_mode,
                                       BcJson *diagnostics, BcError *);

/* Low-level enqueue takes a server-built closed private bundle, never an HTTP
 * caller-selected worker command. Source/support/previous refs are scoped by the
 * caller in the same transaction before enqueue. Bundle bytes go only to FS. */
BcStatus bc_jobs_quantity_enqueue(BcStore *, const BcJobsConfig *, const char *project_id,
                                  const char *idempotency_key, yyjson_val *frozen_bundle,
                                  BcJson *async_operation, BcError *);
/* The worker prepares typed immutable rows before this small CAS transaction.
 * This helper replays before stale CAS, then locks base/project/project-id first.
 * Optional latest project/slot reads are compared only after replay. */
BcStatus bc_jobs_quantity_commit(BcStore *, const BcJobsConfig *, BcSchemaRegistry *, const char *import_id,
                                 const char *idempotency_key, yyjson_val *command,
                                 yyjson_val *current_project, yyjson_val *inventory_slot, BcJson *receipt,
                                 BcError *);
#endif
