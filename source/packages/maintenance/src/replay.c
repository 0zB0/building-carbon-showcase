#define _POSIX_C_SOURCE 200809L
#include "bc/pv_numeric_sources.h"
#include "internal.h"
#include "bc/transport_allocations.h"
#include "bc/operational_model_sources.h"
#include "bc/declared_maintenance_sources.h"
#include "bc/average_replacement_sources.h"
#include "bc/average_v2_capture.h"
#include "bc/water_cycle_sources.h"
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

static bool cancelled(void *context){
    const BcMaintenanceConfig *cfg=context;
    return cfg->progress&&!cfg->progress(cfg->progress_context,"replay_poll",NULL,NULL);
}
static BcStatus replay_record(PGresult *rows,int row,int column,size_t maximum,BcJson *out,BcError *e) {
    size_t size=0;unsigned char *raw=PQgetisnull(rows,row,column)?NULL:
        PQunescapeBytea((const unsigned char *)PQgetvalue(rows,row,column),&size);
    BcStatus status=raw&&size&&size<=maximum?
        bc_calculation_private_parse(&bc_system_allocator,(const char *)raw,size,out,e):
        mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_COMPANION_BYTES");
    PQfreemem(raw);return status;
}
static BcStatus replay_transport(PGconn *connection,BcSchemaRegistry *schemas,const char *workspace,
                                 const char *project,yyjson_val *snapshot,BcError *e) {
    const char *id=mt_text(snapshot,"id");
    PGresult *index=mt_query(connection,"SELECT r.raw_bytes FROM carbon.calculation_snapshots s JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(s.workspace_id,s.project_id,'whole_life','ExtendedCalculationSnapshotIndex',s.snapshot_id,s.index_hash) "
        "WHERE s.workspace_id=$1::uuid AND s.project_id=$2::uuid AND s.snapshot_id=$3::uuid "
        "AND s.namespace='whole_life_inputs_0_3'",3,(const char *[]){workspace,project,id},e);
    if(!index)return e?e->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(index)==1?BC_OK:mt_fail(e,BC_CONFLICT,"MAINTENANCE_COMPANION_INDEX");
    BcJson index_document={0};
    if(status==BC_OK)status=replay_record(index,0,0,MT_MANIFEST_BYTES,&index_document,e);
    PQclear(index);
    PGresult *rows=status==BC_OK?mt_query(connection,"SELECT r.raw_bytes FROM carbon.records r "
        "JOIN carbon.record_edges e ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,"
        "e.source_id,e.source_hash)=(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash) "
        "JOIN carbon.calculation_snapshots s ON(e.workspace_id,e.project_id,e.target_namespace,"
        "e.target_kind,e.target_id,e.target_hash)=(s.workspace_id,s.project_id,'whole_life',"
        "'ExtendedCalculationSnapshotIndex',s.snapshot_id,s.index_hash) "
        "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='base' "
        "AND r.kind='TransportAllocationViewDetails' AND e.relation='allocation_snapshot' "
        "AND s.snapshot_id=$3::uuid AND s.namespace='whole_life_inputs_0_3' "
        "ORDER BY r.id LIMIT 100001",3,(const char *[]){workspace,project,id},e):NULL;
    if(status==BC_OK&&(!rows||PQntuples(rows)>100000))status=mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_COMPANION_LIMIT");
    for(int i=0;status==BC_OK&&i<PQntuples(rows);i++) {
        BcJson document={0};status=replay_record(rows,i,0,BC_TRANSPORT_ALLOCATION_BYTES,&document,e);
        if(status==BC_OK)status=bc_transport_allocation_validate_capture(connection,&bc_system_allocator,schemas,
            workspace,project,yyjson_doc_get_root(document.doc),snapshot,yyjson_doc_get_root(index_document.doc),e);
        bc_json_free(&document);
    }
    PQclear(rows);bc_json_free(&index_document);return status;
}
static BcStatus replay_operational(PGconn *connection,BcSchemaRegistry *schemas,BcArtifactStore *fs,
                                   const char *workspace,const char *project,yyjson_val *snapshot,
                                   yyjson_val *bundle,BcError *e) {
    PGresult *rows=mt_query(connection,"SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace='base' AND kind='OperationalEnergySnapshotCapture' "
        "AND id=$3::uuid LIMIT 2",3,(const char *[]){workspace,project,mt_text(snapshot,"id")},e);
    if(!rows)return e?e->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(rows)<=1?BC_OK:mt_fail(e,BC_CONFLICT,"MAINTENANCE_OPERATIONAL_CAPTURE_AMBIGUOUS");
    BcJson capture={0};
    if(status==BC_OK&&PQntuples(rows)==1)status=replay_record(rows,0,0,MT_MANIFEST_BYTES,&capture,e);
    if(status==BC_OK)status=bc_operational_sources_captured_validate(connection,&bc_system_allocator,schemas,fs,
        yyjson_doc_get_root(capture.doc),snapshot,bundle,e);
    bc_json_free(&capture);PQclear(rows);return status;
}
static BcStatus replay_pv_numeric(PGconn *connection,BcSchemaRegistry *schemas,BcArtifactStore *fs,
                                   const char *workspace,const char *project,yyjson_val *snapshot,
                                   yyjson_val *bundle,BcError *e) {
    PGresult *rows=mt_query(connection,"SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace='base' AND kind='PvNumericSnapshotCapture' "
        "AND id=$3::uuid LIMIT 2",3,(const char *[]){workspace,project,mt_text(snapshot,"id")},e);
    if(!rows)return e?e->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(rows)<=1?BC_OK:mt_fail(e,BC_CONFLICT,"MAINTENANCE_OPERATIONAL_CAPTURE_AMBIGUOUS");
    BcJson capture={0};
    if(status==BC_OK&&PQntuples(rows)==1)status=replay_record(rows,0,0,MT_MANIFEST_BYTES,&capture,e);
    if(status==BC_OK)status=bc_pv_numeric_sources_captured_validate(connection,&bc_system_allocator,schemas,fs,
        yyjson_doc_get_root(capture.doc),snapshot,bundle,e);
    bc_json_free(&capture);PQclear(rows);return status;
}
static BcStatus replay_declared(PGconn *connection,BcSchemaRegistry *schemas,BcArtifactStore *fs,
                                const char *workspace,const char *project,yyjson_val *snapshot,
                                bool ext,BcError *e) {
    PGresult *rows=mt_query(connection,"SELECT i.raw_bytes,c.raw_bytes FROM carbon.calculation_snapshots s "
        "JOIN carbon.records i ON(i.workspace_id,i.project_id,i.namespace,i.kind,i.id,i.content_hash)="
        "(s.workspace_id,s.project_id,$4,$5,s.snapshot_id,s.index_hash) "
        "LEFT JOIN carbon.record_edges edge ON(edge.workspace_id,edge.project_id,edge.source_namespace,"
        "edge.source_kind,edge.source_id,edge.source_hash)=(i.workspace_id,i.project_id,i.namespace,i.kind,"
        "i.id,i.content_hash) AND edge.relation='maintenance_source_capture' "
        "AND edge.target_namespace='base' AND edge.target_kind='DeclaredMaintenanceCapture' "
        "LEFT JOIN carbon.records c ON(c.workspace_id,c.project_id,c.namespace,c.kind,c.id,c.content_hash)="
        "(edge.workspace_id,edge.project_id,edge.target_namespace,edge.target_kind,edge.target_id,edge.target_hash) "
        "WHERE s.workspace_id=$1::uuid AND s.project_id=$2::uuid AND s.snapshot_id=$3::uuid "
        "AND s.namespace=$6 LIMIT 2",6,(const char *[]){workspace,project,mt_text(snapshot,"id"),
            ext?"whole_life":"base",ext?"ExtendedCalculationSnapshotIndex":"CalculationSnapshotIndex",
            ext?"whole_life_inputs_0_3":"base"},e);
    if(!rows)return e?e->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(rows)==1?BC_OK:mt_fail(e,BC_CONFLICT,"MAINTENANCE_DECLARED_CAPTURE_BINDING");
    BcJson index={0},capture={0};
    if(status==BC_OK)status=replay_record(rows,0,0,MT_MANIFEST_BYTES,&index,e);
    if(status==BC_OK&&!PQgetisnull(rows,0,1))status=replay_record(rows,0,1,MT_MANIFEST_BYTES,&capture,e);
    if(status==BC_OK)status=bc_declared_maintenance_sources_captured_validate(connection,&bc_system_allocator,
        schemas,fs,workspace,project,yyjson_doc_get_root(capture.doc),snapshot,yyjson_doc_get_root(index.doc),e);
    bc_json_free(&index);bc_json_free(&capture);PQclear(rows);return status;
}
static BcStatus replay_average(PGconn *connection,BcSchemaRegistry *schemas,BcArtifactStore *fs,
                               const char *workspace,const char *project,yyjson_val *snapshot,
                               bool ext,BcError *e) {
    PGresult *rows=mt_query(connection,"SELECT i.raw_bytes,c.raw_bytes FROM carbon.calculation_snapshots s "
        "JOIN carbon.records i ON(i.workspace_id,i.project_id,i.namespace,i.kind,i.id,i.content_hash)="
        "(s.workspace_id,s.project_id,$4,$5,s.snapshot_id,s.index_hash) "
        "LEFT JOIN carbon.record_edges edge ON(edge.workspace_id,edge.project_id,edge.source_namespace,"
        "edge.source_kind,edge.source_id,edge.source_hash)=(i.workspace_id,i.project_id,i.namespace,i.kind,"
        "i.id,i.content_hash) AND edge.relation='average_replacement_capture' "
        "AND edge.target_namespace='base' AND edge.target_kind='AverageReplacementSnapshotCapture' "
        "LEFT JOIN carbon.records c ON(c.workspace_id,c.project_id,c.namespace,c.kind,c.id,c.content_hash)="
        "(edge.workspace_id,edge.project_id,edge.target_namespace,edge.target_kind,edge.target_id,edge.target_hash) "
        "WHERE s.workspace_id=$1::uuid AND s.project_id=$2::uuid AND s.snapshot_id=$3::uuid "
        "AND s.namespace=$6 LIMIT 2",6,(const char *[]){workspace,project,mt_text(snapshot,"id"),
            ext?"whole_life":"base",ext?"ExtendedCalculationSnapshotIndex":"CalculationSnapshotIndex",
            ext?"whole_life_inputs_0_3":"base"},e);
    if(!rows)return e?e->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(rows)==1?BC_OK:mt_fail(e,BC_CONFLICT,"MAINTENANCE_AVERAGE_CAPTURE_BINDING");
    BcJson index={0},capture={0};
    if(status==BC_OK)status=replay_record(rows,0,0,MT_MANIFEST_BYTES,&index,e);
    if(status==BC_OK&&!PQgetisnull(rows,0,1))status=replay_record(rows,0,1,MT_MANIFEST_BYTES,&capture,e);
    if(status==BC_OK)status=bc_average_replacement_sources_captured_validate(connection,&bc_system_allocator,
        schemas,fs,workspace,project,yyjson_doc_get_root(capture.doc),snapshot,yyjson_doc_get_root(index.doc),e);
    bc_json_free(&index);bc_json_free(&capture);PQclear(rows);return status;
}
static BcStatus replay_average_v2(PGconn *connection,BcSchemaRegistry *schemas,BcArtifactStore *fs,
                                  const char *workspace,const char *project,yyjson_val *snapshot,
                                  bool ext,const BcMaintenanceConfig *cfg,bool *handled,BcError *e) {
    *handled=false;yyjson_val *input=yyjson_obj_get(snapshot,"input_bundle"),
        *base=ext?yyjson_obj_get(input,"base_bundle"):input;
    BcAverageV2StoreLimits limits=bc_average_v2_store_limits();
    limits.pure.cancelled=cancelled;limits.pure.cancellation_context=(void *)cfg;
    limits.source.cancelled=cancelled;limits.source.cancellation_context=(void *)cfg;
    bool required=false;BcStatus status=bc_average_v2_period_required(&bc_system_allocator,base,&limits.pure,&required,e);
    PGresult *rows=status==BC_OK?mt_query(connection,"SELECT i.raw_bytes,c.raw_bytes FROM carbon.calculation_snapshots s "
        "JOIN carbon.records i ON(i.workspace_id,i.project_id,i.namespace,i.kind,i.id,i.content_hash)="
        "(s.workspace_id,s.project_id,$4,$5,s.snapshot_id,s.index_hash) "
        "LEFT JOIN carbon.record_edges edge ON(edge.workspace_id,edge.project_id,edge.source_namespace,edge.source_kind,"
        "edge.source_id,edge.source_hash)=(i.workspace_id,i.project_id,i.namespace,i.kind,i.id,i.content_hash) "
        "AND edge.relation='average_replacement_capture_v2' AND edge.target_namespace='base' AND edge.target_kind=$7 "
        "LEFT JOIN carbon.records c ON(c.workspace_id,c.project_id,c.namespace,c.kind,c.id,c.content_hash)="
        "(edge.workspace_id,edge.project_id,edge.target_namespace,edge.target_kind,edge.target_id,edge.target_hash) "
        "WHERE s.workspace_id=$1::uuid AND s.project_id=$2::uuid AND s.snapshot_id=$3::uuid AND s.namespace=$6 LIMIT 2",7,
        (const char *[]){workspace,project,mt_text(snapshot,"id"),ext?"whole_life":"base",
            ext?"ExtendedCalculationSnapshotIndex":"CalculationSnapshotIndex",ext?"whole_life_inputs_0_3":"base",BC_AVERAGE_V2_CAPTURE_KIND},e):NULL;
    if(status==BC_OK&&(!rows||PQntuples(rows)!=1))status=rows?mt_fail(e,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_CAPTURE_BINDING"):
        e?e->status:BC_STORAGE_FAILURE;
    bool found=status==BC_OK&&!PQgetisnull(rows,0,1);
    if(status==BC_OK&&!found&&required)status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_CAPTURE_REQUIRED");
    BcJson index={0},capture={0};
    if(status==BC_OK&&found)status=replay_record(rows,0,0,MT_MANIFEST_BYTES,&index,e);
    if(status==BC_OK&&found)status=replay_record(rows,0,1,MT_MANIFEST_BYTES,&capture,e);
    if(status==BC_OK&&found)status=bc_average_v2_capture_captured_validate_ex(connection,&bc_system_allocator,
        schemas,fs,workspace,project,yyjson_doc_get_root(capture.doc),snapshot,yyjson_doc_get_root(index.doc),&limits,e);
    if(status==BC_OK&&found)*handled=true;
    bc_json_free(&index);bc_json_free(&capture);PQclear(rows);return status;
}
static BcStatus replay_water(PGconn *connection,BcSchemaRegistry *schemas,BcArtifactStore *fs,
                             const char *workspace,const char *project,yyjson_val *snapshot,
                             yyjson_val *input,BcError *e) {
    PGresult *rows=mt_query(connection,"SELECT c.raw_bytes FROM carbon.calculation_snapshots s "
        "JOIN carbon.records i ON(i.workspace_id,i.project_id,i.namespace,i.kind,i.id,i.content_hash)="
        "(s.workspace_id,s.project_id,'whole_life','ExtendedCalculationSnapshotIndex',s.snapshot_id,s.index_hash) "
        "LEFT JOIN carbon.record_edges edge ON(edge.workspace_id,edge.project_id,edge.source_namespace,edge.source_kind,"
        "edge.source_id,edge.source_hash)=(i.workspace_id,i.project_id,i.namespace,i.kind,i.id,i.content_hash) "
        "AND edge.relation='water_cycle_capture' AND edge.target_namespace='base' AND edge.target_kind='WaterCycleSnapshotCapture' "
        "LEFT JOIN carbon.records c ON(c.workspace_id,c.project_id,c.namespace,c.kind,c.id,c.content_hash)="
        "(edge.workspace_id,edge.project_id,edge.target_namespace,edge.target_kind,edge.target_id,edge.target_hash) "
        "WHERE s.workspace_id=$1::uuid AND s.project_id=$2::uuid AND s.snapshot_id=$3::uuid "
        "AND s.namespace='whole_life_inputs_0_3' LIMIT 2",3,(const char *[]){workspace,project,mt_text(snapshot,"id")},e);
    if(!rows)return e?e->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(rows)==1?BC_OK:mt_fail(e,BC_CONFLICT,"MAINTENANCE_WATER_CAPTURE_BINDING");
    BcJson capture={0};
    if(status==BC_OK&&!PQgetisnull(rows,0,0))status=replay_record(rows,0,0,MT_MANIFEST_BYTES,&capture,e);
    if(status==BC_OK)status=bc_water_cycle_sources_captured_validate(connection,&bc_system_allocator,schemas,fs,
        yyjson_doc_get_root(capture.doc),snapshot,input,e);
    bc_json_free(&capture);PQclear(rows);return status;
}
BcStatus mt_replay(PGconn *connection,MtRoot *root,const BcMaintenanceConfig *cfg,uint64_t *count,BcError *e){
    *count=0;
    PGresult *rows=mt_query(connection,
        "SELECT workspace_id::text,project_id::text,snapshot_id::text,input_hash,result_hash,"
        "namespace,artifact_sha256,artifact_length::text FROM carbon.calculation_snapshots "
        "ORDER BY workspace_id,project_id,snapshot_id LIMIT 100001",0,NULL,e);
    if(!rows)return e?e->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(rows)>100000?mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_REPLAY_LIMIT"):BC_OK;
    BcSchemaRegistry *schemas=NULL;
    if(status==BC_OK)status=bc_schema_registry_create(&bc_system_allocator,&schemas,e);
    BcArtifactStore fs={.root_fd=root->fd,.staging_fd=-1,.objects_fd=-1,.allocator=&bc_system_allocator};
    fs.objects_fd=openat(root->fd,"sha256",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(status==BC_OK&&fs.objects_fd<0)status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_OBJECT_ROOT");
    for(int i=0;status==BC_OK&&i<PQntuples(rows);++i){
        BcArtifact artifact={0};
        if(!mt_hash(PQgetvalue(rows,i,6))||!mt_u64(PQgetvalue(rows,i,7),&artifact.byte_length)){
            status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REPLAY_REFERENCE");break;}
        strcpy(artifact.sha256,PQgetvalue(rows,i,6));
        BcString bytes={0};BcJson frozen={0},replayed={0};
        status=bc_artifact_read(&fs,&artifact,BC_CALCULATION_PRIVATE_CANONICAL_BYTES,&bytes,e);
        if(status==BC_OK)status=bc_calculation_private_parse(&bc_system_allocator,bytes.data,bytes.len,&frozen,e);
        bc_string_free(&bytes);yyjson_val *snapshot=yyjson_doc_get_root(frozen.doc),*bundle=yyjson_obj_get(snapshot,"input_bundle");
        bool ext=!strcmp(PQgetvalue(rows,i,5),"whole_life_inputs_0_3");
        if(status==BC_OK&&(!ext&&strcmp(PQgetvalue(rows,i,5),"base")))status=mt_fail(e,BC_CAPABILITY_UNAVAILABLE,"MAINTENANCE_REPLAY_NAMESPACE");
        if(status==BC_OK&&(strcmp(mt_text(snapshot,"id"),PQgetvalue(rows,i,2))||strcmp(mt_text(snapshot,"workspace_id"),PQgetvalue(rows,i,0))||
            strcmp(mt_text(bundle,"project_id"),PQgetvalue(rows,i,1))||strcmp(mt_text(bundle,"input_hash"),PQgetvalue(rows,i,3))||strcmp(mt_text(snapshot,"result_hash"),PQgetvalue(rows,i,4))))
            status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_REPLAY_BINDING");
        char hash[65];
        if(status==BC_OK)status=bc_canonical_digest_ex(&bc_system_allocator,ext?BC_CANONICAL_WHOLE_LIFE:BC_CANONICAL_BASE,snapshot,"result",BC_CALCULATION_PRIVATE_CANONICAL_BYTES,hash,e);
        if(status==BC_OK&&strcmp(hash,PQgetvalue(rows,i,4)))status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_REPLAY_RESULT_SEAL");
        bool average_v2=false;
        if(status==BC_OK)status=replay_average_v2(connection,schemas,&fs,PQgetvalue(rows,i,0),PQgetvalue(rows,i,1),snapshot,ext,cfg,&average_v2,e);
        if(status==BC_OK&&!average_v2)status=replay_average(connection,schemas,&fs,PQgetvalue(rows,i,0),PQgetvalue(rows,i,1),snapshot,ext,e);
        if(status==BC_OK)status=replay_declared(connection,schemas,&fs,PQgetvalue(rows,i,0),PQgetvalue(rows,i,1),snapshot,ext,e);
        if(status==BC_OK&&ext)status=replay_transport(connection,schemas,PQgetvalue(rows,i,0),PQgetvalue(rows,i,1),snapshot,e);
        if(status==BC_OK&&ext)status=replay_operational(connection,schemas,&fs,PQgetvalue(rows,i,0),PQgetvalue(rows,i,1),snapshot,bundle,e);
        if(status==BC_OK&&ext)status=replay_pv_numeric(connection,schemas,&fs,PQgetvalue(rows,i,0),PQgetvalue(rows,i,1),snapshot,bundle,e);
        if(status==BC_OK&&ext)status=replay_water(connection,schemas,&fs,PQgetvalue(rows,i,0),PQgetvalue(rows,i,1),snapshot,bundle,e);
        yyjson_val *guard=yyjson_obj_get(snapshot,"publication_guard"),*assessment=yyjson_obj_get(snapshot,"assessment_revision_ref");uint64_t generation=0;
        if(status==BC_OK&&(!mt_number(yyjson_obj_get(guard,"worker_fencing_token"),&generation)||!generation))status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REPLAY_FENCE");
        BcCalculationMetadata metadata={mt_text(snapshot,"id"),mt_text(snapshot,"created_at"),mt_text(snapshot,"created_by"),
            mt_text(guard,"job_id"),generation,mt_text(assessment,"id"),mt_text(assessment,"content_hash")};
        yyjson_mut_doc *selection_doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *selection=selection_doc?yyjson_mut_arr(selection_doc):NULL;
        if(selection_doc)yyjson_mut_doc_set_root(selection_doc,selection);
        if(!selection&&status==BC_OK)status=mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
        yyjson_val *totals=yyjson_obj_get(snapshot,"report_totals");
        for(size_t j=0;status==BC_OK&&j<yyjson_arr_size(totals);++j)
            if(!yyjson_mut_arr_add_strcpy(selection_doc,selection,mt_text(yyjson_arr_get(totals,j),"report_set_id")))status=mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
        yyjson_doc *selected=selection_doc?yyjson_mut_doc_imut_copy(selection_doc,NULL):NULL;
        if(status==BC_OK&&!selected)status=mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
        BcCalculationLimits limits=bc_calculation_limits();limits.cancelled=cancelled;limits.cancellation_context=(void *)cfg;
        /* The finite period policy is admitted only after the actual exact
         * v2 capture/native source replay above succeeded. Legacy line/work
         * limits and every cancellation/byte policy remain unchanged. */
        if(status==BC_OK&&average_v2){
            limits.max_lines=ext?30000u:20000u;
            limits.max_reference_checks=8000000u;
        }
        if(status==BC_OK)status=ext?
            bc_calculate_whole_life_selected_ex(&bc_system_allocator,schemas,bundle,yyjson_doc_get_root(selected),&metadata,&limits,NULL,&replayed,e):
            bc_calculate_base_selected_ex(&bc_system_allocator,schemas,bundle,yyjson_doc_get_root(selected),&metadata,&limits,NULL,&replayed,e);
        if(status==BC_OK&&strcmp(mt_text(yyjson_doc_get_root(replayed.doc),"result_hash"),PQgetvalue(rows,i,4)))status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_FROZEN_REPLAY_MISMATCH");
        yyjson_doc_free(selected);yyjson_mut_doc_free(selection_doc);bc_json_free(&replayed);bc_json_free(&frozen);
        if(status==BC_OK)++*count;
    }
    if(fs.objects_fd>=0)close(fs.objects_fd);
    bc_schema_registry_free(schemas);PQclear(rows);return status;
}
