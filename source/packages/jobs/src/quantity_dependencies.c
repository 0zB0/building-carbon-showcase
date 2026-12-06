#include "quantity_internal.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static yyjson_val *get(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static int compare_text(const void *a,const void *b){return strcmp(*(const char *const*)a,*(const char *const*)b);}
typedef struct {const char *key;yyjson_val *entry;} Entry;
static int compare_entry(const void *a,const void *b){return strcmp(((const Entry*)a)->key,((const Entry*)b)->key);}
static bool item_id(yyjson_val *v){return yyjson_is_str(v) && yyjson_get_len(v)>0 && yyjson_get_len(v)<=65536 && !memchr(yyjson_get_str(v),0,yyjson_get_len(v));}
static BcStatus null_array(BcAllocator *a,BcJson *out,BcError *e){return bc_json_parse(a,"[]",2,NULL,out,e);}
BcStatus jobs_removed_targets(BcAllocator *a,yyjson_val *previous,yyjson_val *removed,BcJson *out,BcError *e) {
    *out=(BcJson){0};size_t n=yyjson_arr_size(removed),count=yyjson_arr_size(get(previous,"entries"));
    if(!yyjson_is_arr(removed) || n>50000 || count>50000)return jobs_error(e,BC_RESOURCE_LIMIT,"REMOVAL_TARGET_LIMIT");
    if(!n)return null_array(a,out,e);
    if(!yyjson_is_obj(previous))return jobs_error(e,BC_INVALID_INPUT,"REMOVAL_PREVIOUS_REQUIRED");
    Entry *entries=bc_alloc(a,(count?count:1)*sizeof(*entries));if(!entries)return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_arr_iter it=yyjson_arr_iter_with(get(previous,"entries"));yyjson_val *entry;size_t i=0;BcStatus status=BC_OK;
    while((entry=yyjson_arr_iter_next(&it))) {
        if(!item_id(get(entry,"source_item_id"))){status=jobs_error(e,BC_INVALID_INPUT,"REMOVAL_SOURCE_ID");break;}
        entries[i++]=(Entry){jobs_text(entry,"source_item_id"),entry};
    }
    qsort(entries,i,sizeof(*entries),compare_entry);for(size_t k=1;k<i;++k)if(!strcmp(entries[k-1].key,entries[k].key))status=jobs_error(e,BC_INVALID_INPUT,"REMOVAL_PREVIOUS_DUPLICATE");
    yyjson_mut_doc *d=status==BC_OK?jobs_document(a):NULL;yyjson_mut_val *array=d?yyjson_mut_arr(d):NULL;
    if(status==BC_OK && !array)status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    it=yyjson_arr_iter_with(removed);yyjson_val *key;
    while(status==BC_OK && (key=yyjson_arr_iter_next(&it))) {
        if(!item_id(key)){status=jobs_error(e,BC_INVALID_INPUT,"REMOVAL_SOURCE_ID");break;}
        Entry sought={yyjson_get_str(key),NULL},*found=bsearch(&sought,entries,i,sizeof(*entries),compare_entry);
        if(!found){status=jobs_error(e,BC_INVALID_INPUT,"REMOVAL_NOT_IN_PREVIOUS");break;}
        yyjson_val *mu=get(found->entry,"material_use_revision_ref"),*q=get(found->entry,"quantity_observation_ref");
        if(!jobs_id(jobs_text(mu,"id")) || !jobs_hash(jobs_text(mu,"content_hash")) || !jobs_id(jobs_text(q,"id")) || !jobs_hash(jobs_text(q,"content_hash"))){status=jobs_error(e,BC_INVALID_INPUT,"REMOVAL_TARGET_PIN");break;}
        yyjson_mut_val *v=yyjson_mut_obj(d);bool ok=v && jobs_string(d,v,"source_item_id",yyjson_get_str(key)) && jobs_string(d,v,"mu_id",jobs_text(mu,"id")) && jobs_string(d,v,"mu_hash",jobs_text(mu,"content_hash")) &&
            jobs_string(d,v,"q_id",jobs_text(q,"id")) && jobs_string(d,v,"q_hash",jobs_text(q,"content_hash")) && yyjson_mut_arr_append(array,v);
        if(!ok)status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    }
    if(status==BC_OK)status=jobs_freeze(a,d,array,16u*1024u*1024u,out,e);
    yyjson_mut_doc_free(d);bc_free(a,entries);return status;
}
BcStatus jobs_removed_dependencies(BcStore *s,const char *project,yyjson_val *targets,BcJson *out,BcError *e) {
    *out=(BcJson){0};if(!s || !s->authorized || !s->in_transaction || !jobs_id(project) || !yyjson_is_arr(targets) || yyjson_arr_size(targets)>50000)return jobs_error(e,BC_INVALID_INPUT,"DEPENDENCY_LOOKUP_ARGUMENT");
    if(!yyjson_arr_size(targets))return null_array(s->allocator,out,e);
    BcString bytes={0};BcStatus status=jobs_bytes(s->allocator,targets,&bytes,e);const char *p[]={s->workspace,project,bytes.data};PGresult *r=NULL;
    if(status==BC_OK && bytes.len>16u*1024u*1024u)status=jobs_error(e,BC_RESOURCE_LIMIT,"REMOVAL_TARGET_LIMIT");
    const char *prefix="WITH RECURSIVE targets AS (SELECT * FROM jsonb_to_recordset($3::jsonb) AS t(source_item_id text,mu_id uuid,mu_hash text,q_id uuid,q_hash text)), target_refs AS (SELECT source_item_id,'MaterialUseRevision'::text AS kind,mu_id AS id,mu_hash AS content_hash FROM targets UNION ALL SELECT source_item_id,'QuantityObservation',q_id,q_hash FROM targets) ";
    char check[2048];int written=snprintf(check,sizeof(check),"%s SELECT count(*) FROM targets t WHERE NOT EXISTS(SELECT 1 FROM carbon.records r WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='base' AND r.kind='MaterialUseRevision' AND r.id=t.mu_id AND r.content_hash=t.mu_hash) OR NOT EXISTS(SELECT 1 FROM carbon.records r WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='base' AND r.kind='QuantityObservation' AND r.id=t.q_id AND r.content_hash=t.q_hash)",prefix);
    if(written<0 || (size_t)written>=sizeof(check))status=jobs_error(e,BC_INTERNAL_ERROR,"DEPENDENCY_QUERY_LIMIT");
    if(status==BC_OK)status=jobs_sql(s,check,3,p,NULL,NULL,&r,e);
    if(status==BC_OK && (PQntuples(r)!=1 || strcmp(PQgetvalue(r,0,0),"0")))status=jobs_error(e,BC_INVALID_INPUT,"REMOVAL_TARGET_NOT_SCOPED");
    PQclear(r);r=NULL;
    const char *walk=
        ", roots AS(SELECT h.namespace,h.record_kind AS kind,h.record_id AS id,h.content_hash,h.slot_kind FROM carbon.heads h "
        "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND (h.slot_kind='scenario' OR h.slot_kind LIKE 'resource.%' OR "
        "h.record_kind IN('MappingDecision','QuantitySelection','LifecyclePlan','LifecycleEvent'))), "
        "active(root_namespace,root_kind,root_id,root_hash,root_slot,namespace,kind,id,content_hash) AS("
        "SELECT namespace,kind,id,content_hash,slot_kind,namespace,kind,id,content_hash FROM roots UNION "
        "SELECT a.root_namespace,a.root_kind,a.root_id,a.root_hash,a.root_slot,e.target_namespace,e.target_kind,e.target_id,e.target_hash "
        "FROM active a JOIN carbon.record_edges e ON(e.source_namespace,e.source_kind,e.source_id,e.source_hash)=(a.namespace,a.kind,a.id,a.content_hash) "
        "WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid) "
        "SELECT DISTINCT t.source_item_id COLLATE \"C\" AS source_item_id,a.root_namespace,a.root_id::text,a.root_hash,CASE WHEN a.root_kind='ScenarioRevision' THEN 'scenario' "
        "WHEN a.kind='MappingDecision' THEN 'mapping' WHEN a.kind='QuantitySelection' THEN 'quantity_selection' ELSE 'lifecycle' END AS dependency_kind, "
        "CASE WHEN a.root_kind='ScenarioRevision' THEN 'historical_pin_preserved' ELSE 'unresolved' END AS resolution "
        "FROM active a JOIN carbon.record_edges e ON(e.source_namespace,e.source_kind,e.source_id,e.source_hash)=(a.namespace,a.kind,a.id,a.content_hash) "
        "AND e.workspace_id=$1::uuid AND e.project_id=$2::uuid JOIN target_refs t ON e.target_namespace='base' AND "
        "e.target_kind=t.kind AND e.target_id=t.id AND e.target_hash=t.content_hash "
        "WHERE a.root_kind='ScenarioRevision' OR a.kind IN('MappingDecision','QuantitySelection','LifecyclePlan','LifecycleEvent') "
        "ORDER BY 1,2,3,4,5,6 LIMIT 10001";
    char sql[6144];written=snprintf(sql,sizeof(sql),"%s%s",prefix,walk);if(written<0 || (size_t)written>=sizeof(sql))status=jobs_error(e,BC_INTERNAL_ERROR,"DEPENDENCY_QUERY_LIMIT");
    if(status==BC_OK)status=jobs_sql(s,sql,3,p,NULL,NULL,&r,e);
    if(status==BC_OK && PQntuples(r)>10000)status=jobs_error(e,BC_RESOURCE_LIMIT,"DEPENDENCY_DIAGNOSTIC_LIMIT");
    yyjson_mut_doc *d=status==BC_OK?jobs_document(s->allocator):NULL;yyjson_mut_val *array=d?yyjson_mut_arr(d):NULL;
    if(status==BC_OK && !array)status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    for(int row=0;status==BC_OK && row<PQntuples(r);++row) {
        const char *ns=PQgetvalue(r,row,1);if(strcmp(ns,"base")){status=jobs_error(e,BC_CAPABILITY_UNAVAILABLE,"DEPENDENCY_NAMESPACE_UNSUPPORTED");break;}
        yyjson_mut_val *v=yyjson_mut_obj(d),*pin=yyjson_mut_obj(d);bool preserved=!strcmp(PQgetvalue(r,row,5),"historical_pin_preserved");
        bool ok=v && pin && jobs_string(d,v,"source_item_id",PQgetvalue(r,row,0)) && jobs_string(d,v,"dependent_namespace",ns) && jobs_string(d,pin,"id",PQgetvalue(r,row,2)) &&
            jobs_string(d,pin,"content_hash",PQgetvalue(r,row,3)) && yyjson_mut_obj_add_val(d,v,"dependent_revision_ref",pin) && jobs_string(d,v,"kind",PQgetvalue(r,row,4)) &&
            jobs_string(d,v,"resolution",PQgetvalue(r,row,5)) && jobs_string(d,v,"detail",preserved?"Immutable scenario remains pinned to its historical records.":"Current dependent resource still refers to the removed inventory row.") && yyjson_mut_arr_append(array,v);
        if(!ok)status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    }
    if(status==BC_OK)status=jobs_freeze(s->allocator,d,array,16u*1024u*1024u,out,e);
    yyjson_mut_doc_free(d);PQclear(r);bc_string_free(&bytes);return status;
}
BcStatus bc_jobs_quantity_dependencies(BcStore *s,const char *project,yyjson_val *previous,yyjson_val *uploaded,const char *mode,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    if(!s || !s->authorized || !s->in_transaction || !out || !jobs_id(project) || !mode || !yyjson_is_arr(uploaded) || yyjson_arr_size(uploaded)>50000)return jobs_error(e,BC_INVALID_INPUT,"DEPENDENCY_LOOKUP_ARGUMENT");
    if(strcmp(mode,"create_new") && strcmp(mode,"merge") && strcmp(mode,"replace"))return jobs_error(e,BC_INVALID_INPUT,"IMPORT_MODE_UNSUPPORTED");
    if(yyjson_is_null(previous) || !previous)return !strcmp(mode,"create_new")?null_array(s->allocator,out,e):jobs_error(e,BC_INVALID_INPUT,"PREVIOUS_INVENTORY_REQUIRED");
    if(!strcmp(mode,"create_new") || strcmp(jobs_text(previous,"workspace_id"),s->workspace) || strcmp(jobs_text(previous,"project_id"),project))return jobs_error(e,BC_INVALID_INPUT,"PREVIOUS_INVENTORY_SCOPE");
    char hash[65];BcStatus status=bc_quantity_hash(s->allocator,previous,"content_hash",hash,e);
    if(status==BC_OK && strcmp(hash,jobs_text(previous,"content_hash")))status=jobs_error(e,BC_INVALID_INPUT,"PREVIOUS_INVENTORY_HASH");
    if(status==BC_OK && !jobs_id(jobs_text(previous,"id")))status=jobs_error(e,BC_INVALID_INPUT,"PREVIOUS_INVENTORY_ID");
    if(status==BC_OK) {
        const char *p[]={s->workspace,project,jobs_text(previous,"id"),hash};PGresult *r=NULL;
        status=jobs_sql(s,"SELECT 1 FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='quantity' AND kind='InventoryRevision' AND id=$3::uuid AND content_hash=$4",4,p,NULL,NULL,&r,e);
        if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_INVALID_INPUT,"PREVIOUS_INVENTORY_NOT_SCOPED");
        PQclear(r);
    }
    if(status!=BC_OK)return status;
    size_t count=yyjson_arr_size(uploaded);const char **keys=bc_alloc(s->allocator,(count?count:1)*sizeof(*keys));if(!keys)return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_arr_iter it=yyjson_arr_iter_with(uploaded);yyjson_val *row;size_t n=0;
    while((row=yyjson_arr_iter_next(&it))) {yyjson_val *source=get(row,"source_row");if(!source)source=row;yyjson_val *key=get(source,"source_item_id");if(!item_id(key)){status=jobs_error(e,BC_INVALID_INPUT,"CSV_SOURCE_ITEM_ID");break;}keys[n++]=yyjson_get_str(key);}
    qsort(keys,n,sizeof(*keys),compare_text);for(size_t i=1;i<n;++i)if(!strcmp(keys[i-1],keys[i]))status=jobs_error(e,BC_INVALID_INPUT,"DUPLICATE_ROW_ID");
    yyjson_mut_doc *d=status==BC_OK?jobs_document(s->allocator):NULL;yyjson_mut_val *removed=d?yyjson_mut_arr(d):NULL;BcJson removed_json={0},targets={0};
    if(status==BC_OK && !removed)status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(!strcmp(mode,"replace")) {
        it=yyjson_arr_iter_with(get(previous,"entries"));while(status==BC_OK && (row=yyjson_arr_iter_next(&it))) {
            const char *key=jobs_text(row,"source_item_id");if(!bsearch(&key,keys,n,sizeof(*keys),compare_text) && !yyjson_mut_arr_add_strcpy(d,removed,key))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        }
    }
    if(status==BC_OK)status=jobs_freeze(s->allocator,d,removed,16u*1024u*1024u,&removed_json,e);
    if(status==BC_OK)status=jobs_removed_targets(s->allocator,previous,yyjson_doc_get_root(removed_json.doc),&targets,e);
    if(status==BC_OK)status=jobs_removed_dependencies(s,project,yyjson_doc_get_root(targets.doc),out,e);
    bc_json_free(&removed_json);bc_json_free(&targets);yyjson_mut_doc_free(d);bc_free(s->allocator,keys);return status;
}
