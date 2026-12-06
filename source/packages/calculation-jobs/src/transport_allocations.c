#include "internal.h"
#include "bc/transport_allocations.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {const BcWorkerConfig *worker;
atomic_bool *stopped;
const BcCalculationLimits *limits;
size_t checks;
} Tab;

static yyjson_val *f(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);
}
static const char *s(yyjson_val *v,const char *key){return cj_text(v,key);
}
static BcStatus advance(void *context,BcError *e){Tab *b=context;
if((b->worker&&b->worker->stop&&atomic_load(b->worker->stop))||(b->stopped&&atomic_load(b->stopped))||(b->limits&&b->limits->cancelled&&b->limits->cancelled(b->limits->cancellation_context)))return cj_error(e,BC_CANCELLED,"TRANSPORT_ALLOCATION_CANCELLED");
size_t maximum=b->limits?b->limits->max_reference_checks:2000000u;
if(b->checks++>=maximum)return cj_error(e,BC_RESOURCE_LIMIT,"TRANSPORT_ALLOCATION_REFERENCE_LIMIT");
return BC_OK;
}
static BcStatus digest(BcStore *store,yyjson_mut_doc *d,yyjson_mut_val *v,char out[65],BcError *e){
    BcJson j={0};BcString encoded={0};BcStatus st=cj_freeze(store->allocator,d,v,BC_CALCULATION_JOB_ARTIFACT_BYTES,&j,e);
    if(st==BC_OK)st=bc_canonical_encode_ex(store->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(j.doc),"",BC_CALCULATION_JOB_ARTIFACT_BYTES,&encoded,e);
    if(st==BC_OK)st=bc_sha256(encoded.data,encoded.len,out,e);
    bc_string_free(&encoded);bc_json_free(&j);return st;
}
/* Historical replay borrows an already scoped owner/restore connection. This
 * explicit SELECT-only path does not impersonate a current runtime actor or
 * weaken cj_sql's authorization guard. Its callers use only the two immutable
 * captured-set queries below; live publication/read always use cj_sql. */
static BcStatus custody_query(BcStore *store,bool historical,const char *query,int count,const char *const *parameters,PGresult **out,BcError *e) {
    if(!historical)return cj_sql(store,query,count,parameters,NULL,NULL,out,e);
    *out=NULL;
    if(!store||!store->connection||strncmp(query,"SELECT ",7)||PQstatus(store->connection)!=CONNECTION_OK)
        return cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_CAPTURE_QUERY");
    PGresult *rows=PQexecParams(store->connection,query,count,NULL,parameters,NULL,NULL,0);
    if(!rows||PQresultStatus(rows)!=PGRES_TUPLES_OK){PQclear(rows);return cj_error(e,BC_STORAGE_FAILURE,"TRANSPORT_ALLOCATION_CAPTURE_READ_FAILED");}
    *out=rows;return BC_OK;
}
/* Verify every captured review by immutable hash, and hash complete captured
 * source/review sets. Native builders only receive this exact accepted set. */
