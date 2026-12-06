#ifndef BC_BASE_IMPORT_JOBS_H
#define BC_BASE_IMPORT_JOBS_H
#include "bc/jobs.h"

#define BC_BASE_IMPORT_MAX_FILES 8u
#define BC_BASE_IMPORT_SOURCE_BYTES (16u * 1024u * 1024u)
#define BC_BASE_IMPORT_RECORD_BYTES (1024u * 1024u)

typedef struct {
    BcStringView bytes; /* Exact borrowed multipart bytes; filename is never a path. */
    char media_type[80];
} BcBaseImportFile;
typedef struct {
    char import_kind[16], external_processing[40];
    BcStringView reason;
    BcBaseImportFile files[BC_BASE_IMPORT_MAX_FILES];
    size_t file_count;
} BcBaseImportMultipart;
/* Frozen BASE multipart form: import_kind, repeated files, external_processing,
 * reason. Exactly one of each scalar, no unrecognised parts or MIME headers. */
BcStatus bc_base_import_multipart(const char *content_type, BcStringView, size_t max_bytes,
                                  BcBaseImportMultipart *, BcError *);

typedef struct {
    const char *artifact_id, *media_type;
    BcArtifact artifact;
    bool uploaded; /* true only for server-written request bytes, never HTTP JSON */
} BcBaseImportSource;
typedef struct {
    const char *import_id, *job_id, *dataset_id, *prepared_revision_id;
    const char *created_at, *created_by, *expires_at;
} BcBaseImportMetadata;
typedef struct {
    const char *job_id, *accepted_revision_id, *project_revision_id, *committed_at;
} BcBaseImportCommitMetadata;

/* Pure bounded local adapter. Output records always has products, declarations,
 * impacts and evidence arrays. The contextual native IFC variant also supplies
 * model_revisions, element_revisions, material_uses and quantities; all remain
 * reviewable candidates. Issues is ImportIssue[]. Immutable
 * metadata comes from the job. Source bytes are borrowed, exact and already
 * SHA verified by the caller. Parsing never approves Evidence or observations.
 * Unsupported normalization is an explicit issue, never a fabricated factor.
 * This is the native PDF/IFC adapter integration point; no network or database. */
BcStatus bc_base_import_parse_source(BcAllocator *, BcSchemaRegistry *, const char *import_kind,
                                     const char *workspace_id, const BcBaseImportMetadata *,
                                     const BcBaseImportSource *, BcStringView bytes, BcJson *records,
                                     BcJson *issues, BcError *);
typedef struct {
    const char *document_parser_spool_root; /* Dedicated isolated native service IPC. */
    atomic_bool *stop;
    yyjson_val
        *ifc_support_context; /* Exact sealed QI SupportContext, borrowed; never inferred from source. */
    yyjson_val
        *epd_normalization_context; /* Materialized exact reviewed context/profile/closure; borrowed. */
    const char *ifc_model_slot_id; /* Trusted server capture for explicit replacement only. */
    yyjson_val *source_retrieval; /* Exact immutable source_rt.Metadata, never an inferred URL/time. */
} BcBaseImportParserOptions;
/* Configured service variant. Existing wrapper retains its explicit unavailable
 * behavior. A configured helper crash/protocol failure never degrades silently
 * to source-only success. No executable or arbitrary source path is accepted. */
BcStatus bc_base_import_parse_source_ex(BcAllocator *, BcSchemaRegistry *, const char *import_kind,
                                        const char *workspace_id, const BcBaseImportMetadata *,
                                        const BcBaseImportSource *, BcStringView bytes,
                                        const BcBaseImportParserOptions *, BcJson *records, BcJson *issues,
                                        BcError *);

/* Caller owns an authorized Editor transaction and the project head lock,
 * reserves/replays the exact HTTP operation before stale CAS, and finishes its
 * idempotency with the returned AsyncOperation. Metadata is frozen for retries.
 * Sources are actual FS descriptors already written/verified by the server.
 * Request is the frozen ImportRequest. Multipart is normalised to stored refs.
 * No network fetch, provider AI, anonymous source, or new grant for reused data. */
BcStatus bc_base_import_enqueue(BcStore *, BcSchemaRegistry *, const BcJobsConfig *, const char *project_id,
                                const char *idempotency_key, yyjson_val *project, yyjson_val *request,
                                const BcBaseImportSource *, size_t source_count, const BcBaseImportMetadata *,
                                BcJson *async_operation, BcError *);
BcStatus bc_base_import_commit_enqueue(BcStore *, BcSchemaRegistry *, const BcJobsConfig *,
                                       const char *import_id, const char *idempotency_key,
                                       const char *expected_project_hash, yyjson_val *command,
                                       const BcBaseImportCommitMetadata *, BcJson *, BcError *);

/* All reads need a fresh authorized transaction, including idempotent replays,
 * job events and cancellation. project_id is returned only after source ACL. */
BcStatus bc_base_import_preview(BcStore *, BcSchemaRegistry *, const char *import_id, BcJson *,
                                char project_id[37], BcError *);
BcStatus bc_base_import_job_access(BcStore *, const char *job_id, BcError *);
BcStatus bc_base_import_record_access(BcStore *, const char *project_id, const char *kind,
                                      const char *record_id, BcError *);
/* Concurrency one, same workspace lock 1840911, separate lease heartbeat,
 * current Editor/source ACL, generation fence, atomic preview/commit publication.
 * One call services at most one prepare or commit, oldest first. */
BcStatus bc_base_import_worker_once(const BcWorkerConfig *, bool *worked, BcError *);
#endif
