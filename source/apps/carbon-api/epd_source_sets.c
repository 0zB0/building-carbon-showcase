#include "epd_source_sets.h"
#include "bc/calculation.h"
#include "internal.h"
#include <stdio.h>
#include <string.h>

static const char *text(yyjson_val *v,const char *key){const char *p=yyjson_get_str(yyjson_obj_get(v,key));return p?p:"";}
static void headers(yyjson_val *v,bool programme,BcApiResponse *out){
    (void)snprintf(out->etag,sizeof(out->etag),"%s",text(v,programme?"programme_etag":"review_etag"));
    (void)snprintf(out->location,sizeof(out->location),"/api/v1/runtime/epd-source-sets/0.1.0/source-sets/%s",text(yyjson_obj_get(v,"source_set"),"id"));
}
static BcStatus response(BcSchemaRegistry *schemas,BcJson *details,unsigned status,bool programme,BcApiResponse *out,BcError *e){
    BcStatus st=bc_api_generated_response_for(schemas,"epd_set_rt","SourceSetDetails",details,status,out,e);
    if(st==BC_OK)headers(yyjson_doc_get_root(details->doc),programme,out);
    return st;
}
static BcStatus replay(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,bool programme,BcApiResponse *out,BcError *e){
    BcJson original={0};BcStatus st=bc_calculation_private_parse(s->allocator,out->body.data,out->body.len,&original,e);
    if(st==BC_OK)st=bc_epd_source_set_details_access(s,schemas,cfg->artifacts,yyjson_doc_get_root(original.doc),out->authorized_project,e);
    if(st==BC_OK){headers(yyjson_doc_get_root(original.doc),programme,out);out->generated_document=true;}
    bc_json_free(&original);return st;
}
BcStatus bc_api_epd_source_sets(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *project,yyjson_val *body,BcApiResponse *out,BcError *e){
    if(!cfg||!cfg->artifacts||!s||!schemas||!req||!out||!bc_api_identifier(project))return bc_api_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT");
    bool write=!strcmp(req->method,"POST");
    if(!write&&strcmp(req->method,"GET"))return bc_api_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_METHOD");
    for(size_t i=0;i<req->query_count;i++)if(write||(strcmp(req->queries[i].name,"cursor")&&strcmp(req->queries[i].name,"limit")))return bc_api_error(e,BC_INVALID_INPUT,"QUERY_PARAMETER_UNSUPPORTED");
    (void)snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",project);
    if(!write){BcJson page={0};BcStatus st=bc_epd_source_set_store_list(s,schemas,cfg->artifacts,project,req->limit?req->limit:20,req->cursor,&page,e);
        if(st==BC_OK)st=bc_api_generated_response_for(schemas,"epd_set_rt","SourceSetPage",&page,200,out,e);
        bc_json_free(&page);return st;}
    BcStatus st=bc_schema_validate(schemas,"epd_set_rt","SourceSetInput",body,e);char hash[65]={0};bool repeated=false;
    if(st==BC_OK)st=bc_api_replay(s,req,"createEpdSourceSet",req->path,body,hash,&repeated,out,e);
    if(st==BC_OK&&repeated)return replay(cfg,s,schemas,false,out,e);
    BcJson current={0},details={0};if(st==BC_OK)st=bc_api_project_guard(s,req,project,true,&current,e);
    char id[37]={0},now[32]={0};if(st==BC_OK)st=bc_api_new_id(id,e);
    if(st==BC_OK&&!bc_api_timestamp(now))st=bc_api_error(e,BC_INTERNAL_ERROR,"CLOCK_UNAVAILABLE");
    BcEpdSourceSetMetadata meta={id,now,s->subject};
    if(st==BC_OK)st=bc_epd_source_set_store_create(s,schemas,cfg->artifacts,project,body,&meta,&details,e);
    if(st==BC_OK)st=bc_api_project_advance(s,schemas,project,&current,e);
    if(st==BC_OK)st=response(schemas,&details,201,false,out,e);
    if(st==BC_OK)st=bc_store_idempotency_finish(s,"createEpdSourceSet",req->path,req->idempotency_key,hash,201,(BcStringView){out->body.data,out->body.len},e);
    bc_json_free(&current);bc_json_free(&details);return st;
}
BcStatus bc_api_epd_source_set(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *id,BcApiResponse *out,BcError *e){
    if(!cfg||!cfg->artifacts||!s||!schemas||!req||!out||req->query_count||strcmp(req->method,"GET"))return bc_api_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT");
    BcJson details={0};BcStatus st=bc_epd_source_set_store_details(s,schemas,cfg->artifacts,id,&details,out->authorized_project,e);
    if(st==BC_OK)st=response(schemas,&details,200,false,out,e);
    bc_json_free(&details);return st;
}
static BcStatus decision_precondition(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *id,bool programme,BcError *e){
    /* Lock the Project before the details reader takes shared source-set heads.
     * Authorization and original bytes must pass before an ETag is compared. */
    PGresult *rows=NULL;
    BcStatus st=bc_api_db_query(s,
        "SELECT r.project_id::text FROM carbon.records r JOIN carbon.heads h ON "
        "(h.workspace_id,h.project_id,h.namespace,h.slot_kind,h.slot_id)="
        "(r.workspace_id,r.project_id,'base','project',r.project_id) "
        "WHERE r.workspace_id=$1::uuid AND r.namespace='base' AND r.kind='EpdSourceSet' "
        "AND r.id=$2::uuid AND octet_length(r.raw_bytes)<=8388608 LIMIT 2 FOR UPDATE OF h",
        2,(const char *[]){s->workspace,id},&rows,e);
    char project[37]={0},verified_project[37]={0};
    if(st==BC_OK&&PQntuples(rows)!=1)st=bc_api_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_NOT_FOUND");
    if(st==BC_OK)(void)snprintf(project,sizeof(project),"%s",PQgetvalue(rows,0,0));
    PQclear(rows);
    BcJson current={0};
    if(st==BC_OK)st=bc_epd_source_set_store_details(s,schemas,cfg->artifacts,id,&current,verified_project,e);
    if(st==BC_OK&&strcmp(project,verified_project))st=bc_api_error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_SET_PROJECT_BINDING");
    if(st==BC_OK&&strcmp(req->if_match,text(yyjson_doc_get_root(current.doc),programme?"programme_etag":"review_etag")))st=bc_api_error(e,BC_CONFLICT,"IF_MATCH_FAILED");
    bc_json_free(&current);return st;
}
static BcStatus decision(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *id,yyjson_val *body,bool programme,BcApiResponse *out,BcError *e){
    if(!cfg||!cfg->artifacts||!s||!schemas||!req||!out||req->query_count||strcmp(req->method,"POST"))return bc_api_error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT");
    const char *operation=programme?"recordEpdProgrammeStatus":"reviewEpdSourceSet";
    BcStatus st=bc_schema_validate(schemas,"epd_set_rt",programme?"ProgrammeStatusInput":"SourceSetReviewInput",body,e);
    char hash[65]={0};bool repeated=false;if(st==BC_OK)st=bc_api_replay(s,req,operation,req->path,body,hash,&repeated,out,e);
    if(st==BC_OK&&repeated)return replay(cfg,s,schemas,programme,out,e);
    char expected[65]={0},new_id[37]={0},now[32]={0};
    if(st==BC_OK&&(!req->if_match||strlen(req->if_match)!=66||req->if_match[0]!='"'||req->if_match[65]!='"'))st=bc_api_error(e,BC_INVALID_INPUT,"IF_MATCH_REQUIRED");
    if(st==BC_OK)memcpy(expected,req->if_match+1,64);
    if(st==BC_OK)st=decision_precondition(cfg,s,schemas,req,id,programme,e);
    if(st==BC_OK)st=bc_api_new_id(new_id,e);
    if(st==BC_OK&&!bc_api_timestamp(now))st=bc_api_error(e,BC_INTERNAL_ERROR,"CLOCK_UNAVAILABLE");
    BcEpdSourceSetMetadata meta={new_id,now,s->subject};BcJson details={0},current={0};
    if(st==BC_OK)st=programme?bc_epd_programme_status_store(s,schemas,cfg->artifacts,id,body,expected,&meta,&details,e):bc_epd_source_set_store_review(s,schemas,cfg->artifacts,id,body,expected,&meta,&details,e);
    if(st==BC_OK){(void)snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",text(yyjson_obj_get(yyjson_doc_get_root(details.doc),"source_set"),"project_id"));st=bc_api_get_project(s,out->authorized_project,&current,e);}
    if(st==BC_OK)st=bc_api_project_advance(s,schemas,out->authorized_project,&current,e);
    if(st==BC_OK)st=response(schemas,&details,201,programme,out,e);
    if(st==BC_OK)st=bc_store_idempotency_finish(s,operation,req->path,req->idempotency_key,hash,201,(BcStringView){out->body.data,out->body.len},e);
    bc_json_free(&details);bc_json_free(&current);return st;
}
BcStatus bc_api_epd_source_set_review(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *id,yyjson_val *body,BcApiResponse *out,BcError *e){return decision(cfg,s,schemas,req,id,body,false,out,e);}
BcStatus bc_api_epd_programme_status(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const BcApiRequest *req,const char *id,yyjson_val *body,BcApiResponse *out,BcError *e){return decision(cfg,s,schemas,req,id,body,true,out,e);}
static BcStatus declarations(BcStore *s,const BcScenarioSources *sources,BcJson *out,BcError *e){
    *out=(BcJson){0};if(!sources||sources->record_count>400000)return bc_api_error(e,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_RECORD_LIMIT");
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *values=doc?yyjson_mut_arr(doc):NULL;bool ok=values!=NULL;
    for(size_t i=0;ok&&i<sources->record_count;i++)if(!strcmp(sources->records[i].definition,"DeclarationRevision"))ok=yyjson_mut_arr_append(values,yyjson_val_mut_copy(doc,sources->records[i].value));
    if(doc)yyjson_mut_doc_set_root(doc,values);
    BcString bytes={0};BcStatus st=ok?bc_api_serialize(doc,&bytes,e):bc_api_error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    if(st==BC_OK)st=bc_calculation_private_parse(s->allocator,bytes.data,bytes.len,out,e);
    bc_string_free(&bytes);yyjson_mut_doc_free(doc);return st;
}
BcStatus bc_api_epd_source_facts(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const char *project,const BcScenarioSources *sources,BcJson *out,BcError *e){
    BcJson values={0};BcStatus st=declarations(s,sources,&values,e);
    if(st==BC_OK)st=bc_epd_source_set_facts(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(values.doc),out,e);
    bc_json_free(&values);return st;
}
BcStatus bc_api_epd_source_capture(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const char *project,const BcScenarioSources *sources,yyjson_val *facts,const char *id,const char *created_at,BcJson *out,BcError *e){
    BcJson values={0};BcStatus st=declarations(s,sources,&values,e);BcEpdSourceSetMetadata meta={id,created_at,s->subject};
    if(st==BC_OK)st=bc_epd_source_capture_store(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(values.doc),facts,&meta,out,e);
    bc_json_free(&values);return st;
}
