#ifndef BC_WATER_CYCLE_SOURCES_H
#define BC_WATER_CYCLE_SOURCES_H
#include "bc/calculation_jobs.h"
#include "bc/water_cycle.h"
typedef struct {
    const char *id, *created_at, *created_by;
} BcWaterCycleMetadata;
/* All mutation calls require the caller's authorized transaction and current
 * Project lock. Preparation returns unapproved exact stored source content.
 * Review and binding must use explicit actual ordinary approvals; no embedded
 * candidate is a fictional published DB record. */
BcStatus bc_water_cycle_model_prepare(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                      const char *project_id, yyjson_val *input, const BcWaterCycleMetadata *,
                                      BcJson *, BcError *);
BcStatus bc_water_cycle_model_get(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *model_id,
                                  BcJson *, BcError *);
BcStatus bc_water_cycle_model_review(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
                                     const char *model_id, yyjson_val *input, const BcWaterCycleMetadata *,
                                     BcJson *, BcError *);
BcStatus bc_water_cycle_bind(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
                             const char *model_id, yyjson_val *input, const BcWaterCycleMetadata *, BcJson *,
                             BcError *);
BcStatus bc_water_cycle_binding_get(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *binding_id,
                                    BcJson *, BcError *);
BcStatus bc_water_cycle_binding_sources(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                        const char *model_id, BcJson *, BcError *);
/* New calculation uses current exact model/input/factor/Evidence reviews and
 * original source bytes. The pure guard separately validates frozen math. */
BcStatus bc_water_cycle_sources_check(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                      const char *project_id, yyjson_val *bundle, atomic_bool *, BcJson *,
                                      BcError *);
/* Enqueue stores check's exact owned context in server-authored job metadata.
 * Every worker/publication gate compares that frozen context with current
 * authority, rather than silently substituting a newer equivalent binding. */
BcStatus bc_water_cycle_sources_current(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                        const char *project_id, yyjson_val *captured_context,
                                        yyjson_val *bundle, atomic_bool *, BcError *);
/* Index already exists; caller holds Project lock and worker publication fence. */
BcStatus bc_water_cycle_sources_publish(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                        const char *project_id, yyjson_val *bundle, yyjson_val *snapshot,
                                        const BcRecordRef *snapshot_index, atomic_bool *, BcError *);
/* Exact historical capture and captured at-time approvals; current source ACL
 * and FS remain required. A current rejected review does not erase history. */
BcStatus bc_water_cycle_sources_snapshot(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                         const char *snapshot_id, const char *result_hash, BcJson *,
                                         BcError *);
/* Maintenance-only SELECT path on its supplied verified restore connection.
 * No runtime actor, new connection or current head substitution. */
BcStatus bc_water_cycle_sources_captured_validate(PGconn *, BcAllocator *, BcSchemaRegistry *,
                                                  BcArtifactStore *, yyjson_val *capture,
                                                  yyjson_val *snapshot, yyjson_val *input_bundle, BcError *);
#endif
