#include "ifc_replacement_internal.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static yyjson_val *get(yyjson_val *v,const char *key) {return yyjson_obj_get(v,key);}
static bool is(yyjson_val *v,const char *key,const char *text) {return !strcmp(bi_text(v,key),text);}
static const char *hash(yyjson_val *v) {return get(v,"content_hash")?bi_text(v,"content_hash"):bi_text(v,"preview_hash");}
static bool pin_equal(yyjson_val *a,yyjson_val *b) {return a && b && is(a,"id",bi_text(b,"id")) && is(a,"content_hash",hash(b));}
static BcRecordRef record(const char *family,const char *kind,yyjson_val *v) {
    return (BcRecordRef){family,kind,bi_text(v,"id"),hash(v),!strcmp(kind,"ReplacementPreview")?"preview":"record"};
}
static yyjson_mut_val *pin(yyjson_mut_doc *d,yyjson_val *v) {
    if(!yyjson_is_obj(v))return yyjson_mut_null(d);
    yyjson_mut_val *p=yyjson_mut_obj(d);
    return p && bi_copy(d,p,"id",get(v,"id")) && bi_string(d,p,"content_hash",hash(v))?p:NULL;
}
static bool put(yyjson_mut_doc *d,yyjson_mut_val *v,const char *key,const char *text) {
    return yyjson_mut_obj_put(v,yyjson_mut_str(d,key),yyjson_mut_strcpy(d,text));
}
static bool has_ref(yyjson_val *array,yyjson_val *v) {
    yyjson_arr_iter it=yyjson_arr_iter_with(array);yyjson_val *ref;while((ref=yyjson_arr_iter_next(&it)))if(pin_equal(ref,v))return true;return false;
}
static bool text_in(yyjson_val *array,const char *text) {
    yyjson_arr_iter it=yyjson_arr_iter_with(array);yyjson_val *v;while((v=yyjson_arr_iter_next(&it)))if(yyjson_is_str(v) && !strcmp(yyjson_get_str(v),text))return true;return false;
}
static BcStatus roles(BcStore *s,BcError *e) {
    BcStatus st=bc_store_require_role(s,BC_ROLE_EDITOR,e);if(st==BC_OK)st=bc_store_require_role(s,BC_ROLE_REVIEWER,e);
    if(st==BC_OK)s->role=BC_ROLE_EDITOR;
    return st;
}
static BcStatus store(BcStore *s,const char *project,const char *family,const char *kind,yyjson_val *v,BcError *e) {
    BcString bytes={0};BcStatus st=bi_bytes(s->allocator,v,IR_BYTES,&bytes,e);BcRecordRef ref=record(family,kind,v);
    char review_hash[65];if(st==BC_OK && !strcmp(kind,"ReviewDecision")) {
        st=bc_canonical_digest_ex(s->allocator,BC_CANONICAL_BASE,v,"record",IR_BYTES,review_hash,e);ref.hash=review_hash;
    }
    if(st==BC_OK)st=bc_store_record_put(s,project,&ref,(BcStringView){bytes.data,bytes.len},e);
    bc_string_free(&bytes);
    return st;
}
static BcStatus expires(BcStore *s,yyjson_val *preview,BcError *e) {
    PGresult *r=NULL;BcStatus st=bi_sql(s,"SELECT $1::timestamptz>clock_timestamp()",1,(const char *[]){bi_text(preview,"expires_at")},NULL,NULL,&r,e);
    if(st==BC_OK && strcmp(PQgetvalue(r,0,0),"t"))st=bi_error(e,BC_CONFLICT,"IFC_REPLACEMENT_PREVIEW_EXPIRED");
    PQclear(r);
    return st;
}
static BcStatus mapped_validate(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *preview,yyjson_val *mapping,const IrSource *source,BcError *e) {
    if(!is(mapping,"status","confirmed") || !pin_equal(get(mapping,"preview_revision"),preview) || !is(mapping,"confirmed_by",s->subject))
        return bi_error(e,BC_INVALID_INPUT,"IFC_CONFIRMED_MAPPING_ACTOR_AND_PREVIEW_REQUIRED");
    BcStatus st=ir_mapping_current(s,project,bi_text(preview,"id"),mapping,e);BcJson proposal={0},capture={0};
    if(st==BC_OK)st=ir_capture_read(s,schemas,fs,project,"IdentityMappingRevision",mapping,true,&capture,e);
    if(st==BC_OK)st=ir_confirmation_actor_check(s,project,mapping,e);
    if(st==BC_OK)st=ir_exact(s,schemas,project,"ifc_rt","IdentityMappingRevision",get(mapping,"previous_revision"),&proposal,e);
    yyjson_val *p=yyjson_doc_get_root(proposal.doc);
    if(st==BC_OK && !is(p,"status","proposed"))st=bi_error(e,BC_INVALID_INPUT,"IFC_MAPPING_CONFIRMATION_PARENT");
    static const char *fields[]={"groups","partition_proofs","transfers","evidence","material_uses","quantity_selections","mapping_rules","resource_replacements","required_evidence_hashes","required_transfer_subject_hashes"};
    for(size_t i=0;st==BC_OK && i<sizeof(fields)/sizeof(fields[0]);i++)if(!bc_json_equal(get(p,fields[i]),get(mapping,fields[i])))st=bi_error(e,BC_INVALID_INPUT,"IFC_CONFIRMED_MAPPING_PLAN_CHANGED");
    yyjson_arr_iter proofs=yyjson_arr_iter_with(get(mapping,"partition_proofs"));yyjson_val *proof;
    while(st==BC_OK && (proof=yyjson_arr_iter_next(&proofs)))if(!is(proof,"state","verified"))st=bi_error(e,BC_INVALID_INPUT,"IFC_MAPPING_PARTITION_UNRESOLVED");
    if(st==BC_OK)st=ir_mapping_recheck(s,schemas,preview,p,source,e);
    bc_json_free(&proposal);bc_json_free(&capture);
    return st;
}
static bool replaced_resource(yyjson_val *plan,yyjson_val *root) {
    yyjson_arr_iter it=yyjson_arr_iter_with(get(plan,"resource_replacements"));yyjson_val *v;
    while((v=yyjson_arr_iter_next(&it)))if(pin_equal(get(v,is(root,"namespace","whole_life")?"parent_revision":"previous_revision"),get(root,"revision")))return true;
    return false;
}
static BcStatus retirement(yyjson_val *preview,yyjson_val *command,yyjson_val *plan,yyjson_val *old_dataset,const IrSource *source,BcError *e) {
    yyjson_val *retire=get(command,"retire_resource_revisions");yyjson_arr_iter it=yyjson_arr_iter_with(get(preview,"active_roots"));yyjson_val *root;
    while((root=yyjson_arr_iter_next(&it))) {
        if(is(root,"disposition","preserve") || is(root,"disposition","replace_mapping") || replaced_resource(plan,root))continue;
        if(!has_ref(retire,get(root,"revision")))return bi_error(e,BC_INVALID_INPUT,"IFC_DEPENDENT_RESOURCE_EXPLICIT_RETIREMENT_REQUIRED");
    }
    it=yyjson_arr_iter_with(retire);yyjson_val *ref;
    while((ref=yyjson_arr_iter_next(&it))) {
        bool found=false;yyjson_arr_iter roots=yyjson_arr_iter_with(get(preview,"active_roots"));
        while((root=yyjson_arr_iter_next(&roots)))if(pin_equal(ref,get(root,"revision")) && !is(root,"disposition","preserve") && !replaced_resource(plan,root))found=true;
        if(!found)return bi_error(e,BC_INVALID_INPUT,"IFC_UNKNOWN_OR_PRESERVED_RESOURCE_RETIREMENT");
    }
    bool unmapped=false;yyjson_arr_iter sections=yyjson_arr_iter_with(get(old_dataset,"sections"));yyjson_val *section;
    while((section=yyjson_arr_iter_next(&sections)))if(is(section,"kind","material_use")) {
        yyjson_arr_iter refs=yyjson_arr_iter_with(get(section,"record_refs"));
        while((ref=yyjson_arr_iter_next(&refs))) {
            yyjson_val *use=ir_find(source,"MaterialUseRevision",bi_text(ref,"id"));bool mapped=false;
            yyjson_arr_iter groups=yyjson_arr_iter_with(get(plan,"groups"));yyjson_val *group;
            while((group=yyjson_arr_iter_next(&groups)))if(has_ref(get(group,"source_material_use_revisions"),ref))mapped=true;
            if(!mapped) {
                if(!is(use,"inclusion","unresolved"))unmapped=true;
                for(size_t i=0;i<source->count;i++) {
                    yyjson_val *binding=source->records[i].value;
                    if((!strcmp(source->records[i].definition,"QuantitySelection") && is(binding,"material_use_id",bi_text(use,"id"))) ||
                       (!strcmp(source->records[i].definition,"MappingRule") && is(binding,"scope","material_use_override") && is(binding,"scope_id",bi_text(use,"id"))))unmapped=true;
                }
            }
        }
    }
    if(unmapped && !yyjson_get_bool(get(command,"discard_unmapped_bindings")))return bi_error(e,BC_INVALID_INPUT,"IFC_UNMAPPED_BINDINGS_EXPLICIT_DISCARD_REQUIRED");
    yyjson_arr_iter issues=yyjson_arr_iter_with(get(preview,"issues"));yyjson_val *issue;
    while((issue=yyjson_arr_iter_next(&issues)))if(is(issue,"severity","blocking") || !text_in(get(command,"acknowledged_issue_codes"),bi_text(issue,"code")))
        return bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_ISSUE_NOT_ACKNOWLEDGED");
    yyjson_arr_iter acks=yyjson_arr_iter_with(get(command,"acknowledged_issue_codes"));yyjson_val *ack;
    while((ack=yyjson_arr_iter_next(&acks))) {
        bool found=false;issues=yyjson_arr_iter_with(get(preview,"issues"));while((issue=yyjson_arr_iter_next(&issues)))if(is(issue,"code",yyjson_get_str(ack)))found=true;
        if(!found)return bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_UNKNOWN_ISSUE_ACKNOWLEDGEMENT");
    }
    return BC_OK;
}
BcStatus bc_ifc_replacement_commit_enqueue(BcStore *s,BcSchemaRegistry *schemas,const BcJobsConfig *cfg,const char *preview_id,const char *key,const char *expected,
                                           yyjson_val *command,const BcBaseImportCommitMetadata *m,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    if(!s || !schemas || !cfg || !cfg->artifacts || !out || !bi_id(preview_id) || !key || !*key || strlen(key)>200 || !bi_hash(expected) ||
       !m || !bi_id(m->job_id) || !bi_id(m->accepted_revision_id) || !bi_id(m->project_revision_id) || !m->committed_at)return bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_COMMIT_ARGUMENT");
    BcStatus st=roles(s,e);BcJson preview={0},mapping={0},discard={0},payload={0};IrSource source={0};char project[37]={0};
    if(st==BC_OK)st=bc_schema_validate(schemas,"ifc_rt","ReplacementCommitInput",command,e);
    if(st==BC_OK)st=ir_protocol_load(s,schemas,"ReplacementPreview",preview_id,&preview,project,e);
    yyjson_val *pv=yyjson_doc_get_root(preview.doc),*mapping_ref=get(command,"confirmed_mapping_revision");
    if(st==BC_OK && (!is(command,"preview_hash",hash(pv)) || !is(get(pv,"source_project_revision"),"content_hash",expected)))st=bi_error(e,BC_CONFLICT,"IFC_REPLACEMENT_COMMIT_PIN");
    if(st==BC_OK)st=bi_lock_project(s,project,e);
    if(st==BC_OK)st=expires(s,pv,e);
    if(st==BC_OK)st=bi_ifc_replacement_source(s,schemas,cfg->artifacts,project,bi_text(pv,"import_id"),true,&source,e);
    if(st==BC_OK && yyjson_is_obj(mapping_ref))st=ir_exact(s,schemas,project,"ifc_rt","IdentityMappingRevision",mapping_ref,&mapping,e);
    if(st==BC_OK && mapping.doc)st=mapped_validate(s,schemas,cfg->artifacts,project,pv,yyjson_doc_get_root(mapping.doc),&source,e);
    BcIfcReplacementMetadata metadata={m->job_id,m->committed_at,bi_text(pv,"expires_at")};
    if(st==BC_OK && !mapping.doc)st=ir_discard_plan(s->allocator,schemas,s->workspace,s->subject,&source,&metadata,&discard,e);
    yyjson_val *plan=yyjson_doc_get_root(mapping.doc?mapping.doc:discard.doc);
    if(st==BC_OK)st=retirement(pv,command,plan,yyjson_doc_get_root(source.previous_dataset.doc),&source,e);
    PGresult *r=NULL;const char *import=bi_text(pv,"import_id");
    if(st==BC_OK)st=bi_sql(s,"SELECT 1 FROM carbon.base_import_commits c JOIN carbon.jobs j ON(j.workspace_id,j.project_id,j.id)="
        "(c.workspace_id,c.project_id,c.job_id) WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid AND c.import_id=$3::uuid AND "
        "j.status IN('queued','running','succeeded')",3,(const char *[]){s->workspace,project,import},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r))st=bi_error(e,BC_CONFLICT,"IMPORT_COMMIT_ALREADY_QUEUED");
    PQclear(r);r=NULL;
    yyjson_mut_doc *d=st==BC_OK?bi_doc(s->allocator):NULL;yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL,*meta=d?yyjson_mut_obj(d):NULL;
    bool ok=v && meta && bi_string(d,v,"bundle_version","ifc-replacement-commit-v1") && bi_string(d,v,"workspace_id",s->workspace) &&
        bi_string(d,v,"project_id",project) && bi_string(d,v,"import_id",import) && bi_string(d,v,"expected_project_hash",expected) &&
        yyjson_mut_obj_add_val(d,v,"preview_revision",pin(d,pv)) && bi_copy(d,v,"command",command) &&
        bi_string(d,meta,"job_id",m->job_id) && bi_string(d,meta,"accepted_revision_id",m->accepted_revision_id) && bi_string(d,meta,"project_revision_id",m->project_revision_id) &&
        bi_string(d,meta,"committed_at",m->committed_at) && yyjson_mut_obj_add_val(d,v,"metadata",meta);
    if(st==BC_OK)st=ok?bi_freeze(s->allocator,d,v,IR_BYTES,&payload,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    BcString bytes={0},canonical={0};char digest[65];
    if(st==BC_OK)st=bi_bytes(s->allocator,yyjson_doc_get_root(payload.doc),IR_BYTES,&bytes,e);
    if(st==BC_OK)st=bc_canonical_encode(s->allocator,BC_CANONICAL_JSON,yyjson_doc_get_root(payload.doc),NULL,&canonical,e);
    if(st==BC_OK)st=bc_sha256(canonical.data,canonical.len,digest,e);
    if(st==BC_OK)st=roles(s,e);
    unsigned max=cfg->max_attempts?cfg->max_attempts:3;if(st==BC_OK && max>20)st=bi_error(e,BC_INVALID_INPUT,"JOB_ATTEMPT_LIMIT");
    if(st==BC_OK)st=bc_store_enqueue(s,project,m->job_id,"import_commit",(BcStringView){bytes.data,bytes.len},digest,(int)max,e);
    if(st==BC_OK)st=bi_sql(s,"UPDATE carbon.jobs SET idempotency_key=$4 WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid",4,
        (const char *[]){s->workspace,project,m->job_id,key},NULL,NULL,&r,e);
    PQclear(r);r=NULL;
    if(st==BC_OK)st=bi_sql(s,"INSERT INTO carbon.base_import_commits(workspace_id,project_id,import_id,job_id,accepted_revision_id,project_revision_id,committed_at) "
        "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6::uuid,$7::timestamptz)",7,
        (const char *[]){s->workspace,project,import,m->job_id,m->accepted_revision_id,m->project_revision_id,m->committed_at},NULL,NULL,&r,e);
    PQclear(r);
    if(st==BC_OK)st=bi_async(s,schemas,m->job_id,"import_commit",out,e);
    bc_json_free(&preview);bc_json_free(&mapping);bc_json_free(&discard);bc_json_free(&payload);bi_ifc_replacement_source_free(s->allocator,&source);
    bc_string_free(&bytes);bc_string_free(&canonical);
    yyjson_mut_doc_free(d);
    return st;
}
BcStatus bc_ifc_replacement_get(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *definition,const char *id,BcJson *out,char project[37],BcError *e) {
    if(out)*out=(BcJson){0};
    if(!s || !schemas || !fs || !definition || !bi_id(id) || !out || !project || (strcmp(definition,"ReplacementPreview") && strcmp(definition,"IdentityMappingRevision") && strcmp(definition,"ReplacementReceipt")))return bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_READ_ARGUMENT");
    BcStatus st=bc_store_require_role(s,BC_ROLE_READ,e);BcJson preview={0},current={0},capture={0};
    if(st==BC_OK)st=ir_protocol_load(s,schemas,definition,id,out,project,e);
    yyjson_val *v=yyjson_doc_get_root(out->doc);const char *import=bi_text(v,"import_id");
    if(st==BC_OK && !strcmp(definition,"IdentityMappingRevision")) {
        st=ir_exact(s,schemas,project,"ifc_rt","ReplacementPreview",get(v,"preview_revision"),&preview,e);
        import=bi_text(yyjson_doc_get_root(preview.doc),"import_id");
    }
    if(st==BC_OK)st=bi_project(s,project,&current,e);
    if(st==BC_OK)st=bi_sources_verify(s,fs,project,import,e);
    if(st==BC_OK)st=ir_artifact_refs_check(s,fs,project,get(preview.doc?yyjson_doc_get_root(preview.doc):v,"source_artifacts"),e);
    if(st==BC_OK && strcmp(definition,"ReplacementPreview"))st=ir_capture_read(s,schemas,fs,project,definition,v,false,&capture,e);
    bc_json_free(&preview);bc_json_free(&current);bc_json_free(&capture);if(st!=BC_OK)bc_json_free(out);
    return st;
}
static yyjson_val *plan_find(yyjson_val *plan,const char *kind,const char *id) {
    const char *field=!strcmp(kind,"MaterialUseRevision")?"material_uses":!strcmp(kind,"QuantitySelection")?"quantity_selections":!strcmp(kind,"MappingRule")?"mapping_rules":!strcmp(kind,"Evidence")?"evidence":"";
    yyjson_arr_iter it=yyjson_arr_iter_with(get(plan,field));yyjson_val *v;
    while((v=yyjson_arr_iter_next(&it)))if(is(v,"id",id))return v;
    it=yyjson_arr_iter_with(get(plan,"transfers"));
    while((v=yyjson_arr_iter_next(&it)))if(is(get(v,"subject"),"id",id))return get(v,"subject");
    return NULL;
}
static yyjson_val *resolve(const IrSource *source,yyjson_val *plan,const char *kind,const char *id) {
    yyjson_val *v=plan_find(plan,kind,id);return v?v:ir_find(source,kind,id);
}
static yyjson_val *replacement_use(yyjson_val *plan,yyjson_val *candidate) {
    yyjson_arr_iter it=yyjson_arr_iter_with(get(plan,"material_uses"));yyjson_val *v,*found=NULL;
    while((v=yyjson_arr_iter_next(&it)))if(is(v,"element_revision_id",bi_text(candidate,"element_revision_id"))) {if(found)return NULL;found=v;}
    return found;
}
static BcStatus seal(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_mut_doc *d,yyjson_mut_val *v,const char *family,const char *kind,BcJson *out,BcError *e) {
    BcStatus st=bi_seal(a,d,v,"content_hash","record",out,e);
    if(st==BC_OK)st=bc_schema_validate_ex(schemas,family,kind,yyjson_doc_get_root(out->doc),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    return st;
}
typedef struct {const char *id,*hash;} Ref;
static int ref_order(const void *a,const void *b) {return strcmp(((const Ref *)a)->id,((const Ref *)b)->id);}
static BcStatus section(BcStore *s,yyjson_mut_doc *d,yyjson_mut_val *sections,const char *kind,Ref *refs,size_t n,BcError *e) {
    qsort(refs,n,sizeof(*refs),ref_order);size_t used=0;
    for(size_t i=0;i<n;i++) {
        if(used && !strcmp(refs[i].id,refs[used-1].id)) {if(strcmp(refs[i].hash,refs[used-1].hash))return bi_error(e,BC_INVALID_INPUT,"IFC_DATASET_SECTION_CONFLICT");continue;}
        refs[used++]=refs[i];
    }
    yyjson_mut_val *array=yyjson_mut_arr(d),*value=yyjson_mut_obj(d),*payload=yyjson_mut_obj(d);bool ok=array && value && payload;
    for(size_t i=0;ok && i<used;i++) {
        yyjson_mut_val *ref=yyjson_mut_obj(d);ok=ref && bi_string(d,ref,"id",refs[i].id) && bi_string(d,ref,"content_hash",refs[i].hash) && yyjson_mut_arr_append(array,ref);
    }
    ok=ok && yyjson_mut_obj_add_val(d,payload,"records",array);BcJson frozen={0};char digest[65];
    BcStatus st=ok?bi_freeze(s->allocator,d,payload,IR_BYTES,&frozen,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(st==BC_OK)st=bc_canonical_digest_ex(s->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(frozen.doc),"record",IR_BYTES,digest,e);
    ok=ok && bi_string(d,value,"kind",kind) && yyjson_mut_obj_add_uint(d,value,"record_count",used) &&
        bi_copy(d,value,"record_refs",get(yyjson_doc_get_root(frozen.doc),"records")) && bi_string(d,value,"section_hash",digest) && yyjson_mut_arr_append(sections,value);
    if(st==BC_OK && !ok)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    bc_json_free(&frozen);
    return st;
}
static BcStatus manifest(BcStore *s,BcSchemaRegistry *schemas,const IrSource *source,yyjson_val *plan,yyjson_val *metadata,BcJson *out,BcError *e) {
    yyjson_val *prepared=yyjson_doc_get_root(source->prepared_dataset.doc);yyjson_mut_doc *d=bi_doc(s->allocator);
    yyjson_mut_val *v=d?yyjson_val_mut_copy(d,prepared):NULL,*sections=d?yyjson_mut_arr(d):NULL,*artifacts=d?yyjson_mut_arr(d):NULL;
    bool ok=v && sections && artifacts && put(d,v,"id",bi_text(metadata,"accepted_revision_id")) && put(d,v,"created_at",bi_text(metadata,"committed_at")) &&
        put(d,v,"created_by",s->subject) && put(d,v,"state","accepted") && put(d,v,"version","ifc-model-replacement/1");
    BcStatus st=ok?BC_OK:bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_arr_iter it=yyjson_arr_iter_with(get(prepared,"sections"));yyjson_val *part;
    while(st==BC_OK && (part=yyjson_arr_iter_next(&it))) {
        const char *kind=bi_text(part,"kind");size_t old=yyjson_arr_size(get(part,"record_refs")),extra=is(part,"kind","evidence")?yyjson_arr_size(get(plan,"evidence")):is(part,"kind","quantity")?yyjson_arr_size(get(plan,"transfers")):0;
        if(old+extra>IR_RECORD_LIMIT){st=bi_error(e,BC_RESOURCE_LIMIT,"IFC_DATASET_SECTION_LIMIT");break;}
        Ref *refs=bc_alloc(s->allocator,(old+extra+1)*sizeof(*refs));if(!refs){st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");break;}size_t n=0;
        yyjson_arr_iter pins=yyjson_arr_iter_with(get(part,"record_refs"));yyjson_val *ref;
        while((ref=yyjson_arr_iter_next(&pins))) {
            yyjson_val *replacement=NULL;
            if(is(part,"kind","material_use"))replacement=replacement_use(plan,ir_find(source,"MaterialUseRevision",bi_text(ref,"id")));
            refs[n++]=(Ref){bi_text(replacement?replacement:ref,"id"),hash(replacement?replacement:ref)};
        }
        if(is(part,"kind","evidence")) {
            yyjson_arr_iter records=yyjson_arr_iter_with(get(plan,"evidence"));yyjson_val *item;while((item=yyjson_arr_iter_next(&records)))refs[n++]=(Ref){bi_text(item,"id"),hash(item)};
        }
        if(is(part,"kind","quantity")) {
            yyjson_arr_iter transfers=yyjson_arr_iter_with(get(plan,"transfers"));yyjson_val *t;
            while((t=yyjson_arr_iter_next(&transfers)))if(is(t,"subject_type","quantity_observation")){yyjson_val *q=get(t,"subject");refs[n++]=(Ref){bi_text(q,"id"),hash(q)};}
        }
        st=section(s,d,sections,kind,refs,n,e);bc_free(s->allocator,refs);
    }
    it=yyjson_arr_iter_with(yyjson_doc_get_root(source->artifacts.doc));yyjson_val *artifact;
    while(st==BC_OK && (artifact=yyjson_arr_iter_next(&it))) {
        char url[128];(void)snprintf(url,sizeof(url),"/api/v1/artifacts/%s/content",bi_text(artifact,"artifact_id"));
        yyjson_mut_val *a=yyjson_val_mut_copy(d,artifact);ok=a && bi_string(d,a,"role",is(artifact,"artifact_id",bi_text(source->new_model,"source_artifact_id"))?"source_model":"source_document") &&
            bi_string(d,a,"content_url",url) && yyjson_mut_arr_append(artifacts,a);
        if(!ok)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    }
    ok=ok && yyjson_mut_obj_put(v,yyjson_mut_str(d,"sections"),sections) && yyjson_mut_obj_put(v,yyjson_mut_str(d,"artifacts"),artifacts);
    if(st==BC_OK)st=ok?seal(s->allocator,schemas,d,v,"base","DatasetManifest",out,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus project_next(BcStore *s,BcSchemaRegistry *schemas,const IrSource *source,yyjson_val *dataset,yyjson_val *metadata,BcJson *out,BcError *e) {
    yyjson_val *old=yyjson_doc_get_root(source->project.doc),*previous=yyjson_doc_get_root(source->previous_dataset.doc);
    yyjson_mut_doc *d=bi_doc(s->allocator);yyjson_mut_val *v=d?yyjson_val_mut_copy(d,old):NULL,*refs=d?yyjson_mut_arr(d):NULL;bool ok=v && refs;size_t found=0;
    yyjson_arr_iter it=yyjson_arr_iter_with(get(old,"active_dataset_revision_refs"));yyjson_val *ref;
    while(ok && (ref=yyjson_arr_iter_next(&it))) {
        if(pin_equal(ref,previous)){found++;ref=dataset;}ok=yyjson_mut_arr_append(refs,pin(d,ref));
    }
    BcStringView raw=bc_json_number(get(old,"version"));uint64_t version=0;
    for(size_t i=0;i<raw.len;i++){if(raw.data[i]<'0' || raw.data[i]>'9'){version=0;break;}version=version*10u+(uint64_t)(raw.data[i]-'0');}
    BcStatus st=found==1 && version && version<9007199254740991ULL?BC_OK:bi_error(e,BC_CONFLICT,"IFC_PROJECT_DATASET_REPLACEMENT_BINDING");
    ok=ok && put(d,v,"id",bi_text(metadata,"project_revision_id")) && put(d,v,"updated_at",bi_text(metadata,"committed_at")) &&
        yyjson_mut_obj_put(v,yyjson_mut_str(d,"version"),yyjson_mut_uint(d,version+1u)) && yyjson_mut_obj_put(v,yyjson_mut_str(d,"active_dataset_revision_refs"),refs);
    if(st==BC_OK)st=ok?seal(s->allocator,schemas,d,v,"base","Project",out,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus link_target(BcStore *s,const char *project,const IrSource *source,yyjson_val *plan,const BcRecordRef *from,const char *relation,const char *kind,const char *id,BcError *e) {
    yyjson_val *target=resolve(source,plan,kind,id);if(!target)return bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_TYPED_DEPENDENCY_MISSING");
    BcRecordRef to=record("base",kind,target);return bc_store_link(s,project,from,relation,&to,e);
}
static BcStatus typed_edges(BcStore *s,const char *project,const IrSource *source,yyjson_val *plan,const char *kind,yyjson_val *v,BcError *e) {
    BcRecordRef from=record("base",kind,v);BcStatus st=BC_OK;
    if(!strcmp(kind,"MaterialUseRevision")) {
        st=link_target(s,project,source,plan,&from,"element_revision_id","ElementRevision",bi_text(v,"element_revision_id"),e);
        if(st==BC_OK)st=link_target(s,project,source,plan,&from,"quantity_observation_id","QuantityObservation",bi_text(v,"quantity_observation_id"),e);
        if(st==BC_OK)st=link_target(s,project,source,plan,&from,"application_requirements_revision_id","ApplicationRequirementSet",bi_text(v,"application_requirements_revision_id"),e);
    }
    if(!strcmp(kind,"QuantityObservation")) {
        yyjson_arr_iter it=yyjson_arr_iter_with(get(v,"evidence_ids"));yyjson_val *id;
        while(st==BC_OK && (id=yyjson_arr_iter_next(&it)))st=link_target(s,project,source,plan,&from,"evidence_ids","Evidence",yyjson_get_str(id),e);
        if(st==BC_OK && yyjson_is_obj(get(v,"unit")))st=link_target(s,project,source,plan,&from,"registry_revision_id","ModuleRegistryRevision",bi_text(get(v,"unit"),"registry_revision_id"),e);
    }
    if(!strcmp(kind,"QuantitySelection")) {
        st=link_target(s,project,source,plan,&from,"material_use_id","MaterialUseRevision",bi_text(v,"material_use_id"),e);
        if(st==BC_OK)st=link_target(s,project,source,plan,&from,"quantity_observation_id","QuantityObservation",bi_text(v,"quantity_observation_id"),e);
    }
    if(!strcmp(kind,"MappingRule") || !strcmp(kind,"MappingDecision")) {
        yyjson_val *product=get(v,!strcmp(kind,"MappingRule")?"target_product_revision":"product_revision");
        yyjson_val *target=resolve(source,plan,"ProductRevision",bi_text(product,"id"));
        if(!pin_equal(product,target))st=bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_PRODUCT_PIN");
        if(st==BC_OK)st=link_target(s,project,source,plan,&from,"product_revision","ProductRevision",bi_text(product,"id"),e);
        if(!strcmp(kind,"MappingRule")) {
            yyjson_val *app=get(v,"application_requirements_revision");target=resolve(source,plan,"ApplicationRequirementSet",bi_text(app,"id"));
            if(st==BC_OK && !pin_equal(app,target))st=bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_APPLICATION_PIN");
            if(st==BC_OK)st=link_target(s,project,source,plan,&from,"application_requirements_revision","ApplicationRequirementSet",bi_text(app,"id"),e);
            if(st==BC_OK && is(v,"scope","material_use_override"))st=link_target(s,project,source,plan,&from,"scope_id","MaterialUseRevision",bi_text(v,"scope_id"),e);
        } else {
            yyjson_val *rule=get(v,"mapping_rule_revision");target=resolve(source,plan,"MappingRule",bi_text(rule,"id"));
            if(st==BC_OK && !pin_equal(rule,target))st=bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_RULE_PIN");
            if(st==BC_OK)st=link_target(s,project,source,plan,&from,"mapping_rule_revision","MappingRule",bi_text(rule,"id"),e);
            if(st==BC_OK)st=link_target(s,project,source,plan,&from,"material_use_id","MaterialUseRevision",bi_text(v,"material_use_id"),e);
        }
    }
    return st;
}
static BcStatus plan_records(BcStore *s,const char *project,const IrSource *source,yyjson_val *plan,BcError *e) {
    const char *fields[]={"evidence","material_uses","quantity_selections","mapping_rules"},*kinds[]={"Evidence","MaterialUseRevision","QuantitySelection","MappingRule"};
    BcStatus st=BC_OK;
    for(size_t k=0;st==BC_OK && k<4;k++) {
        yyjson_arr_iter it=yyjson_arr_iter_with(get(plan,fields[k]));yyjson_val *v;while(st==BC_OK && (v=yyjson_arr_iter_next(&it)))st=store(s,project,"base",kinds[k],v,e);
    }
    yyjson_arr_iter it=yyjson_arr_iter_with(get(plan,"transfers"));yyjson_val *t;
    while(st==BC_OK && (t=yyjson_arr_iter_next(&it)))st=store(s,project,"base",is(t,"subject_type","quantity_observation")?"QuantityObservation":"MappingDecision",get(t,"subject"),e);
    for(size_t k=1;st==BC_OK && k<4;k++) {
        yyjson_arr_iter records=yyjson_arr_iter_with(get(plan,fields[k]));yyjson_val *v;while(st==BC_OK && (v=yyjson_arr_iter_next(&records)))st=typed_edges(s,project,source,plan,kinds[k],v,e);
    }
    it=yyjson_arr_iter_with(get(plan,"transfers"));
    while(st==BC_OK && (t=yyjson_arr_iter_next(&it)))st=typed_edges(s,project,source,plan,is(t,"subject_type","quantity_observation")?"QuantityObservation":"MappingDecision",get(t,"subject"),e);
    return st;
}
static BcStatus resource_records(BcStore *s,const char *project,const IrSource *source,yyjson_val *plan,BcError *e) {
    yyjson_arr_iter it=yyjson_arr_iter_with(get(plan,"resource_replacements"));yyjson_val *v;BcStatus st=BC_OK;
    while(st==BC_OK && (v=yyjson_arr_iter_next(&it))) {
        bool extension=yyjson_get_bool(get(v,"immutable"));const char *family=extension?"whole_life":"base";
        const char *kind=extension?"ExtensionResourceRevision":"RevisionedResource";
        st=store(s,project,family,kind,v,e);BcRecordRef from=record(family,kind,v);yyjson_val *payload=get(v,"payload");
        if(is(v,"resource_type","quantity_selections") || is(v,"resource_type","mapping_rules")) {
            const char *fields[]={is(v,"resource_type","mapping_rules")?"rules":"observations","selections"};
            const char *kinds[]={is(v,"resource_type","mapping_rules")?"MappingRule":"QuantityObservation","QuantitySelection"};
            for(size_t k=0;st==BC_OK && k<(extension?1u:2u);k++) {
                yyjson_arr_iter records=yyjson_arr_iter_with(get(payload,fields[k]));yyjson_val *child;
                while(st==BC_OK && (child=yyjson_arr_iter_next(&records))) {
                    st=store(s,project,"base",kinds[k],child,e);BcRecordRef to=record("base",kinds[k],child);
                    if(st==BC_OK)st=bc_store_link(s,project,&from,fields[k],&to,e);
                }
            }
        }
        if(st==BC_OK && is(v,"resource_type","assessment_scope")) {
            st=store(s,project,"base","AssessmentScope",payload,e);BcRecordRef to=record("base","AssessmentScope",payload);
            if(st==BC_OK)st=bc_store_link(s,project,&from,"payload",&to,e);
            if(st==BC_OK && get(payload,"area_quantity_observation_id"))st=link_target(s,project,source,plan,&to,"area_quantity_observation_id","QuantityObservation",bi_text(payload,"area_quantity_observation_id"),e);
            yyjson_arr_iter modules=yyjson_arr_iter_with(get(payload,"module_refs"));yyjson_val *module;
            while(st==BC_OK && (module=yyjson_arr_iter_next(&modules)))st=link_target(s,project,source,plan,&to,"registry_revision_id","ModuleRegistryRevision",bi_text(module,"registry_revision_id"),e);
        }
    }
    return st;
}
static BcStatus manifest_edges(BcStore *s,const char *project,const IrSource *source,yyjson_val *plan,yyjson_val *manifest_value,BcError *e) {
    BcRecordRef from=record("base","DatasetManifest",manifest_value);BcStatus st=BC_OK;yyjson_arr_iter sections=yyjson_arr_iter_with(get(manifest_value,"sections"));yyjson_val *section_value;
    while(st==BC_OK && (section_value=yyjson_arr_iter_next(&sections))) {
        const char *section_kind=bi_text(section_value,"kind"),*kind=!strcmp(section_kind,"evidence")?"Evidence":!strcmp(section_kind,"model_revision")?"ModelRevision":!strcmp(section_kind,"element_revision")?"ElementRevision":
            !strcmp(section_kind,"material_use")?"MaterialUseRevision":!strcmp(section_kind,"quantity")?"QuantityObservation":!strcmp(section_kind,"product")?"ProductRevision":!strcmp(section_kind,"declaration")?"DeclarationRevision":!strcmp(section_kind,"impact")?"ImpactObservation":NULL;
        if(!kind){st=bi_error(e,BC_INVALID_INPUT,"IFC_MANIFEST_SECTION_UNSUPPORTED");break;}
        yyjson_arr_iter refs=yyjson_arr_iter_with(get(section_value,"record_refs"));yyjson_val *ref;
        while(st==BC_OK && (ref=yyjson_arr_iter_next(&refs))) {
            yyjson_val *v=resolve(source,plan,kind,bi_text(ref,"id"));if(!pin_equal(ref,v)){st=bi_error(e,BC_INVALID_INPUT,"IFC_MANIFEST_EXACT_RECORD_PIN");break;}
            BcRecordRef to=record("base",kind,v);st=bc_store_link(s,project,&from,section_kind,&to,e);
        }
    }
    /* Provenance stays in the immutable private receipt. The accepted source
     * graph has no old Project, Dataset, SupportContext or private intent edge. */
    return st;
}
static BcStatus project_edges(BcStore *s,const char *project,const IrSource *source,yyjson_val *next,yyjson_val *dataset,BcError *e) {
    yyjson_val *old=yyjson_doc_get_root(source->project.doc),*retired=yyjson_doc_get_root(source->previous_dataset.doc);PGresult *r=NULL;
    BcStatus st=bi_sql(s,"INSERT INTO carbon.record_edges(workspace_id,project_id,source_namespace,source_kind,source_id,source_hash,relation,target_namespace,target_kind,target_id,target_hash) "
        "SELECT workspace_id,project_id,'base','Project',$5::uuid,$6,relation,target_namespace,target_kind,target_id,target_hash FROM carbon.record_edges "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='base' AND source_kind='Project' AND source_id=$3::uuid AND source_hash=$4 "
        "AND relation<>'active_model' AND NOT(target_namespace='base' AND target_kind='DatasetManifest' AND target_id=$7::uuid AND target_hash=$8)",8,
        (const char *[]){s->workspace,project,bi_text(old,"id"),hash(old),bi_text(next,"id"),hash(next),bi_text(retired,"id"),hash(retired)},NULL,NULL,&r,e);
    PQclear(r);
    BcRecordRef from=record("base","Project",next),to=record("base","DatasetManifest",dataset),model=record("base","ModelRevision",source->new_model);
    if(st==BC_OK)st=bc_store_link(s,project,&from,"dataset",&to,e);
    if(st==BC_OK)st=bc_store_link(s,project,&from,"active_model",&model,e);
    return st;
}
static BcStatus retire_head(BcStore *s,const char *project,yyjson_val *root,BcError *e) {
    PGresult *r=NULL;yyjson_val *ref=get(root,"revision");
    BcStatus st=bi_sql(s,"DELETE FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace=$3 AND slot_kind=$4 AND slot_id=$5::uuid "
        "AND record_kind=$6 AND record_id=$7::uuid AND content_hash=$8 RETURNING 1",8,
        (const char *[]){s->workspace,project,bi_text(root,"namespace"),bi_text(root,"slot_kind"),bi_text(root,"slot_id"),bi_text(root,"record_kind"),bi_text(ref,"id"),hash(ref)},NULL,NULL,&r,e);
    if(st==BC_OK && PQntuples(r)!=1)st=bi_error(e,BC_CONFLICT,"IFC_REPLACEMENT_ACTIVE_ROOT_CAS");
    PQclear(r);
    return st;
}
static BcStatus active_heads(BcStore *s,const char *project,const IrSource *source,yyjson_val *preview,yyjson_val *command,yyjson_val *plan,yyjson_val *dataset,yyjson_val *next,BcError *e) {
    BcStatus st=BC_OK;yyjson_arr_iter roots=yyjson_arr_iter_with(get(preview,"active_roots"));yyjson_val *root;
    while(st==BC_OK && (root=yyjson_arr_iter_next(&roots)))if(is(root,"disposition","replace_mapping") || has_ref(get(command,"retire_resource_revisions"),get(root,"revision")))st=retire_head(s,project,root,e);
    yyjson_arr_iter resources=yyjson_arr_iter_with(get(plan,"resource_replacements"));yyjson_val *v;
    while(st==BC_OK && (v=yyjson_arr_iter_next(&resources))) {
        bool extension=yyjson_get_bool(get(v,"immutable"));const char *family=extension?"whole_life":"base";yyjson_val *previous=get(v,extension?"parent_revision":"previous_revision");
        char slot_kind[128];int n=snprintf(slot_kind,sizeof(slot_kind),"resource.%s",bi_text(v,"resource_type"));
        const char *kind=extension?"ExtensionResourceRevision":"RevisionedResource";
        BcSlot slot={family,slot_kind,project};BcRecordRef old=record(family,kind,previous),following=record(family,kind,v);
        st=n>0 && (size_t)n<sizeof(slot_kind)?bc_store_head_cas(s,project,&slot,yyjson_is_obj(previous)?&old:NULL,&following,e):bi_error(e,BC_RESOURCE_LIMIT,"IFC_RESOURCE_SLOT_LIMIT");
    }
    yyjson_arr_iter transfers=yyjson_arr_iter_with(get(plan,"transfers"));yyjson_val *transfer;
    while(st==BC_OK && (transfer=yyjson_arr_iter_next(&transfers)))if(is(transfer,"subject_type","mapping_decision")) {
        yyjson_val *mapping=get(transfer,"subject");BcSlot slot={"base","mapping",bi_text(mapping,"material_use_id")};BcRecordRef following=record("base","MappingDecision",mapping);
        st=bc_store_head_cas(s,project,&slot,NULL,&following,e);
    }
    BcSlot ds={"base","dataset",bi_text(dataset,"dataset_id")},ms={"base","model",project},ps={"base","project",project};
    BcRecordRef old_dataset=record("base","DatasetManifest",yyjson_doc_get_root(source->previous_dataset.doc)),new_dataset=record("base","DatasetManifest",dataset),
        old_model=record("base","ModelRevision",source->previous_model),new_model=record("base","ModelRevision",source->new_model),
        old_project=record("base","Project",yyjson_doc_get_root(source->project.doc)),new_project=record("base","Project",next);
    if(st==BC_OK)st=bc_store_head_cas(s,project,&ds,&old_dataset,&new_dataset,e);
    if(st==BC_OK)st=bc_store_head_cas(s,project,&ms,&old_model,&new_model,e);
    if(st==BC_OK)st=bc_store_head_cas(s,project,&ps,&old_project,&new_project,e);
    return st;
}
static BcStatus review_records(BcStore *s,const char *project,const IrSource *source,yyjson_val *plan,yyjson_val *reviews,BcError *e) {
    yyjson_arr_iter it=yyjson_arr_iter_with(reviews);yyjson_val *review;BcStatus st=BC_OK;
    while(st==BC_OK && (review=yyjson_arr_iter_next(&it))) {
        st=store(s,project,"base","ReviewDecision",review,e);char digest[65];
        if(st==BC_OK)st=bc_canonical_digest_ex(s->allocator,BC_CANONICAL_BASE,review,"record",IR_BYTES,digest,e);
        const char *kind=is(review,"subject_type","evidence_anchor")?"Evidence":is(review,"subject_type","quantity_observation")?"QuantityObservation":"MappingDecision";
        yyjson_val *subject=resolve(source,plan,kind,bi_text(review,"subject_id"));BcRecordRef from={"base","ReviewDecision",bi_text(review,"id"),digest,"record"};
        if(st==BC_OK && !pin_equal(get(review,"subject_revision"),subject))st=bi_error(e,BC_INVALID_INPUT,"IFC_NEW_REVIEW_SUBJECT_PIN");
        if(st==BC_OK)st=link_target(s,project,source,plan,&from,"subject",kind,bi_text(subject,"id"),e);
        char slot_kind[128];(void)snprintf(slot_kind,sizeof(slot_kind),"review.%s",kind);BcSlot slot={"base",slot_kind,bi_text(subject,"id")};
        if(st==BC_OK)st=bc_store_head_cas(s,project,&slot,NULL,&from,e);
    }
    return st;
}
static BcStatus active_closure(BcStore *s,const char *project,const IrSource *source,BcError *e) {
    PGresult *r=NULL;yyjson_val *old=yyjson_doc_get_root(source->previous_dataset.doc);
    BcStatus st=bi_sql(s,"WITH RECURSIVE a(namespace,kind,id,hash) AS(SELECT namespace,record_kind,record_id,content_hash FROM carbon.heads "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND((namespace='base' AND(slot_kind='project' OR slot_kind='mapping' OR slot_kind LIKE 'resource.%')) "
        "OR(namespace='quantity' AND slot_kind='inventory') OR(namespace='whole_life' AND slot_kind='resource.mapping_rules')) UNION "
        "SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM carbon.record_edges e JOIN a "
        "ON(a.namespace,a.kind,a.id,a.hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid "
        "AND e.target_namespace NOT IN('ifc_rt','epd_rt') AND e.relation<>'library_identity_source' AND NOT(a.namespace='base' AND "
        "a.kind IN('RecommendationRevision','ReviewDecision','SourceImportIntent')) AND NOT(a.namespace='quantity' AND a.kind='SupportContext')) "
        "SELECT count(*),COALESCE(sum(octet_length(r.raw_bytes)),0),count(*) FILTER(WHERE(a.namespace='base' AND a.kind='DatasetManifest' AND a.id=$3::uuid AND a.hash=$4) "
        "OR EXISTS(SELECT 1 FROM carbon.record_edges owner WHERE owner.workspace_id=$1::uuid AND owner.project_id=$2::uuid AND "
        "owner.source_namespace='base' AND owner.source_kind='DatasetManifest' AND owner.source_id=$3::uuid AND owner.source_hash=$4 AND "
        "owner.target_namespace='base' AND owner.target_kind IN('ModelRevision','ElementRevision','MaterialUseRevision','QuantityObservation') AND "
        "(owner.target_namespace,owner.target_kind,owner.target_id,owner.target_hash)=(a.namespace,a.kind,a.id,a.hash))) FROM a JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=($1::uuid,$2::uuid,a.namespace,a.kind,a.id,a.hash)",4,
        (const char *[]){s->workspace,project,bi_text(old,"id"),hash(old)},NULL,NULL,&r,e);
    if(st==BC_OK && (strtoull(PQgetvalue(r,0,0),NULL,10)>IR_RECORD_LIMIT || strtoull(PQgetvalue(r,0,1),NULL,10)>IR_BYTES))st=bi_error(e,BC_RESOURCE_LIMIT,"IFC_REPLACEMENT_ACTIVE_CLOSURE_LIMIT");
    if(st==BC_OK && strcmp(PQgetvalue(r,0,2),"0"))st=bi_error(e,BC_CONFLICT,"IFC_RETIRED_MODEL_REENTERED_ACTIVE_NUMERIC_CLOSURE");
    PQclear(r);
    return st;
}
static bool add_record_pins(yyjson_mut_doc *d,yyjson_mut_val *array,yyjson_val *values) {
    yyjson_arr_iter it=yyjson_arr_iter_with(values);yyjson_val *v;while((v=yyjson_arr_iter_next(&it)))if(!yyjson_mut_arr_append(array,pin(d,v)))return false;return true;
}
static BcStatus receipt(BcStore *s,BcSchemaRegistry *schemas,const BcClaimedJob *job,const IrSource *source,yyjson_val *preview,yyjson_val *mapping,yyjson_val *command,
                         yyjson_val *plan,yyjson_val *reviews,yyjson_val *dataset,yyjson_val *project,yyjson_val *metadata,BcJson *out,BcError *e) {
    yyjson_mut_doc *d=bi_doc(s->allocator);yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL,*resources=d?yyjson_mut_arr(d):NULL,*retired=d?yyjson_mut_arr(d):NULL,
        *uses=d?yyjson_mut_arr(d):NULL,*quantities=d?yyjson_mut_arr(d):NULL,*mappings=d?yyjson_mut_arr(d):NULL,*review_refs=d?yyjson_mut_arr(d):NULL;
    bool ok=v && resources && retired && uses && quantities && mappings && review_refs && bi_string(d,v,"id",job->id) && bi_string(d,v,"workspace_id",s->workspace) &&
        bi_string(d,v,"created_at",bi_text(metadata,"committed_at")) && bi_string(d,v,"created_by",s->subject) && bi_string(d,v,"project_id",job->project) &&
        bi_copy(d,v,"import_id",get(preview,"import_id")) && bi_string(d,v,"job_id",job->id) && yyjson_mut_obj_add_val(d,v,"preview_revision",pin(d,preview)) &&
        yyjson_mut_obj_add_val(d,v,"confirmed_mapping_revision",pin(d,mapping)) && bi_copy(d,v,"source_project_revision",get(preview,"source_project_revision")) &&
        bi_copy(d,v,"previous_model_revision",get(preview,"previous_model_revision")) && bi_copy(d,v,"previous_dataset_revision",get(preview,"previous_dataset_revision")) &&
        yyjson_mut_obj_add_val(d,v,"project_revision",pin(d,project)) && yyjson_mut_obj_add_val(d,v,"model_revision",pin(d,source->new_model)) &&
        yyjson_mut_obj_add_val(d,v,"dataset_revision",pin(d,dataset)) && add_record_pins(d,resources,get(plan,"resource_replacements")) && add_record_pins(d,uses,get(plan,"material_uses"));
    yyjson_arr_iter it=yyjson_arr_iter_with(get(plan,"transfers"));yyjson_val *t;
    while(ok && (t=yyjson_arr_iter_next(&it)))ok=yyjson_mut_arr_append(is(t,"subject_type","quantity_observation")?quantities:mappings,pin(d,get(t,"subject")));
    it=yyjson_arr_iter_with(reviews);yyjson_val *r;BcStatus st=BC_OK;
    while(ok && st==BC_OK && (r=yyjson_arr_iter_next(&it))) {
        char digest[65];st=bc_canonical_digest_ex(s->allocator,BC_CANONICAL_BASE,r,"record",IR_BYTES,digest,e);yyjson_mut_val *ref=yyjson_mut_obj(d);
        ok=ref && bi_copy(d,ref,"id",get(r,"id")) && bi_string(d,ref,"content_hash",digest) && yyjson_mut_arr_append(review_refs,ref);
    }
    it=yyjson_arr_iter_with(get(preview,"active_roots"));yyjson_val *root;
    while(ok && (root=yyjson_arr_iter_next(&it)))if(is(root,"disposition","replace_mapping") || replaced_resource(plan,root) || has_ref(get(command,"retire_resource_revisions"),get(root,"revision")))ok=yyjson_mut_arr_append(retired,yyjson_val_mut_copy(d,root));
    ok=ok && yyjson_mut_obj_add_val(d,v,"resource_revisions",resources) && yyjson_mut_obj_add_val(d,v,"retired_roots",retired) && yyjson_mut_obj_add_val(d,v,"material_use_revisions",uses) &&
        yyjson_mut_obj_add_val(d,v,"quantity_revisions",quantities) && yyjson_mut_obj_add_val(d,v,"mapping_revisions",mappings) && yyjson_mut_obj_add_val(d,v,"review_revisions",review_refs) &&
        bi_copy(d,v,"source_artifacts",get(preview,"source_artifacts"));
    if(st==BC_OK)st=ok?seal(s->allocator,schemas,d,v,"ifc_rt","ReplacementReceipt",out,e):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    return st;
}
BcStatus ir_commit_worker(BcStore *s,BcSchemaRegistry *schemas,const BcWorkerConfig *cfg,const BcClaimedJob *job,yyjson_val *payload,atomic_bool *stop,BcError *e) {
    BcStatus st=bi_actor(s,job,e);if(st==BC_OK)st=roles(s,e);
    if(st==BC_OK)st=bi_lock_project(s,job->project,e);
    if(st==BC_OK)st=bc_store_job_fence(s,job,e);
    if(st==BC_OK && bi_stopped(cfg,stop))st=bi_error(e,BC_CANCELLED,"WORKER_STOPPED");
    BcJson preview={0},mapping={0},discard={0},reviews={0},dataset={0},next={0},result={0},proposal={0},capture={0};IrSource source={0};char project[37]={0};
    yyjson_val *command=get(payload,"command"),*metadata=get(payload,"metadata"),*preview_ref=get(payload,"preview_revision");
    if(st==BC_OK)st=bc_schema_validate(schemas,"ifc_rt","ReplacementCommitInput",command,e);
    if(st==BC_OK)st=ir_protocol_load(s,schemas,"ReplacementPreview",bi_text(preview_ref,"id"),&preview,project,e);
    yyjson_val *pv=yyjson_doc_get_root(preview.doc);
    if(st==BC_OK && (strcmp(project,job->project) || !pin_equal(preview_ref,pv) || !is(pv,"import_id",bi_text(payload,"import_id")) ||
        !is(command,"preview_hash",hash(pv)) || !is(get(pv,"source_project_revision"),"content_hash",bi_text(payload,"expected_project_hash"))))st=bi_error(e,BC_INVALID_INPUT,"IFC_REPLACEMENT_WORKER_BINDING");
    if(st==BC_OK)st=expires(s,pv,e);
    if(st==BC_OK)st=bi_ifc_replacement_source(s,schemas,cfg->jobs.artifacts,project,bi_text(pv,"import_id"),true,&source,e);
    yyjson_val *mapping_ref=get(command,"confirmed_mapping_revision");
    if(st==BC_OK && yyjson_is_obj(mapping_ref))st=ir_exact(s,schemas,project,"ifc_rt","IdentityMappingRevision",mapping_ref,&mapping,e);
    yyjson_val *mv=yyjson_doc_get_root(mapping.doc);
    if(st==BC_OK && mv)st=mapped_validate(s,schemas,cfg->jobs.artifacts,project,pv,mv,&source,e);
    if(st==BC_OK && mv) {bc_json_free(&capture);st=ir_capture_read(s,schemas,cfg->jobs.artifacts,project,"IdentityMappingRevision",mv,true,&capture,e);}
    BcIfcReplacementMetadata plan_metadata={job->id,bi_text(metadata,"committed_at"),bi_text(pv,"expires_at")};
    if(st==BC_OK && !mv)st=ir_discard_plan(s->allocator,schemas,s->workspace,s->subject,&source,&plan_metadata,&discard,e);
    yyjson_val *plan=mv?mv:yyjson_doc_get_root(discard.doc);
    if(st==BC_OK)st=retirement(pv,command,plan,yyjson_doc_get_root(source.previous_dataset.doc),&source,e);
    if(st==BC_OK && mv)st=ir_exact(s,schemas,project,"ifc_rt","IdentityMappingRevision",get(mv,"previous_revision"),&proposal,e);
    BcIfcReplacementMetadata review_metadata={mv?bi_text(yyjson_doc_get_root(proposal.doc),"id"):job->id,mv?bi_text(mv,"confirmed_at"):bi_text(metadata,"committed_at"),bi_text(pv,"expires_at")};
    if(st==BC_OK)st=ir_reviews_build(s->allocator,schemas,s->workspace,s->subject,&source,plan,&review_metadata,&reviews,e);
    if(st==BC_OK)st=manifest(s,schemas,&source,plan,metadata,&dataset,e);
    if(st==BC_OK)st=project_next(s,schemas,&source,yyjson_doc_get_root(dataset.doc),metadata,&next,e);
    if(st==BC_OK)st=roles(s,e);
    if(st==BC_OK && cfg->observe)cfg->observe(cfg->observe_context,BC_WORKER_PREPARED);
    if(st==BC_OK)st=plan_records(s,project,&source,plan,e);
    if(st==BC_OK)st=resource_records(s,project,&source,plan,e);
    if(st==BC_OK)st=review_records(s,project,&source,plan,yyjson_doc_get_root(reviews.doc),e);
    if(st==BC_OK)st=store(s,project,"base","DatasetManifest",yyjson_doc_get_root(dataset.doc),e);
    if(st==BC_OK)st=manifest_edges(s,project,&source,plan,yyjson_doc_get_root(dataset.doc),e);
    if(st==BC_OK)st=store(s,project,"base","Project",yyjson_doc_get_root(next.doc),e);
    if(st==BC_OK)st=project_edges(s,project,&source,yyjson_doc_get_root(next.doc),yyjson_doc_get_root(dataset.doc),e);
    if(st==BC_OK)st=active_heads(s,project,&source,pv,command,plan,yyjson_doc_get_root(dataset.doc),yyjson_doc_get_root(next.doc),e);
    if(st==BC_OK && cfg->observe)cfg->observe(cfg->observe_context,BC_WORKER_BEFORE_COMMIT);
    if(st==BC_OK)st=roles(s,e);
    if(st==BC_OK && mv)st=ir_check_time(s,&source,e);
    if(st==BC_OK && mv) {bc_json_free(&capture);st=ir_capture_read(s,schemas,cfg->jobs.artifacts,project,"IdentityMappingRevision",mv,true,&capture,e);}
    if(st==BC_OK && mv)st=ir_mapping_recheck(s,schemas,pv,yyjson_doc_get_root(proposal.doc),&source,e);
    if(st==BC_OK)st=bi_sources_verify(s,cfg->jobs.artifacts,project,bi_text(pv,"import_id"),e);
    if(st==BC_OK)st=ir_artifact_refs_check(s,cfg->jobs.artifacts,project,get(pv,"source_artifacts"),e);
    if(st==BC_OK)st=expires(s,pv,e);
    if(st==BC_OK)st=bc_store_job_fence(s,job,e);
    if(st==BC_OK && bi_stopped(cfg,stop))st=bi_error(e,BC_CANCELLED,"WORKER_STOPPED");
    if(st==BC_OK)st=bc_jobs_support_refresh(s,schemas,project,e);
    if(st==BC_OK)st=active_closure(s,project,&source,e);
    if(st==BC_OK)st=receipt(s,schemas,job,&source,pv,mv,command,plan,yyjson_doc_get_root(reviews.doc),yyjson_doc_get_root(dataset.doc),yyjson_doc_get_root(next.doc),metadata,&result,e);
    if(st==BC_OK)st=store(s,project,"ifc_rt","ReplacementReceipt",yyjson_doc_get_root(result.doc),e);
    if(st==BC_OK && mv)st=ir_capture_link(s,project,"ReplacementReceipt",yyjson_doc_get_root(result.doc),yyjson_doc_get_root(capture.doc),e);
    if(st==BC_OK && !mv)st=ir_capture_store(s,schemas,cfg->jobs.artifacts,project,"ReplacementReceipt",yyjson_doc_get_root(result.doc),&source,e);
    BcSlot rslot={"ifc_rt","replacement_receipt",job->id};BcRecordRef following=record("ifc_rt","ReplacementReceipt",yyjson_doc_get_root(result.doc));
    if(st==BC_OK)st=bc_store_head_cas(s,project,&rslot,NULL,&following,e);
    yyjson_val *dv=yyjson_doc_get_root(dataset.doc),*nv=yyjson_doc_get_root(next.doc);PGresult *r=NULL;
    if(st==BC_OK)st=bi_sql(s,"INSERT INTO carbon.base_import_receipts(workspace_id,project_id,import_id,job_id,dataset_revision_id,dataset_hash,project_revision_id,project_hash) "
        "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6,$7::uuid,$8)",8,
        (const char *[]){s->workspace,project,bi_text(pv,"import_id"),job->id,bi_text(dv,"id"),hash(dv),bi_text(nv,"id"),hash(nv)},NULL,NULL,&r,e);
    PQclear(r);
    char finished[256];int n=snprintf(finished,sizeof(finished),"{\"resource_type\":\"dataset_manifest\",\"resource_id\":\"%s\",\"content_hash\":\"%s\"}",bi_text(dv,"id"),hash(dv));
    if(st==BC_OK)st=n>0 && (size_t)n<sizeof(finished)?bc_store_job_finish(s,job,(BcStringView){finished,(size_t)n},e):bi_error(e,BC_RESOURCE_LIMIT,"IFC_JOB_RESULT_LIMIT");
    if(st==BC_OK)st=bc_store_commit(s,e);else bc_store_rollback(s);
    if(st==BC_OK && cfg->observe)cfg->observe(cfg->observe_context,BC_WORKER_COMMITTED);
    bc_json_free(&preview);bc_json_free(&mapping);bc_json_free(&discard);bc_json_free(&reviews);bc_json_free(&dataset);bc_json_free(&next);bc_json_free(&result);bc_json_free(&proposal);bc_json_free(&capture);
    bi_ifc_replacement_source_free(s->allocator,&source);
    return st;
}
