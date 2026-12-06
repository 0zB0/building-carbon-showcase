#ifndef BC_API_H
#define BC_API_H
#include "bc/artifact.h"
#include "bc/identity.h"
#include "bc/persistence.h"
#include "bc/schema.h"
typedef struct {
    const char *database_connection; /* borrowed existing connection reference; never log */
    const char *workspace_id;
    size_t max_upload_bytes;
    unsigned token_clock_skew_seconds; /* same bounded <=60 profile as verifier */
    BcArtifactStore *artifacts;        /* existing private root; borrowed thread-safe FD reads */
    unsigned max_job_attempts;         /* server profile; zero uses the bounded test default of three */
    const char *public_base_url;       /* Fixed absolute report artifact origin from owner configuration. */
    const char *source_fetcher_spool_root; /* Dedicated public-egress helper; no direct HTTP fallback. */
} BcApiConfig;
typedef struct {
    const char *name, *value;
} BcApiQuery;
typedef struct {
    const char *method, *path, *if_match, *idempotency_key, *cursor;
    const char *content_type, *last_event_id;
    const BcApiQuery *queries;
    size_t query_count;
    size_t limit;
    BcStringView body;
    /* Only a successful bc_identity_verify_cached/bearer result is accepted by
     * the HTTP transport. Internal integration tests call the handler directly. */
    const BcIdentityActor *actor;
    /* Trusted monotonic deadline supplied by the HTTP transport, never a wire
     * header. Zero is bound once to the finite native-call default at entry. */
    uint64_t deadline_monotonic_ms;
} BcApiRequest;
typedef struct {
    unsigned status;
    BcString body;
    char content_type[80], etag[128], location[256], request_id[37];
    char content_disposition[160];
    int artifact_fd;
    uint64_t artifact_length;
    bool has_artifact_fd;
    bool generated_document;     /* internal finite private response policy; never accepted from HTTP */
    char authorized_project[37]; /* internal response ACL context, never a wire field */
} BcApiResponse;
void bc_api_response_free(BcApiResponse *);
BcStatus bc_api_handle(const BcApiConfig *, const BcApiRequest *, BcApiResponse *, BcError *);
bool bc_report_origin_valid(const char *);
/* Transport errors are formatted with the same closed Problem schema. */
BcStatus bc_api_problem(BcAllocator *, unsigned status, const char *code, const char *detail, BcApiResponse *,
                        BcError *);
#endif