static BcStatus custody(BcStore *store,BcSchemaRegistry *schemas,const char *project,const char *job,bool historical,Tab *budget,BcJson *records,char sources_hash[65],char reviews_hash[65],BcError *e){
    *records=(BcJson){0};
    PGresult *rows=NULL;
    const char *p[]={store->workspace,project,job};
    
    BcStatus st=custody_query(store,historical,"SELECT x.artifact_id::text,x.sha256,a.byte_length::text FROM carbon.calculation_job_sources x JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id,a.sha256)=(x.workspace_id,x.project_id,x.artifact_id,x.sha256) WHERE x.workspace_id=$1::uuid AND x.project_id=$2::uuid AND x.job_id=$3::uuid ORDER BY x.artifact_id LIMIT 20001",3,p,&rows,e);
    
    yyjson_mut_doc *d=cj_doc(store->allocator);
    yyjson_mut_val *source_set=d?yyjson_mut_arr(d):NULL,*review_set=d?yyjson_mut_arr(d):NULL,*values=d?yyjson_mut_arr(d):NULL;
    
    if(st==BC_OK&&(!d||!source_set||!review_set||!values))st=cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    
    if(st==BC_OK&&PQntuples(rows)>20000)st=cj_error(e,BC_RESOURCE_LIMIT,"TRANSPORT_ALLOCATION_SOURCE_LIMIT");
    
    for(int i=0;st==BC_OK&&i<PQntuples(rows);i++){
        st=advance(budget,e);
        char *end=NULL;
        errno=0;
        unsigned long long length=strtoull(PQgetvalue(rows,i,2),&end,10);
        
        if(st==BC_OK&&(errno||!end||*end||length>BC_CALCULATION_JOB_ARTIFACT_BYTES))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SOURCE_LENGTH");
        
        yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL;
        bool ok=v&&cj_string(d,v,"artifact_id",PQgetvalue(rows,i,0))&&cj_string(d,v,"sha256",PQgetvalue(rows,i,1))&&yyjson_mut_obj_add_uint(d,v,"byte_length",(uint64_t)length)&&yyjson_mut_arr_append(source_set,v);
        
        if(st==BC_OK&&!ok)st=cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        
    }
    PQclear(rows);
    rows=NULL;
    if(st==BC_OK)st=digest(store,d,source_set,sources_hash,e);
    
    if(st==BC_OK)st=custody_query(store,historical,"SELECT x.subject_namespace,x.subject_kind,x.subject_id::text,x.review_namespace,x.review_kind,x.review_id::text,x.review_hash,r.raw_bytes FROM carbon.calculation_job_reviews x LEFT JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(x.workspace_id,x.project_id,x.review_namespace,x.review_kind,x.review_id,x.review_hash) WHERE x.workspace_id=$1::uuid AND x.project_id=$2::uuid AND x.job_id=$3::uuid ORDER BY x.subject_namespace COLLATE \"C\",x.subject_kind COLLATE \"C\",x.subject_id LIMIT 50001",3,p,&rows,e);
    
    if(st==BC_OK&&PQntuples(rows)>50000)st=cj_error(e,BC_RESOURCE_LIMIT,"TRANSPORT_ALLOCATION_REVIEW_LIMIT");
    
    size_t bytes=0;
    
    for(int i=0;st==BC_OK&&i<PQntuples(rows);i++){
        st=advance(budget,e);
        if(PQgetisnull(rows,i,7)){st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_CAPTURED_REVIEW_MISSING");
        break;
        }
        BcJson review={0};
        if(st==BC_OK)st=cj_bytea(store,rows,i,7,&review,e);
        yyjson_val *value=yyjson_doc_get_root(review.doc);
        char hash[65];
        const char *ns=PQgetvalue(rows,i,3),*kind=PQgetvalue(rows,i,4),*family=!strcmp(kind,"InputAcceptanceReview")?"whole_life_rt":!strcmp(ns,"base")?"base":"whole_life";
        
        if(st==BC_OK)st=bc_schema_validate(schemas,family,kind,value,e);
        
        if(st==BC_OK)st=bc_canonical_digest(store->allocator,!strcmp(ns,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE,value,"record",hash,e);
        
        if(st==BC_OK&&(strcmp(hash,PQgetvalue(rows,i,6))||strcmp(s(value,"decision"),"accepted")))st=cj_error(e,BC_CONFLICT,"TRANSPORT_ALLOCATION_CAPTURED_REVIEW_INVALID");
        
        yyjson_mut_val *pin=d?yyjson_mut_obj(d):NULL,*record=d?yyjson_mut_obj(d):NULL;
        
        const char *fields[]={"subject_namespace","subject_kind","subject_id","review_namespace","review_kind","review_id","review_hash"};
        bool ok=pin&&record;
        
        for(size_t k=0;ok&&k<7;k++)ok=cj_string(d,pin,fields[k],PQgetvalue(rows,i,(int)k));
        
        ok=ok&&yyjson_mut_arr_append(review_set,pin)&&cj_string(d,record,"namespace",ns)&&cj_string(d,record,"kind",kind)&&cj_copy(d,record,"record",value)&&yyjson_mut_arr_append(values,record);
        
        if(st==BC_OK&&!ok)st=cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        
        if(st==BC_OK){bytes+=(size_t)PQgetlength(rows,i,7);
        if(bytes>BC_CALCULATION_JOB_ARTIFACT_BYTES)st=cj_error(e,BC_RESOURCE_LIMIT,"TRANSPORT_ALLOCATION_CAPTURE_LIMIT");
        }
        bc_json_free(&review);
        
    }
    PQclear(rows);
    if(st==BC_OK)st=digest(store,d,review_set,reviews_hash,e);
    
    if(st==BC_OK)st=cj_freeze(store->allocator,d,values,BC_CALCULATION_JOB_ARTIFACT_BYTES,records,e);
    yyjson_mut_doc_free(d);
    return st;
    
}
static BcStatus link_pin(BcStore *store,const char *project,const BcRecordRef *owner,const char *relation,const char *ns,const char *kind,yyjson_val *pin,BcError *e){BcRecordRef target={ns,kind,s(pin,"id"),s(pin,"content_hash"),"record"};
return bc_store_link(store,project,owner,relation,&target,e);
}
static BcStatus links(BcStore *store,const char *project,const BcRecordRef *owner,yyjson_val *document,BcError *e){yyjson_val *index=f(document,"index"),*snapshot=f(index,"snapshot");
BcStatus st=link_pin(store,project,owner,"allocation_snapshot","whole_life","ExtendedCalculationSnapshotIndex",f(snapshot,"snapshot_index_revision"),e);

    const char *fields[]={"resource_revision","shipment_revision","leg_revision"},*kinds[]={"ExtensionResourceRevision","Shipment","TransportLegExtension"};
    for(size_t i=0;st==BC_OK&&i<3;i++)st=link_pin(store,project,owner,"allocation_source","whole_life",kinds[i],f(index,fields[i]),e);
    
    yyjson_val *factor=f(index,"factor_revision");
    if(st==BC_OK)st=link_pin(store,project,owner,"allocation_factor",s(factor,"namespace"),s(factor,"kind"),f(factor,"revision"),e);
    
    yyjson_val *reviews=f(index,"review_refs"),*ev=f(index,"evidence_refs");
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(reviews);i++){yyjson_val *v=yyjson_arr_get(reviews,i);
    st=link_pin(store,project,owner,"allocation_review",s(v,"namespace"),s(v,"kind"),f(v,"revision"),e);
    }for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(ev);i++)st=link_pin(store,project,owner,"allocation_evidence","base","Evidence",yyjson_arr_get(ev,i),e);
    
    yyjson_val *rows=f(document,"rows");
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(rows);i++){yyjson_val *binding=f(yyjson_arr_get(rows,i),"scope_binding");
    if(strcmp(s(binding,"kind"),"exact_product"))continue;
    const char *names[]={"material_use_revision","mapping_decision_revision","product_revision","mapping_review_revision"},*types[]={"MaterialUseRevision","MappingDecision","ProductRevision","ReviewDecision"};
    for(size_t k=0;st==BC_OK&&k<4;k++)st=link_pin(store,project,owner,"allocation_scope","base",types[k],f(binding,names[k]),e);
    }
    return st;
    
}
BcStatus bc_transport_allocation_publish(BcStore *store,const BcWorkerConfig *cfg,const BcClaimedJob *job,BcSchemaRegistry *schemas,yyjson_val *bundle,yyjson_val *snapshot,yyjson_val *snapshot_index,atomic_bool *stopped,BcError *e){
    if(!store||!cfg||!job||!schemas||!store->authorized||!store->in_transaction)return cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_TRANSACTION_REQUIRED");
    
    Tab budget={.worker=cfg,.stopped=stopped};
    yyjson_val *lines=f(snapshot,"lines");
    bool applicable=false;
    for(size_t i=0;i<yyjson_arr_size(lines);i++)if(!strcmp(s(f(f(yyjson_arr_get(lines,i),"origin"),"target"),"definition"),"TransportLegExtension"))applicable=true;
    
    if(!applicable)return BC_OK;
    
    BcJson reviews={0};
    char source_hash[65],review_hash[65];
    BcStatus st=custody(store,schemas,job->project,job->id,false,&budget,&reviews,source_hash,review_hash,e);
    size_t total_rows=0;
    
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(lines);i++){
        st=advance(&budget,e);
        yyjson_val *line=yyjson_arr_get(lines,i);
        if(strcmp(s(f(f(line,"origin"),"target"),"definition"),"TransportLegExtension"))continue;
        
        BcTransportAllocationContext context={.bundle=bundle,.snapshot=snapshot,.snapshot_index=snapshot_index,.line=line,.review_records=yyjson_doc_get_root(reviews.doc),.source_custody_hash=source_hash,.review_custody_hash=review_hash,.job_rows_used=total_rows,.step=advance,.step_context=&budget};
        BcJson document={0};
        
        if(st==BC_OK)st=bc_transport_allocation_build(store->allocator,schemas,&context,&document,e);
        yyjson_val *v=yyjson_doc_get_root(document.doc),*index=f(v,"index");
        
        if(st==BC_OK)total_rows+=yyjson_arr_size(f(v,"rows"));
        BcString raw={0};
        
        if(st==BC_OK)st=cj_bytes(store->allocator,v,BC_TRANSPORT_ALLOCATION_BYTES,&raw,e);
        BcRecordRef ref={"base","TransportAllocationViewDetails",s(index,"id"),s(v,"content_hash"),"record"};
        
        if(st==BC_OK)st=bc_store_record_put(store,job->project,&ref,(BcStringView){raw.data,raw.len},e);
        
        if(st==BC_OK)st=links(store,job->project,&ref,v,e);
        bc_string_free(&raw);
        bc_json_free(&document);
        
    }
    bc_json_free(&reviews);
    return st;
    
}
static BcStatus exact(BcStore *store,BcSchemaRegistry *schemas,const char *project,const char *ns,const char *kind,yyjson_val *pin,BcJson *out,BcError *e){
    *out=(BcJson){0};
    BcString raw={0};
    BcRecordRef ref={ns,kind,s(pin,"id"),s(pin,"content_hash"),"record"};
    BcStatus st=bc_store_record_get(store,project,&ref,&raw,e);
    
    if(st==BC_OK)st=bc_calculation_private_parse(store->allocator,raw.data,raw.len,out,e);
    bc_string_free(&raw);
    yyjson_val *v=yyjson_doc_get_root(out->doc);
    char hash[65];
    
    const char *family=!strcmp(kind,"InputAcceptanceReview")?"whole_life_rt":!strcmp(ns,"base")?"base":"whole_life";
    
    if(st==BC_OK&&strcmp(kind,"ExtendedCalculationSnapshotIndex"))st=bc_schema_validate_ex(schemas,family,kind,v,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    
    if(st==BC_OK)st=bc_canonical_digest_ex(store->allocator,!strcmp(ns,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE,v,"record",BC_TRANSPORT_ALLOCATION_BYTES,hash,e);
    
    if(st==BC_OK&&(strcmp(hash,s(pin,"content_hash"))||strcmp(s(v,"id"),s(pin,"id"))))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_RECORD_PIN");
    
    if(st!=BC_OK)bc_json_free(out);
    return st;
    
}
static bool pin_equal(yyjson_val *a,yyjson_val *b){return !strcmp(s(a,"id"),s(b,"id"))&&!strcmp(s(a,"content_hash"),s(b,"content_hash"));
}
static BcStatus entity_in_resource(BcStore *store,yyjson_val *rows,yyjson_val *entity,BcError *e){size_t found=0;
char expected[65],actual[65];
BcStatus st=bc_canonical_digest(store->allocator,BC_CANONICAL_WHOLE_LIFE,entity,"record",expected,e);

    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(rows);i++){yyjson_val *v=yyjson_arr_get(rows,i);
    if(strcmp(s(v,"id"),s(entity,"id")))continue;
    found++;
    st=bc_canonical_digest(store->allocator,BC_CANONICAL_WHOLE_LIFE,v,"record",actual,e);
    if(st==BC_OK&&strcmp(actual,expected))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_RESOURCE_PIN");
    }
    if(st==BC_OK&&found!=1)st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_RESOURCE_PIN");
    return st;
    
}
static BcStatus current_reviews_lock(BcStore *store,const char *project,const char *job,BcError *e){PGresult *r=NULL;
const char *p[]={store->workspace,project,job};
BcStatus st=cj_sql(store,"SELECT h.record_id FROM carbon.calculation_job_reviews r JOIN carbon.heads h ON(h.workspace_id,h.project_id,h.namespace,h.slot_kind,h.slot_id,h.record_kind,h.record_id,h.content_hash)=(r.workspace_id,r.project_id,r.review_namespace,'review.'||r.subject_kind,r.subject_id,r.review_kind,r.review_id,r.review_hash) WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.job_id=$3::uuid FOR SHARE OF h",3,p,NULL,NULL,&r,e);
PQclear(r);
if(st==BC_OK)st=cj_reviews_current(store,project,job,e);
return st;
}
static BcStatus captured(BcStore *store,yyjson_val *records,const char *ns,const char *kind,yyjson_val *pin,Tab *budget,bool *found,BcError *e) {
    *found=false;
    for(size_t i=0;i<yyjson_arr_size(records);i++) {
        BcStatus st=advance(budget,e);if(st!=BC_OK)return st;
        yyjson_val *row=yyjson_arr_get(records,i),*v=f(row,"record");
        if(strcmp(s(row,"namespace"),ns)||strcmp(s(row,"kind"),kind)||strcmp(s(v,"id"),s(pin,"id")))continue;
        char hash[65];st=bc_canonical_digest(store->allocator,!strcmp(ns,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE,v,"record",hash,e);
        if(st!=BC_OK)return st;
        *found=!strcmp(hash,s(pin,"content_hash"));return BC_OK;
    }
    return BC_OK;
}
static BcStatus includes(yyjson_val *hashes,const char *value,Tab *budget,bool *found,BcError *e) {
    *found=false;
    for(size_t i=0;i<yyjson_arr_size(hashes);i++) {
        BcStatus st=advance(budget,e);if(st!=BC_OK)return st;
        yyjson_val *v=yyjson_arr_get(hashes,i);
        if(yyjson_is_str(v)&&!strcmp(yyjson_get_str(v),value)){*found=true;return BC_OK;}
    }
    return BC_OK;
}
static int share_order(const void *left,const void *right) {
    return strcmp(s(*(yyjson_val *const *)left,"physical_scope_id"),s(*(yyjson_val *const *)right,"physical_scope_id"));
}
static BcStatus row_bindings(BcStore *store,BcSchemaRegistry *schemas,const char *project,yyjson_val *rows,yyjson_val *captures,Tab *budget,BcError *e){BcStatus st=BC_OK;

    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(rows);i++){
        st=advance(budget,e);
        yyjson_val *row=yyjson_arr_get(rows,i),*binding=f(row,"scope_binding");
        if(strcmp(s(binding,"kind"),"exact_product"))continue;
        
        const char *fields[]={"material_use_revision","mapping_decision_revision","product_revision","mapping_review_revision"},*kinds[]={"MaterialUseRevision","MappingDecision","ProductRevision","ReviewDecision"};
        BcJson records[4]={{0}};
        
        for(size_t k=0;st==BC_OK&&k<4;k++)st=exact(store,schemas,project,"base",kinds[k],f(binding,fields[k]),&records[k],e);
        
        yyjson_val *use=yyjson_doc_get_root(records[0].doc),*mapping=yyjson_doc_get_root(records[1].doc),*product=yyjson_doc_get_root(records[2].doc),*review=yyjson_doc_get_root(records[3].doc);
        
        if(st==BC_OK&&(strcmp(s(use,"physical_scope_id"),s(row,"physical_scope_id"))||strcmp(s(use,"inclusion"),"included")||strcmp(s(mapping,"material_use_id"),s(use,"id"))||strcmp(s(mapping,"decision"),"accepted")||!pin_equal(f(mapping,"product_revision"),f(binding,"product_revision"))||strcmp(s(mapping,"review_decision_id"),s(review,"id"))||strcmp(s(review,"decision"),"accepted")||strcmp(s(review,"subject_type"),"mapping_decision")||strcmp(s(review,"approval_scope"),"mapping")||!pin_equal(f(review,"subject_revision"),f(binding,"mapping_decision_revision"))||strcmp(s(review,"interpreted_value_hash"),s(mapping,"content_hash"))))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_PRODUCT_BINDING");
        
        bool found=false;
        if(st==BC_OK)st=captured(store,captures,"base","ReviewDecision",f(binding,"mapping_review_revision"),budget,&found,e);
        if(st==BC_OK&&!found)st=cj_error(e,BC_CONFLICT,"TRANSPORT_ALLOCATION_MAPPING_REVIEW");
        const char *dependencies[]={s(use,"content_hash"),s(product,"content_hash"),s(f(mapping,"mapping_rule_revision"),"content_hash")};
        for(size_t k=0;st==BC_OK&&k<3;k++) {
            st=includes(f(review,"dependency_hashes"),dependencies[k],budget,&found,e);
            if(st==BC_OK&&!found)st=cj_error(e,BC_CONFLICT,"TRANSPORT_ALLOCATION_MAPPING_REVIEW");
        }
        
        for(size_t k=0;k<4;k++)bc_json_free(&records[k]);
        
    }
    return st;
    
}
static BcStatus document_sources(BcStore *store,BcSchemaRegistry *schemas,const char *project,yyjson_val *document,yyjson_val *captures,Tab *budget,BcError *e){
    yyjson_val *index=f(document,"index"),*rows=f(document,"rows");
    const char *fields[]={"resource_revision","shipment_revision","leg_revision"},*kinds[]={"ExtensionResourceRevision","Shipment","TransportLegExtension"};
    BcJson records[3]={{0}};
    BcStatus st=BC_OK;
    
    for(size_t k=0;st==BC_OK&&k<3;k++)st=exact(store,schemas,project,"whole_life",kinds[k],f(index,fields[k]),&records[k],e);
    
    yyjson_val *resource=yyjson_doc_get_root(records[0].doc),*shipment=yyjson_doc_get_root(records[1].doc),*leg=yyjson_doc_get_root(records[2].doc);
    
    if(st==BC_OK&&(strcmp(s(resource,"resource_type"),"transport_inputs")||strcmp(s(f(leg,"shipment_ref"),"id"),s(shipment,"id"))))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SHIPMENT_CLOSURE");
    
    if(st==BC_OK)st=entity_in_resource(store,f(f(resource,"payload"),"shipments"),shipment,e);
    if(st==BC_OK)st=entity_in_resource(store,f(f(resource,"payload"),"legs"),leg,e);
    
    yyjson_val *shares=f(f(shipment,"allocation"),"shares");
    
    if(st==BC_OK&&!strcmp(s(index,"availability"),"available")&&yyjson_arr_size(shares)!=yyjson_arr_size(rows))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SCOPE_SET");
    
    size_t count=yyjson_arr_size(rows);yyjson_val **sorted=NULL;
    if(st==BC_OK&&count){sorted=bc_alloc(store->allocator,count*sizeof(*sorted));if(!sorted)st=cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");}
    for(size_t i=0;st==BC_OK&&i<count;i++){st=advance(budget,e);sorted[i]=yyjson_arr_get(shares,i);}
    if(st==BC_OK&&count)qsort(sorted,count,sizeof(*sorted),share_order);
    for(size_t i=0;st==BC_OK&&i<count;i++) {
        st=advance(budget,e);yyjson_val *row=yyjson_arr_get(rows,i),*share=sorted[i];
        if(st==BC_OK&&(strcmp(s(share,"physical_scope_id"),s(row,"physical_scope_id"))||(i&&!strcmp(s(share,"physical_scope_id"),s(sorted[i-1],"physical_scope_id")))))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SCOPE_SET");
        if(st==BC_OK&&strcmp(s(share,"share"),s(row,"share")))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SHARE_CHANGED");
    }
    bc_free(store->allocator,sorted);
    yyjson_val *reviews=f(index,"review_refs");
    
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(reviews);i++){st=advance(budget,e);
    yyjson_val *v=yyjson_arr_get(reviews,i);
    bool found=false;
    if(st==BC_OK)st=captured(store,captures,s(v,"namespace"),s(v,"kind"),f(v,"revision"),budget,&found,e);
    if(st==BC_OK&&!found)st=cj_error(e,BC_CONFLICT,"TRANSPORT_ALLOCATION_CAPTURE_CHANGED");
    }
    yyjson_val *factor=f(index,"factor_revision");
    BcJson factor_record={0};
    if(st==BC_OK)st=exact(store,schemas,project,s(factor,"namespace"),s(factor,"kind"),f(factor,"revision"),&factor_record,e);
    bc_json_free(&factor_record);
    
    if(st==BC_OK)st=row_bindings(store,schemas,project,rows,captures,budget,e);
    
    for(size_t k=0;k<3;k++)bc_json_free(&records[k]);
    return st;
    
}
static BcStatus epd_current(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,const char *snapshot,const char *index_hash,BcError *e){
    PGresult *r=NULL;BcStatus st=cj_sql(store,"SELECT target_id::text,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='whole_life' AND source_kind='ExtendedCalculationSnapshotIndex' AND source_id=$3::uuid AND source_hash=$4 AND relation='epd_source_capture' AND target_namespace='base' AND target_kind='EpdSourceCapture' LIMIT 2",4,(const char *[]){store->workspace,project,snapshot,index_hash},NULL,NULL,&r,e);
    if(st==BC_OK&&PQntuples(r)>1)st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_CAPTURE_AMBIGUOUS");
    BcJson capture={0};BcString raw={0};
    if(st==BC_OK&&PQntuples(r)==1){BcRecordRef ref={"base","EpdSourceCapture",PQgetvalue(r,0,0),PQgetvalue(r,0,1),"record"};st=bc_store_record_get(store,project,&ref,&raw,e);if(st==BC_OK)st=bc_calculation_private_parse(store->allocator,raw.data,raw.len,&capture,e);if(st==BC_OK)st=bc_epd_source_capture_check(store,schemas,fs,project,yyjson_doc_get_root(capture.doc),e);}
    bc_string_free(&raw);bc_json_free(&capture);PQclear(r);return st;
}
BcStatus bc_transport_allocation_read(BcStore *store,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *snapshot_id,const char *line_key,const char *expected_result,const BcCalculationLimits *limits,BcJson *out,char project[37],BcError *e){
    if(out)*out=(BcJson){0};
    if(!store||!schemas||!fs||!out||!project||!store->authorized||!store->in_transaction||!cj_id(snapshot_id)||!cj_hash(line_key)||!cj_hash(expected_result))return cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ARGUMENT");
    
    PGresult *snapshot=NULL;
    BcStatus st=cj_snapshot_row(store,snapshot_id,&snapshot,project,e);
    char job[37]={0};
    
    if(st==BC_OK&&(strcmp(PQgetvalue(snapshot,0,8),"whole_life_inputs_0_3")||strcmp(PQgetvalue(snapshot,0,4),expected_result)))st=cj_error(e,BC_CONFLICT,"RESULT_HASH_MISMATCH");
    
    if(st==BC_OK)(void)snprintf(job,sizeof(job),"%s",PQgetvalue(snapshot,0,1));
    
    Tab budget={.limits=limits};
    if(st==BC_OK)st=advance(&budget,e);
    if(st==BC_OK)st=current_reviews_lock(store,project,job,e);
    if(st==BC_OK)st=cj_sources_verify(store,fs,project,job,e);
    
    BcJson captures={0};
    char source_hash[65],review_hash[65];
    if(st==BC_OK)st=custody(store,schemas,project,job,false,&budget,&captures,source_hash,review_hash,e);
    
    char id[37];
    if(st==BC_OK)st=bc_transport_allocation_id(store->allocator,snapshot_id,line_key,id,e);
    PGresult *row=NULL;
    
    if(st==BC_OK)st=cj_sql(store,"SELECT content_hash,raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND kind='TransportAllocationViewDetails' AND id=$3::uuid LIMIT 2",3,(const char *[]){store->workspace,project,id},NULL,NULL,&row,e);
    
    if(st==BC_OK&&PQntuples(row)!=1)st=cj_error(e,BC_CAPABILITY_UNAVAILABLE,"TRANSPORT_ALLOCATION_VIEW_UNAVAILABLE");
    
    if(st==BC_OK)st=cj_bytea(store,row,0,1,out,e);
    yyjson_val *document=yyjson_doc_get_root(out->doc),*index=f(document,"index"),*snap=f(index,"snapshot");
    
    if(st==BC_OK&&strcmp(PQgetvalue(row,0,0),s(document,"content_hash")))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_DOCUMENT_HASH");
    PQclear(row);
    row=NULL;
    
    if(st==BC_OK)st=bc_transport_allocation_validate(store->allocator,schemas,document,limits,e);
    
    if(st==BC_OK&&(strcmp(s(index,"id"),id)||strcmp(s(index,"workspace_id"),store->workspace)||strcmp(s(index,"project_id"),project)||strcmp(s(snap,"snapshot_id"),snapshot_id)||strcmp(s(snap,"result_hash"),expected_result)||strcmp(s(index,"stable_line_key"),line_key)||strcmp(s(index,"source_custody_hash"),source_hash)||strcmp(s(index,"review_custody_hash"),review_hash)))st=cj_error(e,BC_CONFLICT,"TRANSPORT_ALLOCATION_SOURCE_CHANGED");
    
    BcJson stored_index={0};
    if(st==BC_OK)st=exact(store,schemas,project,"whole_life","ExtendedCalculationSnapshotIndex",f(snap,"snapshot_index_revision"),&stored_index,e);
    yyjson_val *ix=yyjson_doc_get_root(stored_index.doc);
    
    if(st==BC_OK&&(strcmp(s(ix,"id"),snapshot_id)||strcmp(s(ix,"result_hash"),expected_result)||strcmp(s(ix,"job_id"),job)||strcmp(s(ix,"input_hash"),s(f(index,"input_bundle_ref"),"input_hash"))||strcmp(s(f(ix,"artifact"),"sha256"),s(snap,"artifact_sha256"))||strcmp(s(f(ix,"artifact"),"sha256"),PQgetvalue(snapshot,0,2))))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SNAPSHOT_PIN");
    
    int fd=-1;
    uint64_t length=0;
    char hash[65],actual_project[37];
    if(st==BC_OK)st=bc_calculation_snapshot_open(store,fs,snapshot_id,&fd,&length,hash,actual_project,e);
    if(fd>=0)(void)close(fd);
    
    if(st==BC_OK&&(strcmp(hash,expected_result)||strcmp(actual_project,project)))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SNAPSHOT_PIN");
    
    if(st==BC_OK)st=cj_sql(store,"SELECT raw,raw_sha256 FROM carbon.calculation_lines WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND snapshot_id=$3::uuid AND job_id=$4::uuid AND stable_line_key=$5 LIMIT 2",5,(const char *[]){store->workspace,project,snapshot_id,job,line_key},NULL,NULL,&row,e);
    
    if(st==BC_OK&&PQntuples(row)!=1)st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_LINE_MISSING");
    BcJson line={0};
    
    if(st==BC_OK){size_t n=0;
    unsigned char *raw=PQunescapeBytea((const unsigned char *)PQgetvalue(row,0,0),&n);
    if(!raw)st=cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(st==BC_OK)st=bc_sha256(raw,n,hash,e);
    if(st==BC_OK&&strcmp(hash,PQgetvalue(row,0,1)))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_LINE_HASH");
    if(st==BC_OK)st=bc_calculation_private_parse(store->allocator,(const char *)raw,n,&line,e);
    PQfreemem(raw);
    }
    PQclear(row);
    row=NULL;
    yyjson_val *lv=yyjson_doc_get_root(line.doc);
    
    if(st==BC_OK)st=bc_canonical_digest(store->allocator,BC_CANONICAL_WHOLE_LIFE,lv,"record",hash,e);
    
    if(st==BC_OK&&(strcmp(hash,s(f(index,"line_revision"),"content_hash"))||strcmp(s(lv,"id"),s(f(index,"line_revision"),"id"))||strcmp(s(lv,"stable_line_key"),line_key)||strcmp(s(f(f(lv,"origin"),"target"),"definition"),"TransportLegExtension")||strcmp(s(f(f(lv,"origin"),"target"),"id"),s(f(index,"leg_revision"),"id"))||(!strcmp(s(index,"availability"),"available")&&strcmp(s(lv,"result_kgco2e"),s(index,"source_result_kgco2e")))))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_LINE_PIN");
    
    if(st==BC_OK)st=document_sources(store,schemas,project,document,yyjson_doc_get_root(captures.doc),&budget,e);
    if(st==BC_OK)st=epd_current(store,schemas,fs,project,snapshot_id,s(f(snap,"snapshot_index_revision"),"content_hash"),e);
    
    if(st==BC_OK)st=advance(&budget,e);
    bc_json_free(&line);
    bc_json_free(&stored_index);
    bc_json_free(&captures);
    PQclear(snapshot);
    if(st!=BC_OK)bc_json_free(out);
    return st;
    
}
BcStatus bc_transport_allocation_validate_capture(PGconn *connection,BcAllocator *allocator,BcSchemaRegistry *schemas,const char *workspace,const char *project,yyjson_val *document,yyjson_val *snapshot,yyjson_val *snapshot_index,BcError *e){
    if(!connection||!allocator||!schemas||!cj_id(workspace)||!cj_id(project)||!document||!snapshot||!snapshot_index)return cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_CAPTURE_ARGUMENT");
    BcStore borrowed={.allocator=allocator,.connection=connection};
    (void)snprintf(borrowed.workspace,sizeof(borrowed.workspace),"%s",workspace);
    BcStatus st=bc_transport_allocation_validate(allocator,schemas,document,NULL,e);
    yyjson_val *index=f(document,"index"),*lines=f(snapshot,"lines");
    if(st==BC_OK&&(strcmp(s(snapshot,"workspace_id"),workspace)||strcmp(s(snapshot,"project_id"),project)||strcmp(s(document,"workspace_id"),workspace)||strcmp(s(document,"project_id"),project)||!cj_id(s(snapshot_index,"job_id"))))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_CAPTURE_SCOPE");
    Tab budget={0};BcJson captures={0},rebuilt={0};char source_hash[65],review_hash[65];
    if(st==BC_OK)st=custody(&borrowed,schemas,project,s(snapshot_index,"job_id"),true,&budget,&captures,source_hash,review_hash,e);
    size_t used=0;bool found=false;
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(lines);i++){
        st=advance(&budget,e);yyjson_val *line=yyjson_arr_get(lines,i);
        if(strcmp(s(f(f(line,"origin"),"target"),"definition"),"TransportLegExtension"))continue;
        BcTransportAllocationContext context={.bundle=f(snapshot,"input_bundle"),.snapshot=snapshot,.snapshot_index=snapshot_index,.line=line,.review_records=yyjson_doc_get_root(captures.doc),.source_custody_hash=source_hash,.review_custody_hash=review_hash,.job_rows_used=used,.step=advance,.step_context=&budget};
        if(st==BC_OK)st=bc_transport_allocation_build(allocator,schemas,&context,&rebuilt,e);
        yyjson_val *actual=yyjson_doc_get_root(rebuilt.doc);
        if(st==BC_OK&&!strcmp(s(line,"stable_line_key"),s(index,"stable_line_key"))){
            found=true;if(!bc_json_equal(actual,document))st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_CAPTURE_REBUILD_MISMATCH");break;
        }
        if(st==BC_OK)used+=yyjson_arr_size(f(actual,"rows"));
        bc_json_free(&rebuilt);
    }
    if(st==BC_OK&&!found)st=cj_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_LINE_MISSING");
    bc_json_free(&rebuilt);bc_json_free(&captures);return st;
}
