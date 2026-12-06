#ifndef BC_IFC_REPLACEMENT_INTERNAL_H
#define BC_IFC_REPLACEMENT_INTERNAL_H
#include "bc/ifc_replacement.h"
#include "bc/scenarios.h"
#include "ifc_geometry.h"
#define IR_RECORD_LIMIT 160000u
#define IR_BYTES (160u * 1024u * 1024u)
typedef struct {
    BcJson document;
    char kind[101], hash[65];
} IrOwnedRecord;
typedef struct {
    IrOwnedRecord *owned;
    BcScenarioRecord *records;
    size_t count, bytes;
    BcJson context, project, previous_dataset, prepared_dataset, profile, roots, root_documents, artifacts;
    BcJson declarations, epd_source_sets;
    yyjson_val *previous_model, *new_model;
    char checked_at[32];
    BcString previous_source, new_source;
    BiIfcGeometry *previous_geometry, *new_geometry;
} IrSource;
/* Caller owns the authorized transaction. These hooks never commit and never
 * make a private context/preview/mapping an active numerical source root. */
BcStatus bi_ifc_replacement_capture(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                    const char *project_id, yyjson_val *project, yyjson_val *request,
                                    const BcBaseImportMetadata *, BcJson *context, BcError *);
BcStatus bi_ifc_replacement_context(BcStore *, const char *project_id, const char *import_id,
                                    BcJson *, BcError *);
BcStatus bi_ifc_replacement_access(BcStore *, BcArtifactStore *, const char *project_id,
                                   const char *import_id, BcError *);
BcStatus bi_ifc_replacement_source(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                   const char *project_id, const char *import_id, bool current,
                                   IrSource *, BcError *);
void bi_ifc_replacement_source_free(BcAllocator *, IrSource *);
yyjson_val *ir_find(const IrSource *, const char *definition, const char *id);
const char *ir_hash(const IrSource *, const char *definition, const char *id);
BcStatus ir_preview_build(BcAllocator *, BcSchemaRegistry *, const char *workspace_id,
                           const char *actor, yyjson_val *input, const IrSource *,
                           const BcIfcReplacementMetadata *, BcJson *, BcError *);
BcStatus ir_mapping_build(BcAllocator *, BcSchemaRegistry *, const char *workspace_id,
                           const char *actor, yyjson_val *preview, yyjson_val *input,
                           const IrSource *, const BcIfcReplacementMetadata *, BcJson *, BcError *);
BcStatus ir_discard_plan(BcAllocator *, BcSchemaRegistry *, const char *, const char *, const IrSource *,
                         const BcIfcReplacementMetadata *, BcJson *, BcError *);
BcStatus ir_reviews_build(BcAllocator *, BcSchemaRegistry *, const char *, const char *, const IrSource *,
                          yyjson_val *plan, const BcIfcReplacementMetadata *, BcJson *, BcError *);
BcStatus ir_protocol_load(BcStore *, BcSchemaRegistry *, const char *, const char *, BcJson *, char[37], BcError *);
BcStatus ir_exact(BcStore *, BcSchemaRegistry *, const char *, const char *, const char *, yyjson_val *, BcJson *, BcError *);
BcStatus ir_mapping_current(BcStore *, const char *, const char *, yyjson_val *, BcError *);
BcStatus ir_mapping_recheck(BcStore *, BcSchemaRegistry *, yyjson_val *, yyjson_val *, const IrSource *, BcError *);
BcStatus ir_artifact_refs_check(BcStore *, BcArtifactStore *, const char *, yyjson_val *, BcError *);
BcStatus ir_confirmation_actor_check(BcStore *, const char *, yyjson_val *, BcError *);
BcStatus ir_check_time(BcStore *, IrSource *, BcError *);
BcStatus ir_capture_read(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *, const char *, yyjson_val *, bool, BcJson *, BcError *);
BcStatus ir_capture_store(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *, const char *, yyjson_val *, const IrSource *, BcError *);
BcStatus ir_capture_link(BcStore *, const char *, const char *, yyjson_val *, yyjson_val *, BcError *);
BcStatus ir_commit_worker(BcStore *, BcSchemaRegistry *, const BcWorkerConfig *, const BcClaimedJob *,
                           yyjson_val *payload, atomic_bool *stop, BcError *);
#endif
