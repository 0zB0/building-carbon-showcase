#include "bc/transport_allocation.h"
#include "bc/canonical.h"
#include "bc/decimal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    BcAllocator *a; BcSchemaRegistry *schemas; yyjson_mut_doc *doc;
    const BcTransportAllocationContext *context; BcError *error; BcStatus status;
    size_t checks;
} Ta;
static yyjson_val *f(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static const char *s(yyjson_val *v,const char *key){const char *p=yyjson_get_str(f(v,key));return p?p:"";}
static bool is(yyjson_val *v,const char *word){return yyjson_is_str(v)&&yyjson_get_len(v)==strlen(word)&&!memcmp(yyjson_get_str(v),word,strlen(word));}
static BcStatus fail(Ta *t,BcStatus status,const char *code){if(t->status==BC_OK)t->status=bc_error(t->error,status,code,"transport_allocation","Exact shipment allocation projection failed");return t->status;}
static bool step(Ta *t){if(t->status!=BC_OK)return false;if(t->checks++>=2000000u){(void)fail(t,BC_RESOURCE_LIMIT,"TRANSPORT_ALLOCATION_REFERENCE_LIMIT");return false;}if(t->context&&t->context->step)t->status=t->context->step(t->context->step_context,t->error);return t->status==BC_OK;}
static void *alloc(void *a,size_t n){return bc_alloc(a,n);}
static void *resize(void *a,void *p,size_t old,size_t n){return bc_resize(a,p,old,n);}
static void release(void *a,void *p){bc_free(a,p);}
static yyjson_alc alc(BcAllocator *a){return(yyjson_alc){alloc,resize,release,a};}
static yyjson_mut_val *object(Ta *t){yyjson_mut_val *v=t->status==BC_OK?yyjson_mut_obj(t->doc):NULL;if(!v&&t->status==BC_OK)(void)fail(t,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");return v;}
static yyjson_mut_val *array(Ta *t){yyjson_mut_val *v=t->status==BC_OK?yyjson_mut_arr(t->doc):NULL;if(!v&&t->status==BC_OK)(void)fail(t,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");return v;}
static void put(Ta *t,yyjson_mut_val *o,const char *key,yyjson_mut_val *v){if(t->status==BC_OK&&(!v||!yyjson_mut_obj_add_val(t->doc,o,key,v)))(void)fail(t,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");}
static void text(Ta *t,yyjson_mut_val *o,const char *key,const char *v){if(t->status==BC_OK)put(t,o,key,v?yyjson_mut_strcpy(t->doc,v):NULL);}
static void copy(Ta *t,yyjson_mut_val *o,const char *key,yyjson_val *v){if(t->status==BC_OK)put(t,o,key,v?yyjson_val_mut_copy(t->doc,v):NULL);}
static void append(Ta *t,yyjson_mut_val *a,yyjson_mut_val *v){if(t->status==BC_OK&&(!v||!yyjson_mut_arr_append(a,v)))(void)fail(t,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");}
static BcStatus freeze(Ta *t,yyjson_mut_val *v,BcJson *out){*out=(BcJson){0};if(t->status!=BC_OK)return t->status;yyjson_mut_doc_set_root(t->doc,v);yyjson_alc a=alc(t->a);size_t n=0;char *raw=yyjson_mut_write_opts(t->doc,0,&a,&n,NULL);if(!raw)return fail(t,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");BcJsonLimits limits=bc_calculation_private_json_limits();limits.max_bytes=BC_TRANSPORT_ALLOCATION_BYTES;t->status=bc_json_parse(t->a,raw,n,&limits,out,t->error);bc_free(t->a,raw);return t->status;}
static BcStatus hash(Ta *t,yyjson_val *v,BcCanonicalProfile family,const char *kind,char out[65]){
    if(step(t)){
        if(!*kind){BcString encoded={0};t->status=bc_canonical_encode_ex(t->a,family,v,"",BC_TRANSPORT_ALLOCATION_BYTES,&encoded,t->error);if(t->status==BC_OK)t->status=bc_sha256(encoded.data,encoded.len,out,t->error);bc_string_free(&encoded);}
        else t->status=bc_canonical_digest_ex(t->a,family,v,kind,BC_TRANSPORT_ALLOCATION_BYTES,out,t->error);
    }
    return t->status;
}
static void seal(Ta *t,yyjson_mut_val *v){BcJson j={0};char h[65];if(freeze(t,v,&j)==BC_OK&&hash(t,yyjson_doc_get_root(j.doc),BC_CANONICAL_BASE,"record",h)==BC_OK)text(t,v,"content_hash",h);
            bc_json_free(&j);}
static yyjson_mut_val *pin(Ta *t,yyjson_val *v,BcCanonicalProfile family){yyjson_mut_val *p=object(t);char h[65];if(hash(t,v,family,"record",h)==BC_OK){copy(t,p,"id",f(v,"id"));text(t,p,"content_hash",h);}return p;}
static bool same_pin(yyjson_val *p,yyjson_val *v){return !strcmp(s(p,"id"),s(v,"id"))&&!strcmp(s(p,"content_hash"),s(v,"content_hash"));}
static bool hash_word(const char *p){if(!p||strlen(p)!=64)return false;for(size_t i=0;i<64;i++)if(!((p[i]>='0'&&p[i]<='9')||(p[i]>='a'&&p[i]<='f')))return false;return true;}
BcStatus bc_transport_allocation_id(BcAllocator *a,const char *snapshot,const char *key,char out[37],BcError *e){
    if(!a||!snapshot||strlen(snapshot)!=36||!hash_word(key)||!out)return bc_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ID_INVALID","","Exact snapshot and stable line key required");
    char input[160],h[65];int n=snprintf(input,sizeof(input),"transport_shipment_share_v1:%s:%s",snapshot,key);if(n<0||(size_t)n>=sizeof(input))return bc_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ID_INVALID","","Projection key too long");BcStatus st=bc_sha256(input,(size_t)n,h,e);if(st!=BC_OK)return st;h[12]='8';unsigned value=(unsigned)(h[16]<='9'?h[16]-'0':h[16]-'a'+10);h[16]="89ab"[value&3u];(void)snprintf(out,37,"%.8s-%.4s-%.4s-%.4s-%.12s",h,h+8,h+12,h+16,h+20);return BC_OK;
}
static yyjson_val *lookup(Ta *t,yyjson_val *rows,const char *id){yyjson_val *found=NULL;for(size_t i=0;i<yyjson_arr_size(rows)&&step(t);i++){yyjson_val *v=yyjson_arr_get(rows,i);if(!strcmp(s(v,"id"),id)){if(found){(void)fail(t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ENTITY_AMBIGUOUS");return NULL;}found=v;}}return found;}
static bool contains_hash(Ta *t,yyjson_val *hashes,const char *wanted){bool found=false;for(size_t i=0;i<yyjson_arr_size(hashes)&&step(t);i++)found|=is(yyjson_arr_get(hashes,i),wanted);
    return found;}
static yyjson_mut_val *typed_pin(Ta *t,const char *ns,const char *kind,yyjson_val *v){yyjson_mut_val *p=object(t);text(t,p,"namespace",ns);text(t,p,"kind",kind);put(t,p,"revision",pin(t,v,!strcmp(ns,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE));return p;}
static yyjson_val *review(Ta *t,const char *ns,const char *kind,yyjson_val *record,yyjson_mut_val *refs){
    char expected[65];if(hash(t,record,!strcmp(ns,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE,"record",expected)!=BC_OK)return NULL;
    yyjson_val *found=NULL,*rows=t->context->review_records;
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(t);i++){
        yyjson_val *row=yyjson_arr_get(rows,i),*v=f(row,"record");if(strcmp(s(row,"namespace"),ns)||strcmp(s(v,"decision"),"accepted"))continue;
        bool matching=false;const char *review_kind=s(row,"kind");
        if(!strcmp(review_kind,"InputAcceptanceReview")){
            yyjson_val *subject=f(v,"subject"),*revision=f(subject,"revision");
            matching=!strcmp(s(subject,"namespace"),ns)&&!strcmp(s(subject,"definition"),kind)&&!strcmp(s(revision,"id"),s(record,"id"))&&!strcmp(s(revision,"content_hash"),expected);
        } else if(!strcmp(review_kind,"InputReviewDecision"))matching=!strcmp(s(f(v,"reviewed_subject"),"definition"),kind)&&!strcmp(s(f(v,"reviewed_subject"),"id"),s(record,"id"));
        else if(!strcmp(review_kind,"ReviewDecision")) {
            const char *type=!strcmp(kind,"Evidence")?"evidence_anchor":!strcmp(kind,"MappingDecision")?"mapping_decision":"impact_observation";
            const char *scope=!strcmp(kind,"Evidence")?"evidence_anchor":!strcmp(kind,"MappingDecision")?"mapping":"impact_value";
            matching=!strcmp(s(v,"subject_type"),type)&&!strcmp(s(v,"approval_scope"),scope)&&!strcmp(s(v,"subject_id"),s(record,"id"))&&!strcmp(s(v,"subject_content_hash"),expected)&&!strcmp(s(v,"interpreted_value_hash"),expected)&&same_pin(f(v,"subject_revision"),record);
        }
        if(!matching)continue;
        const char *family=!strcmp(review_kind,"InputAcceptanceReview")?"whole_life_rt":!strcmp(ns,"base")?"base":"whole_life";
        t->status=bc_schema_validate(t->schemas,family,review_kind,v,t->error);if(t->status!=BC_OK)return NULL;
        if(strcmp(review_kind,"ReviewDecision")){
            yyjson_mut_val *projection=yyjson_val_mut_copy(t->doc,record);if(!projection){(void)fail(t,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");return NULL;}yyjson_mut_obj_remove_key(projection,"review_ref");BcJson j={0};char interpreted[65];
            if(freeze(t,projection,&j)==BC_OK&&hash(t,yyjson_doc_get_root(j.doc),BC_CANONICAL_WHOLE_LIFE,"record",interpreted)==BC_OK&&strcmp(s(v,"interpreted_value_hash"),interpreted))(void)fail(t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_REVIEW_SUBJECT");
            bc_json_free(&j);
        }
        if(found){(void)fail(t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_REVIEW_AMBIGUOUS");return NULL;}found=v;
        if(refs)append(t,refs,typed_pin(t,ns,review_kind,v));
    }
    if(!found&&t->status==BC_OK)(void)fail(t,BC_CONFLICT,"TRANSPORT_ALLOCATION_REVIEW_REQUIRED");
    return found;
}
static bool decimal(Ta *t,BcDecimalOperation op,BcStringView a,BcStringView b,BcString *out){uint32_t flags=0;if(step(t))t->status=bc_decimal_calculate(t->a,op,BC_DECIMAL_STRICT_V1,a,b,out,&flags,t->error);if(t->status==BC_OK&&(flags&MPD_Inexact)){(void)fail(t,BC_CAPABILITY_UNAVAILABLE,"ALLOCATION_INEXACT");return false;}return t->status==BC_OK;}
static int order_text(const void *a,const void *b){return strcmp(yyjson_get_str(*(yyjson_val *const *)a),yyjson_get_str(*(yyjson_val *const *)b));}
static int order_scope(const void *a,const void *b){return strcmp(s(*(yyjson_val *const *)a,"physical_scope_id"),s(*(yyjson_val *const *)b,"physical_scope_id"));}
static void record_check(Ta *t,const char *family,const char *kind,yyjson_val *v){if(!step(t))return;t->status=bc_schema_validate(t->schemas,family,kind,v,t->error);char h[65];if(t->status==BC_OK&&f(v,"content_hash")&&hash(t,v,!strcmp(family,"base")?BC_CANONICAL_BASE:BC_CANONICAL_WHOLE_LIFE,"record",h)==BC_OK&&strcmp(h,s(v,"content_hash")))(void)fail(t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SOURCE_HASH");}
static yyjson_val *base_record(Ta *t,const char *section,const char *definition,const char *id){yyjson_val *base=f(t->context->bundle,"base_bundle"),*found=lookup(t,f(base,section),id),*support=f(t->context->bundle,"base_support_records");for(size_t i=0;i<yyjson_arr_size(support)&&step(t);i++){yyjson_val *row=yyjson_arr_get(support,i),*v=f(row,"record");if(!strcmp(s(row,"definition"),definition)&&!strcmp(s(v,"id"),id)){if(found&&!bc_json_equal(found,v)){(void)fail(t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ENTITY_AMBIGUOUS");return NULL;}found=v;}}return found;}
static void unique_pin(Ta *t,yyjson_mut_val *array_value,yyjson_val *value){const char *id=s(value,"id"),*h=s(value,"content_hash");for(size_t i=0;i<yyjson_mut_arr_size(array_value)&&step(t);i++){yyjson_mut_val *v=yyjson_mut_arr_get(array_value,i);const char *vi=yyjson_mut_get_str(yyjson_mut_obj_get(v,"id")),*vh=yyjson_mut_get_str(yyjson_mut_obj_get(v,"content_hash"));if(vi&&vh&&!strcmp(vi,id)&&!strcmp(vh,h))return;}append(t,array_value,yyjson_val_mut_copy(t->doc,value));}
static void evidence(Ta *t,yyjson_val *source,yyjson_val *approval,yyjson_mut_val *evidence_refs){yyjson_val *refs=f(source,"evidence_refs");for(size_t i=0;i<yyjson_arr_size(refs)&&step(t);i++){yyjson_val *revision=f(yyjson_arr_get(refs,i),"revision"),*v=base_record(t,"evidence","Evidence",s(revision,"id"));if(!v||!same_pin(revision,v)){(void)fail(t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_EVIDENCE_PIN");break;}record_check(t,"base","Evidence",v);(void)review(t,"base","Evidence",v,NULL);if(!contains_hash(t,f(approval,"dependency_hashes"),s(v,"content_hash")))(void)fail(t,BC_CONFLICT,"TRANSPORT_ALLOCATION_REVIEW_DEPENDENCY");unique_pin(t,evidence_refs,revision);}}
static yyjson_mut_val *scope_binding(Ta *t,const char *scope){yyjson_mut_val *binding=object(t);text(t,binding,"kind","physical_scope_only");yyjson_val *base=f(t->context->bundle,"base_bundle"),*uses=f(base,"material_uses"),*use=NULL;size_t matches=0;
    for(size_t i=0;i<yyjson_arr_size(uses)&&step(t);i++){yyjson_val *v=yyjson_arr_get(uses,i);if(!strcmp(s(v,"physical_scope_id"),scope)&&!strcmp(s(v,"inclusion"),"included")){use=v;matches++;}}
    if(matches!=1||t->status!=BC_OK)return binding;
    yyjson_val *decisions=f(base,"mapping_decisions"),*decision=NULL;matches=0;
    for(size_t i=0;i<yyjson_arr_size(decisions)&&step(t);i++){yyjson_val *v=yyjson_arr_get(decisions,i);if(!strcmp(s(v,"material_use_id"),s(use,"id"))&&!strcmp(s(v,"decision"),"accepted")){decision=v;matches++;}}
    if(matches!=1||t->status!=BC_OK)return binding;
    yyjson_val *product=base_record(t,"product_revisions","ProductRevision",s(f(decision,"product_revision"),"id"));
    if(!product||!same_pin(f(decision,"product_revision"),product)){(void)fail(t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_PRODUCT_PIN");return binding;}
    record_check(t,"base","MaterialUseRevision",use);record_check(t,"base","MappingDecision",decision);record_check(t,"base","ProductRevision",product);
    yyjson_val *accepted=review(t,"base","MappingDecision",decision,NULL);
    if(accepted&&strcmp(s(decision,"review_decision_id"),s(accepted,"id")))(void)fail(t,BC_CONFLICT,"TRANSPORT_ALLOCATION_MAPPING_REVIEW");
    if(accepted&&(!contains_hash(t,f(accepted,"dependency_hashes"),s(use,"content_hash"))||!contains_hash(t,f(accepted,"dependency_hashes"),s(product,"content_hash"))||!contains_hash(t,f(accepted,"dependency_hashes"),s(f(decision,"mapping_rule_revision"),"content_hash"))))(void)fail(t,BC_CONFLICT,"TRANSPORT_ALLOCATION_MAPPING_DEPENDENCY");
    if(t->status==BC_OK){yyjson_mut_obj_remove_key(binding,"kind");text(t,binding,"kind","exact_product");put(t,binding,"material_use_revision",pin(t,use,BC_CANONICAL_BASE));put(t,binding,"mapping_decision_revision",pin(t,decision,BC_CANONICAL_BASE));put(t,binding,"product_revision",pin(t,product,BC_CANONICAL_BASE));put(t,binding,"mapping_review_revision",pin(t,accepted,BC_CANONICAL_BASE));}
    return binding;
}
static void unavailable(Ta *t,yyjson_mut_val *index,yyjson_mut_val *rows,const char *code,const char *reason){
    const char *remove[]={"availability","row_count","source_result_kgco2e","allocated_total_kgco2e","difference_kgco2e"};for(size_t i=0;i<sizeof(remove)/sizeof(*remove);i++)yyjson_mut_obj_remove_key(index,remove[i]);
    if(!yyjson_mut_arr_clear(rows))(void)fail(t,BC_INTERNAL_ERROR,"TRANSPORT_ALLOCATION_ROWS_FAILED");
    text(t,index,"availability","unavailable");put(t,index,"row_count",yyjson_mut_uint(t->doc,0));text(t,index,"reason_code",code);text(t,index,"reason",reason);
}
BcStatus bc_transport_allocation_build(BcAllocator *a,BcSchemaRegistry *schemas,const BcTransportAllocationContext *context,BcJson *out,BcError *e){
    if(out)*out=(BcJson){0};
    if(!a||!schemas||!context||!out||!context->bundle||!context->snapshot||!context->snapshot_index||!context->line||!yyjson_is_arr(context->review_records)||!hash_word(context->source_custody_hash)||!hash_word(context->review_custody_hash))return bc_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ARGUMENT","","Exact frozen context and custody are required");
    Ta t={.a=a,.schemas=schemas,.context=context,.error=e};yyjson_alc allocator=alc(a);t.doc=yyjson_mut_doc_new(&allocator);if(!t.doc)return fail(&t,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_val *bundle=context->bundle,*snapshot=context->snapshot,*snapshot_index=context->snapshot_index,*line=context->line,*origin=f(f(line,"origin"),"target");
    yyjson_mut_val *root=object(&t),*index=object(&t),*rows=array(&t),*reviews=array(&t),*evidence_refs=array(&t);put(&t,root,"index",index);put(&t,root,"rows",rows);
    if(strcmp(s(f(line,"origin"),"namespace"),"extension")||strcmp(s(origin,"definition"),"TransportLegExtension")||strcmp(s(snapshot_index,"id"),s(snapshot,"id"))||strcmp(s(snapshot_index,"result_hash"),s(snapshot,"result_hash"))||strcmp(s(snapshot_index,"input_hash"),s(bundle,"input_hash"))||strcmp(s(snapshot,"workspace_id"),s(bundle,"workspace_id"))||strcmp(s(snapshot,"project_id"),s(bundle,"project_id")))(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SNAPSHOT_PIN");
    yyjson_val *leg=NULL,*shipment=NULL,*resource=NULL,*resources=f(bundle,"resource_revisions");
    for(size_t i=0;i<yyjson_arr_size(resources)&&step(&t);i++){yyjson_val *r=yyjson_arr_get(resources,i);if(strcmp(s(r,"resource_type"),"transport_inputs"))continue;yyjson_val *candidate=lookup(&t,f(f(r,"payload"),"legs"),s(origin,"id"));if(candidate){if(leg)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ENTITY_AMBIGUOUS");leg=candidate;resource=r;shipment=lookup(&t,f(f(r,"payload"),"shipments"),s(f(leg,"shipment_ref"),"id"));}}
    if(t.status==BC_OK&&(!leg||!shipment))(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SOURCE_MISSING");
    if(t.status==BC_OK){record_check(&t,"whole_life","ExtensionResourceRevision",resource);record_check(&t,"whole_life","TransportLegExtension",leg);record_check(&t,"whole_life","Shipment",shipment);record_check(&t,"whole_life","ExtendedLedgerLine",line);}
    size_t leg_matches=0;yyjson_val *leg_refs=f(shipment,"leg_refs");for(size_t i=0;i<yyjson_arr_size(leg_refs)&&step(&t);i++)if(!strcmp(s(yyjson_arr_get(leg_refs,i),"id"),s(leg,"id")))leg_matches++;
    if(t.status==BC_OK&&leg_matches!=1)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SHIPMENT_CLOSURE");
    yyjson_val *shipment_review=review(&t,"whole_life","Shipment",shipment,reviews),*leg_review=review(&t,"whole_life","TransportLegExtension",leg,reviews);
    evidence(&t,shipment,shipment_review,evidence_refs);evidence(&t,leg,leg_review,evidence_refs);
    yyjson_val *factor_ref=f(line,"factor"),*factor=NULL;const char *factor_ns=s(factor_ref,"namespace"),*factor_kind=s(f(factor_ref,"target"),"definition");
    if(!strcmp(factor_ns,"base"))factor=base_record(&t,"factor_observations","ImpactObservation",s(f(f(factor_ref,"target"),"revision"),"id"));
    else for(size_t i=0;i<yyjson_arr_size(resources)&&step(&t);i++){yyjson_val *candidate=lookup(&t,f(f(yyjson_arr_get(resources,i),"payload"),"factors"),s(f(factor_ref,"target"),"id"));if(candidate){if(factor)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ENTITY_AMBIGUOUS");factor=candidate;}}
    if(!factor&&t.status==BC_OK)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_FACTOR_PIN");
    const char *factor_namespace=!strcmp(factor_ns,"base")?"base":"whole_life";
    if(t.status==BC_OK)record_check(&t,!strcmp(factor_ns,"base")?"base":"whole_life",factor_kind,factor);
    yyjson_val *factor_review=review(&t,factor_namespace,factor_kind,factor,reviews);
    if(!strcmp(factor_namespace,"whole_life"))evidence(&t,factor,factor_review,evidence_refs);
    char id[37];if(t.status==BC_OK)t.status=bc_transport_allocation_id(a,s(snapshot,"id"),s(line,"stable_line_key"),id,e);
    text(&t,index,"id",id);copy(&t,index,"workspace_id",f(bundle,"workspace_id"));copy(&t,index,"project_id",f(bundle,"project_id"));text(&t,index,"view_kind","shipment_share_breakdown");text(&t,index,"derivation_rule_id","transport_shipment_share_v1");put(&t,index,"contributes_to_ledger",yyjson_mut_false(t.doc));
    text(&t,root,"id",id);copy(&t,root,"workspace_id",f(bundle,"workspace_id"));copy(&t,root,"project_id",f(bundle,"project_id"));
    yyjson_mut_val *snap=object(&t),*input=object(&t);copy(&t,snap,"snapshot_id",f(snapshot,"id"));copy(&t,snap,"result_hash",f(snapshot,"result_hash"));put(&t,snap,"snapshot_index_revision",pin(&t,snapshot_index,BC_CANONICAL_WHOLE_LIFE));copy(&t,snap,"artifact_sha256",f(f(snapshot_index,"artifact"),"sha256"));copy(&t,snap,"artifact_byte_length",f(f(snapshot_index,"artifact"),"byte_length"));put(&t,index,"snapshot",snap);copy(&t,input,"id",f(bundle,"id"));copy(&t,input,"input_hash",f(bundle,"input_hash"));put(&t,index,"input_bundle_ref",input);
    put(&t,index,"scenario_revision",pin(&t,f(bundle,"scenario_revision"),BC_CANONICAL_WHOLE_LIFE));put(&t,index,"resource_revision",pin(&t,resource,BC_CANONICAL_WHOLE_LIFE));put(&t,index,"line_revision",pin(&t,line,BC_CANONICAL_WHOLE_LIFE));
    const char *line_fields[]={"stable_line_key","report_set_id","reporting_module","method_revision_id","indicator_id"};for(size_t i=0;i<sizeof(line_fields)/sizeof(*line_fields);i++)copy(&t,index,line_fields[i],f(line,line_fields[i]));
    put(&t,index,"shipment_revision",pin(&t,shipment,BC_CANONICAL_WHOLE_LIFE));put(&t,index,"leg_revision",pin(&t,leg,BC_CANONICAL_WHOLE_LIFE));put(&t,index,"factor_revision",typed_pin(&t,factor_namespace,factor_kind,factor));put(&t,index,"review_refs",reviews);put(&t,index,"evidence_refs",evidence_refs);text(&t,index,"source_custody_hash",context->source_custody_hash);text(&t,index,"review_custody_hash",context->review_custody_hash);copy(&t,index,"allocation_basis",f(f(shipment,"allocation"),"basis"));
    yyjson_val *shares=f(f(shipment,"allocation"),"shares"),*scopes=f(shipment,"physical_scope_ids");size_t count=yyjson_arr_size(shares);yyjson_val **ordered=NULL,**ordered_scopes=NULL;
    if(t.status==BC_OK&&(!count||count!=yyjson_arr_size(scopes)))(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SCOPE_SET");
    if(t.status==BC_OK&&(count>BC_TRANSPORT_ALLOCATION_MAX_ROWS||context->job_rows_used>BC_TRANSPORT_ALLOCATION_JOB_ROWS-count))unavailable(&t,index,rows,"SCOPE_LIMIT","The explicit share set exceeds the bounded allocation-view capability.");
    else if(t.status==BC_OK&&!is(f(f(leg,"activity"),"kind"),"TRIP"))unavailable(&t,index,rows,"UNSUPPORTED_TRANSPORT_BASIS","This version projects explicitly reviewed complete TRIP ledger rows.");
    else if(t.status==BC_OK){
        ordered=bc_alloc(a,count*sizeof(*ordered));ordered_scopes=bc_alloc(a,count*sizeof(*ordered_scopes));if(!ordered||!ordered_scopes)(void)fail(&t,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        for(size_t i=0;i<count&&step(&t);i++){
            ordered[i]=yyjson_arr_get(shares,i);ordered_scopes[i]=yyjson_arr_get(scopes,i);
            yyjson_val *scope=f(ordered[i],"physical_scope_id");
            if(strlen(s(ordered[i],"physical_scope_id"))!=yyjson_get_len(scope)||strlen(yyjson_get_str(ordered_scopes[i]))!=yyjson_get_len(ordered_scopes[i]))(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SCOPE_INVALID");
        }
        if(t.status==BC_OK){qsort(ordered,count,sizeof(*ordered),order_scope);qsort(ordered_scopes,count,sizeof(*ordered_scopes),order_text);}
        BcString share_total={0},allocated_total={0};if(t.status==BC_OK){(void)decimal(&t,BC_DECIMAL_ADD,(BcStringView){"0",1},(BcStringView){"0",1},&share_total);(void)decimal(&t,BC_DECIMAL_ADD,(BcStringView){"0",1},(BcStringView){"0",1},&allocated_total);}
        for(size_t i=0;i<count&&step(&t);i++){
            yyjson_val *share=ordered[i];const char *scope=s(share,"physical_scope_id");if(i&&!strcmp(scope,s(ordered[i-1],"physical_scope_id"))){(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SCOPE_DUPLICATE");break;}
            if(!is(ordered_scopes[i],scope)){(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SCOPE_SET");break;}
            int sign=0;if(t.status==BC_OK)t.status=bc_decimal_compare_numbers(bc_json_string(f(share,"share")),(BcStringView){"0",1},&sign,e);if(t.status==BC_OK&&sign<0)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SHARE_INVALID");
            BcString next={0},allocated={0},sum={0};(void)decimal(&t,BC_DECIMAL_ADD,(BcStringView){share_total.data,share_total.len},bc_json_string(f(share,"share")),&next);bc_string_free(&share_total);share_total=next;
            (void)decimal(&t,BC_DECIMAL_MULTIPLY,bc_json_string(f(line,"result_kgco2e")),bc_json_string(f(share,"share")),&allocated);
            (void)decimal(&t,BC_DECIMAL_ADD,(BcStringView){allocated_total.data,allocated_total.len},(BcStringView){allocated.data,allocated.len},&sum);bc_string_free(&allocated_total);allocated_total=sum;
            yyjson_mut_val *row=object(&t);text(&t,row,"physical_scope_id",scope);copy(&t,row,"share",f(share,"share"));text(&t,row,"allocated_kgco2e",allocated.data);put(&t,row,"scope_binding",scope_binding(&t,scope));seal(&t,row);append(&t,rows,row);bc_string_free(&allocated);
        }
        int equal=0;if(t.status==BC_OK)t.status=bc_decimal_compare_numbers((BcStringView){share_total.data,share_total.len},(BcStringView){"1",1},&equal,e);
        if(t.status==BC_OK&&equal)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SHARE_SUM");
        if(t.status==BC_OK&&is(f(f(shipment,"allocation"),"basis"),"dedicated")&&count!=1)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_DEDICATED_INVALID");
        if(t.status==BC_OK)t.status=bc_decimal_compare_numbers((BcStringView){allocated_total.data,allocated_total.len},bc_json_string(f(line,"result_kgco2e")),&equal,e);
        if(t.status==BC_OK&&equal)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_NOT_CONSERVED");
        if(t.status==BC_OK){text(&t,index,"availability","available");put(&t,index,"row_count",yyjson_mut_uint(t.doc,count));copy(&t,index,"source_result_kgco2e",f(line,"result_kgco2e"));text(&t,index,"allocated_total_kgco2e",allocated_total.data);text(&t,index,"difference_kgco2e","0");}
        bc_string_free(&share_total);bc_string_free(&allocated_total);
        if(t.status==BC_CAPABILITY_UNAVAILABLE&&e&&!strcmp(e->code,"ALLOCATION_INEXACT")){t.status=BC_OK;unavailable(&t,index,rows,"ALLOCATION_INEXACT","Exact Decimal products cannot conserve this allocation without an unregistered rounding convention.");}
    }
    bc_free(a,ordered_scopes);bc_free(a,ordered);BcJson row_doc={0};char rows_hash[65];if(freeze(&t,rows,&row_doc)==BC_OK&&hash(&t,yyjson_doc_get_root(row_doc.doc),BC_CANONICAL_BASE,"",rows_hash)==BC_OK)text(&t,index,"rows_hash",rows_hash);bc_json_free(&row_doc);seal(&t,index);seal(&t,root);
    if(freeze(&t,root,out)==BC_OK)t.status=bc_schema_validate_ex(schemas,"physical_rt","TransportAllocationViewDocument",yyjson_doc_get_root(out->doc),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    if(t.status!=BC_OK)bc_json_free(out);
    yyjson_mut_doc_free(t.doc);return t.status;
}
typedef struct {BcCalculationLimits limits;size_t checks;} ValidationBudget;
static BcStatus validation_step(void *context,BcError *e){ValidationBudget *b=context;if(b->limits.cancelled&&b->limits.cancelled(b->limits.cancellation_context))return bc_error(e,BC_CANCELLED,"TRANSPORT_ALLOCATION_CANCELLED","","Allocation validation cancelled");if(b->checks++>=b->limits.max_reference_checks)return bc_error(e,BC_RESOURCE_LIMIT,"TRANSPORT_ALLOCATION_REFERENCE_LIMIT","","Allocation validation reference budget exceeded");return BC_OK;}
BcStatus bc_transport_allocation_validate(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *document,const BcCalculationLimits *limits,BcError *e){
    if(!a||!schemas||!document)return bc_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ARGUMENT","","Exact private allocation document required");
    ValidationBudget budget={.limits=limits?*limits:bc_calculation_limits()};BcTransportAllocationContext context={.step=validation_step,.step_context=&budget};Ta t={.a=a,.schemas=schemas,.context=&context,.error=e};
    t.status=bc_schema_validate_ex(schemas,"physical_rt","TransportAllocationViewDocument",document,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    yyjson_val *index=f(document,"index"),*rows=f(document,"rows");char h[65],id[37];
    if(t.status==BC_OK&&(strcmp(s(document,"id"),s(index,"id"))||strcmp(s(document,"workspace_id"),s(index,"workspace_id"))||strcmp(s(document,"project_id"),s(index,"project_id"))))(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_DOCUMENT_SCOPE");
    if(hash(&t,document,BC_CANONICAL_BASE,"record",h)==BC_OK&&strcmp(h,s(document,"content_hash")))(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_DOCUMENT_HASH");
    if(hash(&t,index,BC_CANONICAL_BASE,"record",h)==BC_OK&&strcmp(h,s(index,"content_hash")))(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_INDEX_HASH");
    if(hash(&t,rows,BC_CANONICAL_BASE,"",h)==BC_OK&&strcmp(h,s(index,"rows_hash")))(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ROWS_HASH");
    if(t.status==BC_OK)t.status=bc_transport_allocation_id(a,s(f(index,"snapshot"),"snapshot_id"),s(index,"stable_line_key"),id,e);
    if(t.status==BC_OK&&strcmp(id,s(index,"id")))(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ID_BINDING");
    char count[32];(void)snprintf(count,sizeof(count),"%zu",yyjson_arr_size(rows));int order=0;
    if(t.status==BC_OK)t.status=bc_decimal_compare_numbers(bc_json_number(f(index,"row_count")),(BcStringView){count,strlen(count)},&order,e);
    if(t.status==BC_OK&&order)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ROW_COUNT");
    if(t.status==BC_OK&&is(f(index,"availability"),"unavailable"))return t.status;
    BcString sum={0},shares={0};(void)decimal(&t,BC_DECIMAL_ADD,(BcStringView){"0",1},(BcStringView){"0",1},&sum);(void)decimal(&t,BC_DECIMAL_ADD,(BcStringView){"0",1},(BcStringView){"0",1},&shares);
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(&t);i++){
        yyjson_val *row=yyjson_arr_get(rows,i);if(i&&strcmp(s(yyjson_arr_get(rows,i-1),"physical_scope_id"),s(row,"physical_scope_id"))>=0){(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ROW_ORDER");break;}
        if(hash(&t,row,BC_CANONICAL_BASE,"record",h)==BC_OK&&strcmp(h,s(row,"content_hash")))(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ROW_HASH");
        BcString expected={0},next={0};(void)decimal(&t,BC_DECIMAL_MULTIPLY,bc_json_string(f(index,"source_result_kgco2e")),bc_json_string(f(row,"share")),&expected);
        if(t.status==BC_OK)t.status=bc_decimal_compare_numbers((BcStringView){expected.data,expected.len},bc_json_string(f(row,"allocated_kgco2e")),&order,e);
        if(t.status==BC_OK&&order)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ROW_VALUE");
        bc_string_free(&expected);
        (void)decimal(&t,BC_DECIMAL_ADD,(BcStringView){sum.data,sum.len},bc_json_string(f(row,"allocated_kgco2e")),&next);bc_string_free(&sum);sum=next;next=(BcString){0};
        (void)decimal(&t,BC_DECIMAL_ADD,(BcStringView){shares.data,shares.len},bc_json_string(f(row,"share")),&next);bc_string_free(&shares);shares=next;
    }
    if(t.status==BC_OK)t.status=bc_decimal_compare_numbers((BcStringView){shares.data,shares.len},(BcStringView){"1",1},&order,e);
    if(t.status==BC_OK&&order)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_SHARE_SUM");
    if(t.status==BC_OK)t.status=bc_decimal_compare_numbers((BcStringView){sum.data,sum.len},bc_json_string(f(index,"source_result_kgco2e")),&order,e);
    if(t.status==BC_OK&&order)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_NOT_CONSERVED");
    if(t.status==BC_OK)t.status=bc_decimal_compare_numbers((BcStringView){sum.data,sum.len},bc_json_string(f(index,"allocated_total_kgco2e")),&order,e);
    if(t.status==BC_OK&&order)(void)fail(&t,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_NOT_CONSERVED");
    bc_string_free(&sum);bc_string_free(&shares);return t.status;
}
