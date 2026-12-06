#include "internal.h"
#include <string.h>
static yyjson_val *get(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
BcStatus bc_jobs_inventory_slot(BcStore *s,BcSchemaRegistry *schemas,const char *project,const char *inventory,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    if(!s || !s->authorized || !schemas || !out || !jobs_id(project) || !jobs_id(inventory))return jobs_error(e,BC_INVALID_INPUT,"INVENTORY_SLOT_ARGUMENT");
    BcSlot definition_slot={"quantity","inventory_definition",inventory};BcString definition_bytes={0};BcJson definition={0};
    BcStatus status=bc_store_head_get(s,project,&definition_slot,&definition_bytes,e);
    if(status==BC_OK)status=bc_json_parse(s->allocator,definition_bytes.data,definition_bytes.len,NULL,&definition,e);
    yyjson_val *v=yyjson_doc_get_root(definition.doc);char hash[65];
    if(status==BC_OK)status=bc_quantity_hash(s->allocator,v,"content_hash",hash,e);
    if(status==BC_OK && (yyjson_obj_size(v)!=9 || strcmp(jobs_text(v,"id"),inventory) || strcmp(jobs_text(v,"workspace_id"),s->workspace) ||
        strcmp(jobs_text(v,"project_id"),project) || !jobs_id(jobs_text(v,"dataset_id")) || strcmp(jobs_text(v,"content_hash"),hash)))status=jobs_error(e,BC_STORAGE_FAILURE,"INVENTORY_DEFINITION_INVALID");
    yyjson_mut_doc *d=status==BC_OK?jobs_document(s->allocator):NULL;yyjson_mut_val *root=d?yyjson_mut_obj(d):NULL;
    if(status==BC_OK && (!d || !root))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK) {
        const char *fields[]={"dataset_id","workspace_id","project_id","display_name","physical_scope_description"};bool ok=jobs_string(d,root,"source_inventory_id",inventory);
        for(size_t i=0;i<sizeof(fields)/sizeof(fields[0]);++i)ok=ok && jobs_copy(d,root,fields[i],get(v,fields[i]));
        if(!ok)status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    }
    const char *p[]={s->workspace,project,inventory,jobs_text(v,"dataset_id")};PGresult *r=NULL;
    if(status==BC_OK)status=jobs_sql(s,"SELECT namespace,slot_kind,record_kind,record_id::text,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND ((namespace='quantity' AND slot_kind='inventory' AND slot_id=$3::uuid) OR(namespace='base' AND slot_kind='dataset' AND slot_id=$4::uuid)) ORDER BY namespace",4,p,NULL,NULL,&r,e);
    if(status==BC_OK && PQntuples(r)!=0 && PQntuples(r)!=2)status=jobs_error(e,BC_STORAGE_FAILURE,"INVENTORY_DATASET_HEAD_PAIR");
    if(status==BC_OK) {
        bool ok=true;
        if(!PQntuples(r))ok=yyjson_mut_obj_add_null(d,root,"current_inventory_revision_ref") && yyjson_mut_obj_add_null(d,root,"current_dataset_revision_ref");
        else for(int i=0;i<2;++i) {
            bool inv=!strcmp(PQgetvalue(r,i,0),"quantity");yyjson_mut_val *pin=yyjson_mut_obj(d);
            if(strcmp(PQgetvalue(r,i,2),inv?"InventoryRevision":"DatasetManifest")){status=jobs_error(e,BC_STORAGE_FAILURE,"INVENTORY_HEAD_KIND");break;}
            ok=ok && pin && jobs_string(d,pin,"id",PQgetvalue(r,i,3)) && jobs_string(d,pin,"content_hash",PQgetvalue(r,i,4)) && yyjson_mut_obj_add_val(d,root,inv?"current_inventory_revision_ref":"current_dataset_revision_ref",pin);
        }
        if(status==BC_OK)status=ok?jobs_freeze(s->allocator,d,root,65536,out,e):jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(status==BC_OK)status=bc_quantity_hash(s->allocator,yyjson_doc_get_root(out->doc),NULL,hash,e);
        if(status==BC_OK && !jobs_string(d,root,"slot_etag",hash))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(status==BC_OK){bc_json_free(out);status=jobs_freeze(s->allocator,d,root,65536,out,e);}
        if(status==BC_OK)status=bc_schema_validate(schemas,"quantity","InventorySlot",yyjson_doc_get_root(out->doc),e);
    }
    PQclear(r);yyjson_mut_doc_free(d);bc_json_free(&definition);bc_string_free(&definition_bytes);
    if(status!=BC_OK)bc_json_free(out);
    return status;
}
