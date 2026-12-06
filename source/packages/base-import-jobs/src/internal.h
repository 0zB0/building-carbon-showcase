#ifndef BC_BASE_IMPORT_INTERNAL_H
#define BC_BASE_IMPORT_INTERNAL_H
#include "bc/base_import_jobs.h"
#include "bc/support_context.h"
BcStatus bi_error(BcError *, BcStatus, const char *);
const char *bi_text(yyjson_val *, const char *);
bool bi_id(const char *);
bool bi_hash(const char *);
BcStatus bi_sql(BcStore *, const char *, int, const char *const *, const int *, const int *, PGresult **,
                BcError *);
yyjson_mut_doc *bi_doc(BcAllocator *);
bool bi_string(yyjson_mut_doc *, yyjson_mut_val *, const char *, const char *);
bool bi_copy(yyjson_mut_doc *, yyjson_mut_val *, const char *, yyjson_val *);
BcStatus bi_bytes(BcAllocator *, yyjson_val *, size_t, BcString *, BcError *);
BcStatus bi_freeze(BcAllocator *, yyjson_mut_doc *, yyjson_mut_val *, size_t, BcJson *, BcError *);
BcStatus bi_seal(BcAllocator *, yyjson_mut_doc *, yyjson_mut_val *, const char *, const char *, BcJson *,
                 BcError *);
BcStatus bi_bytea(BcStore *, PGresult *, int, int, BcJson *, BcError *);
BcStatus bi_record(BcStore *, const char *, const char *, yyjson_val *, const char *, BcError *);
BcStatus bi_lock_project(BcStore *, const char *, BcError *);
BcStatus bi_project(BcStore *, const char *, BcJson *, BcError *);
BcStatus bi_actor(BcStore *, const BcClaimedJob *, BcError *);
BcStatus bi_sources_acl(BcStore *, const char *, const char *, BcError *);
BcStatus bi_sources_verify(BcStore *, BcArtifactStore *, const char *, const char *, BcError *);
BcStatus bi_source_retrieval_load(BcStore *, BcSchemaRegistry *, const char *, const char *,
                                  const BcBaseImportSource *, BcJson *, BcError *);
BcStatus bi_async(BcStore *, BcSchemaRegistry *, const char *, const char *, BcJson *, BcError *);
BcStatus bi_prepare(BcStore *, BcSchemaRegistry *, const BcWorkerConfig *, const BcClaimedJob *, yyjson_val *,
                    atomic_bool *, BcError *);
BcStatus bi_commit(BcStore *, BcSchemaRegistry *, const BcWorkerConfig *, const BcClaimedJob *, yyjson_val *,
                   atomic_bool *, BcError *);
BcStatus bi_uuid(const char *namespace_id, const char *name, char[37], BcError *);
BcStatus bi_issue(yyjson_mut_doc *, yyjson_mut_val *, const char *, const char *, const char *, const char *,
                  const char *, BcError *);
bool bi_stopped(const BcWorkerConfig *, atomic_bool *);
BcStatus bi_command(yyjson_val *preview, yyjson_val *command, BcError *);
/* Immutable private EPD capture storage. Old source-only intents may omit it. */
BcStatus bi_epd_contexts_load(BcStore *, const char *project_id, const char *import_id, BcJson *captures,
                              BcError *);
BcStatus bi_epd_contexts_check(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
                               const char *import_id, BcError *);
BcStatus bi_epd_contexts_access(BcStore *, const char *project_id, const char *import_id, BcError *);
#endif
