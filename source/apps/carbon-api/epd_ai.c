#define _POSIX_C_SOURCE 200809L
#include "epd_ai.h"
#include "bc/ai_extraction.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static atomic_flag inference_busy = ATOMIC_FLAG_INIT;
static const char *text(yyjson_val *v, const char *key) {
    yyjson_val *x = yyjson_obj_get(v,key);
    return yyjson_is_str(x) && !memchr(yyjson_get_str(x),0,yyjson_get_len(x)) ? yyjson_get_str(x) : "";
}
static BcStatus response(yyjson_mut_doc *d,BcApiResponse *out,BcError *e) {
    BcStatus st=bc_api_serialize(d,&out->body,e);
    if(st==BC_OK) { out->status=200; (void)snprintf(out->content_type,sizeof(out->content_type),"application/json"); }
    return st;
}
static BcStatus capabilities(const BcAiSettings *settings,BcApiResponse *out,BcError *e) {
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root=d?yyjson_mut_obj(d):NULL,*providers=d?yyjson_mut_arr(d):NULL;
    if(d) yyjson_mut_doc_set_root(d,root);
    bool ok=root && providers && yyjson_mut_obj_add_val(d,root,"providers",providers) &&
        yyjson_mut_obj_add_uint(d,root,"max_output_tokens",4096) &&
        yyjson_mut_obj_add_bool(d,root,"candidate_only",true) &&
        bc_api_put_string(d,root,"default_provider","ollama") &&
        yyjson_mut_obj_add_bool(d,root,"automatic_cloud_fallback",false) &&
        yyjson_mut_obj_add_bool(d,root,"cloud_execution_enabled",settings->cloud_enabled);
    yyjson_mut_val *ocr=d?yyjson_mut_obj(d):NULL;
    ok=ok && ocr && yyjson_mut_obj_add_val(d,root,"ocr",ocr) &&
        yyjson_mut_obj_add_bool(d,ocr,"enabled",settings->ocr_enabled) &&
        yyjson_mut_obj_add_bool(d,ocr,"available",settings->ocr_enabled && bc_ai_layout_available() && bc_ai_local_available(settings->models[3])) &&
        bc_api_put_string(d,ocr,"model",settings->models[3]) &&
        bc_api_put_string(d,ocr,"layout_model","PP-DocLayoutV3");
    yyjson_mut_val *matching=d?yyjson_mut_obj(d):NULL;
    ok=ok && matching && yyjson_mut_obj_add_val(d,root,"matching",matching) &&
        yyjson_mut_obj_add_bool(d,matching,"local_only",true) &&
        yyjson_mut_obj_add_bool(d,matching,"available",bc_ai_local_available(settings->models[4])) &&
        bc_api_put_string(d,matching,"model",settings->models[4]);
    const char *names[]={"ollama","openai","anthropic"};
    const char *key_names[]={"","OPENAI_API_KEY","ANTHROPIC_API_KEY"};
    for(size_t i=0;ok && i<3;i++) {
        yyjson_mut_val *p=yyjson_mut_obj(d);
        const char *model=settings->models[i];
        ok=p && bc_api_put_string(d,p,"id",names[i]) && bc_api_put_string(d,p,"model",model) &&
            bc_api_put_string(d,p,"key_environment_variable",key_names[i]) &&
            yyjson_mut_obj_add_bool(d,p,"key_configured",settings->key_configured[i]) &&
            yyjson_mut_obj_add_bool(d,p,"enabled",i==0 || settings->cloud_enabled) &&
            (i!=0 || yyjson_mut_obj_add_bool(d,p,"available",bc_ai_local_available(model))) &&
            yyjson_mut_arr_append(providers,p);
    }
    BcStatus st=ok?response(d,out,e):bc_api_error(e,BC_OUT_OF_MEMORY,"AI_CAPABILITY_MEMORY");
    yyjson_mut_doc_free(d);return st;
}
static BcStatus save_record(BcStore *s,const char *project,const char *kind,yyjson_mut_doc *d,
                            const char *id,BcError *e) {
    char hash[65]={0};BcString bytes={0};
    BcStatus st=bc_api_seal(d,hash,e);
    if(st==BC_OK) st=bc_api_serialize(d,&bytes,e);
    BcRecordRef ref={"epd_rt",kind,id,hash,"record"};
    if(st==BC_OK) st=bc_store_record_put(s,project,&ref,(BcStringView){bytes.data,bytes.len},e);
    bc_string_free(&bytes);return st;
}
static BcStatus source_access(BcStore *s,const char *project,const char *id,const char *hash,bool matching,BcError *e) {
    const char *p[]={s->workspace,project,id,hash,s->issuer,s->subject,matching?"matching":"pdf"};PGresult *rows=NULL;
    BcStatus st=bc_api_db_query(s,
        "SELECT a.id FROM carbon.artifacts a WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid "
        "AND a.id=$3::uuid AND a.sha256=$4 AND "
        "(($7='pdf' AND a.media_type='application/pdf') OR "
        "($7='matching' AND a.media_type IN ('text/csv','application/csv'))) AND "
        "(a.visibility='workspace_members' OR EXISTS (SELECT 1 FROM carbon.artifact_grants g WHERE "
        "g.workspace_id=a.workspace_id AND g.project_id=a.project_id AND g.artifact_id=a.id "
        "AND g.actor_iss=$5 AND g.actor_sub=$6 AND g.active))",7,p,&rows,e);
    if(st==BC_OK && PQntuples(rows)!=1) st=bc_api_error(e,BC_INVALID_INPUT,"SOURCE_ACCESS_DENIED");
    PQclear(rows);return st;
}
BcStatus bc_api_epd_ai(const BcApiConfig *cfg,BcStore *s,const BcApiRequest *req,const char *project,
                       yyjson_val *body,BcApiResponse *out,BcError *e) {
    (void)cfg;
    BcAiSettings loaded;bc_ai_settings("/run/access",&loaded);
    const BcAiSettings *settings=&loaded;
    if(!strcmp(req->method,"GET")) return capabilities(settings,out,e);
    const char *provider=text(body,"provider"),*model=text(body,"model");
    const char *mode=text(body,"mode");
    bool layout=!strcmp(mode,"table_layout"),ocr=!strcmp(mode,"table_ocr"),matching=!strcmp(mode,"material_matching");
    if(*mode && !layout && !ocr && !matching) return bc_api_error(e,BC_INVALID_INPUT,"AI_MODE_UNSUPPORTED");
    if(matching && strcmp(provider,"ollama")) return bc_api_error(e,BC_INVALID_INPUT,"AI_MATCHING_LOCAL_ONLY");
    if((layout || ocr) && (!settings->ocr_enabled || strcmp(provider,"ollama")))
        return bc_api_error(e,BC_CAPABILITY_UNAVAILABLE,"AI_LOCAL_OCR_DISABLED");
    const char *source=text(body,"artifact_id"),*hash=text(body,"source_hash");
    if(!bc_api_identifier(project) || !bc_api_identifier(source) || strlen(hash)!=64 ||
       strspn(hash,"0123456789abcdef")!=64 || !bc_ai_model_identifier(model))
        return bc_api_error(e,BC_INVALID_INPUT,"AI_SOURCE_OR_MODEL_INVALID");
    const char *allowed[]={"provider","model","artifact_id","source_hash","system","text",
                           "png_base64","schema","external_processing_consent","permission_reason",
                           "mode","source_region"};
    size_t i,n;yyjson_val *key,*value;
    yyjson_obj_foreach(body,i,n,key,value) {
        (void)value;bool found=false;
        for(size_t j=0;j<sizeof(allowed)/sizeof(allowed[0]);j++) if(yyjson_equals_str(key,allowed[j])) found=true;
        if(!found) return bc_api_error(e,BC_INVALID_INPUT,"AI_REQUEST_FIELD_UNSUPPORTED");
    }
    BcAiProvider p=!strcmp(provider,"ollama")?BC_AI_OLLAMA:!strcmp(provider,"openai")?BC_AI_OPENAI:
                   !strcmp(provider,"anthropic")?BC_AI_ANTHROPIC:(BcAiProvider)99;
    if(p>BC_AI_ANTHROPIC) return bc_api_error(e,BC_INVALID_INPUT,"AI_PROVIDER_UNSUPPORTED");
    bool external=p!=BC_AI_OLLAMA;
    if(external && !settings->cloud_enabled) return bc_api_error(e,BC_CAPABILITY_UNAVAILABLE,"AI_CLOUD_PROCESSING_DISABLED");
    bool permission=yyjson_is_true(yyjson_obj_get(body,"external_processing_consent")) &&
                    strlen(text(body,"permission_reason"))>=12;
    if(external && !permission) return bc_api_error(e,BC_INVALID_INPUT,"AI_EXACT_SOURCE_PERMISSION_REQUIRED");
    const char *configured=settings->models[(size_t)p];
    if(matching) configured=settings->models[4];
    if(layout) configured="PP-DocLayoutV3";
    else if(ocr) configured=settings->models[3];
    if(!configured || strcmp(configured,model))
        return bc_api_error(e,BC_INVALID_INPUT,"AI_CONFIGURED_MODEL_REQUIRED");
    if(external && !settings->key_configured[(size_t)p])
        return bc_api_error(e,BC_CAPABILITY_UNAVAILABLE,"AI_API_KEY_UNAVAILABLE");
    BcJson current={0};
    BcStatus st=bc_api_project_guard(s,req,project,false,&current,e);
    if(st==BC_OK && !yyjson_equals_str(yyjson_obj_get(yyjson_doc_get_root(current.doc),"status"),"active"))
        st=bc_api_error(e,BC_CONFLICT,"PROJECT_NOT_ACTIVE");
    bc_json_free(&current);
    if(st==BC_OK) st=source_access(s,project,source,hash,matching,e);
    uint64_t remaining=0;
    if(st==BC_OK) st=bc_api_deadline_remaining(req,&remaining,e);
    const char *image=text(body,"png_base64");
    if(matching && (*image || !*text(body,"text") || strlen(text(body,"text"))>24000 ||
       !*text(body,"source_region") || strlen(text(body,"source_region"))>2000 ||
       !yyjson_is_obj(yyjson_obj_get(body,"schema"))))
        return bc_api_error(e,BC_INVALID_INPUT,"AI_MATCHING_CONTEXT_REQUIRED");
    if((layout || ocr) && (!*image || !*text(body,"source_region") || strlen(text(body,"source_region"))>2000))
        return bc_api_error(e,BC_INVALID_INPUT,"AI_OCR_REGION_REQUIRED");
    BcAiRequest request={.provider=p,.model=model,.system=text(body,"system"),.text=text(body,"text"),
        .png_base64=*image?image:NULL,.output_schema=yyjson_obj_get(body,"schema"),
        .max_output_tokens=4096,.context_tokens=16384,.timeout_ms=(unsigned)(remaining>115000?115000:remaining)};
    if(matching) { request.context_tokens=8192;request.max_output_tokens=3072; }
    if(yyjson_is_null(request.output_schema)) request.output_schema=NULL;
    if(layout || ocr) {
        request.system="";request.text="Table Recognition:";request.output_schema=NULL;
        request.context_tokens=16384;request.max_output_tokens=8192;
    }
    yyjson_mut_doc *wire=NULL;
    if(st==BC_OK) st=bc_ai_build_request(&request,&wire,e);
    yyjson_mut_doc_free(wire);
    if(st!=BC_OK) return st;
    if(atomic_flag_test_and_set(&inference_busy)) return bc_api_error(e,BC_CAPABILITY_UNAVAILABLE,"AI_INFERENCE_BUSY");
    char request_hash[65]={0},attempt_id[37]={0},now[32]={0};bool repeated=false;
    st=bc_api_replay(s,req,"extractEpdAi",req->path,body,request_hash,&repeated,out,e);
    if(st==BC_OK && repeated) { atomic_flag_clear(&inference_busy);return BC_OK; }
    if(st==BC_OK) st=bc_api_new_id(attempt_id,e);
    if(st==BC_OK && !bc_api_timestamp(now)) st=bc_api_error(e,BC_INTERNAL_ERROR,"CLOCK_UNAVAILABLE");
    yyjson_mut_doc *audit=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *a=audit?yyjson_mut_obj(audit):NULL;
    if(audit) yyjson_mut_doc_set_root(audit,a);
    bool ok=a && bc_api_put_string(audit,a,"id",attempt_id) &&
        bc_api_put_string(audit,a,"workspace_id",s->workspace) && bc_api_put_string(audit,a,"project_id",project) &&
        bc_api_put_string(audit,a,"created_at",now) && bc_api_put_string(audit,a,"created_by",s->subject) &&
        bc_api_put_string(audit,a,"source_artifact_id",source) && bc_api_put_string(audit,a,"source_hash",hash) &&
        bc_api_put_string(audit,a,"request_hash",request_hash) && bc_api_put_string(audit,a,"provider",provider) &&
        bc_api_put_string(audit,a,"requested_model",model) &&
        bc_api_put_string(audit,a,"processing_mode",layout?"table_layout":ocr?"table_ocr":matching?"material_matching":"text") &&
        bc_api_put_string(audit,a,"source_region",text(body,"source_region")) &&
        bc_api_put_string(audit,a,"permission_reason",external?text(body,"permission_reason"):"Local processing only") &&
        bc_api_put_string(audit,a,"state","started_outcome_unknown_until_result") &&
        yyjson_mut_obj_add_bool(audit,a,"exact_source_external_permission",external && permission) &&
        yyjson_mut_obj_add_bool(audit,a,"candidate_only",true);
    if(ok && matching) ok=bc_api_put_string(audit,a,"matching_input",text(body,"text")) &&
        bc_api_put_string(audit,a,"matching_system",text(body,"system")) &&
        yyjson_mut_obj_add_val(audit,a,"matching_schema",yyjson_val_mut_copy(audit,yyjson_obj_get(body,"schema")));
    if(st==BC_OK) st=ok?save_record(s,project,"AiExtractionAttempt",audit,attempt_id,e):bc_api_error(e,BC_OUT_OF_MEMORY,"AI_AUDIT_MEMORY");
    yyjson_mut_doc_free(audit);
    if(st!=BC_OK) { atomic_flag_clear(&inference_busy);return st; }
    /* Commit the attempt and idempotency reservation before a possible paid
     * request. A timeout/crash leaves a durable unknown outcome, not a free retry. */
    char workspace[37],issuer[2049],subject[801];
    (void)snprintf(workspace,sizeof(workspace),"%s",s->workspace);
    (void)snprintf(issuer,sizeof(issuer),"%s",s->issuer);
    (void)snprintf(subject,sizeof(subject),"%s",s->subject);
    if(st==BC_OK) st=bc_store_commit(s,e);
    BcActorScope scope={workspace,issuer,subject};
    if(st==BC_OK) st=bc_store_begin(s,&scope,BC_ROLE_EDITOR,e);
    if(st==BC_OK) st=source_access(s,project,source,hash,matching,e);
    /* Inference can exceed the database's 30-second idle transaction bound.
     * Finish the authorization read before waiting on a provider. The durable
     * attempt remains reserved; authorization is checked again before storing
     * or returning any result. */
    if(st==BC_OK) st=bc_store_commit(s,e);
    if(st!=BC_OK) { atomic_flag_clear(&inference_busy);return st; }
    const char *endpoint=ocr?"http://127.0.0.1:18499/api/chat":p==BC_AI_OLLAMA?bc_ai_local_endpoint(model):
                         p==BC_AI_OPENAI?"https://api.openai.com/v1/responses":"https://api.anthropic.com/v1/messages";
    char api_key[4097]={0};
    if(external && !bc_ai_read_key(p,"/run/access",api_key))
        st=bc_api_error(e,BC_CAPABILITY_UNAVAILABLE,"AI_API_KEY_UNAVAILABLE");
    BcAiTransport transport={.provider=p,.endpoint=endpoint,.cloud_enabled=settings->cloud_enabled,
        .exact_source_permission=permission,.api_key=external?api_key:NULL,
        .private_cloud_relay=settings->private_cloud_relay};
    BcJson inference={0};
    if(st==BC_OK) st=bc_api_deadline_remaining(req,&remaining,e);
    if(st==BC_OK) request.timeout_ms=(unsigned)(remaining>115000?115000:remaining);
    if(st==BC_OK) st=layout?bc_ai_detect_tables(image,request.timeout_ms,&inference,e):
                         bc_ai_infer(&transport,&request,&inference,e);
    volatile char *wipe=api_key;for(size_t j=0;j<sizeof(api_key);j++) wipe[j]=0;
    atomic_flag_clear(&inference_busy);
    BcStatus inference_status=st;char code[64];(void)snprintf(code,sizeof(code),"%s",st==BC_OK?"":e->code);
    st=bc_store_begin(s,&scope,BC_ROLE_EDITOR,e);
    if(st==BC_OK) st=source_access(s,project,source,hash,matching,e);
    if(st!=BC_OK) { bc_json_free(&inference);return st; }
    yyjson_mut_doc *result=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v=result?yyjson_mut_obj(result):NULL;
    if(result) yyjson_mut_doc_set_root(result,v);
    char result_id[37]={0};
    if(s->in_transaction) {
        st=bc_api_new_id(result_id,e);
        ok=v && bc_api_put_string(result,v,"id",result_id) && bc_api_put_string(result,v,"attempt_id",attempt_id) &&
            bc_api_put_string(result,v,"workspace_id",s->workspace) && bc_api_put_string(result,v,"project_id",project) &&
            bc_api_put_string(result,v,"source_artifact_id",source) && bc_api_put_string(result,v,"source_hash",hash) &&
            bc_api_put_string(result,v,"request_hash",request_hash) && bc_api_put_string(result,v,"error_code",code) &&
            bc_api_put_string(result,v,"processing_mode",matching?"material_matching":layout?"table_layout":ocr?"table_ocr":"text") &&
            bc_api_put_string(result,v,"state",inference_status==BC_OK?"completed_candidate":"failed_or_outcome_unknown") &&
            yyjson_mut_obj_add_bool(result,v,"candidate_only",true);
        if(ok && inference_status==BC_OK) ok=yyjson_mut_obj_add_val(result,v,"inference",yyjson_val_mut_copy(result,yyjson_doc_get_root(inference.doc)));
        if(st==BC_OK) st=ok?save_record(s,project,"AiExtractionResult",result,result_id,e):bc_api_error(e,BC_OUT_OF_MEMORY,"AI_RESULT_MEMORY");
        if(st==BC_OK) st=response(result,out,e);
        if(st==BC_OK) st=bc_store_idempotency_finish(s,"extractEpdAi",req->path,req->idempotency_key,request_hash,200,
                                                   (BcStringView){out->body.data,out->body.len},e);
    }
    bc_json_free(&inference);yyjson_mut_doc_free(result);
    (void)snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",project);
    return st;
}
