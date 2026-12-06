#include "ifc_replacement_internal.h"
#include "internal.h"
#include "bc/decimal.h"
#include "bc/mapping.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static yyjson_val *get(yyjson_val *v,const char *key) {return yyjson_obj_get(v,key);}
static bool is(yyjson_val *v,const char *key,const char *text) {return !strcmp(bi_text(v,key),text);}
static bool same(yyjson_val *a,yyjson_val *b) {return a && b && bc_json_equal(a,b);}
static const char *value_hash(yyjson_val *v) {return get(v,"content_hash")?bi_text(v,"content_hash"):bi_text(v,"preview_hash");}
static bool pin_equal(yyjson_val *a,yyjson_val *b) {
    return a && b && is(a,"id",bi_text(b,"id")) && is(a,"content_hash",value_hash(b));
}
static bool put(yyjson_mut_doc *d,yyjson_mut_val *v,const char *key,const char *text) {
    return yyjson_mut_obj_put(v,yyjson_mut_str(d,key),yyjson_mut_strcpy(d,text));
}
static bool copy(yyjson_mut_doc *d,yyjson_mut_val *v,const char *key,yyjson_val *value) {
    return value && yyjson_mut_obj_put(v,yyjson_mut_str(d,key),yyjson_val_mut_copy(d,value));
}
static yyjson_mut_val *pin(yyjson_mut_doc *d,yyjson_val *value) {
    if(!yyjson_is_obj(value))return yyjson_mut_null(d);
    yyjson_mut_val *v=yyjson_mut_obj(d);
    return v && bi_copy(d,v,"id",get(value,"id")) && bi_string(d,v,"content_hash",value_hash(value))?v:NULL;
}
static bool meta(yyjson_mut_doc *d,yyjson_mut_val *v,const char *id,const char *workspace,const char *actor,const char *time) {
    return v && put(d,v,"id",id) && put(d,v,"workspace_id",workspace) && put(d,v,"created_at",time) && put(d,v,"created_by",actor);
}
static BcStatus reject(BcError *e,const char *code) {return bi_error(e,BC_INVALID_INPUT,code);}
static BcStatus oom(BcError *e) {return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");}
static uint32_t natural(yyjson_val *v) {
    BcStringView raw=bc_json_number(v);uint32_t n=0;
    for(size_t i=0;i<raw.len;i++) {
        unsigned c=(unsigned char)raw.data[i];if(c<'0' || c>'9' || n>(UINT32_MAX-(c-'0'))/10u)return 0;n=n*10u+c-'0';
    }
    return n;
}
static bool in_section(yyjson_val *dataset,const char *kind,yyjson_val *record) {
    size_t found=0;yyjson_arr_iter it=yyjson_arr_iter_with(get(dataset,"sections"));yyjson_val *section;
    while((section=yyjson_arr_iter_next(&it)))if(is(section,"kind",kind)) {
        yyjson_arr_iter refs=yyjson_arr_iter_with(get(section,"record_refs"));yyjson_val *ref;
        while((ref=yyjson_arr_iter_next(&refs)))if(pin_equal(ref,record))found++;
    }
    return found==1;
}
static yyjson_val *owned_ref(const IrSource *s,yyjson_val *dataset,const char *section,const char *kind,yyjson_val *ref) {
    yyjson_val *v=ir_find(s,kind,bi_text(ref,"id"));return pin_equal(ref,v) && in_section(dataset,section,v)?v:NULL;
}
static BcStatus private_seal(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_mut_doc *d,yyjson_mut_val *v,const char *kind,BcJson *out,BcError *e) {
    bool preview=!strcmp(kind,"ReplacementPreview");
    BcStatus st=bi_seal(a,d,v,preview?"preview_hash":"content_hash",preview?"preview":"record",out,e);
    if(st==BC_OK)st=bc_schema_validate_ex(schemas,"ifc_rt",kind,yyjson_doc_get_root(out->doc),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    if(st!=BC_OK)bc_json_free(out);
    return st;
}
typedef struct {yyjson_val *element;BiIfcSolid solid;BcString name;size_t matches,match;} Element;
static BcStatus elements(BcAllocator *a,const IrSource *s,yyjson_val *dataset,BiIfcGeometry *geometry,Element **out,size_t *count,BcError *e) {
    *out=NULL;*count=0;yyjson_arr_iter it=yyjson_arr_iter_with(get(dataset,"sections"));yyjson_val *section,*refs=NULL;
    while((section=yyjson_arr_iter_next(&it)))if(is(section,"kind","element_revision"))refs=get(section,"record_refs");
    size_t n=yyjson_arr_size(refs);if(n>10000)return bi_error(e,BC_RESOURCE_LIMIT,"IFC_REPLACEMENT_ELEMENT_LIMIT");
    Element *items=bc_alloc(a,(n?n:1)*sizeof(*items));if(!items)return oom(e);memset(items,0,(n?n:1)*sizeof(*items));
    BcStatus st=BC_OK;
    for(size_t i=0;st==BC_OK && i<n;i++) {
        items[i].element=owned_ref(s,dataset,"element_revision","ElementRevision",yyjson_arr_get(refs,i));
        if(!items[i].element){st=reject(e,"IFC_ELEMENT_NOT_OWNED");break;}
        uint32_t step=natural(get(items[i].element,"ifc_step_id"));
        st=bi_ifc_geometry_solid(geometry,step,&items[i].solid,e);
        if(st==BC_OK)st=bi_ifc_geometry_name(geometry,step,&items[i].name,e);
    }
    if(st!=BC_OK){for(size_t i=0;i<n;i++)bc_string_free(&items[i].name);bc_free(a,items);return st;}
    *out=items;*count=n;return st;
}
static bool quantities_equal(const IrSource *s,yyjson_val *left,yyjson_val *right) {
    size_t ln=0,rn=0;static const char *keys[]={"value_state","value","unit","quantity_semantics","net_gross","measurement_basis","method"};
    for(size_t i=0;i<s->count;i++)if(!strcmp(s->records[i].definition,"QuantityObservation") && is(s->records[i].value,"method","ifc_qto") && is(get(s->records[i].value,"status"),"review","candidate")) {
        yyjson_val *q=s->records[i].value;if(is(q,"subject_id",bi_text(left,"id")))ln++;if(is(q,"subject_id",bi_text(right,"id")))rn++;
    }
    if(ln!=rn)return false;
    for(size_t i=0;i<s->count;i++)if(!strcmp(s->records[i].definition,"QuantityObservation") && is(s->records[i].value,"method","ifc_qto") && is(get(s->records[i].value,"status"),"review","candidate") && is(s->records[i].value,"subject_id",bi_text(left,"id"))) {
        yyjson_val *q=s->records[i].value;size_t matches=0;
        for(size_t j=0;j<s->count;j++)if(!strcmp(s->records[j].definition,"QuantityObservation") && is(s->records[j].value,"method","ifc_qto") && is(get(s->records[j].value,"status"),"review","candidate") && is(s->records[j].value,"subject_id",bi_text(right,"id"))) {
            bool equal=true;for(size_t k=0;k<sizeof(keys)/sizeof(keys[0]);k++) {
                yyjson_val *x=get(q,keys[k]),*y=get(s->records[j].value,keys[k]);if((x || y) && !same(x,y))equal=false;
            }
            if(equal)matches++;
        }
        if(matches!=1)return false;
    }
    return true;
}
BcStatus ir_preview_build(BcAllocator *a,BcSchemaRegistry *schemas,const char *workspace,const char *actor,yyjson_val *input,const IrSource *s,
                           const BcIfcReplacementMetadata *m,BcJson *out,BcError *e) {
    *out=(BcJson){0};BcStatus st=bc_schema_validate(schemas,"ifc_rt","ReplacementPreviewInput",input,e);
    yyjson_val *project=yyjson_doc_get_root(s->project.doc),*old=yyjson_doc_get_root(s->previous_dataset.doc),*next=yyjson_doc_get_root(s->prepared_dataset.doc);
    if(st==BC_OK && (!pin_equal(get(input,"expected_project_revision"),project) || !pin_equal(get(input,"prepared_dataset_revision"),next) ||
        !pin_equal(get(input,"previous_model_revision"),s->previous_model) || !is(input,"import_id",bi_text(yyjson_doc_get_root(s->context.doc),"id"))))st=reject(e,"IFC_REPLACEMENT_PREVIEW_PIN_MISMATCH");
    Element *before=NULL,*after=NULL;size_t bn=0,an=0;
    if(st==BC_OK)st=elements(a,s,old,s->previous_geometry,&before,&bn,e);
    if(st==BC_OK)st=elements(a,s,next,s->new_geometry,&after,&an,e);
    /* Matching is explicitly a proposal. Repeated or absent GUIDs never acquire identity authority. */
    for(size_t i=0;st==BC_OK && i<bn;i++)for(size_t j=0;j<an;j++)
        if(*bi_text(before[i].element,"global_id") && is(before[i].element,"global_id",bi_text(after[j].element,"global_id"))) {
            before[i].matches++;before[i].match=j;after[j].matches++;after[j].match=i;
        }
    yyjson_mut_doc *d=st==BC_OK?bi_doc(a):NULL;yyjson_mut_val *root=d?yyjson_mut_obj(d):NULL,*changes=d?yyjson_mut_arr(d):NULL,*counts=d?yyjson_mut_obj(d):NULL,*issues=d?yyjson_mut_arr(d):NULL,*artifacts=d?yyjson_mut_arr(d):NULL;
    static const char *types[]={"added","removed","quantity_changed","geometry_source_changed","name_only","unchanged","ambiguous"};size_t totals[7]={0};
    bool ok=root && changes && counts && issues && artifacts && meta(d,root,m->id,workspace,actor,m->created_at) &&
        bi_copy(d,root,"project_id",get(project,"project_id")) && yyjson_mut_obj_add_val(d,root,"source_project_revision",pin(d,project)) &&
        yyjson_mut_obj_add_val(d,root,"previous_model_revision",pin(d,s->previous_model)) && yyjson_mut_obj_add_val(d,root,"previous_dataset_revision",pin(d,old)) &&
        yyjson_mut_obj_add_val(d,root,"prepared_dataset_revision",pin(d,next)) && yyjson_mut_obj_add_val(d,root,"new_model_revision",pin(d,s->new_model)) &&
        bi_copy(d,root,"import_id",get(input,"import_id")) && bi_copy(d,root,"active_roots",yyjson_doc_get_root(s->roots.doc)) &&
        bi_string(d,root,"expires_at",m->expires_at);
    for(size_t n=0;st==BC_OK && ok && n<bn+an;n++) {
        Element *left=n<bn?before+n:NULL,*right=n>=bn?after+n-bn:NULL;
        if(left && left->matches==1 && after[left->match].matches==1)right=after+left->match;
        if(n>=bn && right->matches==1 && before[right->match].matches==1)continue;
        bool flags[7]={0};flags[0]=!left;flags[1]=!right;
        flags[6]=(left && left->matches && (!right || left->matches!=1 || right->matches!=1)) || (right && right->matches && !left);
        if(left && right) {
            flags[2]=!quantities_equal(s,left->element,right->element);
            flags[3]=!left->solid.fingerprint_known || !right->solid.fingerprint_known || strcmp(left->solid.geometry_hash,right->solid.geometry_hash);
            flags[4]=!flags[2] && !flags[3] && strcmp(left->name.data?left->name.data:"",right->name.data?right->name.data:"");
            flags[5]=!flags[2] && !flags[3] && !flags[4];
        }
        yyjson_mut_val *change=yyjson_mut_obj(d),*kinds=yyjson_mut_arr(d);char name[100],id[37];
        (void)snprintf(name,sizeof(name),"change:%s:%s",left?bi_text(left->element,"id"):"none",right?bi_text(right->element,"id"):"none");
        st=bi_uuid(m->id,name,id,e);ok=change && kinds;
        for(size_t k=0;ok && k<7;k++)if(flags[k]){totals[k]++;ok=yyjson_mut_arr_add_str(d,kinds,types[k]);}
        ok=ok && bi_string(d,change,"id",id) && yyjson_mut_obj_add_val(d,change,"source_element_revision",pin(d,left?left->element:NULL)) &&
            yyjson_mut_obj_add_val(d,change,"target_element_revision",pin(d,right?right->element:NULL)) && yyjson_mut_obj_add_val(d,change,"change_types",kinds) &&
            yyjson_mut_obj_add_val(d,change,"source_name",left && left->name.data?yyjson_mut_strcpy(d,left->name.data):yyjson_mut_null(d)) &&
            yyjson_mut_obj_add_val(d,change,"target_name",right && right->name.data?yyjson_mut_strcpy(d,right->name.data):yyjson_mut_null(d)) &&
            yyjson_mut_obj_add_val(d,change,"source_geometry_hash",left && left->solid.fingerprint_known?yyjson_mut_strcpy(d,left->solid.geometry_hash):yyjson_mut_null(d)) &&
            yyjson_mut_obj_add_val(d,change,"target_geometry_hash",right && right->solid.fingerprint_known?yyjson_mut_strcpy(d,right->solid.geometry_hash):yyjson_mut_null(d)) &&
            bi_string(d,change,"geometry_state",(!left || left->solid.fingerprint_known) && (!right || right->solid.fingerprint_known)?"known":"unresolved") &&
            bi_string(d,change,"reason","Source GUID comparison and semantic geometry fingerprints are proposals; transfer requires an explicit confirmed semantic mapping and new exact reviews.") && yyjson_mut_arr_append(changes,change);
    }
    char roots_hash[65]={0};BcJson roots_preimage={0};yyjson_mut_val *roots_value=d?yyjson_mut_obj(d):NULL;
    if(st==BC_OK)st=roots_value && bi_copy(d,roots_value,"active_roots",yyjson_doc_get_root(s->roots.doc))?bi_freeze(a,d,roots_value,IR_BYTES,&roots_preimage,e):oom(e);
    if(st==BC_OK)st=bc_canonical_digest_ex(a,BC_CANONICAL_BASE,yyjson_doc_get_root(roots_preimage.doc),"record",IR_BYTES,roots_hash,e);
    bc_json_free(&roots_preimage);
    for(size_t i=0;ok && i<7;i++)ok=yyjson_mut_obj_add_uint(d,counts,types[i],totals[i]);
    yyjson_arr_iter ait=yyjson_arr_iter_with(yyjson_doc_get_root(s->artifacts.doc));yyjson_val *artifact;
    while(ok && (artifact=yyjson_arr_iter_next(&ait))) {
        yyjson_mut_val *ref=yyjson_mut_obj(d);ok=ref && bi_string(d,ref,"id",bi_text(artifact,"artifact_id")) && bi_copy(d,ref,"content_hash",get(artifact,"content_hash")) && yyjson_mut_arr_append(artifacts,ref);
    }
    ok=ok && bi_string(d,root,"active_roots_hash",roots_hash) && yyjson_mut_obj_add_val(d,root,"source_artifacts",artifacts) &&
        yyjson_mut_obj_add_val(d,root,"changes",changes) && yyjson_mut_obj_add_val(d,root,"counts",counts) && yyjson_mut_obj_add_val(d,root,"issues",issues);
    if(st==BC_OK)st=ok?private_seal(a,schemas,d,root,"ReplacementPreview",out,e):oom(e);
    for(size_t i=0;i<bn;i++)bc_string_free(&before[i].name);
    for(size_t i=0;i<an;i++)bc_string_free(&after[i].name);
    bc_free(a,before);bc_free(a,after);yyjson_mut_doc_free(d);return st;
}

#define IR_GENERATED 32768u
typedef struct {
    BcAllocator *a;BcSchemaRegistry *schemas;const IrSource *source;const BcIfcReplacementMetadata *m;
    const char *workspace,*actor;BcError *error;BcStatus status;
    yyjson_mut_doc *doc;yyjson_mut_val *root,*evidence,*uses,*selections,*rules,*resources,*transfers,*proofs;
    BcJson *owned;size_t owned_count;BcScenarioRecord *records;size_t count;
    BcScenarioReviewContext *old_reviews;
} Build;
static void fail(Build *b,const char *code) {if(b->status==BC_OK)b->status=reject(b->error,code);}
static bool alloc_ok(Build *b,bool ok) {if(!ok && b->status==BC_OK)b->status=oom(b->error);return ok && b->status==BC_OK;}
static yyjson_val *generated_find(Build *b,const char *kind,const char *id) {
    for(size_t i=b->source->count;i<b->count;i++)if(!strcmp(b->records[i].definition,kind) && is(b->records[i].value,"id",id))return b->records[i].value;
    return ir_find(b->source,kind,id);
}
static bool append(Build *b,yyjson_mut_val *array,yyjson_val *v) {
    return alloc_ok(b,v && yyjson_mut_arr_append(array,yyjson_val_mut_copy(b->doc,v)));
}
static yyjson_val *seal_record(Build *b,yyjson_mut_val *v,const char *family,const char *kind,bool hashed) {
    if(b->status!=BC_OK)return NULL;
    if(b->owned_count==IR_GENERATED || b->count==IR_RECORD_LIMIT){b->status=bi_error(b->error,BC_RESOURCE_LIMIT,"IFC_REPLACEMENT_GENERATED_LIMIT");return NULL;}
    BcJson frozen={0};b->status=hashed?bi_seal(b->a,b->doc,v,"content_hash","record",&frozen,b->error):bi_freeze(b->a,b->doc,v,IR_BYTES,&frozen,b->error);
    if(b->status==BC_OK && hashed && !strcmp(family,"whole_life")) {
        char hash[65];b->status=bc_canonical_digest_ex(b->a,BC_CANONICAL_WHOLE_LIFE,yyjson_doc_get_root(frozen.doc),"record",IR_BYTES,hash,b->error);
        bc_json_free(&frozen);
        if(b->status==BC_OK && !put(b->doc,v,"content_hash",hash))b->status=oom(b->error);
        if(b->status==BC_OK)b->status=bi_freeze(b->a,b->doc,v,IR_BYTES,&frozen,b->error);
    }
    if(b->status==BC_OK)b->status=bc_schema_validate_ex(b->schemas,family,kind,yyjson_doc_get_root(frozen.doc),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,b->error);
    if(b->status!=BC_OK){bc_json_free(&frozen);return NULL;}
    yyjson_val *result=yyjson_doc_get_root(frozen.doc);b->owned[b->owned_count++]=frozen;
    if(!strcmp(family,"base"))b->records[b->count++]=(BcScenarioRecord){kind,result};
    return result;
}
static bool identity(Build *b,const char *kind,const char *owner,char out[37]) {
    char name[256];int n=snprintf(name,sizeof(name),"%s:%s",kind,owner);
    if(b->status==BC_OK)b->status=n>0 && (size_t)n<sizeof(name)?bi_uuid(b->m->id,name,out,b->error):bi_error(b->error,BC_RESOURCE_LIMIT,"IFC_REPLACEMENT_ID_LIMIT");
    return b->status==BC_OK;
}
static yyjson_mut_val *new_record(Build *b,const char *kind,const char *owner) {
    char id[37];if(!identity(b,kind,owner,id))return NULL;yyjson_mut_val *v=yyjson_mut_obj(b->doc);
    if(!alloc_ok(b,meta(b->doc,v,id,b->workspace,b->actor,b->m->created_at)))return NULL;
    return v;
}
static bool set_meta(Build *b,yyjson_mut_val *v,const char *kind,const char *owner) {
    char id[37];return identity(b,kind,owner,id) && alloc_ok(b,meta(b->doc,v,id,b->workspace,b->actor,b->m->created_at));
}
static bool contains(yyjson_val *array,const char *text) {
    yyjson_arr_iter it=yyjson_arr_iter_with(array);yyjson_val *v;
    while((v=yyjson_arr_iter_next(&it)))if(yyjson_is_str(v) && !strcmp(yyjson_get_str(v),text))return true;
    return false;
}
static bool add_id(Build *b,yyjson_mut_val *array,const char *id) {
    for(size_t i=0;i<yyjson_mut_arr_size(array);i++)if(!strcmp(yyjson_mut_get_str(yyjson_mut_arr_get(array,i)),id))return true;
    return alloc_ok(b,yyjson_mut_arr_add_strcpy(b->doc,array,id));
}
static yyjson_val *active_mapping(const IrSource *s,yyjson_val *use) {
    yyjson_arr_iter it=yyjson_arr_iter_with(yyjson_doc_get_root(s->roots.doc));yyjson_val *root,*found=NULL;
    while((root=yyjson_arr_iter_next(&it)))if(is(root,"slot_kind","mapping") && is(root,"slot_id",bi_text(use,"id"))) {
        yyjson_val *v=ir_find(s,"MappingDecision",bi_text(get(root,"revision"),"id"));
        if(!pin_equal(get(root,"revision"),v) || found)return NULL;
        found=v;
    }
    return found;
}
static yyjson_val *selected_quantity(Build *b,yyjson_val *use,bool manual) {
    yyjson_val *selection=NULL;
    for(size_t i=0;i<b->source->count;i++)if(!strcmp(b->source->records[i].definition,"QuantitySelection") && is(b->source->records[i].value,"material_use_id",bi_text(use,"id"))) {
        if(selection){fail(b,"IFC_SOURCE_QUANTITY_SELECTION_AMBIGUOUS");return NULL;}selection=b->source->records[i].value;
    }
    if(manual && (!selection || !yyjson_get_bool(get(selection,"manual_override")))) {fail(b,"IFC_TRANSFER_REQUIRES_SELECTED_MANUAL_OVERRIDE");return NULL;}
    yyjson_val *quantity=ir_find(b->source,"QuantityObservation",selection?bi_text(selection,"quantity_observation_id"):bi_text(use,"quantity_observation_id"));
    if(!quantity || !is(quantity,"value_state","known") || (manual && !is(quantity,"method","manual_override")))fail(b,"IFC_SOURCE_QUANTITY_NOT_KNOWN");
    int order=0;if(b->status==BC_OK)b->status=bc_decimal_compare_numbers(bc_json_string(get(quantity,"value")),(BcStringView){"0",1},&order,b->error);
    if(b->status==BC_OK && order<0)fail(b,"IFC_NEGATIVE_TRANSFER_QUANTITY");
    return b->status==BC_OK?quantity:NULL;
}
static bool reviewed(Build *b,const char *kind,yyjson_val *subject) {
    if(b->status!=BC_OK || !subject)return false;
    const char *type=!strcmp(kind,"Evidence")?"evidence_anchor":!strcmp(kind,"QuantityObservation")?"quantity_observation":"mapping_decision";
    const char *scope=!strcmp(kind,"Evidence")?"evidence_anchor":!strcmp(kind,"QuantityObservation")?"quantity_value":"mapping";
    BcJson dependencies={0};b->status=bc_scenario_review_context_dependencies(b->old_reviews,kind,subject,&dependencies,b->error);size_t matches=0;
    for(size_t i=0;b->status==BC_OK && i<b->source->count;i++) {
        yyjson_val *r=b->source->records[i].value;if(strcmp(b->source->records[i].definition,"ReviewDecision") || !is(r,"subject_id",bi_text(subject,"id")))continue;
        if(is(r,"subject_type",type) && is(r,"approval_scope",scope) && is(r,"decision","accepted") &&
           pin_equal(get(r,"subject_revision"),subject) && is(r,"subject_content_hash",bi_text(subject,"content_hash")) &&
           is(r,"interpreted_value_hash",bi_text(subject,"content_hash")) && same(get(r,"dependency_hashes"),yyjson_doc_get_root(dependencies.doc)))matches++;
    }
    bc_json_free(&dependencies);if(b->status==BC_OK && matches!=1)fail(b,"IFC_TRANSFER_CURRENT_EXACT_REVIEW_REQUIRED");return b->status==BC_OK;
}
static yyjson_val *review_intent(Build *b,const char *kind,yyjson_val *subject,const char *reason) {
    if(b->status!=BC_OK)return NULL;
    BcJson deps={0};b->status=bc_scenario_review_dependencies(b->a,b->schemas,b->records,b->count,yyjson_doc_get_root(b->source->artifacts.doc),kind,subject,&deps,b->error);
    char owner[160];(void)snprintf(owner,sizeof(owner),"%s:%s",kind,bi_text(subject,"id"));
    yyjson_mut_val *v=new_record(b,"ReviewDecision",owner),*fields=yyjson_mut_arr(b->doc),*ids=yyjson_mut_arr(b->doc);
    bool ev=!strcmp(kind,"Evidence"),q=!strcmp(kind,"QuantityObservation");
    const char *paths[4]={ev?"/source_text":q?"/value":"/product_revision",ev?"/locator":q?"/unit":"/mapping_rule_revision",q?"/quantity_semantics":"/condition_results",q?"/net_gross":"/decision"};
    for(size_t i=0;b->status==BC_OK && i<(ev?2u:4u);i++)alloc_ok(b,yyjson_mut_arr_add_str(b->doc,fields,paths[i]));
    if(ev)(void)add_id(b,ids,bi_text(subject,"id"));
    else for(size_t i=0;i<b->count;i++)if(!strcmp(b->records[i].definition,"Evidence") && contains(yyjson_doc_get_root(deps.doc),bi_text(b->records[i].value,"content_hash")))
        (void)add_id(b,ids,bi_text(b->records[i].value,"id"));
    bool ok=v && fields && ids && bi_string(b->doc,v,"subject_id",bi_text(subject,"id")) && bi_string(b->doc,v,"subject_content_hash",bi_text(subject,"content_hash")) &&
        yyjson_mut_obj_add_val(b->doc,v,"subject_revision",pin(b->doc,subject)) && bi_string(b->doc,v,"interpreted_value_hash",bi_text(subject,"content_hash")) &&
        bi_string(b->doc,v,"decision","accepted") && bi_string(b->doc,v,"subject_type",ev?"evidence_anchor":q?"quantity_observation":"mapping_decision") &&
        bi_string(b->doc,v,"approval_scope",ev?"evidence_anchor":q?"quantity_value":"mapping") && bi_string(b->doc,v,"reviewer_id",b->actor) &&
        bi_string(b->doc,v,"reviewed_at",b->m->created_at) && bi_string(b->doc,v,"reason",reason) && yyjson_mut_obj_add_val(b->doc,v,"field_paths",fields) &&
        yyjson_mut_obj_add_val(b->doc,v,"evidence_ids",ids) && bi_copy(b->doc,v,"dependency_hashes",yyjson_doc_get_root(deps.doc));
    alloc_ok(b,ok);yyjson_val *result=seal_record(b,v,"base","ReviewDecision",false);bc_json_free(&deps);return result;
}
static yyjson_val *add_evidence(Build *b,yyjson_val *evidence) {
    if(b->status!=BC_OK || !evidence)return NULL;
    for(size_t i=0;i<yyjson_mut_arr_size(b->evidence);i++)if(!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(yyjson_mut_arr_get(b->evidence,i),"id")),bi_text(evidence,"id")))return evidence;
    (void)append(b,b->evidence,evidence);
    bool generated=false;for(size_t i=b->source->count;i<b->count;i++)if(b->records[i].value==evidence)generated=true;
    if(in_section(yyjson_doc_get_root(b->source->previous_dataset.doc),"evidence",evidence) && !generated)(void)reviewed(b,"Evidence",evidence);
    else (void)review_intent(b,"Evidence",evidence,"Explicit replacement confirmation must review this exact displayed new source Evidence anchor.");
    return evidence;
}
static yyjson_val *geometry_evidence(Build *b,bool previous) {
    yyjson_val *model=previous?b->source->previous_model:b->source->new_model;char id[37];
    if(!identity(b,"solid-source-evidence",bi_text(model,"source_artifact_id"),id))return NULL;
    yyjson_val *existing=generated_find(b,"Evidence",id);if(existing)return existing;
    yyjson_mut_val *v=new_record(b,"solid-source-evidence",bi_text(model,"source_artifact_id")),*locator=yyjson_mut_obj(b->doc);
    BcStringView step=bi_ifc_geometry_step_source(previous?b->source->previous_geometry:b->source->new_geometry);
    bool ok=v && locator && step.data && bi_string(b->doc,v,"source_document_id",bi_text(model,"source_artifact_id")) && bi_string(b->doc,v,"source_content_hash",bi_text(model,"source_hash")) &&
        yyjson_mut_obj_add_strncpy(b->doc,v,"source_text",step.data,step.len) && bi_string(b->doc,v,"supported_claim","Exact decoded STEP member supplies original filled-solid geometry, source placements and unit assignments. Numeric partition acceptance is a separate explicit review.") &&
        bi_string(b->doc,locator,"kind","manual") && bi_string(b->doc,locator,"reason","Entire exact STEP DATA member; physical solid proof follows original IfcExtrudedAreaSolid, IfcRectangleProfileDef, placements and SI units without bounding-box volume inference.") &&
        bi_string(b->doc,locator,"author",b->actor) && yyjson_mut_obj_add_val(b->doc,v,"locator",locator);
    alloc_ok(b,ok);return add_evidence(b,seal_record(b,v,"base","Evidence",true));
}
static bool decimal(Build *b,BcDecimalOperation operation,const char *left,const char *right,char out[BI_IFC_COORDINATE_BYTES]) {
    BcString value={0};uint32_t flags=0;
    if(b->status==BC_OK)b->status=bc_decimal_calculate(b->a,operation,BC_DECIMAL_STRICT_V1,(BcStringView){left,strlen(left)},(BcStringView){right,strlen(right)},&value,&flags,b->error);
    if(b->status==BC_OK && (flags || value.len>=BI_IFC_COORDINATE_BYTES))fail(b,"IFC_TRANSFER_EXACT_DECIMAL_PRECISION");
    if(b->status==BC_OK)memcpy(out,value.data,value.len+1);
    bc_string_free(&value);return b->status==BC_OK;
}
typedef struct {yyjson_val *use,*element,*quantity;BiIfcSolid solid;} Member;
static bool members(Build *b,yyjson_val *refs,bool previous,Member members_out[256],size_t *count) {
    *count=yyjson_arr_size(refs);yyjson_val *dataset=yyjson_doc_get_root(previous?b->source->previous_dataset.doc:b->source->prepared_dataset.doc);
    for(size_t i=0;b->status==BC_OK && i<*count;i++) {
        Member *m=&members_out[i];*m=(Member){0};m->use=owned_ref(b->source,dataset,"material_use","MaterialUseRevision",yyjson_arr_get(refs,i));
        if(!m->use){fail(b,"IFC_MAPPING_MATERIAL_NOT_OWNED");break;}
        m->element=ir_find(b->source,"ElementRevision",bi_text(m->use,"element_revision_id"));
        if(!m->element || !in_section(dataset,"element_revision",m->element) || !pin_equal(get(m->element,"model_revision"),previous?b->source->previous_model:b->source->new_model)) {fail(b,"IFC_MAPPING_ELEMENT_MODEL_PIN");break;}
        if(get(m->use,"fraction") && !is(m->use,"fraction","1")){fail(b,"IFC_MAPPING_FRACTION_SCOPE_UNSUPPORTED");break;}
        b->status=bi_ifc_geometry_solid(previous?b->source->previous_geometry:b->source->new_geometry,natural(get(m->element,"ifc_step_id")),&m->solid,b->error);
    }
    return b->status==BC_OK;
}
static yyjson_mut_val *solid_value(Build *b,const Member *m,bool previous) {
    yyjson_mut_val *v=yyjson_mut_obj(b->doc),*artifact=yyjson_mut_obj(b->doc),*min=yyjson_mut_arr(b->doc),*max=yyjson_mut_arr(b->doc);
    yyjson_val *model=previous?b->source->previous_model:b->source->new_model;
    bool ok=v && artifact && min && max && yyjson_mut_obj_add_val(b->doc,v,"element_revision",pin(b->doc,m->element)) &&
        bi_string(b->doc,artifact,"id",bi_text(model,"source_artifact_id")) && bi_string(b->doc,artifact,"content_hash",bi_text(model,"source_hash")) &&
        yyjson_mut_obj_add_val(b->doc,v,"artifact_revision",artifact) && bi_string(b->doc,v,"geometry_hash",m->solid.geometry_hash) && bi_string(b->doc,v,"unit_id","m");
    for(size_t i=0;ok && i<3;i++)ok=yyjson_mut_arr_add_strcpy(b->doc,min,m->solid.minimum[i]) && yyjson_mut_arr_add_strcpy(b->doc,max,m->solid.maximum[i]);
    ok=ok && yyjson_mut_obj_add_val(b->doc,v,"min",min) && yyjson_mut_obj_add_val(b->doc,v,"max",max) && bi_string(b->doc,v,"volume",m->solid.volume);
    alloc_ok(b,ok);return v;
}
static bool partition(Build *b,yyjson_val *group,Member source[256],size_t sn,Member target[256],size_t tn,char fractions[256][BI_IFC_COORDINATE_BYTES]) {
    bool one=is(group,"kind","one_to_one"),split=is(group,"kind","split");
    if((one && (sn!=1 || tn!=1)) || (split && (sn!=1 || tn<2)) || (is(group,"kind","merge") && (sn<2 || tn!=1))) {fail(b,"IFC_MAPPING_CARDINALITY");return false;}
    yyjson_mut_val *proof=yyjson_mut_obj(b->doc),*sources=yyjson_mut_arr(b->doc),*targets=yyjson_mut_arr(b->doc),*weights=yyjson_mut_arr(b->doc);
    bool verified=true;const char *reason="Explicit confirmed 1:1 semantic correspondence; no geometric numeric acceptance is inherited.";
    if(!one) {
        for(size_t i=0;i<sn;i++)if(!source[i].solid.solid_verified)verified=false;
        for(size_t i=0;i<tn;i++)if(!target[i].solid.solid_verified)verified=false;
        if(verified) {
            BiIfcSolid pieces[256];size_t n=split?tn:sn;for(size_t i=0;i<n;i++)pieces[i]=split?target[i].solid:source[i].solid;
            BcError diagnostic={0};BcStatus st=bi_ifc_geometry_partition(b->a,split?&source[0].solid:&target[0].solid,pieces,n,&diagnostic);
            if(st==BC_OUT_OF_MEMORY || st==BC_RESOURCE_LIMIT || st==BC_INTERNAL_ERROR){b->status=st;*b->error=diagnostic;return false;}
            if(st!=BC_OK)verified=false;
        }
        reason=verified?"Complete filled axis-aligned rectangular extruded solids have disjoint interiors and exact contained union with conserved source volume; allocation is volume-only.":"No complete exact disjoint filled-solid partition is proven. Bounding boxes, rotations, openings, unsupported bodies, gaps and overlap cannot authorize transfer.";
    }
    for(size_t i=0;b->status==BC_OK && i<sn;i++)if(source[i].solid.solid_verified)alloc_ok(b,yyjson_mut_arr_append(sources,solid_value(b,&source[i],true)));
    for(size_t i=0;b->status==BC_OK && i<tn;i++)if(target[i].solid.solid_verified)alloc_ok(b,yyjson_mut_arr_append(targets,solid_value(b,&target[i],false)));
    size_t n=split?tn:sn;
    for(size_t i=0;verified && b->status==BC_OK && i<n;i++) {
        if(one)memcpy(fractions[i],"1",2);
        else (void)decimal(b,BC_DECIMAL_DIVIDE,split?target[i].solid.volume:source[i].solid.volume,split?source[0].solid.volume:target[0].solid.volume,fractions[i]);
        yyjson_mut_val *weight=yyjson_mut_obj(b->doc);
        alloc_ok(b,weight && yyjson_mut_obj_add_val(b->doc,weight,"source_material_use_revision",pin(b->doc,source[split?0:i].use)) &&
            yyjson_mut_obj_add_val(b->doc,weight,"target_material_use_revision",pin(b->doc,target[split?i:0].use)) && bi_string(b->doc,weight,"fraction",fractions[i]) && yyjson_mut_arr_append(weights,weight));
    }
    alloc_ok(b,proof && sources && targets && weights && bi_copy(b->doc,proof,"group_id",get(group,"id")) &&
        bi_string(b->doc,proof,"kind",one?"one_to_one":"axis_aligned_rectangular_extruded_solids") && bi_string(b->doc,proof,"state",verified?"verified":"unresolved") &&
        bi_string(b->doc,proof,"reason",reason) && yyjson_mut_obj_add_val(b->doc,proof,"source_solids",sources) && yyjson_mut_obj_add_val(b->doc,proof,"target_solids",targets) &&
        yyjson_mut_obj_add_val(b->doc,proof,"weights",weights) && yyjson_mut_arr_append(b->proofs,proof));
    return verified && b->status==BC_OK;
}
static void evidence_ids(Build *b,yyjson_mut_val *ids,yyjson_val *subject) {
    yyjson_arr_iter it=yyjson_arr_iter_with(get(subject,"evidence_ids"));yyjson_val *id;
    while(b->status==BC_OK && (id=yyjson_arr_iter_next(&it))) {
        yyjson_val *ev=generated_find(b,"Evidence",yyjson_get_str(id));
        if(!ev){fail(b,"IFC_TRANSFER_EVIDENCE_MISSING");break;}
        (void)add_evidence(b,ev);(void)add_id(b,ids,yyjson_get_str(id));
    }
}
static yyjson_val *quantity_plan(Build *b,yyjson_val *group,Member source[256],size_t sn,Member *target,size_t index,const char *fraction) {
    bool manual=is(group,"quantity_mode","transfer_manual_override"),split=is(group,"kind","split"),merge=is(group,"kind","merge");
    yyjson_val *base=manual?source[0].quantity:target->quantity;
    if(!base || !is(base,"value_state","known")){fail(b,"IFC_TARGET_QUANTITY_NOT_KNOWN");return NULL;}
    int order=0;if(b->status==BC_OK)b->status=bc_decimal_compare_numbers(bc_json_string(get(base,"value")),(BcStringView){"0",1},&order,b->error);
    if(b->status==BC_OK && order<0){fail(b,"IFC_NEGATIVE_TRANSFER_QUANTITY");return NULL;}
    if(manual && !is(group,"kind","one_to_one") &&
       (!is(get(base,"unit"),"dimension","volume") ||
        (!is(base,"quantity_semantics","installed_net_volume") && !is(base,"quantity_semantics","installed_gross_volume")))) {
        fail(b,"IFC_PARTITION_VOLUME_ONLY_NO_MASS_AREA_COUNT_ALLOCATION");return NULL;
    }
    char value[BI_IFC_COORDINATE_BYTES];const char *original=bi_text(base,"value");
    if(strlen(original)>=sizeof(value)){fail(b,"IFC_TRANSFER_QUANTITY_PRECISION_LIMIT");return NULL;}
    memcpy(value,original,strlen(original)+1);
    if(manual && split)(void)decimal(b,BC_DECIMAL_MULTIPLY,original,fraction,value);
    if(manual && merge)for(size_t i=1;b->status==BC_OK && i<sn;i++) {
        if(!same(get(base,"unit"),get(source[i].quantity,"unit")) || !same(get(base,"quantity_semantics"),get(source[i].quantity,"quantity_semantics")) ||
            !same(get(base,"net_gross"),get(source[i].quantity,"net_gross"))) {fail(b,"IFC_MERGE_QUANTITY_SEMANTICS_REQUIRE_NEW_CHOICE");break;}
        (void)decimal(b,BC_DECIMAL_ADD,value,bi_text(source[i].quantity,"value"),value);
    }
    yyjson_mut_val *v=yyjson_val_mut_copy(b->doc,base),*ids=yyjson_mut_arr(b->doc);
    (void)set_meta(b,v,"QuantityObservation",bi_text(target->use,"id"));
    if(manual)for(size_t i=0;b->status==BC_OK && i<sn;i++)evidence_ids(b,ids,source[i].quantity);
    else evidence_ids(b,ids,base);
    yyjson_arr_iter evs=yyjson_arr_iter_with(get(group,"evidence_refs"));yyjson_val *ref;
    while(b->status==BC_OK && (ref=yyjson_arr_iter_next(&evs))) {
        yyjson_val *ev=generated_find(b,"Evidence",bi_text(ref,"id"));
        if(!pin_equal(ref,ev) || (!in_section(yyjson_doc_get_root(b->source->previous_dataset.doc),"evidence",ev) &&
           !in_section(yyjson_doc_get_root(b->source->prepared_dataset.doc),"evidence",ev))) {fail(b,"IFC_MAPPING_EVIDENCE_PIN_NOT_OWNED");break;}
        (void)add_evidence(b,ev);(void)add_id(b,ids,bi_text(ev,"id"));
    }
    yyjson_val *old_geometry=geometry_evidence(b,true),*new_geometry=geometry_evidence(b,false);
    if(old_geometry)(void)add_id(b,ids,bi_text(old_geometry,"id"));
    if(new_geometry)(void)add_id(b,ids,bi_text(new_geometry,"id"));
    char derivation[1024];(void)snprintf(derivation,sizeof(derivation),
        "%s; group %s; %zu source member(s); target index %zu; exact source-volume fraction %s. Original values and Evidence are immutable. New dependency review is mandatory.",
        manual?(split?"Manual volume override multiplied by proven disjoint full-solid volume fraction":merge?"Compatible manual volume overrides summed over a proven disjoint full-solid union":"Identical manual override value retained by explicit 1:1 semantic identity"):
        "Explicit new source QTO value selected without inherited approval",bi_text(group,"id"),sn,index,fraction);
    bool ok=v && ids && put(b->doc,v,"subject_id",bi_text(target->element,"id")) && put(b->doc,v,"value",value) &&
        copy(b->doc,v,"status",get(base,"status")) && put(b->doc,yyjson_mut_obj_get(v,"status"),"review","accepted") &&
        yyjson_mut_obj_put(v,yyjson_mut_str(b->doc,"evidence_ids"),ids);
    if(manual)ok=ok && put(b->doc,v,"method","manual_override") && put(b->doc,v,"measurement_basis",derivation) &&
        put(b->doc,v,"algorithm_revision","carbon.ifc.confirmed-semantic-transfer/1.0.0");
    alloc_ok(b,ok);yyjson_val *quantity=seal_record(b,v,"base","QuantityObservation",true);
    if(b->status!=BC_OK)return NULL;
    (void)review_intent(b,"QuantityObservation",quantity,derivation);
    BcJson deps={0};if(b->status==BC_OK)b->status=bc_scenario_review_dependencies(b->a,b->schemas,b->records,b->count,yyjson_doc_get_root(b->source->artifacts.doc),"QuantityObservation",quantity,&deps,b->error);
    yyjson_mut_val *transfer=new_record(b,"transfer-quantity",bi_text(target->use,"id")),*revisions=yyjson_mut_arr(b->doc);
    if(manual)for(size_t i=0;b->status==BC_OK && i<sn;i++)alloc_ok(b,yyjson_mut_arr_append(revisions,pin(b->doc,source[i].quantity)));
    else alloc_ok(b,yyjson_mut_arr_append(revisions,pin(b->doc,base)));
    /* Transfer DTO has only its declared id; ordinary subject metadata stays inside subject. */
    if(transfer){(void)yyjson_mut_obj_remove_key(transfer,"workspace_id");(void)yyjson_mut_obj_remove_key(transfer,"created_at");(void)yyjson_mut_obj_remove_key(transfer,"created_by");}
    alloc_ok(b,transfer && revisions && bi_copy(b->doc,transfer,"group_id",get(group,"id")) && bi_string(b->doc,transfer,"subject_type","quantity_observation") &&
        yyjson_mut_obj_add_val(b->doc,transfer,"subject_revision",pin(b->doc,quantity)) && bi_copy(b->doc,transfer,"subject",quantity) &&
        yyjson_mut_obj_add_val(b->doc,transfer,"source_revisions",revisions) && bi_copy(b->doc,transfer,"dependency_hashes",yyjson_doc_get_root(deps.doc)) &&
        bi_string(b->doc,transfer,"derivation",derivation) && yyjson_mut_obj_add_bool(b->doc,transfer,"requires_new_review",true) && yyjson_mut_arr_append(b->transfers,transfer));
    bc_json_free(&deps);return b->status==BC_OK?quantity:NULL;
}
static yyjson_val *material_plan(Build *b,yyjson_val *group,Member source[256],Member *target,yyjson_val *quantity) {
    yyjson_mut_val *v=yyjson_val_mut_copy(b->doc,target->use);(void)set_meta(b,v,"MaterialUseRevision",bi_text(target->use,"id"));
    bool included=is(group,"target_inclusion","included");
    bool ok=v && put(b->doc,v,"inclusion",included?"included":"excluded");
    if(is(group,"kind","one_to_one"))ok=ok && copy(b->doc,v,"physical_scope_id",get(source[0].use,"physical_scope_id"));
    if(included)ok=ok && put(b->doc,v,"quantity_observation_id",bi_text(quantity,"id"));
    else ok=ok && copy(b->doc,v,"exclusion_reason",get(group,"exclusion_reason")) && copy(b->doc,v,"scope_rule_id",get(group,"scope_rule_id"));
    alloc_ok(b,ok);yyjson_val *result=seal_record(b,v,"base","MaterialUseRevision",true);(void)append(b,b->uses,result);
    if(included && b->status==BC_OK) {
        yyjson_mut_val *selection=new_record(b,"QuantitySelection",bi_text(target->use,"id"));
        alloc_ok(b,selection && bi_string(b->doc,selection,"material_use_id",bi_text(result,"id")) && bi_string(b->doc,selection,"quantity_observation_id",bi_text(quantity,"id")) &&
            yyjson_mut_obj_add_bool(b->doc,selection,"manual_override",is(group,"quantity_mode","transfer_manual_override")) && bi_copy(b->doc,selection,"reason",get(group,"reason")));
        (void)append(b,b->selections,seal_record(b,selection,"base","QuantitySelection",true));
    }
    return b->status==BC_OK?result:NULL;
}
static BcStatus mapping_id(void *ctx,const char *kind,const char *material,const char *rule,char out[37],BcError *e) {
    Build *b=ctx;char name[256];int n=snprintf(name,sizeof(name),"%s:%s:%s",kind,material,rule);
    return n>0 && (size_t)n<sizeof(name)?bi_uuid(b->m->id,name,out,e):bi_error(e,BC_RESOURCE_LIMIT,"IFC_REPLACEMENT_ID_LIMIT");
}
static yyjson_val *mapping_scenario(Build *b) {
    char id[37];if(!identity(b,"mapping-intent-scenario",b->m->id,id))return NULL;
    yyjson_val *existing=generated_find(b,"ScenarioRevision",id);if(existing)return existing;
    yyjson_mut_val *v=new_record(b,"mapping-intent-scenario",b->m->id);
    yyjson_val *project=yyjson_doc_get_root(b->source->project.doc);
    const char *arrays[]={"changes","dependency_nodes","dependency_edges","resource_revision_refs","dataset_revision_refs"};
    bool ok=v && bi_string(b->doc,v,"scenario_id",b->m->id) && bi_copy(b->doc,v,"project_id",get(project,"project_id")) && yyjson_mut_obj_add_uint(b->doc,v,"version",1) &&
        yyjson_mut_obj_add_null(b->doc,v,"parent_revision") && yyjson_mut_obj_add_null(b->doc,v,"baseline_revision") && bi_string(b->doc,v,"state","blocked") &&
        yyjson_mut_obj_add_bool(b->doc,v,"immutable",true) && yyjson_mut_obj_add_val(b->doc,v,"base_project_revision",pin(b->doc,project));
    for(size_t i=0;ok && i<5;i++)ok=yyjson_mut_obj_add_val(b->doc,v,arrays[i],yyjson_mut_arr(b->doc));
    alloc_ok(b,ok);return seal_record(b,v,"base","ScenarioRevision",true);
}
static void mapping_plan(Build *b,yyjson_val *group,Member source[256],size_t sn,yyjson_val *use,yyjson_val *quantity) {
    yyjson_val *old_mapping=NULL,*old_rule=NULL;
    for(size_t i=0;b->status==BC_OK && i<sn;i++) {
        yyjson_val *candidate=active_mapping(b->source,source[i].use);
        if(!candidate || !is(candidate,"decision","accepted") || !reviewed(b,"MappingDecision",candidate)){fail(b,"IFC_TRANSFER_CURRENT_PRODUCT_MAPPING_REQUIRED");break;}
        if(!source[i].quantity)source[i].quantity=selected_quantity(b,source[i].use,false);
        if(old_mapping && !same(get(old_mapping,"product_revision"),get(candidate,"product_revision"))) {fail(b,"IFC_MERGE_PRODUCT_REQUIRES_NEW_CHOICE");break;}
        if(!same(get(use,"application_requirements_revision_id"),get(source[i].use,"application_requirements_revision_id")) ||
           !same(get(quantity,"unit"),get(source[i].quantity,"unit")) || !same(get(quantity,"quantity_semantics"),get(source[i].quantity,"quantity_semantics")) ||
           !same(get(quantity,"net_gross"),get(source[i].quantity,"net_gross"))) {fail(b,"IFC_TRANSFER_APPLICATION_UNIT_SEMANTICS_REQUIRE_NEW_CHOICE");break;}
        old_mapping=candidate;
    }
    if(b->status!=BC_OK)return;
    old_rule=ir_find(b->source,"MappingRule",bi_text(get(old_mapping,"mapping_rule_revision"),"id"));
    if(!pin_equal(get(old_mapping,"mapping_rule_revision"),old_rule) || !is(old_rule,"review_state","accepted")){fail(b,"IFC_SOURCE_MAPPING_RULE_NOT_ACCEPTED");return;}
    yyjson_mut_val *r=yyjson_val_mut_copy(b->doc,old_rule);
    if(!alloc_ok(b,r!=NULL) || !set_meta(b,r,"MappingRule",bi_text(use,"id")))return;
    char logical[37];if(!identity(b,"logical-mapping-rule",bi_text(use,"id"),logical))return;
    alloc_ok(b,r && put(b->doc,r,"rule_id",logical) && put(b->doc,r,"version","ifc-confirmed-identity/1") && put(b->doc,r,"scope","material_use_override") &&
        put(b->doc,r,"scope_id",bi_text(use,"id")) && put(b->doc,r,"review_state","accepted"));
    yyjson_val *rule=seal_record(b,r,"base","MappingRule",true);(void)append(b,b->rules,rule);
    yyjson_val *scenario=mapping_scenario(b);yyjson_mut_val *request=yyjson_mut_obj(b->doc),*materials=yyjson_mut_arr(b->doc),*rules=yyjson_mut_arr(b->doc);
    alloc_ok(b,request && materials && rules && bi_string(b->doc,request,"scenario_revision_id",bi_text(scenario,"id")) &&
        yyjson_mut_arr_add_strcpy(b->doc,materials,bi_text(use,"id")) && yyjson_mut_obj_add_val(b->doc,request,"material_use_ids",materials) &&
        yyjson_mut_arr_add_strcpy(b->doc,rules,bi_text(rule,"id")) && yyjson_mut_obj_add_val(b->doc,request,"mapping_rule_revision_ids",rules) &&
        bi_copy(b->doc,request,"reason",get(group,"reason")));
    BcJson input={0},preview={0};if(b->status==BC_OK)b->status=bi_freeze(b->a,b->doc,request,IR_BYTES,&input,b->error);
    BcScenarioSources sources={.project_revision=yyjson_doc_get_root(b->source->project.doc),.methodology_profile=yyjson_doc_get_root(b->source->profile.doc),
        .scenario_revision=scenario,.records=b->records,.record_count=b->count,.source_artifacts=yyjson_doc_get_root(b->source->artifacts.doc),.active_model_revision=b->source->new_model};
    BcMappingMetadata metadata={.preview_id=b->m->id,.created_at=b->m->created_at,.created_by=b->actor,.expires_at=b->m->expires_at,
        .checked_at=*b->source->checked_at?b->source->checked_at:b->m->created_at,.record_id=mapping_id,.record_id_context=b,
        .epd_source_sets=yyjson_doc_get_root(b->source->epd_source_sets.doc)};BcMappingLimits limits=bc_mapping_limits();
    if(b->status==BC_OK)b->status=bc_mapping_preview(b->a,b->schemas,&sources,yyjson_doc_get_root(input.doc),&metadata,&limits,&preview,b->error);
    yyjson_val *pv=yyjson_doc_get_root(preview.doc),*candidate=yyjson_arr_get(get(pv,"decisions"),0);bool compatible=yyjson_get_bool(get(pv,"committable")) && yyjson_arr_size(get(pv,"decisions"))==1 && is(candidate,"decision","candidate");
    yyjson_arr_iter conditions=yyjson_arr_iter_with(get(candidate,"condition_results"));yyjson_val *condition;
    while((condition=yyjson_arr_iter_next(&conditions)))if(!is(condition,"status","compatible"))compatible=false;
    if(b->status==BC_OK && !compatible)fail(b,"IFC_TRANSFER_NEW_MAPPING_CONDITIONS_NOT_COMPATIBLE");
    if(b->status!=BC_OK){bc_json_free(&input);bc_json_free(&preview);return;}
    yyjson_mut_val *v=yyjson_val_mut_copy(b->doc,candidate);
    if(!alloc_ok(b,v!=NULL) || !set_meta(b,v,"MappingDecision",bi_text(use,"id"))){bc_json_free(&input);bc_json_free(&preview);return;}
    const char *mapping_revision=yyjson_mut_get_str(yyjson_mut_obj_get(v,"id"));
    if(!mapping_revision || !bi_id(mapping_revision)){fail(b,"IFC_GENERATED_MAPPING_ID_INVALID");bc_json_free(&input);bc_json_free(&preview);return;}
    char review_owner[160],review[37];int review_length=snprintf(review_owner,sizeof(review_owner),"MappingDecision:%s",mapping_revision);
    if(review_length<0 || (size_t)review_length>=sizeof(review_owner)){fail(b,"IFC_REPLACEMENT_ID_LIMIT");bc_json_free(&input);bc_json_free(&preview);return;}
    if(!identity(b,"ReviewDecision",review_owner,review)){bc_json_free(&input);bc_json_free(&preview);return;}
    alloc_ok(b,v && put(b->doc,v,"decision","accepted") && put(b->doc,v,"reason",bi_text(group,"reason")) && put(b->doc,v,"review_decision_id",review));
    yyjson_val *subject=seal_record(b,v,"base","MappingDecision",true);(void)review_intent(b,"MappingDecision",subject,"Explicit identity mapping confirmation accepts newly recalculated product conditions and exact new quantity dependencies.");
    BcJson deps={0};if(b->status==BC_OK)b->status=bc_scenario_review_dependencies(b->a,b->schemas,b->records,b->count,yyjson_doc_get_root(b->source->artifacts.doc),"MappingDecision",subject,&deps,b->error);
    yyjson_mut_val *transfer=new_record(b,"transfer-mapping",bi_text(use,"id")),*revisions=yyjson_mut_arr(b->doc);
    for(size_t i=0;b->status==BC_OK && i<sn;i++)alloc_ok(b,yyjson_mut_arr_append(revisions,pin(b->doc,active_mapping(b->source,source[i].use))));
    if(transfer){(void)yyjson_mut_obj_remove_key(transfer,"workspace_id");(void)yyjson_mut_obj_remove_key(transfer,"created_at");(void)yyjson_mut_obj_remove_key(transfer,"created_by");}
    alloc_ok(b,transfer && revisions && bi_copy(b->doc,transfer,"group_id",get(group,"id")) && bi_string(b->doc,transfer,"subject_type","mapping_decision") &&
        yyjson_mut_obj_add_val(b->doc,transfer,"subject_revision",pin(b->doc,subject)) && bi_copy(b->doc,transfer,"subject",subject) &&
        yyjson_mut_obj_add_val(b->doc,transfer,"source_revisions",revisions) && bi_copy(b->doc,transfer,"dependency_hashes",yyjson_doc_get_root(deps.doc)) &&
        bi_string(b->doc,transfer,"derivation","Explicit semantic identity preserves only the exact common product choice. Ordinary mapping predicates, technical properties, factor and quantity evidence were recalculated for this new material; new review is required.") &&
        yyjson_mut_obj_add_bool(b->doc,transfer,"requires_new_review",true) && yyjson_mut_arr_append(b->transfers,transfer));
    bc_json_free(&input);bc_json_free(&preview);bc_json_free(&deps);
}
static int string_order(const void *a,const void *b) {return strcmp(*(const char *const *)a,*(const char *const *)b);}
static void unique_ownership(Build *b,yyjson_val *groups) {
    size_t counts[3]={yyjson_arr_size(groups),0,0};
    for(size_t i=0;i<counts[0];i++)for(size_t side=0;side<2;side++)counts[side+1]+=yyjson_arr_size(get(yyjson_arr_get(groups,i),side?"target_material_use_revisions":"source_material_use_revisions"));
    if(counts[1]>8192 || counts[2]>8192){fail(b,"IFC_MAPPING_MATERIAL_LIMIT");return;}
    for(size_t side=0;b->status==BC_OK && side<3;side++) {
        const char **ids=bc_alloc(b->a,(counts[side]?counts[side]:1)*sizeof(*ids));if(!ids){b->status=oom(b->error);return;}size_t n=0;
        for(size_t i=0;i<counts[0];i++) {
            yyjson_val *group=yyjson_arr_get(groups,i);if(!side)ids[n++]=bi_text(group,"id");
            else {yyjson_arr_iter it=yyjson_arr_iter_with(get(group,side==1?"source_material_use_revisions":"target_material_use_revisions"));yyjson_val *ref;
                while((ref=yyjson_arr_iter_next(&it)))ids[n++]=bi_text(ref,"id");}
        }
        qsort(ids,n,sizeof(*ids),string_order);for(size_t i=1;i<n;i++)if(!strcmp(ids[i-1],ids[i]))fail(b,"IFC_MAPPING_DUPLICATE_GROUP_OR_PHYSICAL_OWNER");bc_free(b->a,ids);
    }
}
static void group_plan(Build *b,yyjson_val *group) {
    Member source[256],target[256];size_t sn=0,tn=0;char fractions[256][BI_IFC_COORDINATE_BYTES]={{0}};
    if(!members(b,get(group,"source_material_use_revisions"),true,source,&sn) || !members(b,get(group,"target_material_use_revisions"),false,target,&tn))return;
    bool manual=is(group,"quantity_mode","transfer_manual_override"),included=is(group,"target_inclusion","included");
    bool product=yyjson_get_bool(get(group,"transfer_product_mapping"));
    if(included && is(group,"quantity_mode","none")){fail(b,"IFC_INCLUDED_MAPPING_REQUIRES_EXPLICIT_QUANTITY");return;}
    if(!included && (!is(group,"quantity_mode","none") || product)){fail(b,"IFC_EXCLUDED_MAPPING_CANNOT_TRANSFER_NUMERIC_BINDINGS");return;}
    yyjson_arr_iter anchors=yyjson_arr_iter_with(get(group,"evidence_refs"));yyjson_val *anchor;
    while(b->status==BC_OK && (anchor=yyjson_arr_iter_next(&anchors))) {
        yyjson_val *ev=ir_find(b->source,"Evidence",bi_text(anchor,"id"));
        if(!pin_equal(anchor,ev) || (!in_section(yyjson_doc_get_root(b->source->previous_dataset.doc),"evidence",ev) &&
            !in_section(yyjson_doc_get_root(b->source->prepared_dataset.doc),"evidence",ev))){fail(b,"IFC_MAPPING_EVIDENCE_PIN_NOT_OWNED");break;}
        (void)add_evidence(b,ev);
    }
    yyjson_val *source_refs=get(group,"source_quantity_revisions"),*target_refs=get(group,"target_quantity_revisions");
    if((manual && yyjson_arr_size(source_refs)!=sn) || (yyjson_arr_size(source_refs) && yyjson_arr_size(source_refs)!=sn) ||
       (!manual && included && yyjson_arr_size(target_refs)!=tn) || (!included && (yyjson_arr_size(source_refs) || yyjson_arr_size(target_refs)))) {fail(b,"IFC_MAPPING_QUANTITY_CARDINALITY");return;}
    for(size_t i=0;b->status==BC_OK && i<sn;i++)if(manual || product || yyjson_arr_size(source_refs)) {
        source[i].quantity=selected_quantity(b,source[i].use,manual);
        if(yyjson_arr_size(source_refs) && !pin_equal(yyjson_arr_get(source_refs,i),source[i].quantity)) {fail(b,"IFC_SOURCE_SELECTED_QUANTITY_PIN");break;}
        (void)reviewed(b,"QuantityObservation",source[i].quantity);
        yyjson_mut_val *ids=yyjson_mut_arr(b->doc);evidence_ids(b,ids,source[i].quantity);
    }
    if(manual && yyjson_arr_size(target_refs)){fail(b,"IFC_MANUAL_TRANSFER_TARGET_QTO_CHOICE_NOT_USED");return;}
    for(size_t i=0;b->status==BC_OK && i<tn;i++) {
        if(included && !manual) {
            target[i].quantity=owned_ref(b->source,yyjson_doc_get_root(b->source->prepared_dataset.doc),"quantity","QuantityObservation",yyjson_arr_get(target_refs,i));
            if(!target[i].quantity || !is(target[i].quantity,"subject_id",bi_text(target[i].element,"id")) || !is(target[i].quantity,"method","ifc_qto") ||
               !is(target[i].quantity,"value_state","known") || is(target[i].quantity,"net_gross","unknown")) {fail(b,"IFC_TARGET_SELECTED_SOURCE_QTO_PIN");break;}
        }
    }
    if(!partition(b,group,source,sn,target,tn,fractions))return;
    for(size_t i=0;b->status==BC_OK && i<tn;i++) {
        yyjson_val *quantity=included?quantity_plan(b,group,source,sn,&target[i],i,is(group,"kind","split")?fractions[i]:"1"):NULL;
        if(b->status!=BC_OK)break;
        yyjson_val *use=material_plan(b,group,source,&target[i],quantity);
        if(b->status==BC_OK && product)mapping_plan(b,group,source,sn,use,quantity);
    }
}
static bool old_subject(Build *b,yyjson_val *quantity) {
    yyjson_val *old=yyjson_doc_get_root(b->source->previous_dataset.doc);
    if(in_section(old,"quantity",quantity))return true;
    yyjson_val *element=ir_find(b->source,"ElementRevision",bi_text(quantity,"subject_id"));
    if(element && in_section(old,"element_revision",element))return true;
    yyjson_arr_iter it=yyjson_arr_iter_with(get(old,"sections"));yyjson_val *section;
    while((section=yyjson_arr_iter_next(&it)))if(is(section,"kind","material_use")) {
        yyjson_arr_iter refs=yyjson_arr_iter_with(get(section,"record_refs"));yyjson_val *ref;
        while((ref=yyjson_arr_iter_next(&refs))) {
            yyjson_val *use=ir_find(b->source,"MaterialUseRevision",bi_text(ref,"id"));
            if(is(use,"quantity_observation_id",bi_text(quantity,"id")))return true;
            for(size_t i=0;i<b->source->count;i++)if(!strcmp(b->source->records[i].definition,"QuantitySelection") &&
                is(b->source->records[i].value,"material_use_id",bi_text(use,"id")) && is(b->source->records[i].value,"quantity_observation_id",bi_text(quantity,"id")))return true;
        }
    }
    return false;
}
static yyjson_mut_val *resource(Build *b,yyjson_val *old,const char *type,const char *family) {
    yyjson_mut_val *v=old?yyjson_val_mut_copy(b->doc,old):new_record(b,"resource",type);
    if(old)(void)set_meta(b,v,"resource",type);
    uint32_t version=old?natural(get(old,"version")):0;if(old && (!version || version>=2147483646u)){fail(b,"IFC_RESOURCE_VERSION_LIMIT");return NULL;}
    bool extension=!strcmp(family,"whole_life");
    alloc_ok(b,v && put(b->doc,v,"project_id",bi_text(yyjson_doc_get_root(b->source->project.doc),"project_id")) && put(b->doc,v,"resource_type",type) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(b->doc,"version"),yyjson_mut_uint(b->doc,version+1u)) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(b->doc,extension?"parent_revision":"previous_revision"),pin(b->doc,old)));
    if(extension)alloc_ok(b,yyjson_mut_obj_put(v,yyjson_mut_str(b->doc,"immutable"),yyjson_mut_bool(b->doc,true)));
    return v;
}
static void quantity_resource(Build *b,yyjson_val *old) {
    yyjson_mut_val *v=resource(b,old,"quantity_selections","base"),*payload=yyjson_mut_obj(b->doc),*observations=yyjson_mut_arr(b->doc),*selections=yyjson_mut_arr(b->doc);
    yyjson_arr_iter it=yyjson_arr_iter_with(get(get(old,"payload"),"observations"));yyjson_val *q;
    while(b->status==BC_OK && (q=yyjson_arr_iter_next(&it)))if(!old_subject(b,q))(void)append(b,observations,q);
    it=yyjson_arr_iter_with(get(get(old,"payload"),"selections"));yyjson_val *selection;
    while(b->status==BC_OK && (selection=yyjson_arr_iter_next(&it))) {
        yyjson_val *use=ir_find(b->source,"MaterialUseRevision",bi_text(selection,"material_use_id"));
        if(!in_section(yyjson_doc_get_root(b->source->previous_dataset.doc),"material_use",use))(void)append(b,selections,selection);
    }
    for(size_t i=0;b->status==BC_OK && i<yyjson_mut_arr_size(b->transfers);i++) {
        yyjson_mut_val *t=yyjson_mut_arr_get(b->transfers,i);
        if(!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(t,"subject_type")),"quantity_observation"))alloc_ok(b,yyjson_mut_arr_append(observations,yyjson_mut_val_mut_copy(b->doc,yyjson_mut_obj_get(t,"subject"))));
    }
    for(size_t i=0;b->status==BC_OK && i<yyjson_mut_arr_size(b->selections);i++)alloc_ok(b,yyjson_mut_arr_append(selections,yyjson_mut_val_mut_copy(b->doc,yyjson_mut_arr_get(b->selections,i))));
    alloc_ok(b,payload && observations && selections && yyjson_mut_obj_add_val(b->doc,payload,"observations",observations) && yyjson_mut_obj_add_val(b->doc,payload,"selections",selections) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(b->doc,"payload"),payload));
    (void)append(b,b->resources,seal_record(b,v,"base","RevisionedResource",true));
}
static void rules_resource(Build *b,yyjson_val *old) {
    yyjson_mut_val *v=resource(b,old,"mapping_rules","whole_life"),*payload=yyjson_mut_obj(b->doc),*rules=yyjson_mut_arr(b->doc);
    yyjson_arr_iter it=yyjson_arr_iter_with(get(get(old,"payload"),"rules"));yyjson_val *rule;
    while(b->status==BC_OK && (rule=yyjson_arr_iter_next(&it))) {
        yyjson_val *use=ir_find(b->source,"MaterialUseRevision",bi_text(rule,"scope_id"));
        if(!is(rule,"scope","material_use_override") || !in_section(yyjson_doc_get_root(b->source->previous_dataset.doc),"material_use",use))(void)append(b,rules,rule);
    }
    for(size_t i=0;b->status==BC_OK && i<yyjson_mut_arr_size(b->rules);i++)alloc_ok(b,yyjson_mut_arr_append(rules,yyjson_mut_val_mut_copy(b->doc,yyjson_mut_arr_get(b->rules,i))));
    alloc_ok(b,payload && rules && yyjson_mut_obj_add_val(b->doc,payload,"rules",rules) && yyjson_mut_obj_put(v,yyjson_mut_str(b->doc,"payload"),payload));
    (void)append(b,b->resources,seal_record(b,v,"whole_life","ExtensionResourceRevision",true));
}
static void scope_resource(Build *b,yyjson_val *old,yyjson_val *groups) {
    yyjson_mut_val *v=resource(b,old,"assessment_scope","base"),*payload=yyjson_val_mut_copy(b->doc,get(old,"payload")),*included=yyjson_mut_arr(b->doc);
    (void)set_meta(b,payload,"AssessmentScope",bi_text(get(old,"payload"),"id"));
    yyjson_arr_iter it=yyjson_arr_iter_with(get(get(old,"payload"),"included_scope_ids"));yyjson_val *scope;
    while(b->status==BC_OK && (scope=yyjson_arr_iter_next(&it))) {
        bool old_scope=false;
        for(size_t i=0;i<b->source->count;i++)if(!strcmp(b->source->records[i].definition,"MaterialUseRevision") &&
            is(b->source->records[i].value,"physical_scope_id",yyjson_get_str(scope)) && in_section(yyjson_doc_get_root(b->source->previous_dataset.doc),"material_use",b->source->records[i].value))old_scope=true;
        if(!old_scope){(void)add_id(b,included,yyjson_get_str(scope));continue;}
        yyjson_arr_iter gs=yyjson_arr_iter_with(groups);yyjson_val *group;
        while((group=yyjson_arr_iter_next(&gs)))if(is(group,"target_inclusion","included")) {
            bool matched=false;yyjson_arr_iter src=yyjson_arr_iter_with(get(group,"source_material_use_revisions"));yyjson_val *ref;
            while((ref=yyjson_arr_iter_next(&src)))if(is(ir_find(b->source,"MaterialUseRevision",bi_text(ref,"id")),"physical_scope_id",yyjson_get_str(scope)))matched=true;
            if(!matched)continue;
            yyjson_arr_iter targets=yyjson_arr_iter_with(get(group,"target_material_use_revisions"));
            while((ref=yyjson_arr_iter_next(&targets))) {
                char id[37];(void)identity(b,"MaterialUseRevision",bi_text(ref,"id"),id);yyjson_val *use=generated_find(b,"MaterialUseRevision",id);
                if(use)(void)add_id(b,included,bi_text(use,"physical_scope_id"));
            }
        }
    }
    yyjson_mut_val *excluded=yyjson_mut_arr(b->doc);it=yyjson_arr_iter_with(get(get(old,"payload"),"excluded_scopes"));yyjson_val *exclusion;
    while(b->status==BC_OK && (exclusion=yyjson_arr_iter_next(&it))) {
        bool old_scope=false;for(size_t i=0;i<b->source->count;i++)if(!strcmp(b->source->records[i].definition,"MaterialUseRevision") &&
            is(b->source->records[i].value,"physical_scope_id",bi_text(exclusion,"scope_id")) && in_section(yyjson_doc_get_root(b->source->previous_dataset.doc),"material_use",b->source->records[i].value))old_scope=true;
        if(!old_scope)(void)append(b,excluded,exclusion);
    }
    for(size_t i=0;b->status==BC_OK && i<yyjson_mut_arr_size(b->uses);i++) {
        yyjson_mut_val *use=yyjson_mut_arr_get(b->uses,i);if(strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(use,"inclusion")),"excluded"))continue;
        yyjson_mut_val *item=yyjson_mut_obj(b->doc);alloc_ok(b,item && bi_string(b->doc,item,"scope_id",yyjson_mut_get_str(yyjson_mut_obj_get(use,"physical_scope_id"))) &&
            bi_string(b->doc,item,"reason",yyjson_mut_get_str(yyjson_mut_obj_get(use,"exclusion_reason"))) && bi_string(b->doc,item,"scope_rule_id",yyjson_mut_get_str(yyjson_mut_obj_get(use,"scope_rule_id"))) && yyjson_mut_arr_append(excluded,item));
    }
    alloc_ok(b,payload && included && excluded && yyjson_mut_obj_put(payload,yyjson_mut_str(b->doc,"included_scope_ids"),included) && yyjson_mut_obj_put(payload,yyjson_mut_str(b->doc,"excluded_scopes"),excluded));
    yyjson_val *new_scope=seal_record(b,payload,"base","AssessmentScope",true);
    alloc_ok(b,copy(b->doc,v,"payload",new_scope));
    (void)append(b,b->resources,seal_record(b,v,"base","RevisionedResource",true));
}
static void resources_plan(Build *b,yyjson_val *groups) {
    yyjson_val *quantity=NULL,*rules=NULL;yyjson_val *roots=yyjson_doc_get_root(b->source->roots.doc),*documents=yyjson_doc_get_root(b->source->root_documents.doc);
    for(size_t i=0;b->status==BC_OK && i<yyjson_arr_size(roots);i++) {
        yyjson_val *root=yyjson_arr_get(roots,i),*body=yyjson_arr_get(documents,i);
        if(is(root,"slot_kind","resource.quantity_selections"))quantity=body;
        if(is(root,"slot_kind","resource.mapping_rules"))rules=body;
        if(is(root,"disposition","remap_scope")) {
            yyjson_val *area=ir_find(b->source,"QuantityObservation",bi_text(get(body,"payload"),"area_quantity_observation_id"));
            if(!area || !old_subject(b,area))scope_resource(b,body,groups);
        }
    }
    if(b->status==BC_OK && (quantity || yyjson_mut_arr_size(b->selections)))quantity_resource(b,quantity);
    if(b->status==BC_OK && (rules || yyjson_mut_arr_size(b->rules)))rules_resource(b,rules);
}
static yyjson_mut_val *sorted_hashes(Build *b,yyjson_mut_val *array,bool transfers) {
    size_t n=yyjson_mut_arr_size(array);const char **hashes=bc_alloc(b->a,(n?n:1)*sizeof(*hashes));if(!hashes){b->status=oom(b->error);return NULL;}
    for(size_t i=0;i<n;i++) {
        yyjson_mut_val *v=yyjson_mut_arr_get(array,i);if(transfers)v=yyjson_mut_obj_get(v,"subject_revision");
        hashes[i]=yyjson_mut_get_str(yyjson_mut_obj_get(v,"content_hash"));
    }
    qsort(hashes,n,sizeof(*hashes),string_order);yyjson_mut_val *out=yyjson_mut_arr(b->doc);
    for(size_t i=0;b->status==BC_OK && i<n;i++)if(!i || strcmp(hashes[i],hashes[i-1]))alloc_ok(b,yyjson_mut_arr_add_strcpy(b->doc,out,hashes[i]));
    bc_free(b->a,hashes);return out;
}
BcStatus ir_mapping_build(BcAllocator *a,BcSchemaRegistry *schemas,const char *workspace,const char *actor,yyjson_val *preview,yyjson_val *input,const IrSource *source,
                           const BcIfcReplacementMetadata *m,BcJson *out,BcError *e) {
    *out=(BcJson){0};Build b={.a=a,.schemas=schemas,.source=source,.m=m,.workspace=workspace,.actor=actor,.error=e};
    b.status=bc_schema_validate(schemas,"ifc_rt","IdentityMappingInput",input,e);
    if(b.status==BC_OK && !is(input,"preview_hash",bi_text(preview,"preview_hash")))fail(&b,"IFC_MAPPING_PREVIEW_HASH");
    b.doc=bi_doc(a);b.owned=bc_alloc(a,IR_GENERATED*sizeof(*b.owned));b.records=bc_alloc(a,IR_RECORD_LIMIT*sizeof(*b.records));
    if(b.status==BC_OK && (!b.doc || !b.owned || !b.records))b.status=oom(e);
    if(b.records && source->count<=IR_RECORD_LIMIT){memcpy(b.records,source->records,source->count*sizeof(*b.records));b.count=source->count;}
    b.root=b.doc?yyjson_mut_obj(b.doc):NULL;
    yyjson_mut_val **arrays[]={&b.evidence,&b.uses,&b.selections,&b.rules,&b.resources,&b.transfers,&b.proofs};
    for(size_t i=0;i<7;i++){*arrays[i]=b.doc?yyjson_mut_arr(b.doc):NULL;alloc_ok(&b,*arrays[i]!=NULL);}
    BcScenarioLimits limits=bc_scenario_limits();limits.max_records=IR_RECORD_LIMIT;
    if(b.status==BC_OK)b.status=bc_scenario_review_context_create(a,schemas,source->records,source->count,yyjson_doc_get_root(source->artifacts.doc),&limits,&b.old_reviews,e);
    yyjson_val *groups=get(input,"groups");if(b.status==BC_OK)unique_ownership(&b,groups);
    yyjson_arr_iter it=yyjson_arr_iter_with(groups);yyjson_val *group;
    while(b.status==BC_OK && (group=yyjson_arr_iter_next(&it)))group_plan(&b,group);
    if(b.status==BC_OK)resources_plan(&b,groups);
    bool ok=b.root && meta(b.doc,b.root,m->id,workspace,actor,m->created_at) && bi_copy(b.doc,b.root,"project_id",get(preview,"project_id")) &&
        yyjson_mut_obj_add_val(b.doc,b.root,"preview_revision",pin(b.doc,preview)) && bi_copy(b.doc,b.root,"previous_revision",get(input,"previous_mapping_revision")) &&
        bi_string(b.doc,b.root,"status","proposed") && bi_copy(b.doc,b.root,"groups",groups) && bi_copy(b.doc,b.root,"reason",get(input,"reason")) &&
        yyjson_mut_obj_add_val(b.doc,b.root,"material_uses",b.uses) && yyjson_mut_obj_add_val(b.doc,b.root,"quantity_selections",b.selections) &&
        yyjson_mut_obj_add_val(b.doc,b.root,"mapping_rules",b.rules) && yyjson_mut_obj_add_val(b.doc,b.root,"resource_replacements",b.resources) &&
        yyjson_mut_obj_add_val(b.doc,b.root,"partition_proofs",b.proofs) && yyjson_mut_obj_add_val(b.doc,b.root,"transfers",b.transfers) && yyjson_mut_obj_add_val(b.doc,b.root,"evidence",b.evidence) &&
        yyjson_mut_obj_add_val(b.doc,b.root,"required_evidence_hashes",sorted_hashes(&b,b.evidence,false)) &&
        yyjson_mut_obj_add_val(b.doc,b.root,"required_transfer_subject_hashes",sorted_hashes(&b,b.transfers,true)) &&
        yyjson_mut_obj_add_val(b.doc,b.root,"accepted_evidence_hashes",yyjson_mut_arr(b.doc)) && yyjson_mut_obj_add_val(b.doc,b.root,"accepted_transfer_subject_hashes",yyjson_mut_arr(b.doc)) &&
        yyjson_mut_obj_add_null(b.doc,b.root,"confirmed_by") && yyjson_mut_obj_add_null(b.doc,b.root,"confirmed_at");
    if(b.status==BC_OK)b.status=ok?private_seal(a,schemas,b.doc,b.root,"IdentityMappingRevision",out,e):oom(e);
    for(size_t i=0;i<b.owned_count;i++)bc_json_free(&b.owned[i]);
    bc_free(a,b.owned);bc_free(a,b.records);bc_scenario_review_context_free(b.old_reviews);yyjson_mut_doc_free(b.doc);return b.status;
}
static void build_free(Build *b) {
    for(size_t i=0;i<b->owned_count;i++)bc_json_free(&b->owned[i]);
    bc_free(b->a,b->owned);bc_free(b->a,b->records);bc_scenario_review_context_free(b->old_reviews);yyjson_mut_doc_free(b->doc);
}
static void build_begin(Build *b) {
    b->doc=bi_doc(b->a);b->owned=bc_alloc(b->a,IR_GENERATED*sizeof(*b->owned));b->records=bc_alloc(b->a,IR_RECORD_LIMIT*sizeof(*b->records));
    if(!b->doc || !b->owned || !b->records){b->status=oom(b->error);return;}
    if(b->source->count>IR_RECORD_LIMIT){fail(b,"IFC_REPLACEMENT_SOURCE_LIMIT");return;}
    memcpy(b->records,b->source->records,b->source->count*sizeof(*b->records));b->count=b->source->count;
}
BcStatus ir_discard_plan(BcAllocator *a,BcSchemaRegistry *schemas,const char *workspace,const char *actor,const IrSource *source,
                         const BcIfcReplacementMetadata *m,BcJson *out,BcError *e) {
    Build b={.a=a,.schemas=schemas,.source=source,.m=m,.workspace=workspace,.actor=actor,.error=e};build_begin(&b);
    yyjson_mut_val *v=b.doc?yyjson_mut_obj(b.doc):NULL;
    b.transfers=b.doc?yyjson_mut_arr(b.doc):NULL;b.selections=b.doc?yyjson_mut_arr(b.doc):NULL;b.rules=b.doc?yyjson_mut_arr(b.doc):NULL;b.resources=b.doc?yyjson_mut_arr(b.doc):NULL;
    alloc_ok(&b,v && b.transfers && b.selections && b.rules && b.resources);
    if(b.status==BC_OK)resources_plan(&b,NULL);
    const char *empty[]={"groups","evidence","material_uses","quantity_selections","mapping_rules","transfers"};
    for(size_t i=0;b.status==BC_OK && i<6;i++)alloc_ok(&b,yyjson_mut_obj_add_val(b.doc,v,empty[i],yyjson_mut_arr(b.doc)));
    alloc_ok(&b,yyjson_mut_obj_add_val(b.doc,v,"resource_replacements",b.resources));
    if(b.status==BC_OK)b.status=bi_freeze(a,b.doc,v,IR_BYTES,out,e);
    build_free(&b);return b.status;
}
static void borrow_generated(Build *b,const char *kind,yyjson_val *v) {
    if(b->status!=BC_OK)return;
    for(size_t i=0;i<b->count;i++)if(!strcmp(b->records[i].definition,kind) && is(b->records[i].value,"id",bi_text(v,"id"))) {
        if(!same(b->records[i].value,v))fail(b,"IFC_REPLACEMENT_PLAN_RECORD_COLLISION");
        return;
    }
    if(b->count==IR_RECORD_LIMIT){fail(b,"IFC_REPLACEMENT_GENERATED_LIMIT");return;}
    b->records[b->count++]=(BcScenarioRecord){kind,v};
}
BcStatus ir_reviews_build(BcAllocator *a,BcSchemaRegistry *schemas,const char *workspace,const char *actor,const IrSource *source,yyjson_val *plan,
                          const BcIfcReplacementMetadata *m,BcJson *out,BcError *e) {
    Build b={.a=a,.schemas=schemas,.source=source,.m=m,.workspace=workspace,.actor=actor,.error=e};build_begin(&b);
    const char *fields[]={"evidence","material_uses","quantity_selections","mapping_rules"},*kinds[]={"Evidence","MaterialUseRevision","QuantitySelection","MappingRule"};
    for(size_t k=0;b.status==BC_OK && k<4;k++) {
        yyjson_arr_iter it=yyjson_arr_iter_with(get(plan,fields[k]));yyjson_val *v;
        while(b.status==BC_OK && (v=yyjson_arr_iter_next(&it)))borrow_generated(&b,kinds[k],v);
    }
    yyjson_arr_iter transfers=yyjson_arr_iter_with(get(plan,"transfers"));yyjson_val *transfer;
    while(b.status==BC_OK && (transfer=yyjson_arr_iter_next(&transfers)))borrow_generated(&b,is(transfer,"subject_type","quantity_observation")?"QuantityObservation":"MappingDecision",get(transfer,"subject"));
    yyjson_mut_val *reviews=b.doc?yyjson_mut_arr(b.doc):NULL;alloc_ok(&b,reviews!=NULL);
    yyjson_arr_iter evidence=yyjson_arr_iter_with(get(plan,"evidence"));yyjson_val *ev;
    while(b.status==BC_OK && (ev=yyjson_arr_iter_next(&evidence)))if(!in_section(yyjson_doc_get_root(source->previous_dataset.doc),"evidence",ev))
        (void)append(&b,reviews,review_intent(&b,"Evidence",ev,"Explicit replacement confirmation accepts this exact displayed Evidence source text, locator and source artifact hash."));
    transfers=yyjson_arr_iter_with(get(plan,"transfers"));
    while(b.status==BC_OK && (transfer=yyjson_arr_iter_next(&transfers)))
        (void)append(&b,reviews,review_intent(&b,is(transfer,"subject_type","quantity_observation")?"QuantityObservation":"MappingDecision",get(transfer,"subject"),bi_text(transfer,"derivation")));
    if(b.status==BC_OK)b.status=bi_freeze(a,b.doc,reviews,IR_BYTES,out,e);
    build_free(&b);return b.status;
}
