#include "internal.h"
#include "bc/declared_maintenance.h"
#include "bc/operational_models.h"
#include "bc/pv_numeric_sources.h"
#include "bc/transport_allocation.h"
#include "bc/average_replacements.h"
#include "bc/average_v2_capture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *table, *hash, *length, *row, *artifact_id;
} Reference;
/* This registry describes FS byte hashes, never a domain canonical digest.
 * Each published, queued and prepared reference is included, including blobs
 * that have no carbon.artifacts row. Optional artifact IDs check their exact
 * source binding as well. Migration13 adds an existing-store reference;
 * migrations14/15/16 change namespace/intent constraints and migration17 changes
 * two shared ledger storage bounds. Migration18 widens only the report manifest
 * byte bound, with no new columns or filesystem paths.
 * The reviewed column fingerprint remains unchanged. */
static const Reference registry[]={
    {"artifacts","sha256","byte_length","t.workspace_id::text||':'||t.project_id::text||':'||t.id::text",NULL},
    {"job_artifacts","sha256","byte_length","t.workspace_id::text||':'||t.project_id::text||':'||t.job_id::text||':'||t.role",NULL},
    {"quantity_prepares","artifact_sha256","artifact_length","t.workspace_id::text||':'||t.project_id::text||':'||t.import_id::text",NULL},
    {"quantity_prepares","source_hash","source_length","t.workspace_id::text||':'||t.project_id::text||':'||t.import_id::text","source_artifact_id"},
    {"calculation_job_inputs","input_sha256","input_length","t.workspace_id::text||':'||t.project_id::text||':'||t.job_id::text",NULL},
    {"calculation_job_sources","sha256",NULL,"t.workspace_id::text||':'||t.project_id::text||':'||t.job_id::text||':'||t.artifact_id::text","artifact_id"},
    {"calculation_snapshots","artifact_sha256","artifact_length","t.workspace_id::text||':'||t.project_id::text||':'||t.snapshot_id::text",NULL},
    {"report_states","manifest_sha256","manifest_length","t.workspace_id::text||':'||t.project_id::text||':'||t.id::text",NULL},
    {"report_states","bundle_sha256","bundle_length","t.workspace_id::text||':'||t.project_id::text||':'||t.id::text",NULL},
    {"report_artifacts","sha256","byte_length","t.workspace_id::text||':'||t.project_id::text||':'||t.report_id::text||':'||t.format","artifact_id"},
    {"base_import_sources","sha256","byte_length","t.workspace_id::text||':'||t.project_id::text||':'||t.import_id::text||':'||t.ordinal::text","artifact_id"},
    {"comparison_snapshots","artifact_sha256","artifact_length","t.workspace_id::text||':'||t.id::text",NULL},
    {"comparison_snapshots","diff_sha256","diff_length","t.workspace_id::text||':'||t.id::text",NULL},
    {"whole_life_record_sources","sha256","byte_length","t.workspace_id::text||':'||t.project_id::text||':'||t.record_kind||':'||t.record_id::text||':'||t.artifact_id::text","artifact_id"},
    {"whole_life_inputs","sha256","byte_length","t.workspace_id::text||':'||t.project_id::text||':'||t.id::text",NULL},
    {"whole_life_input_sources","sha256","byte_length","t.workspace_id::text||':'||t.project_id::text||':'||t.input_id::text||':'||t.artifact_id::text","artifact_id"},
    {"whole_life_imports","source_sha256","source_length","t.workspace_id::text||':'||t.project_id::text||':'||t.id::text","artifact_id"},
    {"whole_life_import_sources","sha256","byte_length","t.workspace_id::text||':'||t.project_id::text||':'||t.id::text||':'||t.artifact_id::text","artifact_id"},
    {"whole_life_import_prepares","sha256","byte_length","t.workspace_id::text||':'||t.project_id::text||':'||t.id::text",NULL},
    {"whole_life_comparisons","sha256","byte_length","t.workspace_id::text||':'||t.id::text",NULL},
    {"quantity_rebase_sources","sha256","byte_length","t.workspace_id::text||':'||t.project_id::text||':'||t.rebase_id::text||':'||t.artifact_id::text","artifact_id"},
    {"epd_normalization_contexts","source_sha256","source_length","t.workspace_id::text||':'||t.project_id::text||':'||t.id::text","source_artifact_id"},
};
typedef struct {const char *kind,*family,*definition;} PrivateRecord;
#define MT_PHYSICAL_DOCUMENT_BYTES (256u*1024u*1024u)
/* Only these explicit typed private ledgers add authority/reference rules.
 * Unknown JSON strings never become filesystem or record authority. */
static const PrivateRecord private_records[]={
    {"SourceRetrievalReceipt","source_rt","Receipt"},
    {"InventoryDeclarationReceipt","inventory_rt","Receipt"},
    {"EpdSourceSet","epd_set_rt","SourceSet"},
    {"EpdSourceSetReview","epd_set_rt","SourceSetReview"},
    {"EpdProgrammeStatus","epd_set_rt","ProgrammeStatus"},
    {"EpdSourceCapture","export_rt","EpdCapture"},
    {"SnapshotApprovalCustody","export_rt","Document"},
    {"PhysicalPreviewDetails","physical_rt","PhysicalPreviewDocument"},
    {"TransportAllocationViewDetails","physical_rt","TransportAllocationViewDocument"},
    {"OperationalEnergySnapshotCapture","energy_rt","SnapshotCapture"},
    {"DeclaredMaintenanceBinding","maintenance_rt","Binding"},
    {"DeclaredMaintenanceCapture","maintenance_rt","Capture"},
    {"AverageReplacementSourceAnchor","average_rt","SourceAnchorPreparation"},
    {"AverageReplacementModelRevision","average_rt","ModelRevision"},
    {"AverageReplacementCandidate","average_rt","PreparedCandidate"},
    {"AverageReplacementBinding","average_rt","Binding"},
    {"AverageReplacementSnapshotCapture","average_rt","SnapshotCapture"},
    {BC_AVERAGE_V2_PLAN_KIND,"average_v2_rt","SourcePlanIndex"},
    {BC_AVERAGE_V2_ANCHOR_KIND,"average_v2_rt","SourceAnchor"},
    {BC_AVERAGE_V2_WITNESS_KIND,"average_v2_rt","RslWitness"},
    {BC_AVERAGE_V2_MODEL_KIND,"average_v2_rt","FactorModel"},
    {BC_AVERAGE_V2_CANDIDATE_KIND,"average_v2_rt","Candidate"},
    {BC_AVERAGE_V2_BINDING_KIND,"average_v2_rt","Binding"},
    {BC_AVERAGE_V2_CAPTURE_KIND,"average_v2_rt","SnapshotCaptureIndex"},
    {"WaterCycleModelRevision","water_cycle_rt","PreparedModel"},
    {"WaterCycleBinding","water_cycle_rt","Binding"},
    {"WaterCycleSnapshotCapture","water_cycle_rt","SnapshotCapture"},
    {"ReviewBatchReceipt","review_batch_rt","ReviewBatchReceipt"},
    {"ReportPublicationIndex",NULL,NULL},
    {"PvNumericSnapshotCapture","pv_numeric_rt","SnapshotCapture"},
};
static const char *const private_sources[]={
    "records.SourceRetrievalReceipt.source", "records.InventoryDeclarationReceipt.source",
    "records.EpdSourceSet.representations", "records.EpdSourceCapture.representations",
    "records.SnapshotApprovalCustody.source_pins", "records.ReportPublicationIndex.approval_custody_artifact",
    "records.OperationalEnergySnapshotCapture.source_pins",
    "records.DeclaredMaintenanceBinding.source_artifacts",
    "records.DeclaredMaintenanceCapture.source_artifacts",
    "records.AverageReplacementModelRevision.source_context.source_artifacts",
    "records.AverageReplacementCandidate.source_document",
    "records.AverageReplacementBinding.source_artifacts",
    "records.AverageReplacementSnapshotCapture.source_artifacts",
    "records.AverageReplacementSourcePlanV2.facts_document",
    "records.AverageReplacementCandidateV2.source_document",
    "records.AverageReplacementSnapshotCaptureIndexV2.custody_document",
    "records.AverageReplacementSnapshotCaptureIndexV2.pages",
    "calculation_job_sources.average_v2_selection",
    "records.WaterCycleModelRevision.source_artifact",
    "records.WaterCycleBinding.source_artifacts",
    "records.WaterCycleSnapshotCapture.source_artifacts",
    "records.PvNumericSnapshotCapture.source_pins",
};
static const char *average_v2_definition(const char *kind) {
    for(size_t i=0;i<sizeof(private_records)/sizeof(private_records[0]);i++)
        if(!strcmp(private_records[i].kind,kind)&&private_records[i].family&&
           !strcmp(private_records[i].family,"average_v2_rt"))return private_records[i].definition;
    return NULL;
}
static const char *water_definition(const char *kind) {
    for(size_t i=0;i<sizeof(private_records)/sizeof(private_records[0]);i++)
        if(!strcmp(private_records[i].kind,kind)&&private_records[i].family&&
           !strcmp(private_records[i].family,"water_cycle_rt"))return private_records[i].definition;
    return NULL;
}
static const char *average_definition(const char *kind) {
    for(size_t i=0;i<sizeof(private_records)/sizeof(private_records[0]);i++)
        if(!strcmp(private_records[i].kind,kind)&&private_records[i].family&&
           !strcmp(private_records[i].family,"average_rt"))return private_records[i].definition;
    return NULL;
}
static BcStatus private_references(PGconn *,yyjson_mut_doc *,yyjson_mut_val *,BcError *);
static BcStatus average_v2_job_references(PGconn *,yyjson_mut_doc *,yyjson_mut_val *,BcError *);
static int reference_order(const void *left,const void *right) {
    yyjson_mut_val *a=*(yyjson_mut_val *const *)left,*b=*(yyjson_mut_val *const *)right;
    int source=strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(a,"source")),yyjson_mut_get_str(yyjson_mut_obj_get(b,"source")));
    return source?source:strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(a,"row")),yyjson_mut_get_str(yyjson_mut_obj_get(b,"row")));
}
static BcStatus references_sort(yyjson_mut_val *array,BcError *e) {
    size_t count=yyjson_mut_arr_size(array);if(count<2)return BC_OK;
    if(count>MT_REFERENCES||count>SIZE_MAX/sizeof(yyjson_mut_val *))return mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_REFERENCE_LIMIT");
    yyjson_mut_val **values=malloc(count*sizeof(*values));
    if(!values)return mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
    yyjson_mut_arr_iter it=yyjson_mut_arr_iter_with(array);size_t n=0;yyjson_mut_val *v;
    while((v=yyjson_mut_arr_iter_next(&it)))values[n++]=v;
    qsort(values,count,sizeof(*values),reference_order);yyjson_mut_arr_clear(array);
    bool ok=n==count;for(size_t i=0;ok&&i<count;i++)ok=yyjson_mut_arr_append(array,values[i]);
    free(values);return ok?BC_OK:mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
}
static const char schema_columns_sha256[]=
    "a5d794521a8fcbfd3f7ca24c220c3393379206f6b25625fb81d619ca89c61b12";

