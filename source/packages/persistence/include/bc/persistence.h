#ifndef BC_PERSISTENCE_H
#define BC_PERSISTENCE_H
#include "bc/canonical.h"
#include <libpq-fe.h>
#include <stdint.h>

/* A connection and transaction have one owner. All strings are borrowed per call.
 * Identity comes only from successful signature/claims verification, never HTTP
 * user-supplied actor headers. The fixed scope is cleared on commit/rollback. */
typedef struct {
    const char *workspace_id, *issuer, *subject;
} BcActorScope;
typedef enum {
    BC_ROLE_READ,
    BC_ROLE_EDITOR,
    BC_ROLE_REVIEWER,
    BC_ROLE_APPROVER,
    BC_ROLE_ISSUER,
    BC_ROLE_ADMIN
} BcRole;
typedef struct {
    PGconn *connection;
    BcAllocator *allocator;
    bool in_transaction, authorized;
    char workspace[37], issuer[2049], subject[801];
    BcRole role;
} BcStore;
typedef struct {
    const char *namespace_name, *kind, *id, *hash, *hash_kind;
} BcRecordRef;
typedef struct {
    const char *namespace_name, *kind, *id;
} BcSlot;
typedef struct {
    char workspace[37], project[37], id[37], owner[37], issuer[2049], subject[801], kind[101];
    int64_t generation;
    BcString payload;
} BcClaimedJob;

BcStatus bc_store_open(BcAllocator *, const char *conninfo, BcStore *, BcError *);
void bc_store_close(BcStore *);
/* Explicit trusted owner operation. Not called by application startup. */
BcStatus bc_store_migrate(BcStore *, const char *sql, BcError *);
BcStatus bc_store_begin(BcStore *, const BcActorScope *, BcRole, BcError *);
/* Require an additional current application role in an already authorized
 * transaction. Does not create or change any membership. */
BcStatus bc_store_require_role(BcStore *, BcRole, BcError *);
/* Worker-only read-only scheduling hint before taking the workspace heavy lock.
 * Exact workspace/kind and due queued/expired running rows only; no payload,
 * authorization, reservation or ownership is returned. Claim remains decisive. */
BcStatus bc_store_jobs_available(BcStore *, const char *workspace_id, const char *kind, bool *, BcError *);
BcStatus bc_store_commit(BcStore *, BcError *);
void bc_store_rollback(BcStore *);
BcStatus bc_store_project_create(BcStore *, const char *project_id, BcError *);
BcStatus bc_store_record_put(BcStore *, const char *project_id, const BcRecordRef *, BcStringView raw,
                             BcError *);
/* Server-generated immutable documents only. Explicit finite policy (at most
 * 256 MiB); public decoders and the default writer keep their original limits. */
BcStatus bc_store_record_put_ex(BcStore *, const char *project_id, const BcRecordRef *, BcStringView raw,
                                const BcJsonLimits *, size_t max_canonical_bytes, BcError *);
BcStatus bc_store_record_get(BcStore *, const char *project_id, const BcRecordRef *, BcString *, BcError *);
/* Persist a typed immutable dependency edge. Both endpoints must exist with the
 * exact namespace/kind/ID/hash in the same authorized workspace/project. */
BcStatus bc_store_link(BcStore *, const char *project_id, const BcRecordRef *source, const char *relation,
                       const BcRecordRef *target, BcError *);
/* expected NULL creates an empty slot. Existing refs compare kind, ID and hash
 * under row lock. The caller publishes all related records/slots in one txn. */
BcStatus bc_store_head_cas(BcStore *, const char *project_id, const BcSlot *, const BcRecordRef *expected,
                           const BcRecordRef *next, BcError *);
BcStatus bc_store_head_get(BcStore *, const char *project_id, const BcSlot *, BcString *, BcError *);
/* Reserve before CAS. Same completed request replays only inside a newly
 * authorized txn. Pending rows are never treated as successful receipts. */
BcStatus bc_store_idempotency(BcStore *, const char *operation, const char *target, const char *key,
                              const char *hash, bool *replayed, int *http_status, BcString *response,
                              BcError *);
BcStatus bc_store_idempotency_finish(BcStore *, const char *operation, const char *target, const char *key,
                                     const char *hash, int http_status, BcStringView response, BcError *);
BcStatus bc_store_enqueue(BcStore *, const char *project_id, const char *job_id, const char *kind,
                          BcStringView payload, const char *input_hash, int max_attempts, BcError *);
/* Worker-only queue operation; no actor HTTP endpoint. Global selection is the
 * sole unscoped read. Publication requires bc_store_begin with claimed actor. */
BcStatus bc_store_claim(BcStore *, const char *owner_id, int lease_seconds, BcClaimedJob *, bool *found,
                        BcError *);
/* Scoped worker queue. Exact kind prevents unsupported or paid-provider jobs
 * from being consumed by the native quantity worker. */
BcStatus bc_store_claim_kind(BcStore *, const char *workspace_id, const char *kind, const char *owner_id,
                             int lease_seconds, BcClaimedJob *, bool *, BcError *);
void bc_claimed_job_free(BcClaimedJob *);
BcStatus bc_store_heartbeat(BcStore *, const BcClaimedJob *, int lease_seconds, BcError *);
BcStatus bc_store_job_finish(BcStore *, const BcClaimedJob *, BcStringView result, BcError *);
BcStatus bc_store_job_cancel(BcStore *, const char *project_id, const char *job_id, BcError *);
BcStatus bc_store_job_fence(BcStore *, const BcClaimedJob *, BcError *);
/* Exact current owner/generation/running/unexpired-lease observation for
 * preparation. Does not lock the jobs row against its own heartbeat. Every
 * atomic publication/finish still requires the locking job_fence immediately
 * before commit; this check is never publication authority by itself. */
BcStatus bc_store_job_check(BcStore *, const BcClaimedJob *, BcError *);
BcStatus bc_store_job_progress(BcStore *, const BcClaimedJob *, const char *stage, int64_t completed,
                               int64_t total, BcError *);
BcStatus bc_store_job_fail(BcStore *, const BcClaimedJob *, const char *code, const char *error_class,
                           bool retry, int backoff_ms, BcError *);
/* Worker-only terminal recovery for expired exhausted leases or revoked actors.
 * A terminal job is never returned to running. */
BcStatus bc_store_jobs_reap(BcStore *, const char *workspace_id, size_t limit, size_t *changed, BcError *);
#endif
