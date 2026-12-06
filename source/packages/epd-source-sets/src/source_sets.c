#include "bc/epd_source_sets.h"
#include "bc/decimal.h"
#include "bc/calculation.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SET_RECORDS 20000u
#define SET_CLAIMS 1024u
#define SET_CELLS 512u
#define SET_CHECKS 2000000u
typedef struct { const char *kind; yyjson_val *value; bool sealed; } Record;
typedef struct {
    BcAllocator *a; BcSchemaRegistry *schemas; const BcEpdSourceSetSources *sources;
    const BcEpdSourceSetMetadata *meta; BcError *error; BcStatus status;
    yyjson_mut_doc *doc; Record *records; size_t *index, index_size, checks;
    yyjson_mut_val *reviews;
} Set;
static yyjson_val *f(yyjson_val *v,const char *key) { return yyjson_obj_get(v,key); }
static const char *s(yyjson_val *v) { const char *p=yyjson_get_str(v); return p ? p : ""; }
static bool is(yyjson_val *v,const char *text) { return yyjson_is_str(v) && yyjson_get_len(v)==strlen(text) && !memcmp(s(v),text,strlen(text)); }
static bool eq(yyjson_val *a,yyjson_val *b) { return a && b && bc_json_equal(a,b); }
static bool pin(yyjson_val *p,yyjson_val *v) { return eq(f(p,"id"),f(v,"id")) && eq(f(p,"content_hash"),f(v,"content_hash")); }
static BcStatus fail(Set *c,BcStatus status,const char *code,const char *path) {
    if(c->status==BC_OK)c->status=bc_error(c->error,status,code,path,"Exact EPD source identity, evidence, adjudication or source pin is unavailable");
    return c->status;
}
static bool step(Set *c) { return c->status==BC_OK && (c->checks++<SET_CHECKS || fail(c,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_CHECK_LIMIT","")==BC_OK); }
static void *alloc(void *a,size_t n) { return bc_alloc(a,n); }
static void *resize(void *a,void *p,size_t old,size_t n) { return bc_resize(a,p,old,n); }
static void release(void *a,void *p) { bc_free(a,p); }
static yyjson_alc alc(BcAllocator *a) { return (yyjson_alc){alloc,resize,release,a}; }
static yyjson_mut_val *object(Set *c) { yyjson_mut_val *v=c->status==BC_OK?yyjson_mut_obj(c->doc):NULL; if(!v&&c->status==BC_OK)(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");return v; }
static yyjson_mut_val *array(Set *c) { yyjson_mut_val *v=c->status==BC_OK?yyjson_mut_arr(c->doc):NULL; if(!v&&c->status==BC_OK)(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");return v; }
static yyjson_mut_val *copy(Set *c,yyjson_val *v) { yyjson_mut_val *r=c->status==BC_OK&&v?yyjson_val_mut_copy(c->doc,v):NULL;if(!r&&c->status==BC_OK)(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");return r; }
static bool put(Set *c,yyjson_mut_val *v,const char *key,yyjson_mut_val *value) {
    if(c->status!=BC_OK)return false;
    if(!value||!yyjson_mut_obj_put(v,yyjson_mut_strcpy(c->doc,key),value)){(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");return false;}return true;
}
static bool string(Set *c,yyjson_mut_val *v,const char *key,const char *text) { return put(c,v,key,c->status==BC_OK?yyjson_mut_strcpy(c->doc,text):NULL); }
static bool append(Set *c,yyjson_mut_val *v,yyjson_mut_val *value) {
    if(c->status!=BC_OK)return false;
    if(!value||!yyjson_mut_arr_append(v,value)){(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");return false;}return true;
}
static BcStatus freeze(Set *c,yyjson_mut_val *root,BcJson *out) {
    *out=(BcJson){0};if(c->status!=BC_OK)return c->status; yyjson_mut_doc_set_root(c->doc,root);
    yyjson_alc allocator=alc(c->a);size_t n=0;char *bytes=yyjson_mut_write_opts(c->doc,0,&allocator,&n,NULL);
    if(!bytes)return fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");
    BcJsonLimits limits=bc_json_limits();limits.max_bytes=64u*1024u*1024u;limits.max_nodes=2000000;
    c->status=bc_json_parse(c->a,bytes,n,&limits,out,c->error);bc_free(c->a,bytes);return c->status;
}
static yyjson_mut_val *ref(Set *c,yyjson_val *v) {
    yyjson_mut_val *r=object(c);(void)put(c,r,"id",copy(c,f(v,"id")));(void)put(c,r,"content_hash",copy(c,f(v,"content_hash")));return r;
}
static void seal(Set *c,yyjson_mut_val *v) {
    BcJson value={0};char hash[65];(void)freeze(c,v,&value);
    if(c->status==BC_OK)c->status=bc_canonical_digest(c->a,BC_CANONICAL_BASE,yyjson_doc_get_root(value.doc),"record",hash,c->error);
    if(c->status==BC_OK)(void)string(c,v,"content_hash",hash);
    bc_json_free(&value);
}
static size_t hash_key(const char *kind,const char *id,size_t mask) {
    uint64_t h=UINT64_C(14695981039346656037);const char *parts[]={kind,id};
    for(size_t j=0;j<2;j++){for(const unsigned char *p=(const unsigned char *)parts[j];*p;p++)h=(h^*p)*UINT64_C(1099511628211);h=(h^255u)*UINT64_C(1099511628211);}return(size_t)(h&(uint64_t)mask);
}
static Record *lookup(Set *c,const char *kind,const char *id,size_t *slot) {
    if(!c->index||!id)return NULL;
    size_t at=hash_key(kind,id,c->index_size-1);
    for(size_t i=0;i<c->index_size&&step(c);i++,at=(at+1)&(c->index_size-1)){
        if(!c->index[at]){if(slot)*slot=at;return NULL;}Record *r=&c->records[c->index[at]-1];
        if(!strcmp(r->kind,kind)&&is(f(r->value,"id"),id)){if(slot)*slot=at;return r;}
    }return NULL;
}
static yyjson_val *exact(Set *c,const char *kind,yyjson_val *wanted) {
    const char *id=s(yyjson_is_obj(wanted)?f(wanted,"id"):wanted);Record *r=lookup(c,kind,id,NULL);
    if(!r&&c->status==BC_OK)(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_REFERENCE_MISSING",kind);
    if(!r||c->status!=BC_OK)return NULL;
    if(!r->sealed){
        c->status=bc_schema_validate(c->schemas,"base",kind,r->value,c->error);
        if(c->status==BC_OK&&!is(f(r->value,"workspace_id"),c->sources->workspace_id))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_SCOPE",kind);
        if(c->status==BC_OK&&f(r->value,"content_hash")){char hash[65];c->status=bc_canonical_digest(c->a,BC_CANONICAL_BASE,r->value,"record",hash,c->error);if(c->status==BC_OK&&!is(f(r->value,"content_hash"),hash))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_RECORD_HASH",kind);}
        r->sealed=c->status==BC_OK;
    }
    if(c->status==BC_OK&&yyjson_is_obj(wanted)&&!pin(wanted,r->value))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_REFERENCE_HASH",kind);
    return c->status==BC_OK?r->value:NULL;
}
static void end(Set *c) { yyjson_mut_doc_free(c->doc);bc_free(c->a,c->records);bc_free(c->a,c->index); }
static BcStatus begin(Set *c,BcAllocator *a,BcSchemaRegistry *schemas,const BcEpdSourceSetSources *sources,const BcEpdSourceSetMetadata *meta,BcError *e) {
    *c=(Set){.a=a,.schemas=schemas,.sources=sources,.meta=meta,.error=e};
    if(!a||!schemas||!sources||!meta||!meta->id||!meta->created_at||!meta->created_by||!sources->workspace_id||!sources->project_id||(!sources->records&&sources->record_count))return fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT","");
    if(sources->record_count>SET_RECORDS)return fail(c,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_RECORD_LIMIT","");
    size_t size=0;c->index_size=8;while(c->index_size<sources->record_count*2)c->index_size*=2;
    if(!bc_size_multiply(sources->record_count,sizeof(*c->records),&size))return fail(c,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_SIZE","");
    c->records=bc_alloc(a,size?size:1);c->index=bc_alloc(a,c->index_size*sizeof(*c->index));
    if(!c->records||!c->index)return fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");
    memset(c->index,0,c->index_size*sizeof(*c->index));
    yyjson_alc allocator=alc(a);c->doc=yyjson_mut_doc_new(&allocator);if(!c->doc)return fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");c->reviews=array(c);
    for(size_t i=0;i<sources->record_count&&step(c);i++){
        const BcEpdSourceSetRecord *item=&sources->records[i];if(!item->definition||!yyjson_is_obj(item->value)||!yyjson_is_str(f(item->value,"id"))){(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_RECORD","");break;}
        size_t slot=0;Record *old=lookup(c,item->definition,s(f(item->value,"id")),&slot);
        if(old){if(!eq(old->value,item->value))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_AMBIGUOUS_RECORD","");continue;}
        c->records[i]=(Record){item->definition,item->value,false};c->index[slot]=i+1;
    }return c->status;
}
static bool contains(yyjson_val *values,yyjson_val *value) { for(size_t i=0;i<yyjson_arr_size(values);i++)if(eq(yyjson_arr_get(values,i),value))return true;return false; }
static yyjson_val *review_evidence(Set *c,yyjson_val *evidence) {
    yyjson_val *found=NULL;
    for(size_t i=0;i<c->sources->record_count&&step(c);i++){
        const BcEpdSourceSetRecord *r=&c->sources->records[i];if(strcmp(r->definition,"ReviewDecision")||!eq(f(r->value,"subject_id"),f(evidence,"id"))||!is(f(r->value,"subject_type"),"evidence_anchor")||!is(f(r->value,"approval_scope"),"evidence_anchor"))continue;
        if(found&&!eq(found,r->value)){(void)fail(c,BC_CONFLICT,"EPD_SOURCE_SET_REVIEW_AMBIGUOUS","Evidence");return NULL;}found=exact(c,"ReviewDecision",f(r->value,"id"));
    }
    yyjson_val *artifact=NULL;for(size_t i=0;i<yyjson_arr_size(c->sources->source_artifacts)&&step(c);i++){yyjson_val *v=yyjson_arr_get(c->sources->source_artifacts,i);if(eq(f(v,"artifact_id"),f(evidence,"source_document_id"))&&eq(f(v,"content_hash"),f(evidence,"source_content_hash")))artifact=v;}
    if(c->status==BC_OK&&(!artifact||!found||!is(f(found,"decision"),"accepted")||!pin(f(found,"subject_revision"),evidence)||!eq(f(found,"subject_content_hash"),f(evidence,"content_hash"))||!eq(f(found,"interpreted_value_hash"),f(evidence,"content_hash"))||yyjson_arr_size(f(found,"dependency_hashes"))!=1||!eq(yyjson_arr_get(f(found,"dependency_hashes"),0),f(artifact,"content_hash"))))
        (void)fail(c,BC_CONFLICT,"EPD_SOURCE_SET_EVIDENCE_REVIEW_REQUIRED","evidence_refs");
    if(c->status==BC_OK){char hash[65];c->status=bc_canonical_digest(c->a,BC_CANONICAL_BASE,found,"record",hash,c->error);bool present=false;
        for(size_t i=0;i<yyjson_mut_arr_size(c->reviews);i++)if(!strcmp(s(f(found,"id")),yyjson_mut_get_str(yyjson_mut_obj_get(yyjson_mut_arr_get(c->reviews,i),"id"))))present=true;
        if(!present){yyjson_mut_val *r=object(c);(void)put(c,r,"id",copy(c,f(found,"id")));(void)string(c,r,"content_hash",hash);(void)append(c,c->reviews,r);}
    }return c->status==BC_OK?found:NULL;
}
static bool identity_matches(yyjson_val *identity,yyjson_val *declaration) {
    const char *keys[]={"program_operator_namespace","program_document_id","version"};for(size_t i=0;i<3;i++)if(!eq(f(identity,keys[i]),f(declaration,keys[i])))return false;return true;
}
BcStatus bc_epd_source_set_identity(BcAllocator *a,yyjson_val *identity,char out[37],BcError *e) {
    if(!a||!out||!yyjson_is_obj(identity))return bc_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT","identity","Exact identity and output are required");
    char hash[65];BcStatus status=bc_canonical_digest(a,BC_CANONICAL_BASE,identity,"record",hash,e);if(status!=BC_OK)return status;
    hash[12]='8';const char variants[]="89ab";unsigned digit=(unsigned)(hash[16]<='9'?hash[16]-'0':hash[16]-'a'+10);hash[16]=variants[digit&3u];
    (void)snprintf(out,37,"%.8s-%.4s-%.4s-%.4s-%.12s",hash,hash+8,hash+12,hash+16,hash+20);return BC_OK;
}
static yyjson_mut_val *semantic_basis(Set *c,yyjson_val *v,size_t depth) {
    if(depth>64||!step(c)){if(c->status==BC_OK)(void)fail(c,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_BASIS_DEPTH","");return NULL;}
    if(yyjson_is_obj(v)){yyjson_mut_val *r=object(c);yyjson_obj_iter it=yyjson_obj_iter_with(v);yyjson_val *key;
        while((key=yyjson_obj_iter_next(&it)))if(strcmp(s(key),"evidence_ids")){
            yyjson_val *value=yyjson_obj_iter_get_val(key);
            if(yyjson_is_str(value)&&(!strcmp(s(key),"quantity")||(!strcmp(s(key),"value")&&f(v,"unit")))){
                BcString decimal={0};if(c->status==BC_OK)c->status=bc_decimal_normalize_number(c->a,bc_json_string(value),&decimal,c->error);
                if(c->status==BC_OK)(void)string(c,r,s(key),decimal.data);
                bc_string_free(&decimal);
            }else (void)put(c,r,s(key),semantic_basis(c,value,depth+1));
        }return r;}
    if(yyjson_is_arr(v)){yyjson_mut_val *r=array(c);for(size_t i=0;i<yyjson_arr_size(v);i++)(void)append(c,r,semantic_basis(c,yyjson_arr_get(v,i),depth+1));return r;}return copy(c,v);
}
static void meta(Set *c,yyjson_mut_val *v) { if(c->status!=BC_OK)return;(void)string(c,v,"id",c->meta->id);(void)string(c,v,"workspace_id",c->sources->workspace_id);(void)string(c,v,"project_id",c->sources->project_id);(void)string(c,v,"created_at",c->meta->created_at);(void)string(c,v,"created_by",c->meta->created_by); }
typedef struct { char key[65];BcJson scope;yyjson_val *product,*impact;size_t representation; } Claim;
static int claim_order(const void *a,const void *b) { const Claim *x=a,*y=b;int order=strcmp(x->key,y->key);if(!order)order=(x->representation>y->representation)-(x->representation<y->representation);return order?order:strcmp(s(f(x->impact,"id")),s(f(y->impact,"id"))); }
static int value_id_order(const void *a,const void *b) { return strcmp(s(*(yyjson_val *const *)a),s(*(yyjson_val *const *)b)); }
static void scope(Set *c,Claim *claim) {
    yyjson_val *impact=claim->impact,*product=claim->product;BcJson basis={0};char basis_hash[65];
    (void)freeze(c,semantic_basis(c,f(impact,"reference_basis"),0),&basis);
    if(c->status==BC_OK)c->status=bc_canonical_digest(c->a,BC_CANONICAL_BASE,yyjson_doc_get_root(basis.doc),"record",basis_hash,c->error);
    bc_json_free(&basis);
    char product_basis_hash[65];(void)freeze(c,semantic_basis(c,f(product,"reference_basis"),0),&basis);
    if(c->status==BC_OK)c->status=bc_canonical_digest(c->a,BC_CANONICAL_BASE,yyjson_doc_get_root(basis.doc),"record",product_basis_hash,c->error);
    bc_json_free(&basis);
    if(c->status==BC_OK&&strcmp(basis_hash,product_basis_hash))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_PRODUCT_BASIS","reference_basis");
    yyjson_mut_val *v=object(c);const char *keys[]={"method","indicator_id","numerator_unit","module_registry_revision_id","source_scenario_id"};
    for(size_t i=0;i<5;i++)(void)put(c,v,keys[i],copy(c,f(impact,keys[i])));
    (void)put(c,v,"product_id",copy(c,f(product,"product_id")));(void)put(c,v,"product_variant_id",copy(c,f(product,"product_variant_id")));
    (void)put(c,v,"plant_id",f(product,"plant_id")?copy(c,f(product,"plant_id")):(c->status==BC_OK?yyjson_mut_null(c->doc):NULL));
    (void)put(c,v,"representativeness",copy(c,f(f(impact,"status"),"representativeness")));
    (void)string(c,v,"reference_basis_hash",basis_hash);
    yyjson_val *modules=f(impact,"covered_module_ids");size_t n=yyjson_arr_size(modules);yyjson_val **ordered=c->status==BC_OK?bc_alloc(c->a,(n?n:1)*sizeof(*ordered)):NULL;
    if(!ordered&&c->status==BC_OK)(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");
    for(size_t i=0;i<n&&step(c);i++)ordered[i]=yyjson_arr_get(modules,i);
    if(c->status==BC_OK)qsort(ordered,n,sizeof(*ordered),value_id_order);
    yyjson_mut_val *sorted=array(c);
    for(size_t i=0;i<n&&step(c);i++)(void)append(c,sorted,copy(c,ordered[i]));
    bc_free(c->a,ordered);(void)put(c,v,"covered_module_ids",sorted);
    (void)freeze(c,v,&claim->scope);if(c->status==BC_OK)c->status=bc_canonical_digest(c->a,BC_CANONICAL_BASE,yyjson_doc_get_root(claim->scope.doc),"record",claim->key,c->error);
}
BcStatus bc_epd_source_set_build(BcAllocator *a,BcSchemaRegistry *schemas,const BcEpdSourceSetSources *sources,yyjson_val *input,const BcEpdSourceSetMetadata *metadata,BcJson *out,BcError *e) {
    if(!out)return bc_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT","","Output is required");
    *out=(BcJson){0};Set c={0};(void)begin(&c,a,schemas,sources,metadata,e);
    if(c.status==BC_OK)c.status=bc_schema_validate(schemas,"epd_set_rt","SourceSetInput",input,e);
    yyjson_val *representations=f(input,"representations");size_t count=0;
    for(size_t i=0;i<yyjson_arr_size(representations)&&step(&c);i++){size_t n=yyjson_arr_size(f(yyjson_arr_get(representations,i),"claims"));if(n>SET_CLAIMS-count){(void)fail(&c,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_CLAIM_LIMIT","");break;}count+=n;}
    Claim *claims=c.status==BC_OK?bc_alloc(a,(count?count:1)*sizeof(*claims)):NULL;if(!claims&&c.status==BC_OK)(void)fail(&c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");if(claims)memset(claims,0,count*sizeof(*claims));size_t used=0;
    for(size_t i=0;i<yyjson_arr_size(representations)&&step(&c);i++){
        yyjson_val *representation=yyjson_arr_get(representations,i),*source=f(representation,"source");bool artifact=false;
        for(size_t j=0;j<yyjson_arr_size(sources->source_artifacts)&&step(&c);j++){yyjson_val *v=yyjson_arr_get(sources->source_artifacts,j);if(eq(f(v,"artifact_id"),f(source,"artifact_id"))&&eq(f(v,"content_hash"),f(source,"content_hash"))&&eq(f(v,"media_type"),f(source,"media_type")))artifact=true;}
        if(c.status==BC_OK&&!artifact)(void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARTIFACT_PIN","source");
        for(size_t j=0;j<i&&step(&c);j++)if(eq(f(f(yyjson_arr_get(representations,j),"source"),"artifact_id"),f(source,"artifact_id")))(void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_DUPLICATE_SOURCE","representations");
        yyjson_val *declaration=exact(&c,"DeclarationRevision",f(representation,"declaration_ref"));
        if(c.status==BC_OK&&!identity_matches(f(input,"identity"),declaration))(void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_DECLARATION_IDENTITY","identity");
        yyjson_val *anchors=f(representation,"identity_evidence_refs");
        for(size_t j=0;j<yyjson_arr_size(anchors)&&step(&c);j++){yyjson_val *evidence=exact(&c,"Evidence",yyjson_arr_get(anchors,j));if(c.status==BC_OK&&(!eq(f(evidence,"source_document_id"),f(source,"artifact_id"))||!eq(f(evidence,"source_content_hash"),f(source,"content_hash"))))(void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_IDENTITY_EVIDENCE_SOURCE","identity_evidence_refs");(void)review_evidence(&c,evidence);}
        yyjson_val *rows=f(representation,"claims");
        for(size_t j=0;j<yyjson_arr_size(rows)&&step(&c);j++){
            yyjson_val *row=yyjson_arr_get(rows,j);Claim *claim=&claims[used++];claim->representation=i;claim->product=exact(&c,"ProductRevision",f(row,"product_ref"));claim->impact=exact(&c,"ImpactObservation",f(row,"impact_ref"));
            if(c.status==BC_OK&&(!eq(f(claim->product,"product_variant_id"),f(claim->impact,"product_variant_id"))||!contains(f(claim->product,"declaration_revision_ids"),f(declaration,"id"))||!eq(f(claim->impact,"declaration_revision_id"),f(declaration,"id"))))(void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_PRODUCT_VARIANT_BINDING","claims");
            yyjson_val *evidence_ids=f(claim->impact,"evidence_ids");if(c.status==BC_OK&&!yyjson_arr_size(evidence_ids))(void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_CELL_EVIDENCE_REQUIRED","claims");
            for(size_t k=0;k<yyjson_arr_size(evidence_ids)&&step(&c);k++){yyjson_val *evidence=exact(&c,"Evidence",yyjson_arr_get(evidence_ids,k));if(c.status==BC_OK&&(!eq(f(evidence,"source_document_id"),f(source,"artifact_id"))||!eq(f(evidence,"source_content_hash"),f(source,"content_hash"))))(void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_CELL_EVIDENCE_SOURCE","claims");(void)review_evidence(&c,evidence);}
            if(c.status==BC_OK)scope(&c,claim);
        }
    }
    if(c.status==BC_OK)qsort(claims,used,sizeof(*claims),claim_order);
    yyjson_mut_val *cells=array(&c);size_t cell_count=0;
    for(size_t i=0;i<used&&step(&c);){size_t next=i+1;while(next<used&&!strcmp(claims[i].key,claims[next].key)&&step(&c))next++;
        if(++cell_count>SET_CELLS||next-i>16){(void)fail(&c,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_CELL_LIMIT","cells");break;}
        bool consistent=true,known=is(f(claims[i].impact,"declaration_state"),"declared")&&f(claims[i].impact,"value");
        unsigned observed=0,expected=0;
        yyjson_val *cell_scope=yyjson_doc_get_root(claims[i].scope.doc);
        for(size_t j=0;j<used&&step(&c);j++){
            yyjson_val *other=yyjson_doc_get_root(claims[j].scope.doc);
            if(eq(f(cell_scope,"product_id"),f(other,"product_id"))&&eq(f(cell_scope,"product_variant_id"),f(other,"product_variant_id"))&&
                eq(f(cell_scope,"plant_id"),f(other,"plant_id"))&&eq(f(cell_scope,"reference_basis_hash"),f(other,"reference_basis_hash")))expected|=1u<<(unsigned)claims[j].representation;
        }
        yyjson_mut_val *observations=array(&c);
        for(size_t j=i;j<next&&step(&c);j++){
            yyjson_val *impact=claims[j].impact;
            observed|=1u<<(unsigned)claims[j].representation;
            if(j>i&&claims[j].representation==claims[j-1].representation)(void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_DUPLICATE_CELL","claims");
            if(!eq(f(impact,"declaration_state"),f(claims[i].impact,"declaration_state")))consistent=false;
            if(c.status==BC_OK&&known&&f(impact,"value")){int comparison=0;c.status=bc_decimal_compare_numbers(bc_json_string(f(claims[i].impact,"value")),bc_json_string(f(impact,"value")),&comparison,e);if(comparison)consistent=false;}else if(known||f(impact,"value"))consistent=false;
            yyjson_mut_val *v=object(&c),*refs=array(&c);char number[8];(void)snprintf(number,sizeof(number),"%zu",claims[j].representation);
            (void)put(&c,v,"representation_index",c.status==BC_OK?yyjson_mut_rawcpy(c.doc,number):NULL);(void)put(&c,v,"product_ref",ref(&c,claims[j].product));(void)put(&c,v,"impact_ref",ref(&c,impact));(void)put(&c,v,"declaration_state",copy(&c,f(impact,"declaration_state")));
            (void)put(&c,v,"value",f(impact,"value")?copy(&c,f(impact,"value")):(c.status==BC_OK?yyjson_mut_null(c.doc):NULL));yyjson_val *ids=f(impact,"evidence_ids");
            for(size_t k=0;k<yyjson_arr_size(ids)&&step(&c);k++)(void)append(&c,refs,ref(&c,exact(&c,"Evidence",yyjson_arr_get(ids,k))));
            (void)put(&c,v,"evidence_refs",refs);(void)append(&c,observations,v);
        }
        yyjson_mut_val *cell=object(&c);(void)string(&c,cell,"cell_key",claims[i].key);(void)put(&c,cell,"scope",copy(&c,cell_scope));(void)string(&c,cell,"state",!consistent?"conflict":known&&observed==expected?"consistent":"unknown");(void)put(&c,cell,"observations",observations);(void)append(&c,cells,cell);i=next;
    }
    yyjson_mut_val *root=object(&c);meta(&c,root);const char *keys[]={"identity","representations","reason"};for(size_t i=0;i<3;i++)(void)put(&c,root,keys[i],copy(&c,f(input,keys[i])));(void)put(&c,root,"previous_ref",copy(&c,f(input,"expected_previous_ref")));
    /* The caller supplies the exact catalogue/evidence closure, including
     * product basis, properties and declaration evidence. Those current anchor
     * heads are part of custody even when not repeated in a numeric cell. */
    for(size_t i=0;c.status==BC_OK&&i<sources->record_count&&step(&c);i++)
        if(!strcmp(sources->records[i].definition,"Evidence"))
            (void)review_evidence(&c,exact(&c,"Evidence",f(sources->records[i].value,"id")));
    char identity[37]={0};if(c.status==BC_OK)c.status=bc_epd_source_set_identity(a,f(input,"identity"),identity,e);(void)string(&c,root,"identity_key",identity);(void)put(&c,root,"cells",cells);(void)put(&c,root,"evidence_review_refs",c.reviews);seal(&c,root);(void)freeze(&c,root,out);
    if(c.status==BC_OK)c.status=bc_schema_validate_ex(schemas,"epd_set_rt","SourceSet",yyjson_doc_get_root(out->doc),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    for(size_t i=0;i<used;i++)bc_json_free(&claims[i].scope);
    bc_free(a,claims);BcStatus result=c.status;end(&c);if(result!=BC_OK)bc_json_free(out);return result;
}
static void ledger(Set *c,const char *kind,yyjson_val *value) {
    if(c->status!=BC_OK)return;
    c->status=bc_schema_validate_ex(c->schemas,"epd_set_rt",kind,value,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,c->error);
    char hash[65];
    if(c->status==BC_OK)c->status=bc_canonical_digest(c->a,BC_CANONICAL_BASE,value,"record",hash,c->error);
    if(c->status==BC_OK&&!is(f(value,"content_hash"),hash))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_LEDGER_HASH",kind);
}
static void subject(Set *c,const char *kind,yyjson_val *value,yyjson_val *workspace){
    if(c->status!=BC_OK)return;
    c->status=bc_schema_validate(c->schemas,"base",kind,value,c->error);
    char hash[65];if(c->status==BC_OK)c->status=bc_canonical_digest(c->a,BC_CANONICAL_BASE,value,"record",hash,c->error);
    if(c->status==BC_OK&&!is(f(value,"content_hash"),hash))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_RECORD_HASH",kind);
    if(c->status==BC_OK&&!eq(f(value,"workspace_id"),workspace))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_SCOPE",kind);
}
static yyjson_val *find_cell(yyjson_val *source_set,yyjson_val *key) {
    yyjson_val *cells=f(source_set,"cells");
    for(size_t i=0;i<yyjson_arr_size(cells);i++)if(eq(f(yyjson_arr_get(cells,i),"cell_key"),key))return yyjson_arr_get(cells,i);
    return NULL;
}
static yyjson_val *chosen_observation(yyjson_val *cell,yyjson_val *wanted) {
    yyjson_val *rows=f(cell,"observations");
    for(size_t i=0;i<yyjson_arr_size(rows);i++)if(eq(f(yyjson_arr_get(rows,i),"impact_ref"),wanted))return yyjson_arr_get(rows,i);
    return NULL;
}
static bool cell_evidence(yyjson_val *source_set,yyjson_val *cell,yyjson_val *wanted) {
    yyjson_val *rows=f(cell,"observations");
    for(size_t i=0;i<yyjson_arr_size(rows);i++)if(contains(f(yyjson_arr_get(rows,i),"evidence_refs"),wanted))return true;
    rows=f(source_set,"representations");
    for(size_t i=0;i<yyjson_arr_size(rows);i++)if(contains(f(yyjson_arr_get(rows,i),"identity_evidence_refs"),wanted))return true;
    return false;
}
static void decisions(Set *c,yyjson_val *source_set,yyjson_val *input,bool check_evidence) {
    yyjson_val *rows=f(input,"cell_decisions"),*cells=f(source_set,"cells");
    bool accepted=is(f(input,"decision"),"accepted");
    if(c->status==BC_OK&&((accepted&&yyjson_arr_size(rows)!=yyjson_arr_size(cells))||(!accepted&&yyjson_arr_size(rows))))
        (void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_ALL_CELLS_REQUIRED","cell_decisions");
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(c);i++){
        yyjson_val *row=yyjson_arr_get(rows,i),*cell=find_cell(source_set,f(row,"cell_key"));
        if(!cell){(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_CELL_UNKNOWN","cell_decisions");break;}
        for(size_t j=0;j<i&&step(c);j++)if(eq(f(yyjson_arr_get(rows,j),"cell_key"),f(row,"cell_key")))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_CELL_DUPLICATE","cell_decisions");
        bool select=is(f(row,"decision"),"select");yyjson_val *chosen=select?chosen_observation(cell,f(row,"selected_observation_ref")):NULL;
        if(c->status==BC_OK&&((select&&(!chosen||!is(f(chosen,"declaration_state"),"declared")||yyjson_is_null(f(chosen,"value"))))||(!select&&!yyjson_is_null(f(row,"selected_observation_ref")))))
            (void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_SELECTION_INVALID","selected_observation_ref");
        yyjson_val *proofs=f(row,"evidence_refs"),*required=f(chosen,"evidence_refs");
        for(size_t j=0;j<yyjson_arr_size(required)&&step(c);j++)if(!contains(proofs,yyjson_arr_get(required,j)))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_SELECTED_EVIDENCE_REQUIRED","evidence_refs");
        for(size_t j=0;j<yyjson_arr_size(proofs)&&step(c);j++){
            yyjson_val *proof=yyjson_arr_get(proofs,j);
            if(!cell_evidence(source_set,cell,proof))(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_UNRELATED_EVIDENCE","evidence_refs");
            if(check_evidence)(void)review_evidence(c,exact(c,"Evidence",proof));
        }
    }
}
BcStatus bc_epd_source_set_review(BcAllocator *a,BcSchemaRegistry *schemas,const BcEpdSourceSetSources *sources,yyjson_val *source_set,yyjson_val *input,yyjson_val *previous,const BcEpdSourceSetMetadata *metadata,BcJson *out,BcError *e) {
    if(!out)return bc_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT","","Output is required");
    *out=(BcJson){0};Set c={0};(void)begin(&c,a,schemas,sources,metadata,e);ledger(&c,"SourceSet",source_set);
    if(c.status==BC_OK)c.status=bc_schema_validate(schemas,"epd_set_rt","SourceSetReviewInput",input,e);
    if(c.status==BC_OK&&(!pin(f(input,"expected_source_set_ref"),source_set)||!is(f(source_set,"workspace_id"),sources->workspace_id)||!is(f(source_set,"project_id"),sources->project_id)))
        (void)fail(&c,BC_CONFLICT,"EPD_SOURCE_SET_REVIEW_CAS","expected_source_set_ref");
    if(previous){ledger(&c,"SourceSetReview",previous);if(c.status==BC_OK&&!pin(f(previous,"source_set_ref"),source_set))(void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_PREVIOUS_REVIEW","previous_review_ref");}
    bool accepted=is(f(input,"decision"),"accepted");BcJson rebuilt={0},request={0};
    if(c.status==BC_OK&&accepted){
        yyjson_mut_val *v=object(&c);const char *keys[]={"identity","representations","reason"};
        for(size_t i=0;i<3;i++)(void)put(&c,v,keys[i],copy(&c,f(source_set,keys[i])));
        (void)put(&c,v,"expected_previous_ref",copy(&c,f(source_set,"previous_ref")));(void)freeze(&c,v,&request);
        BcEpdSourceSetMetadata original={s(f(source_set,"id")),s(f(source_set,"created_at")),s(f(source_set,"created_by"))};
        if(c.status==BC_OK)c.status=bc_epd_source_set_build(a,schemas,sources,yyjson_doc_get_root(request.doc),&original,&rebuilt,e);
        if(c.status==BC_OK&&!eq(source_set,yyjson_doc_get_root(rebuilt.doc)))(void)fail(&c,BC_CONFLICT,"EPD_SOURCE_SET_EVIDENCE_CHANGED","source_set_ref");
    }
    decisions(&c,source_set,input,accepted);
    yyjson_mut_val *root=object(&c);meta(&c,root);const char *keys[]={"decision","cell_decisions","reason"};for(size_t i=0;i<3;i++)(void)put(&c,root,keys[i],copy(&c,f(input,keys[i])));
    (void)put(&c,root,"source_set_ref",ref(&c,source_set));(void)put(&c,root,"identity_key",copy(&c,f(source_set,"identity_key")));
    (void)put(&c,root,"previous_review_ref",previous?ref(&c,previous):(c.status==BC_OK?yyjson_mut_null(c.doc):NULL));
    (void)put(&c,root,"evidence_review_refs",accepted?copy(&c,f(source_set,"evidence_review_refs")):array(&c));
    seal(&c,root);(void)freeze(&c,root,out);if(c.status==BC_OK)c.status=bc_schema_validate_ex(schemas,"epd_set_rt","SourceSetReview",yyjson_doc_get_root(out->doc),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    bc_json_free(&rebuilt);bc_json_free(&request);BcStatus result=c.status;end(&c);if(result!=BC_OK)bc_json_free(out);return result;
}
BcStatus bc_epd_source_set_eligibility(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *facts,yyjson_val *declaration,yyjson_val *product,yyjson_val *impact,bool *associated,bool *selected,BcError *e) {
    if(!associated||!selected)return bc_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT","","Eligibility outputs are required");
    *associated=false;*selected=true;
    if(!facts)return BC_OK;
    if(!a||!schemas||!yyjson_is_arr(facts)||yyjson_arr_size(facts)>512)return bc_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_CAPTURE_INVALID","","Captured exact source-set facts must be a bounded array");
    Set c={.a=a,.schemas=schemas,.error=e};yyjson_val *found=NULL;
    for(size_t i=0;i<yyjson_arr_size(facts)&&step(&c);i++){
        yyjson_val *details=yyjson_arr_get(facts,i),*set=f(details,"source_set");if(!identity_matches(f(set,"identity"),declaration))continue;
        if(found){(void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_CURRENT_AMBIGUOUS","identity");break;}found=details;
    }
    if(!found)return c.status;
    *associated=true;*selected=false;yyjson_val *set=f(found,"source_set"),*review=f(found,"review"),*programme=f(found,"programme_status");
    if(c.status==BC_OK)c.status=bc_schema_validate_ex(schemas,"epd_set_rt","SourceSetDetails",found,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    ledger(&c,"SourceSet",set);
    subject(&c,"DeclarationRevision",declaration,f(set,"workspace_id"));
    subject(&c,"ImpactObservation",impact,f(set,"workspace_id"));
    if(product)subject(&c,"ProductRevision",product,f(set,"workspace_id"));
    bool declaration_pinned=false;yyjson_val *representations=f(set,"representations");
    for(size_t i=0;i<yyjson_arr_size(representations)&&step(&c);i++)
        if(pin(f(yyjson_arr_get(representations,i),"declaration_ref"),declaration))declaration_pinned=true;
    if(c.status==BC_OK&&!declaration_pinned)(void)fail(&c,BC_CONFLICT,"EPD_SOURCE_SET_DECLARATION_PIN","declaration_ref");
    if(c.status==BC_OK&&(!eq(f(impact,"declaration_revision_id"),f(declaration,"id"))||
        (product&&(!eq(f(product,"product_variant_id"),f(impact,"product_variant_id"))||!contains(f(product,"declaration_revision_ids"),f(declaration,"id"))))))
        (void)fail(&c,BC_INVALID_INPUT,"EPD_SOURCE_SET_FACTOR_REFERENCE","impact_ref");
    if(c.status==BC_OK&&(!yyjson_is_obj(review)||!is(f(review,"decision"),"accepted")||!pin(f(review,"source_set_ref"),set)||!pin(f(found,"current_source_set_ref"),set)))
        (void)fail(&c,BC_CONFLICT,"EPD_SOURCE_SET_NOT_ADJUDICATED","source_set_ref");
    ledger(&c,"SourceSetReview",review);
    if(c.status==BC_OK&&(!yyjson_is_obj(programme)||!is(f(programme,"status"),"active")||!eq(f(programme,"identity_key"),f(set,"identity_key"))||!pin(f(programme,"source_set_ref"),set)||!identity_matches(f(programme,"identity"),declaration)))
        (void)fail(&c,BC_CONFLICT,"EPD_DECLARATION_PROGRAMME_UNAVAILABLE","programme_status");
    ledger(&c,"ProgrammeStatus",programme);
    if(c.status==BC_OK&&!yyjson_is_true(f(found,"available_for_new_numeric_use")))
        (void)fail(&c,BC_CONFLICT,"EPD_SOURCE_SET_CAPTURE_UNAVAILABLE","source_set_ref");
    decisions(&c,set,review,false);
    yyjson_val *rows=f(review,"cell_decisions");
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(&c);i++){
        yyjson_val *decision=yyjson_arr_get(rows,i);
        yyjson_val *cell=find_cell(set,f(decision,"cell_key")),*cell_scope=f(cell,"scope");
        yyjson_val *observation=chosen_observation(cell,f(decision,"selected_observation_ref"));
        bool plant=f(product,"plant_id")?eq(f(product,"plant_id"),f(cell_scope,"plant_id")):yyjson_is_null(f(cell_scope,"plant_id"));
        if(is(f(decision,"decision"),"select")&&pin(f(decision,"selected_observation_ref"),impact)&&
            pin(f(observation,"product_ref"),product)&&eq(f(cell_scope,"product_id"),f(product,"product_id"))&&
            eq(f(cell_scope,"product_variant_id"),f(product,"product_variant_id"))&&plant)*selected=true;
    }
    return c.status;
}
/* A request-local bounded index keeps selected-flow gates linear in ordinary
 * inventories. Historical records remain in the frozen bundle, while only the
 * exact selected Product/Impact pair is evaluated and memoized. */
#define GATE_RECORDS 200000u
typedef struct { const char *kind,*key,*secondary; yyjson_val *value; size_t next; } GateRecord;
typedef struct { Set c; GateRecord *records; size_t *index,capacity,count,index_size; } Gate;
static GateRecord *gate_lookup_pair(Gate *g,const char *kind,const char *key,const char *secondary,size_t *slot) {
    if(!g->index||!key)return NULL;
    size_t at=(hash_key(kind,key,g->index_size-1)^hash_key(secondary?secondary:"","",g->index_size-1));
    for(size_t i=0;i<g->index_size&&step(&g->c);i++,at=(at+1)&(g->index_size-1)){
        if(!g->index[at]){if(slot)*slot=at;return NULL;}
        GateRecord *r=&g->records[g->index[at]-1];
        if(!strcmp(r->kind,kind)&&!strcmp(r->key,key)&&((!secondary&&!r->secondary)||(secondary&&r->secondary&&!strcmp(secondary,r->secondary)))){if(slot)*slot=at;return r;}
    }
    if(g->c.status==BC_OK)(void)fail(&g->c,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_GATE_INDEX_LIMIT","");
    return NULL;
}
static GateRecord *gate_lookup(Gate *g,const char *kind,const char *key,size_t *slot) { return gate_lookup_pair(g,kind,key,NULL,slot); }
static GateRecord *gate_put_pair(Gate *g,const char *kind,const char *key,const char *secondary,yyjson_val *value,bool multiple) {
    size_t slot=0;GateRecord *old=gate_lookup_pair(g,kind,key,secondary,&slot);
    if(old&&!multiple){if(!eq(old->value,value))(void)fail(&g->c,BC_INVALID_INPUT,"EPD_SOURCE_SET_AMBIGUOUS_RECORD",kind);return old;}
    if(g->c.status!=BC_OK)return NULL;
    if(g->count>=g->capacity){(void)fail(&g->c,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_GATE_RECORD_LIMIT","");return NULL;}
    GateRecord *r=&g->records[g->count];*r=(GateRecord){kind,key,secondary,value,multiple?g->index[slot]:0};g->index[slot]=++g->count;return r;
}
static GateRecord *gate_put(Gate *g,const char *kind,const char *key,yyjson_val *value,bool multiple) { return gate_put_pair(g,kind,key,NULL,value,multiple); }
static yyjson_val *gate_record(Gate *g,const char *kind,yyjson_val *id) {
    GateRecord *r=yyjson_is_str(id)?gate_lookup(g,kind,s(id),NULL):NULL;return r?r->value:NULL;
}
static void gate_array(Gate *g,const char *kind,yyjson_val *rows) {
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(&g->c);i++){
        yyjson_val *v=yyjson_arr_get(rows,i),*id=f(v,"id");
        if(!yyjson_is_str(id)||yyjson_get_len(id)!=36){(void)fail(&g->c,BC_INVALID_INPUT,"EPD_SOURCE_SET_FACTOR_REFERENCE",kind);break;}
        (void)gate_put(g,kind,s(id),v,false);
    }
}
static BcStatus gate_begin(Gate *g,BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *bundle,bool products,BcError *e) {
    *g=(Gate){.c={.a=a,.schemas=schemas,.error=e}};
    if(!a||!yyjson_is_obj(bundle))return fail(&g->c,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT","");
    size_t capacity=8;const char *arrays[]={"factor_observations","declaration_revisions","product_revisions","material_uses","mapping_decisions"};
    for(size_t i=0;i<(products?5u:2u);i++){
        size_t count=yyjson_arr_size(f(bundle,arrays[i]));size_t multiplier=i==1?2:i==4?2:1;
        if(count>GATE_RECORDS/multiplier||capacity>GATE_RECORDS-count*multiplier)return fail(&g->c,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_GATE_RECORD_LIMIT",arrays[i]);
        capacity+=count*multiplier;
    }
    yyjson_val *selections=f(bundle,"factor_selections");
    if(products)for(size_t i=0;i<yyjson_arr_size(selections)&&step(&g->c);i++){
        size_t count=yyjson_arr_size(f(yyjson_arr_get(selections,i),"factor_observation_ids"));
        if(count>GATE_RECORDS/2||capacity>GATE_RECORDS-count*2)return fail(&g->c,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_GATE_RECORD_LIMIT","factor_selections");
        capacity+=count*2;
    }
    if(g->c.status!=BC_OK)return g->c.status;
    g->capacity=capacity;g->index_size=8;while(g->index_size<capacity*2)g->index_size*=2;
    g->records=bc_alloc(a,capacity*sizeof(*g->records));g->index=bc_alloc(a,g->index_size*sizeof(*g->index));
    if(!g->records||!g->index)return fail(&g->c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");
    memset(g->index,0,g->index_size*sizeof(*g->index));
    gate_array(g,"impact",f(bundle,"factor_observations"));gate_array(g,"declaration",f(bundle,"declaration_revisions"));
    if(products){
        gate_array(g,"product",f(bundle,"product_revisions"));gate_array(g,"material",f(bundle,"material_uses"));
        yyjson_val *mappings=f(bundle,"mapping_decisions");
        for(size_t i=0;i<yyjson_arr_size(mappings)&&step(&g->c);i++){
            yyjson_val *mapping=yyjson_arr_get(mappings,i);if(!is(f(mapping,"decision"),"accepted"))continue;
            yyjson_val *material=gate_record(g,"material",f(mapping,"material_use_id"));
            yyjson_val *product=gate_record(g,"product",f(f(mapping,"product_revision"),"id"));
            if(!material||!product||!pin(f(mapping,"product_revision"),product)||!yyjson_is_str(f(material,"physical_scope_id"))){(void)fail(&g->c,BC_INVALID_INPUT,"EPD_SOURCE_SET_FACTOR_REFERENCE","mapping_decisions");break;}
            const char *scope=s(f(material,"physical_scope_id"));
            if(!gate_lookup_pair(g,"scope-product-used",scope,s(f(product,"id")),NULL)){
                (void)gate_put_pair(g,"scope-product-used",scope,s(f(product,"id")),product,false);
                (void)gate_put(g,"scope-product",scope,product,true);
            }
        }
    }
    return g->c.status;
}
static void gate_end(Gate *g) { end(&g->c);bc_free(g->c.a,g->records);bc_free(g->c.a,g->index); }
static bool physical_factor_source(Gate *g,yyjson_val *bundle,yyjson_val *scope,yyjson_val *impact) {
    yyjson_val *id=f(impact,"id"),*plans=f(bundle,"transport_plans");
    for(size_t i=0;i<yyjson_arr_size(plans)&&step(&g->c);i++){
        yyjson_val *legs=f(yyjson_arr_get(plans,i),"legs");
        for(size_t j=0;j<yyjson_arr_size(legs)&&step(&g->c);j++)if(eq(f(yyjson_arr_get(legs,j),"factor_observation_id"),id))return true;
    }
    const char *arrays[]={"energy_inputs","water_inputs"};
    for(size_t a=0;a<2;a++){
        yyjson_val *inputs=f(bundle,arrays[a]);
        for(size_t i=0;i<yyjson_arr_size(inputs)&&step(&g->c);i++){
            yyjson_val *input=yyjson_arr_get(inputs,i);if(!eq(f(input,"project_id"),scope))continue;
            yyjson_val *years=f(input,"year_values");
            for(size_t j=0;j<yyjson_arr_size(years)&&step(&g->c);j++)if(eq(f(yyjson_arr_get(years,j),"factor_observation_id"),id))return true;
        }
    }
    yyjson_val *routes=f(f(bundle,"lifecycle_plan"),"end_of_life_routes");
    for(size_t i=0;i<yyjson_arr_size(routes)&&step(&g->c);i++)if(contains(f(yyjson_arr_get(routes,i),"factor_observation_ids"),id))return true;
    return false;
}
static yyjson_val *physical_product(Gate *g,yyjson_val *facts,yyjson_val *declaration,yyjson_val *impact) {
    GateRecord *cached=gate_lookup(g,"physical-product",s(f(impact,"id")),NULL);if(cached)return cached->value;
    yyjson_val *product=NULL;
    for(size_t i=0;i<g->count&&step(&g->c);i++){
        GateRecord *r=&g->records[i];if(strcmp(r->kind,"product")||!eq(f(r->value,"product_variant_id"),f(impact,"product_variant_id"))||!contains(f(r->value,"declaration_revision_ids"),f(declaration,"id")))continue;
        bool associated=false,selected=true;
        g->c.status=bc_epd_source_set_eligibility(g->c.a,g->c.schemas,facts,declaration,r->value,impact,&associated,&selected,g->c.error);
        if(g->c.status!=BC_OK||!selected)continue;
        if(product&&!eq(product,r->value)){(void)fail(&g->c,BC_INVALID_INPUT,"EPD_SOURCE_SET_SELECTED_PRODUCT_AMBIGUOUS","factor_selections");break;}product=r->value;
    }
    if(product&&g->c.status==BC_OK)(void)gate_put(g,"physical-product",s(f(impact,"id")),product,false);
    return product;
}
BcStatus bc_epd_source_set_bundle_declarations(BcAllocator *a,yyjson_val *bundle,BcJson *out,BcError *e){
    if(!out)return bc_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT","","Output is required");
    *out=(BcJson){0};Gate g={0};(void)gate_begin(&g,a,NULL,bundle,false,e);Set *c=&g.c;
    yyjson_alc allocator=alc(a);if(c->status==BC_OK)c->doc=yyjson_mut_doc_new(&allocator);
    if(c->status==BC_OK&&!c->doc)(void)fail(c,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED","");
    yyjson_mut_val *values=array(c);yyjson_val *rows=f(bundle,"factor_selections");
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(c);i++){
        yyjson_val *ids=f(yyjson_arr_get(rows,i),"factor_observation_ids");
        for(size_t j=0;j<yyjson_arr_size(ids)&&step(c);j++){
            yyjson_val *impact=gate_record(&g,"impact",yyjson_arr_get(ids,j));
            yyjson_val *declaration=gate_record(&g,"declaration",f(impact,"declaration_revision_id"));
            if(!impact||!declaration){(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_FACTOR_REFERENCE","factor_selections");break;}
            if(!gate_lookup(&g,"used-declaration",s(f(declaration,"id")),NULL)){
                (void)gate_put(&g,"used-declaration",s(f(declaration,"id")),declaration,false);
                (void)append(c,values,copy(c,declaration));
            }
        }
    }
    (void)freeze(c,values,out);BcStatus status=c->status;gate_end(&g);if(status!=BC_OK)bc_json_free(out);return status;
}
BcStatus bc_epd_source_set_gate_bundle(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *facts,yyjson_val *bundle,BcError *e) {
    if(!facts||(yyjson_is_arr(facts)&&!yyjson_arr_size(facts)))return BC_OK;
    if(!a||!schemas||!yyjson_is_arr(facts)||yyjson_arr_size(facts)>512||!yyjson_is_obj(bundle))
        return bc_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_CAPTURE_INVALID","","Exact captured source-set facts and numeric bundle are required");
    Gate g={0};(void)gate_begin(&g,a,schemas,bundle,true,e);Set *c=&g.c;
    yyjson_val *selections=f(bundle,"factor_selections");
    for(size_t i=0;i<yyjson_arr_size(selections)&&step(c);i++){
        yyjson_val *selection=yyjson_arr_get(selections,i),*ids=f(selection,"factor_observation_ids");
        for(size_t j=0;j<yyjson_arr_size(ids)&&step(c);j++){
            yyjson_val *impact=gate_record(&g,"impact",yyjson_arr_get(ids,j));
            yyjson_val *declaration=gate_record(&g,"declaration",f(impact,"declaration_revision_id"));
            if(!impact||!declaration){(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_FACTOR_REFERENCE","factor_selections");break;}
            yyjson_val *product=NULL;GateRecord *r=gate_lookup(&g,"scope-product",s(f(selection,"scope_id")),NULL);
            while(r&&step(c)){
                if(eq(f(r->value,"product_variant_id"),f(impact,"product_variant_id"))){
                    if(product&&!eq(product,r->value)){(void)fail(c,BC_INVALID_INPUT,"EPD_SOURCE_SET_SELECTED_PRODUCT_AMBIGUOUS","factor_selections");break;}product=r->value;
                }
                r=r->next?&g.records[r->next-1]:NULL;
            }
            if(!product&&physical_factor_source(&g,bundle,f(selection,"scope_id"),impact))
                product=physical_product(&g,facts,declaration,impact);
            const char *product_id=product?s(f(product,"id")):"no-product";
            if(gate_lookup_pair(&g,"eligible-pair",product_id,s(f(impact,"id")),NULL))continue;
            bool associated=false,selected=false;
            if(c->status==BC_OK)c->status=bc_epd_source_set_eligibility(a,schemas,facts,declaration,product,impact,&associated,&selected,e);
            if(c->status==BC_OK&&associated&&!selected)(void)fail(c,BC_CONFLICT,"EPD_SOURCE_OBSERVATION_NOT_SELECTED","factor_selections");
            if(c->status==BC_OK)(void)gate_put_pair(&g,"eligible-pair",product_id,s(f(impact,"id")),impact,false);
        }
    }
    BcStatus status=c->status;gate_end(&g);return status;
}