BcStatus mt_registry_hash(char out[65],BcError *e){
    char text[32768];size_t used=0;
    for(size_t i=0;i<sizeof(registry)/sizeof(registry[0]);++i){const Reference *r=&registry[i];
        int n=snprintf(text+used,sizeof(text)-used,"%s|%s|%s|%s|%s\n",r->table,r->hash,r->length?r->length:"artifacts.byte_length",r->row,r->artifact_id?r->artifact_id:"");
        if(n<0||(size_t)n>=sizeof(text)-used)return mt_fail(e,BC_INTERNAL_ERROR,"MAINTENANCE_REGISTRY_LIMIT");
        used+=(size_t)n;
    }
    for(size_t i=0;i<sizeof(private_records)/sizeof(private_records[0]);i++) {
        const PrivateRecord *r=&private_records[i];
        int n=snprintf(text+used,sizeof(text)-used,"typed-private-v1|base|%s|%s|%s\n",r->kind,r->family?r->family:"private-index",r->definition?r->definition:"typed-descriptor");
        if(n<0||(size_t)n>=sizeof(text)-used)return mt_fail(e,BC_INTERNAL_ERROR,"MAINTENANCE_REGISTRY_LIMIT");
        used+=(size_t)n;
    }
    for(size_t i=0;i<sizeof(private_sources)/sizeof(private_sources[0]);i++) {
        int n=snprintf(text+used,sizeof(text)-used,"typed-source-v1|%s\n",private_sources[i]);
        if(n<0||(size_t)n>=sizeof(text)-used)return mt_fail(e,BC_INTERNAL_ERROR,"MAINTENANCE_REGISTRY_LIMIT");
        used+=(size_t)n;
    }
    return bc_sha256(text,used,out,e);
}
bool mt_reference_source_known(const char *source){
    char name[160];
    for(size_t i=0;i<sizeof(registry)/sizeof(registry[0]);++i){snprintf(name,sizeof(name),"%s.%s",registry[i].table,registry[i].hash);if(!strcmp(source,name))return true;}
    for(size_t i=0;i<sizeof(private_sources)/sizeof(private_sources[0]);i++)if(!strcmp(source,private_sources[i]))return true;
    return false;
}
BcStatus mt_registry_compatible(const char *hash,yyjson_val *references,bool *compatible,BcError *e) {
    *compatible=false;char current[65];BcStatus status=mt_registry_hash(current,e);
    if(status!=BC_OK)return status;
    if(!strcmp(hash,current)){*compatible=true;return BC_OK;}
    /* Older producer registries cannot name the new typed PV source. Restore still
     * recomputes the complete reference set from the restored DB. */
    yyjson_arr_iter pv_it=yyjson_arr_iter_with(references);yyjson_val *pv_ref;
    while((pv_ref=yyjson_arr_iter_next(&pv_it)))
        if(!strcmp(mt_text(pv_ref,"source"),"records.PvNumericSnapshotCapture.source_pins"))return BC_OK;
    if(!strcmp(hash,"6b8839a123aaf815b603fc772508270d970f6800aa24d4422b69d415b1a503b7")&&yyjson_is_arr(references)){*compatible=true;return BC_OK;}
    /* Exact immediately preceding registry: the added review receipt is
     * metadata only and contributes no FS path. Current typed DB/edge checks
     * still run after restore, including receipts in an older-labelled dump. */
    if(!strcmp(hash,"c7e546fd395fcc72135146db986885434d6f2b5203c2b52a8288a58a47ccf714")&&
       yyjson_is_arr(references)){*compatible=true;return BC_OK;}
    /* Exact pre-v2/pre-water registry, not an ignore/force mode. Restored DB
     * reference recomputation still requires exact manifest list equality. */
    if(strcmp(hash,"690583028a29ae85a1968ed947759fe4c14106f40706804cf3cb847f3f1e513e")||
        !yyjson_is_arr(references))return BC_OK;
    yyjson_arr_iter it=yyjson_arr_iter_with(references);yyjson_val *ref;
    while((ref=yyjson_arr_iter_next(&it))) {
        const char *source=mt_text(ref,"source");
        for(size_t i=13;i<sizeof(private_sources)/sizeof(private_sources[0]);i++)
            if(!strcmp(source,private_sources[i]))return BC_OK;
    }
    *compatible=true;return BC_OK;
}
BcStatus mt_schema_fingerprint(PGconn *c,char out[65],BcError *e){
    PGresult *settings=mt_query(c,"SET search_path=pg_catalog",0,NULL,e);
    if(!settings)return e?e->status:BC_STORAGE_FAILURE;
    PQclear(settings);
    PGresult *r=mt_query(c,
        "SELECT json_agg(json_build_array(c.relname,a.attname,pg_catalog.format_type(a.atttypid,a.atttypmod),"
        "a.attnotnull,a.attgenerated,pg_get_expr(d.adbin,d.adrelid)) ORDER BY c.relname COLLATE \"C\",a.attnum)::text "
        "FROM pg_catalog.pg_class c JOIN pg_catalog.pg_namespace n ON n.oid=c.relnamespace "
        "JOIN pg_catalog.pg_attribute a ON a.attrelid=c.oid AND a.attnum>0 AND NOT a.attisdropped "
        "LEFT JOIN pg_catalog.pg_attrdef d ON(d.adrelid,d.adnum)=(c.oid,a.attnum) "
        "WHERE n.nspname='carbon' AND c.relkind IN('r','p','v','m','f')",0,NULL,e);
    if(!r)return e?e->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(r)==1&&!PQgetisnull(r,0,0)?bc_sha256(PQgetvalue(r,0,0),(size_t)PQgetlength(r,0,0),out,e):mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_SCHEMA_REQUIRED");
    PQclear(r);return status;
}
bool mt_schema_version_known(uint64_t version){
    return version==16u||version==17u||version==BC_MAINTENANCE_SCHEMA_VERSION;
}
BcStatus mt_schema(PGconn *c,uint64_t *actual_version,BcError *e){
    if(actual_version)*actual_version=0;
    PGresult *r=mt_query(c,"SELECT max(version)::text,count(*)::text,min(version)::text FROM carbon.schema_migrations",0,NULL,e);
    if(!r)return e?e->status:BC_STORAGE_FAILURE;
    uint64_t version=0,count=0,minimum=0;
    bool known=PQntuples(r)==1&&mt_u64(PQgetvalue(r,0,0),&version)&&mt_u64(PQgetvalue(r,0,1),&count)&&mt_u64(PQgetvalue(r,0,2),&minimum)&&minimum==1&&mt_schema_version_known(version)&&count==version;
    PQclear(r);
    if(!known)return mt_fail(e,BC_CAPABILITY_UNAVAILABLE,"MAINTENANCE_SCHEMA_NOT_REVIEWED");
    char hash[65];BcStatus status=mt_schema_fingerprint(c,hash,e);
    if(status==BC_OK&&strcmp(hash,schema_columns_sha256))status=mt_fail(e,BC_CAPABILITY_UNAVAILABLE,"MAINTENANCE_SCHEMA_COLUMNS_NOT_REVIEWED");
    if(status==BC_OK){
        r=mt_query(c,
            "SELECT conrelid::pg_catalog.regclass::text,conname,pg_catalog.pg_get_expr(conbin,conrelid),"
            "convalidated AND conislocal AND coninhcount=0 AND NOT connoinherit "
            "FROM pg_catalog.pg_constraint WHERE contype='c' AND "
            "((conrelid='carbon.calculation_lines'::pg_catalog.regclass AND conname='calculation_lines_ordinal_check') "
            "OR (conrelid='carbon.calculation_snapshots'::pg_catalog.regclass AND conname='calculation_snapshots_line_count_check') "
            "OR (conrelid='carbon.report_states'::pg_catalog.regclass AND conname='report_states_manifest_length_check')) "
            "ORDER BY conname COLLATE \"C\"",0,NULL,e);
        if(!r)status=e?e->status:BC_STORAGE_FAILURE;
        else {
            const char *ordinal=version==16u?"((ordinal >= 0) AND (ordinal < 10000))":"((ordinal >= 0) AND (ordinal < 30000))";
            const char *lines=version==16u?"((line_count >= 0) AND (line_count <= 10000))":"((line_count >= 0) AND (line_count <= 30000))";
            const char *manifest=version==18u?"((manifest_length > 0) AND (manifest_length <= 67108864))":
                "((manifest_length > 0) AND (manifest_length <= 16777216))";
            if(PQntuples(r)!=3||strcmp(PQgetvalue(r,0,0),"carbon.calculation_lines")||
               strcmp(PQgetvalue(r,0,1),"calculation_lines_ordinal_check")||strcmp(PQgetvalue(r,0,2),ordinal)||
               strcmp(PQgetvalue(r,0,3),"t")||strcmp(PQgetvalue(r,1,0),"carbon.calculation_snapshots")||
               strcmp(PQgetvalue(r,1,1),"calculation_snapshots_line_count_check")||strcmp(PQgetvalue(r,1,2),lines)||
               strcmp(PQgetvalue(r,1,3),"t")||strcmp(PQgetvalue(r,2,0),"carbon.report_states")||
               strcmp(PQgetvalue(r,2,1),"report_states_manifest_length_check")||strcmp(PQgetvalue(r,2,2),manifest)||
               strcmp(PQgetvalue(r,2,3),"t"))
                status=mt_fail(e,BC_CAPABILITY_UNAVAILABLE,"MAINTENANCE_SCHEMA_CONSTRAINTS_NOT_REVIEWED");
        }
        PQclear(r);
    }
    if(status==BC_OK&&actual_version)*actual_version=version;
    return status;
}
BcStatus mt_references(PGconn *c,BcJson *out,BcError *e){
    *out=(BcJson){0};char sql[32768]="SELECT * FROM (";size_t used=strlen(sql);
    for(size_t i=0;i<sizeof(registry)/sizeof(registry[0]);++i){const Reference *r=&registry[i];char join[1200]="",length[100],where[250];
        if(r->artifact_id){
            int n=snprintf(join,sizeof(join)," LEFT JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id,a.sha256)=(t.workspace_id,t.project_id,t.%s,t.%s)",r->artifact_id,r->hash);
            if(n<0||(size_t)n>=sizeof(join))return mt_fail(e,BC_INTERNAL_ERROR,"MAINTENANCE_REGISTRY_LIMIT");
        }
        if(r->length)snprintf(length,sizeof(length),"t.%s",r->length);else strcpy(length,"a.byte_length");
        if(r->length)snprintf(where,sizeof(where),"t.%s IS NOT NULL OR t.%s IS NOT NULL",r->hash,r->length);else snprintf(where,sizeof(where),"t.%s IS NOT NULL",r->hash);
        char binding[256]="true";
        if(r->artifact_id&&r->length)snprintf(binding,sizeof(binding),"a.id IS NOT NULL AND a.byte_length=t.%s",r->length);
        else if(r->artifact_id)strcpy(binding,"a.id IS NOT NULL");
        int n=snprintf(sql+used,sizeof(sql)-used,"%sSELECT '%s.%s'::text AS source,(%s) AS row_key,t.%s AS hash,(%s)::text AS length,(%s) AS binding FROM carbon.%s t%s WHERE %s",i?" UNION ALL ":"",r->table,r->hash,r->row,r->hash,length,binding,r->table,join,where);
        if(n<0||(size_t)n>=sizeof(sql)-used)return mt_fail(e,BC_INTERNAL_ERROR,"MAINTENANCE_REGISTRY_LIMIT");
        used+=(size_t)n;
    }
    int written=snprintf(sql+used,sizeof(sql)-used,") references_v1 ORDER BY source COLLATE \"C\",row_key COLLATE \"C\" LIMIT %u",MT_REFERENCES+1);
    if(written<0||(size_t)written>=sizeof(sql)-used)return mt_fail(e,BC_INTERNAL_ERROR,"MAINTENANCE_REGISTRY_LIMIT");
    PGresult *r=mt_query(c,sql,0,NULL,e);
    if(!r)return e?e->status:BC_STORAGE_FAILURE;
    BcStatus status=BC_OK;
    if((unsigned)PQntuples(r)>MT_REFERENCES)status=mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_REFERENCE_LIMIT");
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *array=doc?yyjson_mut_arr(doc):NULL;
    if(!array)status=mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
    if(doc)yyjson_mut_doc_set_root(doc,array);
    for(int i=0;status==BC_OK&&i<PQntuples(r);++i){uint64_t size=0;
        if(PQgetisnull(r,i,0)||PQgetisnull(r,i,1)||PQgetisnull(r,i,2)||PQgetisnull(r,i,3)||
            !mt_hash(PQgetvalue(r,i,2))||!mt_u64(PQgetvalue(r,i,3),&size)||strcmp(PQgetvalue(r,i,4),"t")||strlen(PQgetvalue(r,i,1))>512){status=mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REFERENCE_INVALID");break;}
        yyjson_mut_val *v=yyjson_mut_obj(doc);
        bool ok=v&&yyjson_mut_obj_add_strcpy(doc,v,"source",PQgetvalue(r,i,0))&&yyjson_mut_obj_add_strcpy(doc,v,"row",PQgetvalue(r,i,1))&&yyjson_mut_obj_add_strcpy(doc,v,"sha256",PQgetvalue(r,i,2))&&yyjson_mut_obj_add_uint(doc,v,"byte_length",size)&&yyjson_mut_arr_append(array,v);
        if(!ok)status=mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
    }
    PQclear(r);
    if(status==BC_OK)status=private_references(c,doc,array,e);
    if(status==BC_OK)status=average_v2_job_references(c,doc,array,e);
    if(status==BC_OK)status=references_sort(array,e);
    size_t length=0;char *bytes=status==BC_OK?yyjson_mut_write(doc,YYJSON_WRITE_NOFLAG,&length):NULL;
    if(status==BC_OK&&(!bytes||length>MT_MANIFEST_BYTES))status=mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_MANIFEST_LIMIT");
    BcJsonLimits limits={MT_MANIFEST_BYTES,10000000,16,512,20};
    if(status==BC_OK)status=bc_json_parse(&bc_system_allocator,bytes,length,&limits,out,e);
    free(bytes);yyjson_mut_doc_free(doc);return status;
}

typedef struct {
    char **slots;
    size_t capacity,count;
} CompanionMemo;
typedef struct {
    PGconn *connection;BcSchemaRegistry *schemas;yyjson_mut_doc *doc;yyjson_mut_val *array;
    const char *workspace,*project,*kind,*id;size_t ordinal;BcError *error;
    CompanionMemo *memo;
} Typed;
static yyjson_val *get(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static uint64_t companion_memo_hash(const char *key) {
    uint64_t hash=UINT64_C(1469598103934665603);
    for(const unsigned char *p=(const unsigned char *)key;*p;p++)
        hash=(hash^*p)*UINT64_C(1099511628211);
    return hash;
}
static void companion_memo_free(CompanionMemo *memo) {
    for(size_t i=0;i<memo->capacity;i++)free(memo->slots[i]);
    free(memo->slots);*memo=(CompanionMemo){0};
}
static bool companion_memo_has(const CompanionMemo *memo,const char *key) {
    if(!memo->capacity)return false;
    size_t slot=(size_t)companion_memo_hash(key)&(memo->capacity-1);
    while(memo->slots[slot]) {
        if(!strcmp(memo->slots[slot],key))return true;
        slot=(slot+1)&(memo->capacity-1);
    }
    return false;
}
static BcStatus companion_memo_add(CompanionMemo *memo,const char *key,BcError *e) {
    if(memo->count>=MT_REFERENCES)return mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_REFERENCE_LIMIT");
    if(!memo->capacity||memo->count>=memo->capacity/2) {
        size_t capacity=memo->capacity?memo->capacity*2:1024;
        if(capacity>SIZE_MAX/sizeof(char *))return mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_REFERENCE_LIMIT");
        char **slots=calloc(capacity,sizeof(*slots));
        if(!slots)return mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
        for(size_t i=0;i<memo->capacity;i++)if(memo->slots[i]) {
            size_t slot=(size_t)companion_memo_hash(memo->slots[i])&(capacity-1);
            while(slots[slot])slot=(slot+1)&(capacity-1);
            slots[slot]=memo->slots[i];
        }
        free(memo->slots);memo->slots=slots;memo->capacity=capacity;
    }
    size_t slot=(size_t)companion_memo_hash(key)&(memo->capacity-1);
    while(memo->slots[slot]) {
        if(!strcmp(memo->slots[slot],key))return BC_OK;
        slot=(slot+1)&(memo->capacity-1);
    }
    size_t length=strlen(key);char *copy=malloc(length+1);
    if(!copy)return mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
    memcpy(copy,key,length+1);memo->slots[slot]=copy;++memo->count;return BC_OK;
}
static BcStatus typed_json_limit(PGresult *r,int row,int column,size_t limit,BcJson *out,BcError *e) {
    size_t length=0;unsigned char *raw=PQgetisnull(r,row,column)?NULL:PQunescapeBytea((const unsigned char *)PQgetvalue(r,row,column),&length);
    BcStatus status=raw&&length&&length<=limit?bc_calculation_private_parse(&bc_system_allocator,(const char *)raw,length,out,e):
        mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PRIVATE_RECORD_BYTES");
    PQfreemem(raw);return status;
}
static BcStatus typed_json(PGresult *r,int row,int column,BcJson *out,BcError *e) {
    return typed_json_limit(r,row,column,MT_MANIFEST_BYTES,out,e);
}
static BcStatus typed_source(Typed *t,const char *registry_source,const char *id,const char *hash,
                              yyjson_val *length_value,const char *media) {
    if(yyjson_mut_arr_size(t->array)>=MT_REFERENCES)return mt_fail(t->error,BC_RESOURCE_LIMIT,"MAINTENANCE_REFERENCE_LIMIT");
    PGresult *r=mt_query(t->connection,"SELECT byte_length::text,media_type FROM carbon.artifacts "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4",4,
        (const char *[]){t->workspace,t->project,id,hash},t->error);
    if(!r)return t->error?t->error->status:BC_STORAGE_FAILURE;
    uint64_t length=0,expected=0;BcStatus status=BC_OK;
    if(PQntuples(r)!=1||!mt_hash(hash)||!mt_u64(PQgetvalue(r,0,0),&length)||
        (length_value&&(!mt_number(length_value,&expected)||expected!=length))||
        (media&&strcmp(media,PQgetvalue(r,0,1))))status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PRIVATE_SOURCE_BINDING");
    char row[512];int n=snprintf(row,sizeof(row),"%s:%s:%s:%s:%zu",t->workspace,t->project,t->kind,t->id,t->ordinal++);
    yyjson_mut_val *item=status==BC_OK?yyjson_mut_obj(t->doc):NULL;
    bool ok=item&&n>0&&(size_t)n<sizeof(row)&&yyjson_mut_obj_add_strcpy(t->doc,item,"source",registry_source)&&
        yyjson_mut_obj_add_strcpy(t->doc,item,"row",row)&&yyjson_mut_obj_add_strcpy(t->doc,item,"sha256",hash)&&
        yyjson_mut_obj_add_uint(t->doc,item,"byte_length",length)&&yyjson_mut_arr_append(t->array,item);
    if(status==BC_OK&&!ok)status=mt_fail(t->error,BC_OUT_OF_MEMORY,"MAINTENANCE_JSON_MEMORY");
    PQclear(r);return status;
}
static BcStatus typed_target(Typed *t,const char *ns,const char *kind,yyjson_val *pin,yyjson_val *expected) {
    PGresult *r=mt_query(t->connection,"SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6",6,
        (const char *[]){t->workspace,t->project,ns,kind,mt_text(pin,"id"),mt_text(pin,"content_hash")},t->error);
    if(!r)return t->error?t->error->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(r)==1?BC_OK:mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PRIVATE_RECORD_REFERENCE");
    BcJson record={0};
    if(status==BC_OK&&expected)status=typed_json(r,0,0,&record,t->error);
    if(status==BC_OK&&expected&&!bc_json_equal(expected,yyjson_doc_get_root(record.doc)))
        status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PRIVATE_RECEIPT_BINDING");
    bc_json_free(&record);PQclear(r);return status;
}
/* New companion references are verified from their exact stored raw records;
 * matching lookup columns alone do not prove a usable restored dependency. */
static BcStatus companion_reference(Typed *t,const char *ns,const char *kind,const char *id,const char *expected) {
    char key[512];int written=snprintf(key,sizeof(key),"%s|%s|%s|%s|%s|%s",t->workspace,t->project,ns,kind,id,expected);
    if(t->memo&&(written<0||(size_t)written>=sizeof(key)))return mt_fail(t->error,BC_RESOURCE_LIMIT,"MAINTENANCE_REFERENCE_LIMIT");
    if(t->memo&&companion_memo_has(t->memo,key))return BC_OK;
    PGresult *r=mt_query(t->connection,"SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6",6,
        (const char *[]){t->workspace,t->project,ns,kind,id,expected},t->error);
    if(!r)return t->error?t->error->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(r)==1?BC_OK:mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_COMPANION_REFERENCE");
    BcJson record={0};char hash[65];
    if(status==BC_OK)status=typed_json(r,0,0,&record,t->error);
    yyjson_val *value=yyjson_doc_get_root(record.doc);
    bool maintenance=!strcmp(ns,"base")&&(!strcmp(kind,"DeclaredMaintenanceBinding")||!strcmp(kind,"DeclaredMaintenanceCapture"));
    const char *average=!strcmp(ns,"base")?average_definition(kind):NULL,
               *average_v2=!strcmp(ns,"base")?average_v2_definition(kind):NULL,
               *water=!strcmp(ns,"base")?water_definition(kind):NULL;
    const char *family=water?"water_cycle_rt":average_v2?"average_v2_rt":average?"average_rt":maintenance?"maintenance_rt":!strcmp(kind,"InputAcceptanceReview")?"whole_life_rt":ns,
               *definition=water?water:average_v2?average_v2:average?average:maintenance?(!strcmp(kind,"DeclaredMaintenanceBinding")?"Binding":"Capture"):kind;
    if(status==BC_OK&&strcmp(kind,"ExtendedCalculationSnapshotIndex")&&strcmp(kind,"CalculationSnapshotIndex"))
        status=bc_schema_validate_ex(t->schemas,family,definition,value,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,t->error);
    if(status==BC_OK)status=bc_canonical_digest_ex(&bc_system_allocator,
        !strcmp(ns,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE,value,"record",MT_MANIFEST_BYTES,hash,t->error);
    if(status==BC_OK&&(strcmp(hash,expected)||strcmp(mt_text(value,"id"),id)||
        (get(value,"workspace_id")&&strcmp(mt_text(value,"workspace_id"),t->workspace))||
        (get(value,"project_id")&&strcmp(mt_text(value,"project_id"),t->project))))
        status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_COMPANION_RECORD_PIN");
    bc_json_free(&record);PQclear(r);
    if(status==BC_OK&&t->memo)status=companion_memo_add(t->memo,key,t->error);
    return status;
}
static BcStatus companion_target(Typed *t,const char *ns,const char *kind,yyjson_val *pin) {
    return companion_reference(t,ns,kind,mt_text(pin,"id"),mt_text(pin,"content_hash"));
}
static BcStatus companion_embedded(Typed *t,const char *ns,const char *kind,yyjson_val *value) {
    char hash[65];BcStatus status=bc_canonical_digest_ex(&bc_system_allocator,
        !strcmp(ns,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE,value,"record",MT_MANIFEST_BYTES,hash,t->error);
    if(status==BC_OK)status=companion_reference(t,ns,kind,mt_text(value,"id"),hash);
    return status;
}
static BcStatus declared_sources(Typed *t,yyjson_val *value,const char *source) {
    yyjson_val *artifacts=get(value,"source_artifacts");BcStatus status=BC_OK;
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(artifacts);i++) {
        yyjson_val *artifact=yyjson_arr_get(artifacts,i);
        status=typed_source(t,source,mt_text(artifact,"artifact_id"),mt_text(artifact,"sha256"),
                            get(artifact,"byte_length"),NULL);
    }
    return status;
}
static BcStatus declared_heads(Typed *t,yyjson_val *value) {
    yyjson_val *heads=get(value,"current_heads");BcStatus status=BC_OK;
    /* These are captured record pins. Restore never compares them to current
     * heads or invents a currently authorized actor. */
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(heads);i++) {
        yyjson_val *head=yyjson_arr_get(heads,i);
        status=companion_target(t,mt_text(head,"namespace"),mt_text(head,"kind"),get(head,"revision"));
    }
    return status;
}
static BcStatus declared_envelope(Typed *t,yyjson_val *envelope) {
    if(!yyjson_is_obj(envelope))return BC_OK;
    yyjson_val *selection=get(envelope,"selection"),*acceptance=get(selection,"acceptance_revision");
    BcStatus status=companion_embedded(t,"whole_life",mt_text(selection,"definition"),get(envelope,"value"));
    if(status==BC_OK)status=companion_target(t,"whole_life","ExtensionResourceRevision",get(selection,"resource_revision"));
    if(status==BC_OK)status=companion_embedded(t,"whole_life",mt_text(acceptance,"kind"),get(envelope,"acceptance"));
    return status;
}
static BcStatus declared_binding_document(Typed *t,yyjson_val *value) {
    BcJson projection={0};BcStatus status=bc_declared_maintenance_project(&bc_system_allocator,t->schemas,
        value,NULL,NULL,NULL,&projection,t->error);bc_json_free(&projection);
    yyjson_val *base=get(value,"base_context"),*records=get(value,"source_records");
    const char *roots[]={"project_revision","methodology_profile","lifecycle_plan"},
               *root_kinds[]={"Project","MethodologyProfileRevision","LifecyclePlan"};
    for(size_t i=0;status==BC_OK&&i<3;i++)status=companion_embedded(t,"base",root_kinds[i],get(base,roots[i]));
    const char *arrays[]={"resource_revisions","material_uses","quantity_observations","product_revisions",
        "mapping_decisions","factor_observations","declaration_revisions","review_decisions","evidence"},
               *kinds[]={"RevisionedResource","MaterialUseRevision","QuantityObservation","ProductRevision",
        "MappingDecision","ImpactObservation","DeclarationRevision","ReviewDecision","Evidence"};
    for(size_t i=0;status==BC_OK&&i<sizeof(arrays)/sizeof(arrays[0]);i++)
        for(size_t j=0;status==BC_OK&&j<yyjson_arr_size(get(base,arrays[i]));j++)
            status=companion_embedded(t,"base",kinds[i],yyjson_arr_get(get(base,arrays[i]),j));
    /* AssessmentScope may exist only as the exact immutable resource payload.
     * The already verified resource record, not a fictional standalone row,
     * witnesses its original full canonical scope. */
    char scope_hash[65];size_t scope_witnesses=0;yyjson_val *scope=get(base,"assessment_scope"),*resources=get(base,"resource_revisions");
    if(status==BC_OK)status=bc_canonical_digest_ex(&bc_system_allocator,BC_CANONICAL_BASE,scope,
        "record",MT_MANIFEST_BYTES,scope_hash,t->error);
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(resources);i++) {
        yyjson_val *resource=yyjson_arr_get(resources,i);if(strcmp(mt_text(resource,"resource_type"),"assessment_scope"))continue;
        char hash[65];status=bc_canonical_digest_ex(&bc_system_allocator,BC_CANONICAL_BASE,get(resource,"payload"),
            "record",MT_MANIFEST_BYTES,hash,t->error);
        if(status==BC_OK&&!strcmp(hash,scope_hash)&&!strcmp(mt_text(get(resource,"payload"),"id"),mt_text(scope,"id")))scope_witnesses++;
    }
    if(status==BC_OK&&scope_witnesses!=1)status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_DECLARED_SCOPE_WITNESS");
    if(status==BC_OK)status=companion_target(t,"base","ScenarioRevision",get(get(value,"selection"),"base_scenario_revision"));
    const char *envelopes[]={"aggregate","equipment","source_factor"};
    for(size_t i=0;status==BC_OK&&i<3;i++)status=declared_envelope(t,get(records,envelopes[i]));
    yyjson_val *events=get(records,"events");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(events);i++)status=declared_envelope(t,yyjson_arr_get(events,i));
    if(status==BC_OK)status=declared_heads(t,value);
    if(status==BC_OK)status=declared_sources(t,value,private_sources[7]);
    return status;
}
static BcStatus declared_capture_document(Typed *t,yyjson_val *value) {
    yyjson_val *bindings=get(value,"binding_revisions");BcStatus status=BC_OK;
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(bindings);i++)
        status=companion_target(t,"base","DeclaredMaintenanceBinding",yyjson_arr_get(bindings,i));
    if(status==BC_OK)status=declared_heads(t,value);
    if(status==BC_OK)status=declared_sources(t,value,private_sources[8]);
    return status;
}
static BcStatus average_selection(Typed *t,yyjson_val *value) {
    BcStatus status=companion_target(t,"base","Project",get(value,"project_revision"));
    if(status==BC_OK)status=companion_target(t,"base","MethodologyProfileRevision",get(value,"methodology_profile_revision"));
    const char *arrays[]={"dataset_revision_refs","resource_revision_refs"},
               *kinds[]={"DatasetManifest","RevisionedResource"};
    for(size_t a=0;status==BC_OK&&a<2;a++)
        for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(get(value,arrays[a]));i++) {
            yyjson_val *ref=yyjson_arr_get(get(value,arrays[a]),i);
            status=companion_target(t,"base",kinds[a],a?get(ref,"revision"):ref);
        }
    yyjson_val *model=get(value,"active_model_revision");
    if(status==BC_OK&&yyjson_is_obj(model))status=companion_target(t,"base","ModelRevision",model);
    char hash[65];
    if(status==BC_OK)status=bc_canonical_digest_ex(&bc_system_allocator,BC_CANONICAL_BASE,value,
        "record",MT_MANIFEST_BYTES,hash,t->error);
    if(status==BC_OK&&strcmp(hash,mt_text(value,"content_hash")))
        status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_SELECTION_HASH");
    return status;
}
static BcStatus average_sources(Typed *t,yyjson_val *value,const char *source) {
    yyjson_val *artifacts=get(value,"source_artifacts");BcStatus status=BC_OK;
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(artifacts);i++) {
        yyjson_val *artifact=yyjson_arr_get(artifacts,i);
        status=typed_source(t,source,mt_text(artifact,"artifact_id"),mt_text(artifact,"sha256"),
            get(artifact,"byte_length"),mt_text(artifact,"media_type"));
    }
    return status;
}
static BcStatus average_anchor_document(Typed *t,yyjson_val *value) {
    BcStatus status=average_selection(t,get(value,"source_selection"));
    const char *fields[]={"material_use_revision","quantity_revision","product_revision","mapping_revision",
                          "original_factor_revision","lifecycle_plan_revision"},
               *kinds[]={"MaterialUseRevision","QuantityObservation","ProductRevision","MappingDecision",
                         "ImpactObservation","LifecyclePlan"};
    for(size_t i=0;status==BC_OK&&i<6;i++)status=companion_target(t,"base",kinds[i],get(value,fields[i]));
    const char *nested[]={"source_event","source_flow"};
    for(size_t i=0;status==BC_OK&&i<2;i++) {
        yyjson_val *record=get(value,nested[i]);char hash[65];
        status=bc_canonical_digest_ex(&bc_system_allocator,BC_CANONICAL_BASE,record,
            "record",MT_MANIFEST_BYTES,hash,t->error);
        if(status==BC_OK&&strcmp(hash,mt_text(record,"content_hash")))
            status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_ANCHOR_HASH");
    }
    yyjson_val *flow=get(value,"source_flow"),*event=get(value,"source_event");
    if(status==BC_OK&&(strcmp(mt_text(event,"event_type"),"install")||strcmp(mt_text(event,"time_years"),"0")||
        strcmp(mt_text(flow,"event_id"),mt_text(event,"id"))||
        strcmp(mt_text(flow,"quantity_observation_id"),mt_text(get(value,"quantity_revision"),"id"))))
        status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_INITIAL_ANCHOR");
    /* Native-derived event/flow are nested proofs, not fictional DB rows. */
    return status;
}
static BcStatus average_context(Typed *t,yyjson_val *context) {
    const char *fields[]={"project_revision","methodology_profile","lifecycle_resource_revision","lifecycle_plan",
        "material_use","quantity_observation","product_revision","mapping_decision","original_impact",
        "original_declaration","source_anchor"},
        *kinds[]={"Project","MethodologyProfileRevision","RevisionedResource","LifecyclePlan",
        "MaterialUseRevision","QuantityObservation","ProductRevision","MappingDecision","ImpactObservation",
        "DeclarationRevision","AverageReplacementSourceAnchor"};
    BcStatus status=BC_OK;
    for(size_t i=0;status==BC_OK&&i<sizeof(fields)/sizeof(fields[0]);i++)
        status=companion_embedded(t,"base",kinds[i],get(context,fields[i]));
    const char *arrays[]={"evidence","review_decisions"},*array_kinds[]={"Evidence","ReviewDecision"};
    for(size_t a=0;status==BC_OK&&a<2;a++)
        for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(get(context,arrays[a]));i++)
            status=companion_embedded(t,"base",array_kinds[a],yyjson_arr_get(get(context,arrays[a]),i));
    if(status==BC_OK)status=declared_heads(t,context);
    if(status==BC_OK)status=average_sources(t,context,
        "records.AverageReplacementModelRevision.source_context.source_artifacts");
    return status;
}
static BcStatus average_candidate_document(Typed *t,yyjson_val *value) {
    BcStatus status=bc_average_replacement_validate_proposal(&bc_system_allocator,t->schemas,value,NULL,t->error);
    if(status==BC_OK)status=companion_embedded(t,"base","AverageReplacementModelRevision",get(value,"model"));
    if(status==BC_OK)status=average_context(t,get(get(value,"model"),"source_context"));
    yyjson_val *source=get(value,"source_document");
    if(status==BC_OK)status=typed_source(t,"records.AverageReplacementCandidate.source_document",
        mt_text(source,"artifact_id"),mt_text(source,"sha256"),get(source,"byte_length"),mt_text(source,"media_type"));
    return status;
}
static BcStatus average_model_document(Typed *t,yyjson_val *value) {
    PGresult *rows=mt_query(t->connection,"SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND namespace='base' AND kind='AverageReplacementCandidate' AND id=$3::uuid",3,
        (const char *[]){t->workspace,t->project,mt_text(get(value,"candidate_ids"),"proposal_id")},t->error);
    if(!rows)return t->error?t->error->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(rows)==1?BC_OK:mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_CANDIDATE_REQUIRED");
    BcJson candidate={0};
    if(status==BC_OK)status=typed_json(rows,0,0,&candidate,t->error);
    yyjson_val *proposal=yyjson_doc_get_root(candidate.doc);
    if(status==BC_OK)status=bc_average_replacement_validate_proposal(&bc_system_allocator,t->schemas,proposal,NULL,t->error);
    if(status==BC_OK&&!bc_json_equal(value,get(proposal,"model")))
        status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_MODEL_BINDING");
    if(status==BC_OK)status=average_context(t,get(value,"source_context"));
    bc_json_free(&candidate);PQclear(rows);return status;
}
static BcStatus average_binding_document(Typed *t,yyjson_val *value) {
    BcStatus status=companion_embedded(t,"base","AverageReplacementCandidate",get(value,"proposal"));
    if(status==BC_OK)status=bc_average_replacement_validate_binding(&bc_system_allocator,t->schemas,value,NULL,t->error);
    yyjson_val *accepted=get(value,"accepted_records");
    const char *fields[]={"product_revision","mapping_decision","derived_impact","engineering_declaration","source_evidence"},
               *kinds[]={"ProductRevision","MappingDecision","ImpactObservation","DeclarationRevision","Evidence"};
    for(size_t i=0;status==BC_OK&&i<5;i++)status=companion_embedded(t,"base",kinds[i],get(accepted,fields[i]));
    yyjson_val *reviews=get(value,"review_decisions");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(reviews);i++)
        status=companion_embedded(t,"base","ReviewDecision",yyjson_arr_get(reviews,i));
    if(status==BC_OK)status=declared_heads(t,value);
    if(status==BC_OK)status=average_sources(t,value,"records.AverageReplacementBinding.source_artifacts");
    return status;
}
static BcStatus average_capture_document(Typed *t,yyjson_val *value) {
    BcStatus status=BC_OK;yyjson_val *bindings=get(value,"bindings");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(bindings);i++)
        status=companion_embedded(t,"base","AverageReplacementBinding",yyjson_arr_get(bindings,i));
    yyjson_val *pins=get(value,"record_pins");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(pins);i++) {
        yyjson_val *pin=yyjson_arr_get(pins,i);const char *ns=mt_text(pin,"namespace"),*kind=mt_text(pin,"kind");
        if(strcmp(mt_text(pin,"hash_kind"),"record")) {
            status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_RECORD_HASH_KIND");break;
        }
        /* Derived nested events/flows are proven by native replay. They must
         * never masquerade as independently stored record pins. */
        if(!strcmp(ns,"base")&&(!strcmp(kind,"PhysicalFlow")||!strcmp(kind,"LifecycleEvent"))) {
            status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_DERIVED_RECORD_PIN");break;
        }
        status=companion_reference(t,ns,kind,mt_text(pin,"id"),mt_text(pin,"content_hash"));
    }
    if(status==BC_OK)status=average_sources(t,value,"records.AverageReplacementSnapshotCapture.source_artifacts");
    bool ext=!strcmp(mt_text(value,"snapshot_namespace"),"whole_life");
    PGresult *rows=status==BC_OK?mt_query(t->connection,
        "SELECT 1 FROM carbon.calculation_snapshots s JOIN carbon.records i ON "
        "(i.workspace_id,i.project_id,i.namespace,i.kind,i.id,i.content_hash)="
        "(s.workspace_id,s.project_id,$4,$5,s.snapshot_id,s.index_hash) "
        "JOIN carbon.record_edges e ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)="
        "(i.workspace_id,i.project_id,i.namespace,i.kind,i.id,i.content_hash) AND e.relation='average_replacement_capture' "
        "AND e.target_namespace='base' AND e.target_kind='AverageReplacementSnapshotCapture' "
        "AND e.target_id=$7::uuid AND e.target_hash=$8 "
        "JOIN carbon.record_edges back ON(back.workspace_id,back.project_id,back.source_namespace,back.source_kind,back.source_id,back.source_hash)="
        "(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,e.target_id,e.target_hash) "
        "AND back.relation='average_snapshot' AND(back.target_namespace,back.target_kind,back.target_id,back.target_hash)="
        "(i.namespace,i.kind,i.id,i.content_hash) WHERE s.workspace_id=$1::uuid AND s.project_id=$2::uuid "
        "AND s.snapshot_id=$3::uuid AND s.namespace=$6 AND s.input_hash=$9 AND s.result_hash=$10 LIMIT 2",10,
        (const char *[]){t->workspace,t->project,mt_text(value,"snapshot_id"),ext?"whole_life":"base",
            ext?"ExtendedCalculationSnapshotIndex":"CalculationSnapshotIndex",ext?"whole_life_inputs_0_3":"base",
            t->id,mt_text(value,"content_hash"),mt_text(value,"input_hash"),mt_text(value,"result_hash")},t->error):NULL;
    if(status==BC_OK&&(!rows||PQntuples(rows)!=1))
        status=rows?mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_SNAPSHOT_EDGE"):
            t->error?t->error->status:BC_STORAGE_FAILURE;
    PQclear(rows);return status;
}
static BcStatus average_v2_artifact(Typed *t,const char *source,yyjson_val *pin) {
    BcStatus status=bc_schema_validate(t->schemas,"average_v2_rt","SourceArtifact",pin,t->error);
    if(status==BC_OK)status=typed_source(t,source,mt_text(pin,"artifact_id"),mt_text(pin,"sha256"),
        get(pin,"byte_length"),mt_text(pin,"media_type"));
    PGresult *rows=status==BC_OK?mt_query(t->connection,
        "SELECT 1 FROM carbon.artifacts WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid "
        "AND sha256=$4 AND redistribution=$5",5,(const char *[]){t->workspace,t->project,
            mt_text(pin,"artifact_id"),mt_text(pin,"sha256"),mt_text(pin,"redistribution")},t->error):NULL;
    if(status==BC_OK&&(!rows||PQntuples(rows)!=1))status=rows?
        mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_SOURCE_RIGHTS"):t->error?t->error->status:BC_STORAGE_FAILURE;
    PQclear(rows);return status;
}
static BcStatus average_v2_edge(Typed *t,yyjson_val *owner,const char *relation,const char *kind,yyjson_val *pin) {
    PGresult *rows=mt_query(t->connection,"SELECT 1 FROM carbon.record_edges WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND source_namespace='base' AND source_kind=$3 AND source_id=$4::uuid "
        "AND source_hash=$5 AND relation=$6 AND target_namespace='base' AND target_kind=$7 "
        "AND target_id=$8::uuid AND target_hash=$9",9,(const char *[]){t->workspace,t->project,t->kind,t->id,
            mt_text(owner,"content_hash"),relation,kind,mt_text(pin,"id"),mt_text(pin,"content_hash")},t->error);
    BcStatus status=rows&&PQntuples(rows)==1?BC_OK:rows?
        mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_EDGE"):t->error?t->error->status:BC_STORAGE_FAILURE;
    PQclear(rows);return status;
}
static BcStatus water_edge(Typed *t,const char *owner_ns,const char *owner_kind,const char *owner_id,
                            const char *owner_hash,const char *relation,const char *target_ns,
                            const char *target_kind,const char *target_id,const char *target_hash) {
    PGresult *rows=mt_query(t->connection,"SELECT 1 FROM carbon.record_edges WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND source_namespace=$3 AND source_kind=$4 AND source_id=$5::uuid "
        "AND source_hash=$6 AND relation=$7 AND target_namespace=$8 AND target_kind=$9 "
        "AND target_id=$10::uuid AND target_hash=$11",11,(const char *[]){t->workspace,t->project,
            owner_ns,owner_kind,owner_id,owner_hash,relation,target_ns,target_kind,target_id,target_hash},t->error);
    BcStatus status=rows&&PQntuples(rows)==1?BC_OK:rows?
        mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_WATER_EDGE"):t->error?t->error->status:BC_STORAGE_FAILURE;
    PQclear(rows);return status;
}
static BcStatus water_embedded(Typed *t,yyjson_val *owner,const char *ns,const char *kind,yyjson_val *record) {
    BcStatus status=companion_embedded(t,ns,kind,record);char hash[65];
    if(status==BC_OK)status=bc_canonical_digest_ex(&bc_system_allocator,
        !strcmp(ns,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE,record,"record",MT_MANIFEST_BYTES,hash,t->error);
    if(status==BC_OK)status=water_edge(t,"base",t->kind,t->id,mt_text(owner,"content_hash"),"source",ns,kind,mt_text(record,"id"),hash);
    return status;
}
static BcStatus average_v2_document(Typed *t,const char *definition,yyjson_val *value) {
    BcStatus status=BC_OK;
    if(!strcmp(definition,"SourcePlanIndex")) {
        status=average_selection(t,get(value,"source_selection"));
        if(status==BC_OK)status=average_v2_artifact(t,"records.AverageReplacementSourcePlanV2.facts_document",get(value,"facts_document"));
        if(status==BC_OK)status=average_v2_edge(t,value,"prepared_project","Project",get(get(value,"source_selection"),"project_revision"));
        return status;
    }
    if(!strcmp(definition,"SourceAnchor")||!strcmp(definition,"RslWitness")) {
        status=companion_target(t,"base",BC_AVERAGE_V2_PLAN_KIND,get(value,"source_plan_revision"));
        if(status==BC_OK)status=companion_target(t,"base","MaterialUseRevision",get(value,"material_use_revision"));
        if(status==BC_OK)status=companion_target(t,"base","LifecyclePlan",get(value,"lifecycle_plan_revision"));
        if(!strcmp(definition,"RslWitness")) {
            yyjson_arr_iter it=yyjson_arr_iter_with(get(value,"evidence_revision_refs"));yyjson_val *pin;
            while(status==BC_OK&&(pin=yyjson_arr_iter_next(&it)))status=companion_target(t,"base","Evidence",pin);
            return status;
        }
        const char *fields[]={"quantity_revision","product_revision","mapping_revision","original_factor_revision"},
            *kinds[]={"QuantityObservation","ProductRevision","MappingDecision","ImpactObservation"};
        for(size_t i=0;status==BC_OK&&i<4;i++)status=companion_target(t,"base",kinds[i],get(value,fields[i]));
        const char *nested[]={"source_event","source_flow"},*types[]={"LifecycleEvent","PhysicalFlow"};
        for(size_t i=0;status==BC_OK&&i<2;i++) {
            yyjson_val *record=get(value,nested[i]);char hash[65];
            status=bc_schema_validate(t->schemas,"base",types[i],record,t->error);
            if(status==BC_OK)status=bc_canonical_digest_ex(&bc_system_allocator,BC_CANONICAL_BASE,record,"record",MT_MANIFEST_BYTES,hash,t->error);
            if(status==BC_OK&&strcmp(hash,mt_text(record,"content_hash")))status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_ANCHOR");
        }
        yyjson_val *event=get(value,"source_event"),*flow=get(value,"source_flow");
        if(status==BC_OK&&(strcmp(mt_text(event,"event_type"),"install")||strcmp(mt_text(event,"time_years"),"0")||
            strcmp(mt_text(flow,"purpose"),"installed_product")||strcmp(mt_text(flow,"event_id"),mt_text(event,"id"))||
            strcmp(mt_text(flow,"scope_id"),mt_text(event,"physical_scope_id"))||
            strcmp(mt_text(flow,"quantity_observation_id"),mt_text(get(value,"quantity_revision"),"id"))))
            status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_ANCHOR");
        /* These genuine native installation proofs are nested, never fictional
         * individually persisted PhysicalFlow/LifecycleEvent tuples. */
        return status;
    }
    if(!strcmp(definition,"FactorModel")) {
        const char *fields[]={"source_plan_revision","representative_anchor_revision","representative_rsl_witness_revision"},
            *kinds[]={BC_AVERAGE_V2_PLAN_KIND,BC_AVERAGE_V2_ANCHOR_KIND,BC_AVERAGE_V2_WITNESS_KIND};
        for(size_t i=0;status==BC_OK&&i<3;i++)status=companion_target(t,"base",kinds[i],get(value,fields[i]));
        if(status==BC_OK)status=average_v2_edge(t,value,"source_plan",BC_AVERAGE_V2_PLAN_KIND,get(value,"source_plan_revision"));
        PGresult *rows=status==BC_OK?mt_query(t->connection,"SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND namespace='base' AND kind=$3 AND id=$4::uuid",4,
            (const char *[]){t->workspace,t->project,BC_AVERAGE_V2_CANDIDATE_KIND,mt_text(get(value,"candidate_ids"),"candidate_id")},t->error):NULL;
        BcJson candidate={0};
        if(status==BC_OK&&(!rows||PQntuples(rows)!=1))status=rows?mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_CANDIDATE"):
            t->error?t->error->status:BC_STORAGE_FAILURE;
        if(status==BC_OK)status=typed_json(rows,0,0,&candidate,t->error);
        if(status==BC_OK&&!bc_json_equal(get(yyjson_doc_get_root(candidate.doc),"model"),value))
            status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_MODEL");
        bc_json_free(&candidate);PQclear(rows);return status;
    }
    if(!strcmp(definition,"Candidate")) {
        status=companion_embedded(t,"base",BC_AVERAGE_V2_MODEL_KIND,get(value,"model"));
        if(status==BC_OK)status=companion_embedded(t,"base","Evidence",get(value,"source_evidence"));
        if(status==BC_OK)status=average_v2_artifact(t,"records.AverageReplacementCandidateV2.source_document",get(value,"source_document"));
        /* Product/Declaration/Impact remain proposals until ordinary adoption;
         * preparation does not manufacture their accepted DB rows or reviews. */
        return status;
    }
    if(!strcmp(definition,"Binding")) {
        const char *proof_fields[]={"source_plan_revision","source_anchor_revision","rsl_witness_revision","candidate_revision","factor_model_revision"},
            *proof_kinds[]={BC_AVERAGE_V2_PLAN_KIND,BC_AVERAGE_V2_ANCHOR_KIND,BC_AVERAGE_V2_WITNESS_KIND,BC_AVERAGE_V2_CANDIDATE_KIND,BC_AVERAGE_V2_MODEL_KIND};
        for(size_t i=0;status==BC_OK&&i<5;i++) {
            status=companion_target(t,"base",proof_kinds[i],get(value,proof_fields[i]));
            if(status==BC_OK&&i<4)status=average_v2_edge(t,value,"native_proof",proof_kinds[i],get(value,proof_fields[i]));
        }
        yyjson_val *selection=get(value,"selection");
        const char *fields[]={"methodology_profile_revision","lifecycle_resource_revision","lifecycle_plan_revision","material_use_revision",
            "quantity_revision","product_revision","mapping_revision","impact_revision","declaration_revision","evidence_revision"},
            *kinds[]={"MethodologyProfileRevision","RevisionedResource","LifecyclePlan","MaterialUseRevision","QuantityObservation",
                "ProductRevision","MappingDecision","ImpactObservation","DeclarationRevision","Evidence"};
        for(size_t i=0;status==BC_OK&&i<10;i++) {
            status=companion_target(t,"base",kinds[i],get(selection,fields[i]));
            if(status==BC_OK)status=average_v2_edge(t,value,"source",kinds[i],get(selection,fields[i]));
        }
        yyjson_arr_iter it=yyjson_arr_iter_with(get(value,"review_decision_refs"));yyjson_val *pin;
        while(status==BC_OK&&(pin=yyjson_arr_iter_next(&it))) {
            status=companion_target(t,"base","ReviewDecision",pin);
            if(status==BC_OK)status=average_v2_edge(t,value,"source","ReviewDecision",pin);
        }
        char relation[100];snprintf(relation,sizeof(relation),"average_v2_binding.%s",mt_text(get(selection,"material_use_revision"),"id"));
        PGresult *rows=status==BC_OK?mt_query(t->connection,"SELECT 1 FROM carbon.record_edges WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND source_namespace='base' AND source_kind='RevisionedResource' AND source_id=$3::uuid "
            "AND source_hash=$4 AND relation=$5 AND target_namespace='base' AND target_kind=$6 AND target_id=$7::uuid AND target_hash=$8",8,
            (const char *[]){t->workspace,t->project,mt_text(get(selection,"lifecycle_resource_revision"),"id"),
                mt_text(get(selection,"lifecycle_resource_revision"),"content_hash"),relation,t->kind,t->id,mt_text(value,"content_hash")},t->error):NULL;
        if(status==BC_OK&&(!rows||PQntuples(rows)!=1))status=rows?mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_OWNER_EDGE"):
            t->error?t->error->status:BC_STORAGE_FAILURE;
        PQclear(rows);return status;
    }
    if(!strcmp(definition,"SnapshotCaptureIndex")) {
        status=average_v2_artifact(t,"records.AverageReplacementSnapshotCaptureIndexV2.custody_document",get(value,"custody_document"));
        yyjson_arr_iter it=yyjson_arr_iter_with(get(value,"pages"));yyjson_val *page;uint64_t ordinal=0,index=0;
        while(status==BC_OK&&(page=yyjson_arr_iter_next(&it))) {
            uint64_t page_index=0,start=0,count=0;
            if(!mt_number(get(page,"page_index"),&page_index)||!mt_number(get(page,"start_ordinal"),&start)||
                !mt_number(get(page,"row_count"),&count)||page_index!=index++||start!=ordinal||!count||count>200)
                status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_PAGES");
            ordinal+=count;
            if(status==BC_OK)status=average_v2_artifact(t,"records.AverageReplacementSnapshotCaptureIndexV2.pages",get(page,"artifact"));
        }
        uint64_t total=0;if(status==BC_OK&&(!mt_number(get(value,"attribution_count"),&total)||total!=ordinal))
            status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_PAGES");
        yyjson_val *snapshot=get(value,"snapshot");bool ext=!strcmp(mt_text(snapshot,"namespace"),"whole_life");
        PGresult *rows=status==BC_OK?mt_query(t->connection,"SELECT 1 FROM carbon.record_edges e JOIN carbon.calculation_snapshots s "
            "ON(s.workspace_id,s.project_id,s.snapshot_id,s.index_hash)=(e.workspace_id,e.project_id,e.target_id,e.target_hash) "
            "JOIN carbon.record_edges forward ON(forward.workspace_id,forward.project_id,forward.source_namespace,forward.source_kind,"
            "forward.source_id,forward.source_hash)=(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,e.target_id,e.target_hash) "
            "AND forward.relation='average_replacement_capture_v2' AND forward.target_namespace='base' AND forward.target_kind=$3 "
            "AND forward.target_id=$4::uuid AND forward.target_hash=$5 WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid "
            "AND e.source_namespace='base' AND e.source_kind=$3 AND e.source_id=$4::uuid AND e.source_hash=$5 "
            "AND e.relation='average_snapshot_v2' AND e.target_namespace=$6 AND e.target_kind=$7 AND e.target_id=$8::uuid "
            "AND s.namespace=$9 AND s.input_hash=$10 AND s.result_hash=$11 LIMIT 2",11,(const char *[]){t->workspace,t->project,t->kind,t->id,
                mt_text(value,"content_hash"),ext?"whole_life":"base",ext?"ExtendedCalculationSnapshotIndex":"CalculationSnapshotIndex",
                mt_text(snapshot,"id"),ext?"whole_life_inputs_0_3":"base",mt_text(snapshot,"input_hash"),mt_text(snapshot,"result_hash")},t->error):NULL;
        if(status==BC_OK&&(!rows||PQntuples(rows)!=1))status=rows?mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_SNAPSHOT_EDGE"):
            t->error?t->error->status:BC_STORAGE_FAILURE;
        PQclear(rows);return status;
    }
    return mt_fail(t->error,BC_INVALID_INPUT,"MAINTENANCE_AVERAGE_V2_KIND");
}
static BcStatus water_document(Typed *t,const char *definition,yyjson_val *value) {
    BcStatus status=BC_OK;
    if(!strcmp(definition,"PreparedModel")) {
        const char *fields[]={"context_project","profile","policy","building_description","root_evidence"},
            *kinds[]={"Project","MethodologyProfileRevision","ExtensionPolicy","BuildingDescription","Evidence"},
            *namespaces[]={"base","base","whole_life","whole_life","base"};
        for(size_t i=0;status==BC_OK&&i<5;i++)status=water_embedded(t,value,namespaces[i],kinds[i],get(value,fields[i]));
        const char *arrays[]={"factor_records","support_evidence"},*types[]={"FactorRevision","Evidence"};
        for(size_t i=0;status==BC_OK&&i<2;i++) {
            yyjson_arr_iter it=yyjson_arr_iter_with(get(value,arrays[i]));yyjson_val *record;
            while(status==BC_OK&&(record=yyjson_arr_iter_next(&it)))status=water_embedded(t,value,i?"base":"whole_life",types[i],record);
        }
        if(status==BC_OK)status=average_v2_artifact(t,"records.WaterCycleModelRevision.source_artifact",get(value,"source_artifact"));
        return status;
    }
    if(!strcmp(definition,"Binding")) {
        status=companion_target(t,"base","WaterCycleModelRevision",get(value,"prepared_model_revision"));
        yyjson_arr_iter it=yyjson_arr_iter_with(get(value,"water_inputs"));yyjson_val *input;
        while(status==BC_OK&&(input=yyjson_arr_iter_next(&it))) {
            char hash[65];status=companion_embedded(t,"whole_life","WaterInputExtension",input);
            if(status==BC_OK)status=bc_canonical_digest_ex(&bc_system_allocator,BC_CANONICAL_WHOLE_LIFE,input,
                "record",MT_MANIFEST_BYTES,hash,t->error);
            if(status==BC_OK)status=water_edge(t,"whole_life","WaterInputExtension",mt_text(input,"id"),hash,
                "water_cycle_binding","base",t->kind,t->id,mt_text(value,"content_hash"));
        }
    } else if(!strcmp(definition,"SnapshotCapture")) {
        status=companion_target(t,"whole_life","ExtensionScenarioRevision",get(value,"scenario_revision"));
        if(status==BC_OK)status=companion_target(t,"base","MethodologyProfileRevision",get(value,"profile_revision"));
        if(status==BC_OK)status=companion_target(t,"whole_life","ExtensionPolicy",get(value,"policy_revision"));
        yyjson_arr_iter it=yyjson_arr_iter_with(get(value,"binding_revisions"));yyjson_val *pin;
        while(status==BC_OK&&(pin=yyjson_arr_iter_next(&it)))status=companion_target(t,"base","WaterCycleBinding",pin);
        yyjson_val *snapshot=get(value,"snapshot"),*index=get(snapshot,"index_revision");
        if(status==BC_OK)status=companion_target(t,"whole_life","ExtendedCalculationSnapshotIndex",index);
        if(status==BC_OK)status=water_edge(t,"whole_life","ExtendedCalculationSnapshotIndex",mt_text(index,"id"),
            mt_text(index,"content_hash"),"water_cycle_capture","base",t->kind,t->id,mt_text(value,"content_hash"));
        if(status==BC_OK)status=water_edge(t,"base",t->kind,t->id,mt_text(value,"content_hash"),"water_snapshot",
            "whole_life","ExtendedCalculationSnapshotIndex",mt_text(index,"id"),mt_text(index,"content_hash"));
        PGresult *rows=status==BC_OK?mt_query(t->connection,"SELECT 1 FROM carbon.calculation_snapshots "
            "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND snapshot_id=$3::uuid "
            "AND namespace='whole_life_inputs_0_3' AND index_hash=$4 AND input_hash=$5 AND result_hash=$6",6,
            (const char *[]){t->workspace,t->project,mt_text(snapshot,"snapshot_id"),mt_text(index,"content_hash"),
                mt_text(snapshot,"input_hash"),mt_text(snapshot,"result_hash")},t->error):NULL;
        if(status==BC_OK&&(!rows||PQntuples(rows)!=1||strcmp(t->id,mt_text(snapshot,"snapshot_id"))||
            strcmp(t->id,mt_text(index,"id"))))status=rows?mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_WATER_SNAPSHOT_EDGE"):
                t->error?t->error->status:BC_STORAGE_FAILURE;
        PQclear(rows);
    } else return mt_fail(t->error,BC_INVALID_INPUT,"MAINTENANCE_WATER_KIND");
    yyjson_arr_iter it=yyjson_arr_iter_with(get(value,"record_pins"));yyjson_val *pin;
    while(status==BC_OK&&(pin=yyjson_arr_iter_next(&it))) {
        status=companion_reference(t,mt_text(pin,"namespace"),mt_text(pin,"kind"),mt_text(pin,"id"),mt_text(pin,"content_hash"));
        if(status==BC_OK)status=water_edge(t,"base",t->kind,t->id,mt_text(value,"content_hash"),"source",
            mt_text(pin,"namespace"),mt_text(pin,"kind"),mt_text(pin,"id"),mt_text(pin,"content_hash"));
    }
    if(status==BC_OK)status=average_sources(t,value,!strcmp(definition,"Binding")?
        "records.WaterCycleBinding.source_artifacts":"records.WaterCycleSnapshotCapture.source_artifacts");
    return status;
}
static BcStatus transport_document(Typed *t,yyjson_val *value) {
    BcStatus status=bc_transport_allocation_validate(&bc_system_allocator,t->schemas,value,NULL,t->error);
    yyjson_val *index=get(value,"index"),*snapshot=get(index,"snapshot"),*input=get(index,"input_bundle_ref");
    if(status==BC_OK)status=companion_target(t,"whole_life","ExtendedCalculationSnapshotIndex",get(snapshot,"snapshot_index_revision"));
    const char *fields[]={"scenario_revision","resource_revision","shipment_revision","leg_revision"},
               *kinds[]={"ExtensionScenarioRevision","ExtensionResourceRevision","Shipment","TransportLegExtension"};
    for(size_t i=0;status==BC_OK&&i<4;i++)status=companion_target(t,"whole_life",kinds[i],get(index,fields[i]));
    yyjson_val *factor=get(index,"factor_revision"),*reviews=get(index,"review_refs"),*evidence=get(index,"evidence_refs");
    if(status==BC_OK)status=companion_target(t,mt_text(factor,"namespace"),mt_text(factor,"kind"),get(factor,"revision"));
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(reviews);i++) {
        yyjson_val *pin=yyjson_arr_get(reviews,i);
        status=companion_target(t,mt_text(pin,"namespace"),mt_text(pin,"kind"),get(pin,"revision"));
    }
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(evidence);i++)status=companion_target(t,"base","Evidence",yyjson_arr_get(evidence,i));
    yyjson_val *rows=get(value,"rows");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(rows);i++) {
        yyjson_val *binding=get(yyjson_arr_get(rows,i),"scope_binding");
        if(strcmp(mt_text(binding,"kind"),"exact_product"))continue;
        const char *names[]={"material_use_revision","mapping_decision_revision","product_revision","mapping_review_revision"},
                   *types[]={"MaterialUseRevision","MappingDecision","ProductRevision","ReviewDecision"};
        for(size_t j=0;status==BC_OK&&j<4;j++)status=companion_target(t,"base",types[j],get(binding,names[j]));
    }
    uint64_t artifact_length=0;char length_text[32];
    if(status==BC_OK&&!mt_number(get(snapshot,"artifact_byte_length"),&artifact_length))
        status=mt_fail(t->error,BC_INVALID_INPUT,"MAINTENANCE_TRANSPORT_SNAPSHOT_LENGTH");
    (void)snprintf(length_text,sizeof(length_text),"%llu",(unsigned long long)artifact_length);
    PGresult *r=status==BC_OK?mt_query(t->connection,"SELECT 1 FROM carbon.calculation_snapshots s JOIN carbon.whole_life_inputs i "
        "ON(i.workspace_id,i.project_id,i.id,i.input_hash)=(s.workspace_id,s.project_id,$4::uuid,$5) "
        "JOIN carbon.record_edges e ON(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,"
        "e.target_id,e.target_hash)=(s.workspace_id,s.project_id,'whole_life',"
        "'ExtendedCalculationSnapshotIndex',s.snapshot_id,s.index_hash) WHERE "
        "s.workspace_id=$1::uuid AND s.project_id=$2::uuid AND s.snapshot_id=$3::uuid AND "
        "s.namespace='whole_life_inputs_0_3' AND s.input_hash=$5 AND s.result_hash=$6 AND s.index_hash=$7 "
        "AND s.artifact_sha256=$8 AND s.artifact_length=$9::bigint AND e.source_namespace='base' "
        "AND e.source_kind='TransportAllocationViewDetails' AND e.source_id=$10::uuid "
        "AND e.source_hash=$11 AND e.relation='allocation_snapshot'",11,
        (const char *[]){t->workspace,t->project,mt_text(snapshot,"snapshot_id"),mt_text(input,"id"),mt_text(input,"input_hash"),
            mt_text(snapshot,"result_hash"),mt_text(get(snapshot,"snapshot_index_revision"),"content_hash"),
            mt_text(snapshot,"artifact_sha256"),length_text,t->id,mt_text(value,"content_hash")},t->error):NULL;
    if(status==BC_OK&&(!r||PQntuples(r)!=1))status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_TRANSPORT_SNAPSHOT_BINDING");
    PQclear(r);return status;
}
static BcStatus operational_document(Typed *t,yyjson_val *value) {
    BcStatus status=bc_operational_capture_validate(&bc_system_allocator,t->schemas,value,t->error);
    yyjson_val *pins=get(value,"record_pins"),*sources=get(value,"source_pins");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(pins);i++) {
        yyjson_val *pin=yyjson_arr_get(pins,i);
        status=companion_target(t,mt_text(pin,"namespace"),mt_text(pin,"definition"),get(pin,"revision"));
    }
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(sources);i++) {
        yyjson_val *pin=yyjson_arr_get(sources,i);
        status=typed_source(t,private_sources[6],mt_text(pin,"artifact_id"),mt_text(pin,"content_hash"),get(pin,"byte_length"),mt_text(pin,"media_type"));
    }
    PGresult *r=status==BC_OK?mt_query(t->connection,"SELECT 1 FROM carbon.calculation_snapshots s JOIN carbon.record_edges e "
        "ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)="
        "(s.workspace_id,s.project_id,'whole_life','ExtendedCalculationSnapshotIndex',s.snapshot_id,s.index_hash) "
        "WHERE s.workspace_id=$1::uuid AND s.project_id=$2::uuid AND s.snapshot_id=$3::uuid AND "
        "s.namespace='whole_life_inputs_0_3' AND s.result_hash=$4 AND s.input_hash=$5 AND "
        "e.relation='operational_energy_source_capture' AND e.target_namespace='base' AND "
        "e.target_kind='OperationalEnergySnapshotCapture' AND e.target_id=$3::uuid AND e.target_hash=$6",6,
        (const char *[]){t->workspace,t->project,mt_text(value,"snapshot_id"),mt_text(value,"result_hash"),
            mt_text(get(value,"input_bundle"),"input_hash"),mt_text(value,"content_hash")},t->error):NULL;
    if(status==BC_OK&&(!r||PQntuples(r)!=1))status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_OPERATIONAL_SNAPSHOT_BINDING");
    PQclear(r);return status;
}
static BcStatus pv_numeric_document(Typed *t,yyjson_val *value) {
    BcStatus status=bc_pv_numeric_capture_validate(&bc_system_allocator,t->schemas,value,t->error);
    yyjson_val *pins=get(value,"record_pins"),*sources=get(value,"source_pins");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(pins);i++) {
        yyjson_val *pin=yyjson_arr_get(pins,i);
        status=companion_target(t,mt_text(pin,"namespace"),mt_text(pin,"definition"),get(pin,"revision"));
    }
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(sources);i++) {
        yyjson_val *pin=yyjson_arr_get(sources,i);
        status=typed_source(t,"records.PvNumericSnapshotCapture.source_pins",mt_text(pin,"artifact_id"),mt_text(pin,"content_hash"),get(pin,"byte_length"),mt_text(pin,"media_type"));
    }
    PGresult *r=status==BC_OK?mt_query(t->connection,"SELECT 1 FROM carbon.calculation_snapshots s JOIN carbon.record_edges e "
        "ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)="
        "(s.workspace_id,s.project_id,'whole_life','ExtendedCalculationSnapshotIndex',s.snapshot_id,s.index_hash) "
        "WHERE s.workspace_id=$1::uuid AND s.project_id=$2::uuid AND s.snapshot_id=$3::uuid AND "
        "s.namespace='whole_life_inputs_0_3' AND s.result_hash=$4 AND s.input_hash=$5 AND "
        "e.relation='pv_numeric_source_capture' AND e.target_namespace='base' AND "
        "e.target_kind='PvNumericSnapshotCapture' AND e.target_id=$3::uuid AND e.target_hash=$6",6,
        (const char *[]){t->workspace,t->project,mt_text(value,"snapshot_id"),mt_text(value,"result_hash"),
            mt_text(get(value,"input_bundle"),"input_hash"),mt_text(value,"content_hash")},t->error):NULL;
    if(status==BC_OK&&(!r||PQntuples(r)!=1))status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_OPERATIONAL_SNAPSHOT_BINDING");
    PQclear(r);return status;
}
static BcStatus representations(Typed *t,yyjson_val *set,const char *source) {
    yyjson_val *values=get(set,"representations");BcStatus status=BC_OK;
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(values);i++) {
        yyjson_val *pin=get(yyjson_arr_get(values,i),"source");
        status=typed_source(t,source,mt_text(pin,"artifact_id"),mt_text(pin,"content_hash"),get(pin,"byte_length"),mt_text(pin,"media_type"));
    }
    return status;
}
static BcStatus custody_document(Typed *t,yyjson_val *value) {
    yyjson_val *snapshot=get(value,"snapshot"),*index=get(snapshot,"index"),*owner=get(index,"revision");
    bool ext=!strcmp(mt_text(snapshot,"namespace"),"whole_life_inputs_0_3");
    if(strcmp(mt_text(value,"id"),mt_text(snapshot,"id"))||strcmp(mt_text(owner,"id"),mt_text(value,"id"))||
        strcmp(mt_text(index,"namespace"),ext?"whole_life":"base")||
        strcmp(mt_text(index,"kind"),ext?"ExtendedCalculationSnapshotIndex":"CalculationSnapshotIndex"))
        return mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_CUSTODY_SNAPSHOT_BINDING");
    BcStatus status=typed_target(t,mt_text(index,"namespace"),mt_text(index,"kind"),owner,NULL);
    PGresult *r=NULL;
    if(status==BC_OK)r=mt_query(t->connection,"SELECT j.payload FROM carbon.calculation_snapshots c JOIN carbon.jobs j "
        "ON(j.workspace_id,j.project_id,j.id)=(c.workspace_id,c.project_id,c.job_id) WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid "
        "AND c.snapshot_id=$3::uuid AND c.namespace=$4 AND c.job_id=$5::uuid AND c.input_hash=$6 AND c.result_hash=$7 AND c.artifact_sha256=$8",8,
        (const char *[]){t->workspace,t->project,mt_text(snapshot,"id"),mt_text(snapshot,"namespace"),mt_text(snapshot,"calculation_job_id"),
            mt_text(snapshot,"input_hash"),mt_text(snapshot,"result_hash"),mt_text(snapshot,"artifact_sha256")},t->error);
    if(status==BC_OK&&(!r||PQntuples(r)!=1))status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_CUSTODY_SNAPSHOT_BINDING");
    if(status==BC_OK) {
        size_t length=0;unsigned char *raw=PQunescapeBytea((const unsigned char *)PQgetvalue(r,0,0),&length);char hash[65];
        if(!raw||!length||length>MT_MANIFEST_BYTES)status=mt_fail(t->error,BC_INVALID_INPUT,"MAINTENANCE_CUSTODY_JOB_BYTES");
        if(status==BC_OK)status=bc_sha256(raw,length,hash,t->error);
        if(status==BC_OK&&strcmp(hash,mt_text(snapshot,"job_payload_sha256")))status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_CUSTODY_JOB_BINDING");
        PQfreemem(raw);
    }
    PQclear(r);yyjson_val *receipts=get(value,"receipts");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(receipts);i++) {
        yyjson_val *receipt=yyjson_arr_get(receipts,i),*record=get(receipt,"record"),*pin=get(receipt,"revision");char hash[65];
        bool whole=!strcmp(mt_text(receipt,"namespace"),"whole_life");
        status=bc_canonical_digest_ex(&bc_system_allocator,whole?BC_CANONICAL_WHOLE_LIFE:BC_CANONICAL_BASE,record,"record",MT_MANIFEST_BYTES,hash,t->error);
        if(status==BC_OK&&(strcmp(hash,mt_text(pin,"content_hash"))||strcmp(mt_text(record,"id"),mt_text(pin,"id"))||
            (get(record,"content_hash")&&strcmp(hash,mt_text(record,"content_hash")))))
            status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_CUSTODY_RECEIPT_HASH");
        if(status==BC_OK)status=typed_target(t,mt_text(receipt,"namespace"),mt_text(receipt,"kind"),pin,record);
    }
    yyjson_val *pins=get(value,"source_pins");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(pins);i++) {
        yyjson_val *pin=yyjson_arr_get(pins,i);status=typed_source(t,private_sources[4],mt_text(pin,"artifact_id"),mt_text(pin,"content_hash"),NULL,NULL);
    }
    return status;
}
static bool physical_pin(yyjson_val *left,yyjson_val *right) {
    return !strcmp(mt_text(left,"id"),mt_text(right,"id"))&&
           !strcmp(mt_text(left,"content_hash"),mt_text(right,"content_hash"));
}
static BcStatus physical_hash(Typed *t,yyjson_val *record,yyjson_val *pin) {
    char hash[65];BcStatus status=bc_canonical_digest_ex(&bc_system_allocator,BC_CANONICAL_BASE,record,
        "record",MT_PHYSICAL_DOCUMENT_BYTES,hash,t->error);
    if(status==BC_OK&&(strcmp(hash,mt_text(pin,"content_hash"))||strcmp(mt_text(record,"id"),mt_text(pin,"id"))||
        (get(record,"content_hash")&&strcmp(hash,mt_text(record,"content_hash")))))
        status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PHYSICAL_RECORD_HASH");
    return status;
}
static BcStatus physical_document(Typed *t,yyjson_val *value) {
    yyjson_val *index=get(value,"index"),*preview=get(index,"preview_revision"),*snapshots=get(index,"source_snapshot_refs");
    const char *keys[]={"id","workspace_id","project_id","created_at","created_by"};
    for(size_t i=0;i<sizeof(keys)/sizeof(keys[0]);i++)
        if(strcmp(mt_text(value,keys[i]),mt_text(index,keys[i])))
            return mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PHYSICAL_INDEX_BINDING");
    if(strcmp(mt_text(value,"id"),mt_text(preview,"id"))||strcmp(mt_text(index,"preview_hash"),mt_text(preview,"content_hash")))
        return mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PHYSICAL_INDEX_BINDING");
    BcStatus status=physical_hash(t,index,index);
    if(status==BC_OK)status=typed_target(t,"base","ChangePreview",preview,NULL);
    if(status==BC_OK)status=typed_target(t,"base","Project",get(index,"project_revision"),NULL);
    if(status==BC_OK)status=typed_target(t,"base","ScenarioRevision",get(index,"base_scenario_revision"),NULL);
    yyjson_val *profile=get(index,"methodology_profile_revision");PGresult *profile_row=NULL;
    if(status==BC_OK)profile_row=mt_query(t->connection,"SELECT 1 FROM (SELECT id FROM carbon.records "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND kind='MethodologyProfileRevision' "
        "AND id=$3::uuid AND content_hash=$4 UNION ALL SELECT id FROM carbon.library_records WHERE workspace_id=$1::uuid "
        "AND namespace='base' AND kind='MethodologyProfileRevision' AND id=$3::uuid AND content_hash=$4) p LIMIT 1",4,
        (const char *[]){t->workspace,t->project,mt_text(profile,"id"),mt_text(profile,"content_hash")},t->error);
    if(status==BC_OK&&(!profile_row||PQntuples(profile_row)!=1))status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PRIVATE_RECORD_REFERENCE");
    PQclear(profile_row);
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(snapshots);i++) {
        yyjson_val *snapshot=yyjson_arr_get(snapshots,i),*scenario=get(index,"base_scenario_revision");
        status=typed_target(t,"base","CalculationSnapshotIndex",snapshot,NULL);
        PGresult *row=status==BC_OK?mt_query(t->connection,"SELECT 1 FROM carbon.calculation_snapshots WHERE "
            "workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND snapshot_id=$3::uuid AND index_hash=$4 "
            "AND scenario_revision_id=$5::uuid AND scenario_hash=$6",6,(const char *[]){t->workspace,t->project,mt_text(snapshot,"id"),
            mt_text(snapshot,"content_hash"),mt_text(scenario,"id"),mt_text(scenario,"content_hash")},t->error):NULL;
        if(status==BC_OK&&(!row||PQntuples(row)!=1))status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PHYSICAL_SNAPSHOT_BINDING");
        PQclear(row);
    }
    const char *arrays[]={"flows","source_lines"},*hashes[]={"flow_choices_hash","source_line_choices_hash"},
               *counts[]={"flow_count","source_line_count"};
    for(size_t i=0;status==BC_OK&&i<2;i++) {
        yyjson_val *rows=get(value,arrays[i]);BcString encoded={0};char hash[65];uint64_t count=0;
        status=bc_canonical_encode_ex(&bc_system_allocator,BC_CANONICAL_BASE,rows,"",MT_PHYSICAL_DOCUMENT_BYTES,&encoded,t->error);
        if(status==BC_OK)status=bc_sha256(encoded.data,encoded.len,hash,t->error);
        bc_string_free(&encoded);
        if(status==BC_OK&&(strcmp(hash,mt_text(index,hashes[i]))||!mt_number(get(index,counts[i]),&count)||count!=yyjson_arr_size(rows)))
            status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PHYSICAL_ARRAY_HASH");
        for(size_t j=0;status==BC_OK&&j<yyjson_arr_size(rows);j++) {
            yyjson_val *choice=yyjson_arr_get(rows,j),*flow=get(choice,"flow"),*event=get(choice,"event");
            status=physical_hash(t,flow,i?flow:get(choice,"flow_revision"));
            if(status==BC_OK)status=physical_hash(t,event,event);
            if(status==BC_OK&&(strcmp(mt_text(flow,"workspace_id"),t->workspace)||strcmp(mt_text(event,"workspace_id"),t->workspace)||
                strcmp(mt_text(flow,"event_id"),mt_text(event,"id"))||strcmp(mt_text(flow,"scope_id"),mt_text(event,"physical_scope_id"))))
                status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PHYSICAL_CHOICE_BINDING");
            if(i&&status==BC_OK) {
                yyjson_val *line=get(choice,"line"),*snapshot=get(choice,"snapshot_index_revision");bool found=false;
                for(size_t k=0;k<yyjson_arr_size(snapshots);k++)if(physical_pin(snapshot,yyjson_arr_get(snapshots,k)))found=true;
                status=physical_hash(t,line,get(choice,"line_revision"));
                if(status==BC_OK&&(!found||strcmp(mt_text(line,"workspace_id"),t->workspace)||
                    strcmp(mt_text(line,"physical_flow_id"),mt_text(flow,"id"))||strcmp(mt_text(line,"event_id"),mt_text(event,"id"))||
                    strcmp(mt_text(line,"scope_id"),mt_text(flow,"scope_id"))))
                    status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_PHYSICAL_CHOICE_BINDING");
            }
        }
    }
    return status;
}
static BcStatus review_batch_edge(Typed *t,const char *kind,const char *id,const char *hash,
                                  const char *relation,const char *target_kind,yyjson_val *target) {
    PGresult *rows=mt_query(t->connection,"SELECT 1 FROM carbon.record_edges WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND source_namespace='base' AND source_kind=$3 AND source_id=$4::uuid "
        "AND source_hash=$5 AND relation=$6 AND target_namespace='base' AND target_kind=$7 "
        "AND target_id=$8::uuid AND target_hash=$9",9,(const char *[]){t->workspace,t->project,kind,id,
            hash,relation,target_kind,mt_text(target,"id"),mt_text(target,"content_hash")},t->error);
    BcStatus status=rows&&PQntuples(rows)==1?BC_OK:rows?
        mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_REVIEW_BATCH_EDGE"):t->error?t->error->status:BC_STORAGE_FAILURE;
    PQclear(rows);return status;
}
static BcStatus review_batch_document(Typed *t,yyjson_val *value) {
    const char *const parent_fields[]={"project_revision","scenario_revision"},
        *const parent_kinds[]={"Project","ScenarioRevision"};
    BcStatus status=BC_OK;
    for(size_t i=0;status==BC_OK&&i<2;i++) {
        yyjson_val *pin=get(value,parent_fields[i]);if(yyjson_is_null(pin))continue;
        status=companion_target(t,"base",parent_kinds[i],pin);
        if(status==BC_OK)status=review_batch_edge(t,t->kind,t->id,mt_text(value,"content_hash"),
            i?"scenario":"project",parent_kinds[i],pin);
    }
    const char *types[]={"evidence_anchor","quantity_observation","impact_observation","mapping_decision","methodology_profile_revision"},
        *kinds[]={"Evidence","QuantityObservation","ImpactObservation","MappingDecision","MethodologyProfileRevision"},
        *scopes[]={"evidence_anchor","quantity_value","impact_value","mapping","methodology_profile"};
    const char *type=NULL,*subjects[200];size_t used=0;
    yyjson_arr_iter iterator=yyjson_arr_iter_with(get(value,"items"));yyjson_val *item;
    while(status==BC_OK&&(item=yyjson_arr_iter_next(&iterator))) {
        yyjson_val *decision=get(item,"review_decision"),*pin=get(item,"review_revision"),*subject=get(decision,"subject_revision");
        const char *subject_id=mt_text(decision,"subject_id"),*subject_type=mt_text(decision,"subject_type"),*kind=NULL,*scope=NULL;
        if(type&&strcmp(type,subject_type))return mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_REVIEW_BATCH_BINDING");
        type=subject_type;
        for(size_t i=0;i<5;i++)if(!strcmp(types[i],type)){kind=kinds[i];scope=scopes[i];}
        if(!kind||used==200)return mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_REVIEW_BATCH_BINDING");
        for(size_t i=0;i<used;i++)if(!strcmp(subjects[i],subject_id))return mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_REVIEW_BATCH_BINDING");
        subjects[used++]=subject_id;char hash[65];
        status=bc_canonical_digest_ex(&bc_system_allocator,BC_CANONICAL_BASE,decision,"record",MT_MANIFEST_BYTES,hash,t->error);
        if(status==BC_OK&&(strcmp(hash,mt_text(pin,"content_hash"))||strcmp(mt_text(decision,"id"),mt_text(pin,"id"))||
            strcmp(mt_text(decision,"workspace_id"),t->workspace)||strcmp(subject_id,mt_text(subject,"id"))||
            strcmp(mt_text(decision,"subject_content_hash"),mt_text(subject,"content_hash"))||
            strcmp(mt_text(decision,"interpreted_value_hash"),mt_text(subject,"content_hash"))||
            strcmp(scope,mt_text(decision,"approval_scope"))))status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_REVIEW_BATCH_BINDING");
        if(status==BC_OK)status=companion_target(t,"base","ReviewDecision",pin);
        if(status==BC_OK)status=companion_embedded(t,"base","ReviewDecision",decision);
        if(status==BC_OK)status=review_batch_edge(t,t->kind,t->id,mt_text(value,"content_hash"),"review","ReviewDecision",pin);
        if(status==BC_OK)status=companion_target(t,"base",kind,subject);
        if(status==BC_OK)status=review_batch_edge(t,"ReviewDecision",mt_text(pin,"id"),hash,"subject",kind,subject);
    }
    return status;
}
static BcStatus private_record(Typed *t,const PrivateRecord *type,yyjson_val *v) {
    BcStatus status=BC_OK;
    if(type->family)status=bc_schema_validate_ex(t->schemas,type->family,type->definition,v,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,t->error);
    if(status!=BC_OK)return status;
    if(!strcmp(type->kind,"SourceRetrievalReceipt")) {
        yyjson_val *retrieval=get(v,"retrieval");
        if(strcmp(mt_text(v,"id"),mt_text(v,"source_document_id"))||strcmp(mt_text(v,"source_content_hash"),mt_text(retrieval,"sha256")))
            return mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_SOURCE_RECEIPT_BINDING");
        return typed_source(t,private_sources[0],mt_text(v,"source_document_id"),mt_text(v,"source_content_hash"),get(retrieval,"byte_length"),mt_text(retrieval,"media_type"));
    }
    if(!strcmp(type->kind,"InventoryDeclarationReceipt")) {
        yyjson_val *source=get(v,"source");return typed_source(t,private_sources[1],mt_text(source,"artifact_id"),mt_text(source,"content_hash"),get(source,"byte_length"),mt_text(source,"media_type"));
    }
    if(!strcmp(type->kind,"EpdSourceSet"))return representations(t,v,private_sources[2]);
    if(!strcmp(type->kind,"EpdSourceCapture")) {
        yyjson_val *facts=get(v,"facts");
        for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(facts);i++)status=representations(t,get(yyjson_arr_get(facts,i),"source_set"),private_sources[3]);
    }
    if(!strcmp(type->kind,"SnapshotApprovalCustody"))return custody_document(t,v);
    if(!strcmp(type->kind,"PhysicalPreviewDetails"))return physical_document(t,v);
    if(!strcmp(type->kind,"TransportAllocationViewDetails"))return transport_document(t,v);
    if(!strcmp(type->kind,"OperationalEnergySnapshotCapture"))return operational_document(t,v);
    if(!strcmp(type->kind,"PvNumericSnapshotCapture"))return pv_numeric_document(t,v);
    if(!strcmp(type->kind,"DeclaredMaintenanceBinding"))return declared_binding_document(t,v);
    if(!strcmp(type->kind,"DeclaredMaintenanceCapture"))return declared_capture_document(t,v);
    if(!strcmp(type->kind,"AverageReplacementSourceAnchor"))return average_anchor_document(t,v);
    if(!strcmp(type->kind,"AverageReplacementModelRevision"))return average_model_document(t,v);
    if(!strcmp(type->kind,"AverageReplacementCandidate"))return average_candidate_document(t,v);
    if(!strcmp(type->kind,"AverageReplacementBinding"))return average_binding_document(t,v);
    if(!strcmp(type->kind,"AverageReplacementSnapshotCapture"))return average_capture_document(t,v);
    const char *average_v2=average_v2_definition(type->kind),*water=water_definition(type->kind);
    if(average_v2)return average_v2_document(t,average_v2,v);
    if(water)return water_document(t,water,v);
    if(!strcmp(type->kind,"ReviewBatchReceipt"))return review_batch_document(t,v);
    if(!strcmp(type->kind,"ReportPublicationIndex")) {
        yyjson_val *descriptor=get(v,"approval_custody_artifact");
        if(descriptor) {
            status=bc_schema_validate(t->schemas,"export_rt","ArtifactRef",descriptor,t->error);
            if(status==BC_OK&&strcmp(mt_text(get(descriptor,"document_revision"),"id"),mt_text(v,"snapshot_id")))
                status=mt_fail(t->error,BC_CONFLICT,"MAINTENANCE_CUSTODY_REPORT_BINDING");
            if(status==BC_OK)status=typed_target(t,"base","SnapshotApprovalCustody",get(descriptor,"document_revision"),NULL);
            if(status==BC_OK)status=typed_source(t,private_sources[5],mt_text(descriptor,"artifact_id"),mt_text(descriptor,"sha256"),get(descriptor,"byte_length"),mt_text(descriptor,"media_type"));
        }
    }
    return status;
}
static BcStatus private_references(PGconn *c,yyjson_mut_doc *doc,yyjson_mut_val *array,BcError *e) {
    PGresult *r=mt_query(c,"SELECT workspace_id::text,project_id::text,kind,id::text,content_hash,raw_bytes FROM carbon.records "
        "WHERE namespace='base' AND kind IN('SourceRetrievalReceipt','InventoryDeclarationReceipt','EpdSourceSet','EpdSourceSetReview',"
        "'EpdProgrammeStatus','EpdSourceCapture','SnapshotApprovalCustody','PhysicalPreviewDetails',"
        "'TransportAllocationViewDetails','OperationalEnergySnapshotCapture','PvNumericSnapshotCapture','DeclaredMaintenanceBinding',"
        "'DeclaredMaintenanceCapture','AverageReplacementSourceAnchor','AverageReplacementModelRevision',"
        "'AverageReplacementCandidate','AverageReplacementBinding','AverageReplacementSnapshotCapture',"
        "'AverageReplacementSourcePlanV2','AverageReplacementSourceAnchorV2','AverageReplacementRslWitnessV2',"
        "'AverageReplacementFactorModelV2','AverageReplacementCandidateV2','AverageReplacementBindingV2',"
        "'AverageReplacementSnapshotCaptureIndexV2','WaterCycleModelRevision','WaterCycleBinding','WaterCycleSnapshotCapture','ReviewBatchReceipt',"
        "'ReportPublicationIndex') ORDER BY workspace_id,project_id,kind COLLATE \"C\",id,content_hash LIMIT 100001",0,NULL,e);
    if(!r)return e?e->status:BC_STORAGE_FAILURE;
    BcStatus status=PQntuples(r)>100000?mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_PRIVATE_RECORD_LIMIT"):BC_OK;
    BcSchemaRegistry *schemas=NULL;if(status==BC_OK&&PQntuples(r)>0)status=bc_schema_registry_create(&bc_system_allocator,&schemas,e);
    CompanionMemo memo={0};
    for(int i=0;status==BC_OK&&i<PQntuples(r);i++) {
        Typed t={.connection=c,.schemas=schemas,.doc=doc,.array=array,.workspace=PQgetvalue(r,i,0),
            .project=PQgetvalue(r,i,1),.kind=PQgetvalue(r,i,2),.id=PQgetvalue(r,i,3),.error=e};
        if(average_v2_definition(t.kind)||water_definition(t.kind)||!strcmp(t.kind,"ReviewBatchReceipt"))t.memo=&memo;
        const PrivateRecord *type=NULL;
        for(size_t j=0;j<sizeof(private_records)/sizeof(private_records[0]);j++)if(!strcmp(t.kind,private_records[j].kind))type=&private_records[j];
        size_t byte_limit=!strcmp(t.kind,"PhysicalPreviewDetails")?MT_PHYSICAL_DOCUMENT_BYTES:MT_MANIFEST_BYTES;
        BcJson record={0};status=typed_json_limit(r,i,5,byte_limit,&record,e);yyjson_val *v=yyjson_doc_get_root(record.doc);char hash[65];
        if(status==BC_OK&&(!type||strcmp(mt_text(v,"id"),t.id)||strcmp(mt_text(v,"workspace_id"),t.workspace)||strcmp(mt_text(v,"project_id"),t.project)))
            status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_PRIVATE_RECORD_SCOPE");
        if(status==BC_OK)status=bc_canonical_digest_ex(&bc_system_allocator,BC_CANONICAL_BASE,v,"record",byte_limit,hash,e);
        if(status==BC_OK&&(strcmp(hash,PQgetvalue(r,i,4))||strcmp(hash,mt_text(v,"content_hash"))))status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_PRIVATE_RECORD_HASH");
        if(status==BC_OK)status=private_record(&t,type,v);
        bc_json_free(&record);
    }
    companion_memo_free(&memo);bc_schema_registry_free(schemas);PQclear(r);return status;
}
/* Queue metadata is server-authored and bounded independently of the actual
 * <=2 MiB selector artifact. Read it in finite pages, without a JSONB cast or
 * treating arbitrary MIME/JSON strings as authority. Every recognized exact
 * descriptor must retain the real job-source tuple as well as FS metadata. */
