#ifndef BC_DECLARED_MAINTENANCE_STORE_H
#define BC_DECLARED_MAINTENANCE_STORE_H
#include "bc/declared_maintenance.h"
#include "bc/persistence.h"
#include "bc/artifact.h"
typedef struct { const char *id,*created_at,*created_by; } BcDeclaredMaintenanceMetadata;
/* Private BASE DeclaredMaintenanceBinding/DeclaredMaintenanceCapture. Caller
 * owns the authorized transaction and Project lock; none of these commits. */
BcStatus bc_declared_maintenance_binding_publish(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *project,yyjson_val *binding,BcError *);
BcStatus bc_declared_maintenance_binding_read(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *project,const BcRecordRef *,bool require_current,BcJson *,BcError *);
BcStatus bc_declared_maintenance_bindings_load(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *project,yyjson_val *exact_lifecycle_resources,BcJson *,BcError *);
BcStatus bc_declared_maintenance_capture_store(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *project,yyjson_val *candidate_bindings,yyjson_val *base_bundle,
    const BcDeclaredMaintenanceMetadata *,BcJson *,BcError *);
BcStatus bc_declared_maintenance_capture_check(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *project,yyjson_val *capture,yyjson_val *base_bundle,BcError *);
BcStatus bc_declared_maintenance_capture_link(BcStore *,const char *,const BcRecordRef *,yyjson_val *,BcError *);
/* Historical custody: exact immutable receipt + current source ACL/bytes only;
 * no latest review/programme/head substitution. */
BcStatus bc_declared_maintenance_capture_read(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *,const BcRecordRef *,BcJson *,bool *,BcError *);
#endif
