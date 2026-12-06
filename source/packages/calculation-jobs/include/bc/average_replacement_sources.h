#ifndef BC_AVERAGE_REPLACEMENT_SOURCES_H
#define BC_AVERAGE_REPLACEMENT_SOURCES_H
#include "bc/average_replacement_store.h"
#include "bc/calculation_jobs.h"
/* Current source/review/head/FS gates. An exact native average source with an
 * absent binding fails; an ordinary unmarked legacy input is a cheap no-op. */
BcStatus bc_average_replacement_sources_enqueue(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                                const char *project, yyjson_val *bundle,
                                                const BcCalculationJobMetadata *, BcJson *binding_refs,
                                                BcError *);
BcStatus bc_average_replacement_sources_current(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                                const char *project, yyjson_val *job_payload,
                                                yyjson_val *bundle, BcError *);
BcStatus bc_average_replacement_sources_publish(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                                const char *project, yyjson_val *job_payload,
                                                yyjson_val *bundle, yyjson_val *snapshot,
                                                const BcRecordRef *snapshot_index, atomic_bool *stopped,
                                                BcError *);
BcStatus bc_average_replacement_sources_snapshot_guard(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                                       const char *snapshot_id, BcError *);
/* SELECT-only maintenance-owner path. Supplied frozen snapshot/index are already
 * FD/hash verified. NULL capture succeeds only for actual unmarked legacy data.
 * No BcStore actor, grants, current heads, new connection or mutation is invented. */
BcStatus bc_average_replacement_sources_captured_validate(PGconn *, BcAllocator *, BcSchemaRegistry *,
                                                          BcArtifactStore *, const char *workspace,
                                                          const char *project, yyjson_val *capture,
                                                          yyjson_val *snapshot, yyjson_val *snapshot_index,
                                                          BcError *);
#endif