static BcStatus average_v2_job_references(PGconn *c,yyjson_mut_doc *doc,yyjson_mut_val *array,BcError *e) {
    char workspace[37]="",project[37]="",job[37]="";size_t scanned=0;BcStatus status=BC_OK;
    BcSchemaRegistry *schemas=NULL;
    for(bool more=true;more&&status==BC_OK;) {
        PGresult *rows=mt_query(c,"SELECT i.workspace_id::text,i.project_id::text,i.job_id::text,"
            "i.input_hash,j.input_hash,i.input_sha256,i.input_length::text,CASE WHEN octet_length(j.payload)<=65536 "
            "THEN j.payload ELSE NULL END FROM carbon.calculation_job_inputs i JOIN carbon.jobs j "
            "ON(j.workspace_id,j.project_id,j.id)=(i.workspace_id,i.project_id,i.job_id) "
            "WHERE ($1='' OR (i.workspace_id,i.project_id,i.job_id)>(NULLIF($1,'')::uuid,NULLIF($2,'')::uuid,NULLIF($3,'')::uuid)) "
            "ORDER BY i.workspace_id,i.project_id,i.job_id LIMIT 200",3,(const char *[]){workspace,project,job},e);
        if(!rows){status=e?e->status:BC_STORAGE_FAILURE;break;}
        int count=PQntuples(rows);more=count==200;
        for(int i=0;i<count&&status==BC_OK;i++) {
            if(++scanned>100000){status=mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_REPLAY_LIMIT");break;}
            BcJson payload={0};status=typed_json_limit(rows,i,7,65536,&payload,e);
            yyjson_val *root=yyjson_doc_get_root(payload.doc),*metadata=get(root,"metadata"),
                *descriptor=get(metadata,"average_replacement_bindings_v2");
            if(status==BC_OK&&descriptor) {
                if(!schemas)status=bc_schema_registry_create(&bc_system_allocator,&schemas,e);
                if(status==BC_OK)status=bc_schema_validate(schemas,"average_v2_rt","SourceArtifact",descriptor,e);
                uint64_t source_length=0,input_length=0,payload_length=0;
                if(status==BC_OK&&(!mt_number(get(descriptor,"byte_length"),&source_length)||!source_length||source_length>2097152||
                    strcmp(mt_text(descriptor,"media_type"),"application/vnd.building-carbon.average-binding-selection+json")||
                    strcmp(mt_text(metadata,"job_id"),PQgetvalue(rows,i,2))||strcmp(PQgetvalue(rows,i,3),PQgetvalue(rows,i,4))||
                    strcmp(mt_text(root,"input_sha256"),PQgetvalue(rows,i,5))||!mt_u64(PQgetvalue(rows,i,6),&input_length)||
                    !mt_number(get(root,"input_length"),&payload_length)||input_length!=payload_length))
                    status=mt_fail(e,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_SELECTOR_BINDING");
                Typed t={.connection=c,.schemas=schemas,.doc=doc,.array=array,.workspace=PQgetvalue(rows,i,0),
                    .project=PQgetvalue(rows,i,1),.kind="calculation_job_inputs",.id=PQgetvalue(rows,i,2),.error=e};
                if(status==BC_OK)status=average_v2_artifact(&t,"calculation_job_sources.average_v2_selection",descriptor);
                PGresult *source=status==BC_OK?mt_query(c,"SELECT 1 FROM carbon.calculation_job_sources "
                    "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND job_id=$3::uuid "
                    "AND artifact_id=$4::uuid AND sha256=$5",5,(const char *[]){t.workspace,t.project,t.id,
                        mt_text(descriptor,"artifact_id"),mt_text(descriptor,"sha256")},e):NULL;
                if(status==BC_OK&&(!source||PQntuples(source)!=1))status=source?
                    mt_fail(e,BC_CONFLICT,"MAINTENANCE_AVERAGE_V2_SELECTOR_SOURCE"):e?e->status:BC_STORAGE_FAILURE;
                PQclear(source);
            }
            bc_json_free(&payload);
        }
        if(status==BC_OK&&count) {
            (void)snprintf(workspace,sizeof(workspace),"%s",PQgetvalue(rows,count-1,0));
            (void)snprintf(project,sizeof(project),"%s",PQgetvalue(rows,count-1,1));
            (void)snprintf(job,sizeof(job),"%s",PQgetvalue(rows,count-1,2));
        }
        PQclear(rows);
    }
    bc_schema_registry_free(schemas);return status;
}
