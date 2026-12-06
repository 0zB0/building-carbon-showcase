#include "quantity_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

BcStatus bc_jobs_quantity_bundle(BcAllocator *a,const BcQuantityJobInput *input,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    if(!a || !input || !out || !jobs_hash(input->source.sha256) || !input->source.byte_length || input->source.byte_length>10u*1024u*1024u)return jobs_error(e,BC_INVALID_INPUT,"QUANTITY_JOB_INPUT");
    yyjson_mut_doc *d=jobs_document(a);if(!d)return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_val *v=yyjson_mut_obj(d),*source=yyjson_mut_obj(d),*metadata=yyjson_mut_obj(d);const BcQuantityMetadata *m=&input->metadata;
    bool ok=v && source && metadata && jobs_string(d,v,"bundle_version","quantity-prepare-job-v1") && jobs_string(d,source,"sha256",input->source.sha256) &&
        yyjson_mut_obj_add_uint(d,source,"byte_length",input->source.byte_length) && yyjson_mut_obj_add_val(d,v,"source",source) &&
        jobs_copy(d,v,"options",input->options) && jobs_copy(d,v,"inventory_slot",input->inventory_slot) && jobs_copy(d,v,"support_context",input->support_context) &&
        jobs_copy(d,v,"dependency_diagnostics",input->dependency_diagnostics);
    ok=ok && (input->previous_inventory?jobs_copy(d,v,"previous_inventory",input->previous_inventory):yyjson_mut_obj_add_null(d,v,"previous_inventory"));
    ok=ok && (input->previous_publication_ref?jobs_copy(d,v,"previous_publication",input->previous_publication_ref):yyjson_mut_obj_add_null(d,v,"previous_publication"));
    const char *keys[]={"import_id","job_id","inventory_revision_id","dataset_revision_id","source_artifact_id","created_at","created_by","expires_at","source_role","supported_claim","source_redistribution"};
    const char *values[]={m->import_id,m->job_id,m->inventory_revision_id,m->dataset_revision_id,m->source_artifact_id,m->created_at,m->created_by,m->expires_at,m->source_role,
        m->supported_claim?m->supported_claim:"CSV row quantity and source identity; no environmental factor approval",m->source_redistribution?m->source_redistribution:"unknown"};
    for(size_t i=0;i<sizeof(keys)/sizeof(keys[0]);++i)ok=ok && values[i] && jobs_string(d,metadata,keys[i],values[i]);
    ok=ok && yyjson_mut_obj_add_val(d,v,"metadata",metadata);
    BcStatus status=ok?jobs_freeze(a,d,v,16u*1024u*1024u,out,e):jobs_error(e,BC_OUT_OF_MEMORY,"QUANTITY_JOB_INPUT_OR_MEMORY");
    yyjson_mut_doc_free(d);return status;
}
BcStatus bc_jobs_quantity_previous(BcStore *s,const char *project,yyjson_val *pin,BcJson *inventory,BcJson *publication,BcError *e) {
    if(inventory)*inventory=(BcJson){0};
    if(publication)*publication=(BcJson){0};
    if(!s || !s->authorized || !inventory || !publication || !jobs_id(project))return jobs_error(e,BC_INVALID_INPUT,"QUANTITY_PREVIOUS_ARGUMENT");
    if(yyjson_is_null(pin)) {
        BcStatus status=bc_json_parse(s->allocator,"null",4,NULL,inventory,e);if(status==BC_OK)status=bc_json_parse(s->allocator,"null",4,NULL,publication,e);
        if(status!=BC_OK){bc_json_free(inventory);bc_json_free(publication);}return status;
    }
    if(!jobs_id(jobs_text(pin,"id")) || !jobs_hash(jobs_text(pin,"content_hash")))return jobs_error(e,BC_INVALID_INPUT,"QUANTITY_PREVIOUS_PIN");
    const char *p[]={s->workspace,project,jobs_text(pin,"id"),jobs_text(pin,"content_hash")};PGresult *r=NULL;
    BcStatus status=jobs_sql(s,"SELECT q.artifact_sha256,q.artifact_length::text FROM carbon.quantity_prepares q JOIN carbon.quantity_commit_receipts c USING(workspace_id,project_id,import_id) "
        "WHERE q.workspace_id=$1::uuid AND q.project_id=$2::uuid AND q.inventory_id=$3::uuid AND q.inventory_hash=$4",4,p,NULL,NULL,&r,e);
    if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_INVALID_INPUT,"PREVIOUS_PUBLICATION_NOT_COMMITTED");
    yyjson_mut_doc *d=status==BC_OK?jobs_document(s->allocator):NULL;yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL;
    if(status==BC_OK && (!v || !jobs_string(d,v,"sha256",PQgetvalue(r,0,0)) || !yyjson_mut_obj_add_uint(d,v,"byte_length",strtoull(PQgetvalue(r,0,1),NULL,10))))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=jobs_freeze(s->allocator,d,v,65536,publication,e);
    PQclear(r);yyjson_mut_doc_free(d);
    BcRecordRef reference={"quantity","InventoryRevision",p[2],p[3],"record"};BcString bytes={0};
    if(status==BC_OK)status=bc_store_record_get(s,project,&reference,&bytes,e);
    if(status==BC_OK)status=bc_json_parse(s->allocator,bytes.data,bytes.len,NULL,inventory,e);
    if(status==BC_OK) {
        yyjson_mut_doc *options=jobs_document(s->allocator);yyjson_mut_val *o=options?yyjson_mut_obj(options):NULL;BcJson frozen={0};
        bool ok=o && jobs_copy(options,o,"previous_dataset_revision_ref",yyjson_obj_get(yyjson_doc_get_root(inventory->doc),"dataset_revision_ref"));
        status=ok?jobs_freeze(s->allocator,options,o,65536,&frozen,e):jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(status==BC_OK)status=jobs_previous_acl(s,project,yyjson_doc_get_root(frozen.doc),e);
        bc_json_free(&frozen);yyjson_mut_doc_free(options);
    }
    bc_string_free(&bytes);if(status!=BC_OK){bc_json_free(inventory);bc_json_free(publication);}return status;
}
