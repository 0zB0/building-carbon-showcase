#define _POSIX_C_SOURCE 200809L
#include "bc/epd_source_set_store.h"
#include "bc/calculation.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define ES_BYTES (8u*1024u*1024u)
#define ES_RECORDS 20000u
static yyjson_val *get(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static const char *text(yyjson_val *v,const char *key){const char *value=yyjson_get_str(get(v,key));return value?value:"";}
static bool equal(yyjson_val *a,yyjson_val *b){return a&&b&&bc_json_equal(a,b);}
static bool uuid_text(const char *value){
    if(!value||strlen(value)!=36)return false;
    for(size_t i=0;i<36;i++){char c=value[i];if(i==8||i==13||i==18||i==23){if(c!='-')return false;}else if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')))return false;}return true;
}
static bool same_pin(yyjson_val *pin,yyjson_val *value){if(!pin||yyjson_is_null(pin))return !value||yyjson_is_null(value);return equal(get(pin,"id"),get(value,"id"))&&equal(get(pin,"content_hash"),get(value,"content_hash"));}
static BcStatus error(BcError *e,BcStatus status,const char *code){return bc_error(e,status,code,"","Exact EPD source-set custody, access, review or programme state is unavailable");}
static BcStatus query(BcStore *s,const char *sql,int count,const char *const *parameters,PGresult **out,BcError *e){
    *out=PQexecParams(s->connection,sql,count,NULL,parameters,NULL,NULL,0);
    if(!*out||(PQresultStatus(*out)!=PGRES_TUPLES_OK&&PQresultStatus(*out)!=PGRES_COMMAND_OK)){PQclear(*out);*out=NULL;return error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_SET_DATABASE");}return BC_OK;
}
static BcStatus freeze(BcAllocator *a,yyjson_mut_doc *doc,yyjson_mut_val *root,BcJson *out,BcError *e){
    *out=(BcJson){0};if(doc)yyjson_mut_doc_set_root(doc,root);size_t length=0;char *raw=doc&&root?yyjson_mut_write(doc,0,&length):NULL;
    if(!raw)return error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    BcJsonLimits limits=bc_json_limits();limits.max_bytes=ES_BYTES;limits.max_nodes=2000000;
    BcStatus status=bc_json_parse(a,raw,length,&limits,out,e);free(raw);return status;
}
static bool copy(yyjson_mut_doc *doc,yyjson_mut_val *root,const char *key,yyjson_val *value){return value&&yyjson_mut_obj_add_val(doc,root,key,yyjson_val_mut_copy(doc,value));}
static bool string(yyjson_mut_doc *doc,yyjson_mut_val *root,const char *key,const char *value){return yyjson_mut_obj_add_strcpy(doc,root,key,value);}
static yyjson_mut_val *pin(yyjson_mut_doc *doc,yyjson_val *value){
    if(!value||yyjson_is_null(value))return yyjson_mut_null(doc);
    yyjson_mut_val *v=yyjson_mut_obj(doc);if(!v||!copy(doc,v,"id",get(value,"id"))||!copy(doc,v,"content_hash",get(value,"content_hash")))return NULL;return v;
}
static BcStatus bytea(BcStore *s,PGresult *rows,int row,int column,BcJson *out,BcError *e){
    size_t length=0;unsigned char *raw=PQunescapeBytea((const unsigned char *)PQgetvalue(rows,row,column),&length);
    if(!raw)return error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    BcJsonLimits limits=bc_json_limits();limits.max_bytes=ES_BYTES;limits.max_nodes=2000000;
    BcStatus status=bc_json_parse(s->allocator,(const char *)raw,length,&limits,out,e);PQfreemem(raw);return status;
}
static const char *definition(const char *kind){
    if(!strcmp(kind,"EpdSourceSet"))return "SourceSet";
    if(!strcmp(kind,"EpdSourceSetReview"))return "SourceSetReview";
    if(!strcmp(kind,"EpdProgrammeStatus"))return "ProgrammeStatus";
    return kind;
}
static BcStatus validate(BcStore *s,BcSchemaRegistry *schemas,const char *kind,yyjson_val *value,const char *hash,BcError *e){
    bool private_kind=!strcmp(kind,"EpdSourceSet")||!strcmp(kind,"EpdSourceSetReview")||!strcmp(kind,"EpdProgrammeStatus");
    BcStatus status=!strcmp(kind,"EpdSourceCapture")?BC_OK:bc_schema_validate_ex(schemas,private_kind?"epd_set_rt":"base",definition(kind),value,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    char digest[65];if(status==BC_OK)status=bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,value,"record",digest,e);
    bool external=!strcmp(kind,"ReviewDecision");
    if(status==BC_OK&&(strcmp(text(value,"workspace_id"),s->workspace)||(!external&&strcmp(text(value,"content_hash"),digest))||(hash&&strcmp(hash,digest))))status=error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_SET_RECORD_INTEGRITY");
    return status;
}
static BcStatus exact(BcStore *s,BcSchemaRegistry *schemas,const char *project,const char *kind,yyjson_val *wanted,BcJson *out,BcError *e){
    *out=(BcJson){0};const char *id=yyjson_is_obj(wanted)?text(wanted,"id"):yyjson_get_str(wanted);
    if(!id||strlen(id)!=36)return error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_REFERENCE_INVALID");
    const char *p[]={s->workspace,project,kind,id,yyjson_is_obj(wanted)?text(wanted,"content_hash"):NULL};PGresult *rows=NULL;
    BcStatus status=query(s,"SELECT raw_bytes,content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND kind=$3 AND id=$4::uuid AND ($5::text IS NULL OR content_hash=$5) AND octet_length(raw_bytes)<=8388608 LIMIT 2",5,p,&rows,e);
    if(status==BC_OK&&PQntuples(rows)!=1)status=error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_REFERENCE_NOT_FOUND");
    if(status==BC_OK)status=bytea(s,rows,0,0,out,e);
    if(status==BC_OK)status=validate(s,schemas,kind,yyjson_doc_get_root(out->doc),PQgetvalue(rows,0,1),e);
    PQclear(rows);if(status!=BC_OK)bc_json_free(out);return status;
}
static BcStatus head(BcStore *s,BcSchemaRegistry *schemas,const char *project,const char *slot,const char *id,const char *kind,BcJson *out,BcError *e){
    *out=(BcJson){0};const char *p[]={s->workspace,project,slot,id,kind};PGresult *rows=NULL;
    BcStatus status=query(s,"SELECT r.raw_bytes,r.content_hash FROM carbon.heads h JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind=$3 AND h.slot_id=$4::uuid AND r.kind=$5 AND octet_length(r.raw_bytes)<=8388608 FOR SHARE OF h",5,p,&rows,e);
    if(status==BC_OK&&PQntuples(rows)>1)status=error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_SET_HEAD_AMBIGUOUS");
    if(status==BC_OK&&PQntuples(rows)==1){status=bytea(s,rows,0,0,out,e);if(status==BC_OK)status=validate(s,schemas,kind,yyjson_doc_get_root(out->doc),PQgetvalue(rows,0,1),e);}
    PQclear(rows);if(status!=BC_OK)bc_json_free(out);return status;
}
static BcStatus lock_project(BcStore *s,const char *project,BcError *e){
    const char *p[]={s->workspace,project};PGresult *rows=NULL;
    BcStatus status=query(s,"SELECT r.projection->>'status' FROM carbon.heads h JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind='project' AND h.slot_id=$2::uuid FOR UPDATE OF h",2,p,&rows,e);
    if(status==BC_OK&&(PQntuples(rows)!=1||strcmp(PQgetvalue(rows,0,0),"active")))status=error(e,BC_CONFLICT,"EPD_SOURCE_SET_PROJECT_UNAVAILABLE");
    PQclear(rows);return status;
}
static BcStatus put_record(BcStore *s,const char *project,const char *kind,yyjson_val *value,BcRecordRef *ref,char digest[65],BcError *e){
    BcStatus status=bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,value,"record",digest,e);
    yyjson_mut_doc *doc=status==BC_OK?yyjson_mut_doc_new(NULL):NULL;yyjson_mut_val *v=doc?yyjson_val_mut_copy(doc,value):NULL;if(doc)yyjson_mut_doc_set_root(doc,v);
    size_t length=0;char *raw=doc&&v?yyjson_mut_write(doc,0,&length):NULL;
    if(status==BC_OK&&!raw)status=error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    if(status==BC_OK){*ref=(BcRecordRef){"base",kind,text(value,"id"),digest,"record"};status=bc_store_record_put(s,project,ref,(BcStringView){raw,length},e);}
    free(raw);yyjson_mut_doc_free(doc);return status;
}
typedef struct {
    BcStore *store;BcSchemaRegistry *schemas;BcArtifactStore *fs;const char *project;
    BcEpdSourceSetRecord *records;BcJson *owned;size_t count,capacity;
    yyjson_mut_doc *doc;yyjson_mut_val *artifacts;BcJson frozen_artifacts;
} Closure;
static void closure_free(Closure *c){for(size_t i=0;i<c->count;i++)bc_json_free(&c->owned[i]);if(c->store){bc_free(c->store->allocator,c->records);bc_free(c->store->allocator,c->owned);}yyjson_mut_doc_free(c->doc);bc_json_free(&c->frozen_artifacts);memset(c,0,sizeof(*c));}
static BcStatus add(Closure *c,const char *kind,yyjson_val *wanted,yyjson_val **value,BcError *e){
    *value=NULL;const char *id=yyjson_is_obj(wanted)?text(wanted,"id"):yyjson_get_str(wanted);
    for(size_t i=0;id&&i<c->count;i++)if(!strcmp(c->records[i].definition,kind)&&!strcmp(text(c->records[i].value,"id"),id)){
        if(yyjson_is_obj(wanted)&&!same_pin(wanted,c->records[i].value))return error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_REFERENCE_HASH");
        *value=c->records[i].value;return BC_OK;
    }
    if(c->count>=ES_RECORDS)return error(e,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_RECORD_LIMIT");
    if(c->count==c->capacity){size_t next=c->capacity?c->capacity*2:32;BcEpdSourceSetRecord *records=bc_resize(c->store->allocator,c->records,c->capacity*sizeof(*c->records),next*sizeof(*c->records));if(!records)return error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");c->records=records;BcJson *owned=bc_resize(c->store->allocator,c->owned,c->capacity*sizeof(*c->owned),next*sizeof(*c->owned));if(!owned)return error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");c->owned=owned;c->capacity=next;}
    BcJson loaded={0};BcStatus status=exact(c->store,c->schemas,c->project,kind,wanted,&loaded,e);
    if(status==BC_OK){c->owned[c->count]=loaded;c->records[c->count]=(BcEpdSourceSetRecord){kind,yyjson_doc_get_root(loaded.doc)};*value=c->records[c->count].value;c->count++;}
    return status;
}
static BcStatus artifact(Closure *c,const char *id,const char *hash,yyjson_val *descriptor,BcError *e){
    const char *p[]={c->store->workspace,c->project,id,hash,c->store->issuer,c->store->subject};PGresult *rows=NULL;
    BcStatus status=query(c->store,"WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND active FOR SHARE) SELECT a.byte_length::text,a.media_type,a.redistribution FROM carbon.artifacts a WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND a.id=$3::uuid AND a.sha256=$4 AND(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) FOR SHARE OF a",6,p,&rows,e);
    if(status==BC_OK&&PQntuples(rows)!=1)status=error(e,BC_INVALID_INPUT,"SOURCE_ACCESS_DENIED");
    uint64_t length=0;
    if(status==BC_OK){char *end=NULL;errno=0;unsigned long long parsed=strtoull(PQgetvalue(rows,0,0),&end,10);if(errno||!end||*end||!parsed||parsed>16777216)status=error(e,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_SOURCE_LENGTH");else length=(uint64_t)parsed;}
    if(status==BC_OK&&descriptor){BcStringView raw=bc_json_number(get(descriptor,"byte_length"));char number[32];(void)snprintf(number,sizeof(number),"%llu",(unsigned long long)length);if(raw.len!=strlen(number)||memcmp(raw.data,number,raw.len)||strcmp(text(descriptor,"media_type"),PQgetvalue(rows,0,1)))status=error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARTIFACT_METADATA");}
    BcArtifact source={.byte_length=length};if(strlen(hash)==64)memcpy(source.sha256,hash,65);else if(status==BC_OK)status=error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARTIFACT_HASH");
    int fd=-1;if(status==BC_OK)status=bc_artifact_open_verified(c->fs,&source,&fd,e);if(fd>=0)(void)close(fd);
    bool present=false;
    for(size_t i=0;status==BC_OK&&i<yyjson_mut_arr_size(c->artifacts);i++)if(!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(yyjson_mut_arr_get(c->artifacts,i),"artifact_id")),id)){
        if(strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(yyjson_mut_arr_get(c->artifacts,i),"content_hash")),hash))status=error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARTIFACT_CONFLICT");
        present=true;
    }
    if(status==BC_OK&&!present){yyjson_mut_val *v=yyjson_mut_obj(c->doc);if(!v||!string(c->doc,v,"artifact_id",id)||!string(c->doc,v,"content_hash",hash)||!string(c->doc,v,"media_type",PQgetvalue(rows,0,1))||!string(c->doc,v,"redistribution",PQgetvalue(rows,0,2))||!yyjson_mut_arr_append(c->artifacts,v))status=error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");}
    PQclear(rows);return status;
}
static BcStatus evidence(Closure *c,yyjson_val *wanted,BcError *e){
    yyjson_val *value=NULL;BcStatus status=add(c,"Evidence",wanted,&value,e);
    if(status==BC_OK)status=artifact(c,text(value,"source_document_id"),text(value,"source_content_hash"),NULL,e);
    BcJson current={0};
    if(status==BC_OK)status=head(c->store,c->schemas,c->project,"review.Evidence",text(value,"id"),"ReviewDecision",&current,e);
    if(status==BC_OK&&current.doc){yyjson_val *ignored=NULL;status=add(c,"ReviewDecision",get(yyjson_doc_get_root(current.doc),"id"),&ignored,e);}
    bc_json_free(&current);return status;
}
static BcStatus walk_evidence(Closure *c,yyjson_val *value,size_t depth,BcError *e){
    if(depth>64)return error(e,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_EVIDENCE_DEPTH");
    BcStatus status=BC_OK;
    if(yyjson_is_obj(value)){
        yyjson_val *ids=get(value,"evidence_ids");for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(ids);i++)status=evidence(c,yyjson_arr_get(ids,i),e);
        yyjson_obj_iter it=yyjson_obj_iter_with(value);yyjson_val *key;
        while(status==BC_OK&&(key=yyjson_obj_iter_next(&it)))if(strcmp(yyjson_get_str(key),"evidence_ids"))status=walk_evidence(c,yyjson_obj_iter_get_val(key),depth+1,e);
    }else if(yyjson_is_arr(value))for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(value);i++)status=walk_evidence(c,yyjson_arr_get(value,i),depth+1,e);
    return status;
}
static BcStatus closure_init(Closure *c,BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,BcError *e){
    *c=(Closure){.store=s,.schemas=schemas,.fs=fs,.project=project};c->doc=yyjson_mut_doc_new(NULL);c->artifacts=c->doc?yyjson_mut_arr(c->doc):NULL;
    return c->artifacts?BC_OK:error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
}
static BcStatus closure_input(Closure *c,yyjson_val *input,BcError *e){
    BcStatus status=BC_OK;yyjson_val *representations=get(input,"representations");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(representations);i++){
        yyjson_val *representation=yyjson_arr_get(representations,i),*source=get(representation,"source");
        status=artifact(c,text(source,"artifact_id"),text(source,"content_hash"),source,e);
        yyjson_val *value=NULL;if(status==BC_OK)status=add(c,"DeclarationRevision",get(representation,"declaration_ref"),&value,e);
        if(status==BC_OK)status=walk_evidence(c,value,0,e);
        yyjson_val *anchors=get(representation,"identity_evidence_refs");
        for(size_t j=0;status==BC_OK&&j<yyjson_arr_size(anchors);j++)status=evidence(c,yyjson_arr_get(anchors,j),e);
        yyjson_val *claims=get(representation,"claims");
        for(size_t j=0;status==BC_OK&&j<yyjson_arr_size(claims);j++){
            yyjson_val *claim=yyjson_arr_get(claims,j);
            status=add(c,"ProductRevision",get(claim,"product_ref"),&value,e);if(status==BC_OK)status=walk_evidence(c,value,0,e);
            if(status==BC_OK)status=add(c,"ImpactObservation",get(claim,"impact_ref"),&value,e);
            if(status==BC_OK)status=walk_evidence(c,value,0,e);
        }
    }
    if(status==BC_OK)status=freeze(c->store->allocator,c->doc,c->artifacts,&c->frozen_artifacts,e);
    return status;
}
static BcEpdSourceSetSources source_values(const Closure *c){return(BcEpdSourceSetSources){c->store->workspace,c->project,c->records,c->count,yyjson_doc_get_root(c->frozen_artifacts.doc)};}
static BcStatus source_set_input(Closure *c,yyjson_val *set,BcJson *out,BcError *e){
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *v=doc?yyjson_mut_obj(doc):NULL;
    bool ok=v&&copy(doc,v,"identity",get(set,"identity"))&&copy(doc,v,"representations",get(set,"representations"))&&copy(doc,v,"reason",get(set,"reason"))&&copy(doc,v,"expected_previous_ref",get(set,"previous_ref"));
    BcStatus status=ok?freeze(c->store->allocator,doc,v,out,e):error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");yyjson_mut_doc_free(doc);return status;
}
static BcStatus set_access(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *set,bool *current_evidence,BcError *e){
    *current_evidence=false;Closure c={0};BcStatus status=closure_init(&c,s,schemas,fs,project,e);
    if(status==BC_OK)status=closure_input(&c,set,e);
    BcJson input={0},rebuilt={0};if(status==BC_OK)status=source_set_input(&c,set,&input,e);
    if(status==BC_OK){BcEpdSourceSetSources sources=source_values(&c);BcEpdSourceSetMetadata meta={text(set,"id"),text(set,"created_at"),text(set,"created_by")};
        BcError comparison_error={0};BcStatus compared=bc_epd_source_set_build(s->allocator,schemas,&sources,yyjson_doc_get_root(input.doc),&meta,&rebuilt,&comparison_error);
        if(compared==BC_OK)*current_evidence=equal(set,yyjson_doc_get_root(rebuilt.doc));
        else if(compared==BC_OUT_OF_MEMORY||compared==BC_STORAGE_FAILURE){status=compared;*e=comparison_error;}
    }
    bc_json_free(&input);bc_json_free(&rebuilt);closure_free(&c);return status;
}
static BcStatus lookup_set(BcStore *s,BcSchemaRegistry *schemas,const char *id,BcJson *out,char project[37],BcError *e){
    *out=(BcJson){0};const char *p[]={s->workspace,id};PGresult *rows=NULL;
    BcStatus status=query(s,"SELECT project_id::text,raw_bytes,content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND namespace='base' AND kind='EpdSourceSet' AND id=$2::uuid AND octet_length(raw_bytes)<=8388608 LIMIT 2",2,p,&rows,e);
    if(status==BC_OK&&PQntuples(rows)!=1)status=error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_NOT_FOUND");
    if(status==BC_OK){(void)snprintf(project,37,"%s",PQgetvalue(rows,0,0));status=bytea(s,rows,0,1,out,e);}
    if(status==BC_OK)status=validate(s,schemas,"EpdSourceSet",yyjson_doc_get_root(out->doc),PQgetvalue(rows,0,2),e);
    PQclear(rows);if(status!=BC_OK)bc_json_free(out);return status;
}
static BcStatus role(BcStore *s,BcRole required,BcError *e){
    if(!s||!s->authorized||!s->in_transaction)return error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_AUTHORIZATION_REQUIRED");
    BcRole previous=s->role;BcStatus status=bc_store_require_role(s,required,e);if(status==BC_OK&&required==BC_ROLE_READ)s->role=previous;return status;
}
static BcStatus link_value(BcStore *s,const char *project,const BcRecordRef *owner,const char *relation,const char *kind,yyjson_val *value,BcError *e){
    char hash[65];BcStatus status=bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,value,"record",hash,e);
    BcRecordRef target={"base",kind,text(value,"id"),hash,"record"};if(status==BC_OK)status=bc_store_link(s,project,owner,relation,&target,e);return status;
}
static BcStatus link_closure(Closure *c,const BcRecordRef *owner,BcError *e){
    BcStatus status=BC_OK;
    for(size_t i=0;status==BC_OK&&i<c->count;i++)status=link_value(c->store,c->project,owner,"source_dependency",c->records[i].definition,c->records[i].value,e);
    return status;
}
static BcStatus status_access(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *programme,bool *valid,BcError *e){
    *valid=false;if(!yyjson_is_obj(programme))return BC_OK;
    Closure c={0};BcStatus status=closure_init(&c,s,schemas,fs,project,e);
    yyjson_val *proofs=get(programme,"evidence_refs");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(proofs);i++)status=evidence(&c,yyjson_arr_get(proofs,i),e);
    bool accepted=true;yyjson_val *expected=get(programme,"evidence_review_refs");size_t matched=0;
    for(size_t i=0;status==BC_OK&&i<c.count;i++){
        if(strcmp(c.records[i].definition,"ReviewDecision"))continue;
        yyjson_val *review=c.records[i].value;char hash[65];status=bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,review,"record",hash,e);bool found=false;
        for(size_t j=0;j<yyjson_arr_size(expected);j++){yyjson_val *ref=yyjson_arr_get(expected,j);if(!strcmp(text(ref,"id"),text(review,"id"))&&!strcmp(text(ref,"content_hash"),hash))found=true;}
        if(!found||strcmp(text(review,"decision"),"accepted"))accepted=false;
        matched++;
    }
    if(status==BC_OK)*valid=accepted&&matched==yyjson_arr_size(expected)&&matched==yyjson_arr_size(proofs);
    closure_free(&c);return status;
}
static BcStatus prospective_dates(BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *set,bool *valid,BcError *e){
    *valid=true;time_t now=time(NULL);struct tm utc;char today[11];
    if(!gmtime_r(&now,&utc)||!strftime(today,sizeof(today),"%Y-%m-%d",&utc))return error(e,BC_STORAGE_FAILURE,"CLOCK_UNAVAILABLE");
    yyjson_val *representations=get(set,"representations");BcStatus status=BC_OK;
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(representations);i++){
        BcJson declaration={0};status=exact(s,schemas,project,"DeclarationRevision",get(yyjson_arr_get(representations,i),"declaration_ref"),&declaration,e);
        yyjson_val *value=yyjson_doc_get_root(declaration.doc);
        if(status==BC_OK&&(strcmp(text(value,"declaration_status"),"active")||strcmp(text(value,"valid_from"),today)>0||strcmp(text(value,"valid_until"),today)<0))*valid=false;
        bc_json_free(&declaration);
    }return status;
}
BcStatus bc_epd_source_set_store_details(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *id,BcJson *out,char project[37],BcError *e){
    if(!s||!schemas||!fs||!out||!project||!uuid_text(id))return error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT");
    *out=(BcJson){0};BcStatus status=role(s,BC_ROLE_READ,e);BcJson set={0},current={0},review={0},programme={0};
    if(status==BC_OK)status=lookup_set(s,schemas,id,&set,project,e);
    yyjson_val *value=yyjson_doc_get_root(set.doc);
    if(status==BC_OK)status=head(s,schemas,project,"epd_source_set",text(value,"identity_key"),"EpdSourceSet",&current,e);
    if(status==BC_OK&&!current.doc)status=error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_SET_CURRENT_MISSING");
    if(status==BC_OK)status=head(s,schemas,project,"epd_source_set_review",id,"EpdSourceSetReview",&review,e);
    if(status==BC_OK)status=head(s,schemas,project,"epd_programme_status",text(value,"identity_key"),"EpdProgrammeStatus",&programme,e);
    bool evidence_current=false,programme_current=false,dates=false;
    if(status==BC_OK)status=set_access(s,schemas,fs,project,value,&evidence_current,e);
    if(status==BC_OK)status=status_access(s,schemas,fs,project,yyjson_doc_get_root(programme.doc),&programme_current,e);
    if(status==BC_OK)status=prospective_dates(s,schemas,project,value,&dates,e);
    yyjson_val *rv=yyjson_doc_get_root(review.doc),*ps=yyjson_doc_get_root(programme.doc);
    bool available=status==BC_OK&&equal(value,yyjson_doc_get_root(current.doc))&&review.doc&&!strcmp(text(rv,"decision"),"accepted")&&same_pin(get(rv,"source_set_ref"),value)&&programme.doc&&same_pin(get(ps,"source_set_ref"),value)&&!strcmp(text(ps,"status"),"active")&&evidence_current&&programme_current&&dates;
    yyjson_mut_doc *doc=status==BC_OK?yyjson_mut_doc_new(NULL):NULL;yyjson_mut_val *root=doc?yyjson_mut_obj(doc):NULL;
    const char *review_hash=review.doc?text(rv,"content_hash"):text(value,"content_hash"),*programme_hash=programme.doc?text(ps,"content_hash"):text(value,"content_hash");
    char re[68],pe[68];(void)snprintf(re,sizeof(re),"\"%s\"",review_hash);(void)snprintf(pe,sizeof(pe),"\"%s\"",programme_hash);
    bool ok=root&&string(doc,root,"contract_version","epd-source-set-0.1.0")&&copy(doc,root,"source_set",value)&&
        yyjson_mut_obj_add_val(doc,root,"review",review.doc?yyjson_val_mut_copy(doc,rv):yyjson_mut_null(doc))&&
        yyjson_mut_obj_add_val(doc,root,"programme_status",programme.doc?yyjson_val_mut_copy(doc,ps):yyjson_mut_null(doc))&&
        yyjson_mut_obj_add_val(doc,root,"current_source_set_ref",pin(doc,yyjson_doc_get_root(current.doc)))&&
        string(doc,root,"review_etag",re)&&string(doc,root,"programme_etag",pe)&&yyjson_mut_obj_add_bool(doc,root,"available_for_new_numeric_use",available);
    if(status==BC_OK)status=ok?freeze(s->allocator,doc,root,out,e):error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    if(status==BC_OK)status=bc_schema_validate_ex(schemas,"epd_set_rt","SourceSetDetails",yyjson_doc_get_root(out->doc),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    yyjson_mut_doc_free(doc);bc_json_free(&set);bc_json_free(&current);bc_json_free(&review);bc_json_free(&programme);if(status!=BC_OK)bc_json_free(out);return status;
}
BcStatus bc_epd_source_set_details_access(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,yyjson_val *details,char project[37],BcError *e){
    if(!s||!schemas||!fs||!project)return error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT");
    BcStatus status=role(s,BC_ROLE_READ,e);
    if(status==BC_OK)status=bc_schema_validate_ex(schemas,"epd_set_rt","SourceSetDetails",details,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    yyjson_val *set=get(details,"source_set");if(status==BC_OK)(void)snprintf(project,37,"%s",text(set,"project_id"));
    const char *names[]={"source_set","review","programme_status"},*kinds[]={"EpdSourceSet","EpdSourceSetReview","EpdProgrammeStatus"};
    for(size_t i=0;status==BC_OK&&i<3;i++)if(yyjson_is_obj(get(details,names[i]))){
        BcJson stored={0};status=exact(s,schemas,project,kinds[i],get(details,names[i]),&stored,e);
        if(status==BC_OK&&!equal(get(details,names[i]),yyjson_doc_get_root(stored.doc)))status=error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_SET_RECEIPT_INTEGRITY");
        bc_json_free(&stored);
    }
    bool ignored=false;if(status==BC_OK)status=set_access(s,schemas,fs,project,set,&ignored,e);
    if(status==BC_OK)status=status_access(s,schemas,fs,project,get(details,"programme_status"),&ignored,e);
    return status;
}
BcStatus bc_epd_source_set_store_create(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *input,const BcEpdSourceSetMetadata *meta,BcJson *out,BcError *e){
    if(!s||!schemas||!fs||!out||!uuid_text(project)||!meta||!uuid_text(meta->id)||!meta->created_at||!meta->created_by)return error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT");
    *out=(BcJson){0};BcStatus status=role(s,BC_ROLE_EDITOR,e);
    if(status==BC_OK)status=bc_schema_validate(schemas,"epd_set_rt","SourceSetInput",input,e);
    if(status==BC_OK)status=lock_project(s,project,e);
    char identity[37]={0};if(status==BC_OK)status=bc_epd_source_set_identity(s->allocator,get(input,"identity"),identity,e);
    BcJson current={0},created={0};if(status==BC_OK)status=head(s,schemas,project,"epd_source_set",identity,"EpdSourceSet",&current,e);
    if(status==BC_OK&&!same_pin(get(input,"expected_previous_ref"),yyjson_doc_get_root(current.doc)))status=error(e,BC_CONFLICT,"EPD_SOURCE_SET_CAS_FAILED");
    Closure c={0};if(status==BC_OK)status=closure_init(&c,s,schemas,fs,project,e);if(status==BC_OK)status=closure_input(&c,input,e);
    if(status==BC_OK){BcEpdSourceSetSources sources=source_values(&c);status=bc_epd_source_set_build(s->allocator,schemas,&sources,input,meta,&created,e);}
    BcRecordRef next={0};char hash[65];if(status==BC_OK)status=put_record(s,project,"EpdSourceSet",yyjson_doc_get_root(created.doc),&next,hash,e);
    if(status==BC_OK)status=link_closure(&c,&next,e);
    if(status==BC_OK&&current.doc)status=link_value(s,project,&next,"previous_source_set","EpdSourceSet",yyjson_doc_get_root(current.doc),e);
    BcSlot slot={"base","epd_source_set",identity};yyjson_val *cv=yyjson_doc_get_root(current.doc);BcRecordRef old={"base","EpdSourceSet",text(cv,"id"),text(cv,"content_hash"),"record"};
    if(status==BC_OK)status=bc_store_head_cas(s,project,&slot,current.doc?&old:NULL,&next,e);
    char checked_project[37];if(status==BC_OK)status=bc_epd_source_set_store_details(s,schemas,fs,meta->id,out,checked_project,e);
    closure_free(&c);bc_json_free(&current);bc_json_free(&created);return status;
}
BcStatus bc_epd_source_set_store_review(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *id,yyjson_val *input,const char *expected,const BcEpdSourceSetMetadata *meta,BcJson *out,BcError *e){
    if(!s||!schemas||!fs||!out||!uuid_text(id)||!meta||!uuid_text(meta->id)||!meta->created_at||!meta->created_by)return error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT");
    *out=(BcJson){0};BcStatus status=role(s,BC_ROLE_REVIEWER,e);BcJson set={0},current={0},previous={0},created={0};char project[37]={0};
    if(status==BC_OK)status=bc_schema_validate(schemas,"epd_set_rt","SourceSetReviewInput",input,e);
    if(status==BC_OK)status=lookup_set(s,schemas,id,&set,project,e);
    if(status==BC_OK)status=lock_project(s,project,e);
    yyjson_val *value=yyjson_doc_get_root(set.doc);
    if(status==BC_OK)status=head(s,schemas,project,"epd_source_set",text(value,"identity_key"),"EpdSourceSet",&current,e);
    if(status==BC_OK&&(!equal(value,yyjson_doc_get_root(current.doc))||!same_pin(get(input,"expected_source_set_ref"),value)))status=error(e,BC_CONFLICT,"EPD_SOURCE_SET_REVIEW_CAS");
    if(status==BC_OK)status=head(s,schemas,project,"epd_source_set_review",id,"EpdSourceSetReview",&previous,e);
    yyjson_val *pv=yyjson_doc_get_root(previous.doc);const char *actual=previous.doc?text(pv,"content_hash"):text(value,"content_hash");
    if(status==BC_OK&&(!expected||strcmp(expected,actual)))status=error(e,BC_CONFLICT,"EPD_SOURCE_SET_REVIEW_CAS");
    Closure c={0};if(status==BC_OK)status=closure_init(&c,s,schemas,fs,project,e);if(status==BC_OK)status=closure_input(&c,value,e);
    if(status==BC_OK){BcEpdSourceSetSources sources=source_values(&c);status=bc_epd_source_set_review(s->allocator,schemas,&sources,value,input,previous.doc?pv:NULL,meta,&created,e);}
    BcRecordRef next={0};char hash[65];if(status==BC_OK)status=put_record(s,project,"EpdSourceSetReview",yyjson_doc_get_root(created.doc),&next,hash,e);
    if(status==BC_OK)status=link_value(s,project,&next,"source_set","EpdSourceSet",value,e);
    if(status==BC_OK)status=link_closure(&c,&next,e);
    if(status==BC_OK&&previous.doc)status=link_value(s,project,&next,"previous_review","EpdSourceSetReview",pv,e);
    BcSlot slot={"base","epd_source_set_review",id};BcRecordRef old={"base","EpdSourceSetReview",text(pv,"id"),text(pv,"content_hash"),"record"};
    if(status==BC_OK)status=bc_store_head_cas(s,project,&slot,previous.doc?&old:NULL,&next,e);
    char checked[37];if(status==BC_OK)status=bc_epd_source_set_store_details(s,schemas,fs,id,out,checked,e);
    closure_free(&c);bc_json_free(&set);bc_json_free(&current);bc_json_free(&previous);bc_json_free(&created);return status;
}
static bool time_after(const char *a,const char *b){
    if(strlen(a)<20||strlen(b)<20||a[strlen(a)-1]!='Z'||b[strlen(b)-1]!='Z')return true;
    int order=memcmp(a,b,19);if(order)return order>0;
    size_t an=a[19]=='.'?strlen(a)-21:0,bn=b[19]=='.'?strlen(b)-21:0;
    for(size_t i=0;i<(an>bn?an:bn);i++){char x=i<an?a[20+i]:'0',y=i<bn?b[20+i]:'0';if(x!=y)return x>y;}return false;
}
static bool evidence_review_valid(Closure *c,yyjson_val *proof,yyjson_val *review){
    return review&&!strcmp(text(review,"decision"),"accepted")&&!strcmp(text(review,"subject_type"),"evidence_anchor")&&
        !strcmp(text(review,"approval_scope"),"evidence_anchor")&&same_pin(get(review,"subject_revision"),proof)&&
        equal(get(review,"subject_content_hash"),get(proof,"content_hash"))&&equal(get(review,"interpreted_value_hash"),get(proof,"content_hash"))&&
        yyjson_arr_size(get(review,"dependency_hashes"))==1&&equal(yyjson_arr_get(get(review,"dependency_hashes"),0),get(proof,"source_content_hash"))&&
        !strcmp(text(proof,"workspace_id"),c->store->workspace);
}
static BcStatus evidence_review_refs(Closure *c,yyjson_val *proofs,yyjson_mut_doc *doc,yyjson_mut_val *out,BcError *e){
    BcStatus status=BC_OK;
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(proofs);i++){
        yyjson_val *wanted=yyjson_arr_get(proofs,i),*proof=NULL,*review=NULL;
        status=add(c,"Evidence",wanted,&proof,e);
        for(size_t j=0;j<c->count;j++)if(!strcmp(c->records[j].definition,"ReviewDecision")&&!strcmp(text(c->records[j].value,"subject_id"),text(proof,"id")))review=c->records[j].value;
        if(status==BC_OK&&!evidence_review_valid(c,proof,review))status=error(e,BC_CONFLICT,"EPD_PROGRAMME_EVIDENCE_REVIEW_REQUIRED");
        char hash[65];if(status==BC_OK)status=bc_canonical_digest(c->store->allocator,BC_CANONICAL_BASE,review,"record",hash,e);
        yyjson_mut_val *ref=doc?yyjson_mut_obj(doc):NULL;
        if(status==BC_OK&&(!ref||!string(doc,ref,"id",text(review,"id"))||!string(doc,ref,"content_hash",hash)||!yyjson_mut_arr_append(out,ref)))status=error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    }return status;
}
BcStatus bc_epd_programme_status_store(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *id,yyjson_val *input,const char *expected,const BcEpdSourceSetMetadata *meta,BcJson *out,BcError *e){
    if(!s||!schemas||!fs||!out||!uuid_text(id)||!meta||!uuid_text(meta->id)||!meta->created_at||!meta->created_by)return error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_ARGUMENT");
    *out=(BcJson){0};BcStatus status=role(s,BC_ROLE_REVIEWER,e);BcJson set={0},current={0},previous={0},created={0};char project[37]={0};
    if(status==BC_OK)status=bc_schema_validate(schemas,"epd_set_rt","ProgrammeStatusInput",input,e);
    if(status==BC_OK)status=lookup_set(s,schemas,id,&set,project,e);
    if(status==BC_OK)status=lock_project(s,project,e);
    yyjson_val *value=yyjson_doc_get_root(set.doc);
    if(status==BC_OK)status=head(s,schemas,project,"epd_source_set",text(value,"identity_key"),"EpdSourceSet",&current,e);
    if(status==BC_OK&&(!equal(value,yyjson_doc_get_root(current.doc))||!same_pin(get(input,"expected_source_set_ref"),value)))status=error(e,BC_CONFLICT,"EPD_SOURCE_SET_PROGRAMME_CAS");
    if(status==BC_OK)status=head(s,schemas,project,"epd_programme_status",text(value,"identity_key"),"EpdProgrammeStatus",&previous,e);
    yyjson_val *pv=yyjson_doc_get_root(previous.doc);const char *actual=previous.doc?text(pv,"content_hash"):text(value,"content_hash");
    if(status==BC_OK&&(!expected||strcmp(expected,actual)||!same_pin(get(input,"expected_previous_ref"),pv)))status=error(e,BC_CONFLICT,"EPD_SOURCE_SET_PROGRAMME_CAS");
    if(status==BC_OK&&time_after(text(input,"checked_at"),meta->created_at))status=error(e,BC_INVALID_INPUT,"EPD_PROGRAMME_CHECK_IN_FUTURE");
    if(status==BC_OK&&previous.doc&&time_after(text(pv,"checked_at"),text(input,"checked_at")))status=error(e,BC_CONFLICT,"EPD_PROGRAMME_CHECK_STALE");
    Closure c={0};if(status==BC_OK)status=closure_init(&c,s,schemas,fs,project,e);yyjson_val *proofs=get(input,"evidence_refs");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(proofs);i++)status=evidence(&c,yyjson_arr_get(proofs,i),e);
    /* The role-gated assertion must cite this programme document, rather than
     * treating a future expiry date or an unrelated source review as status. */
    for(size_t i=0;status==BC_OK&&i<c.count;i++)if(!strcmp(c.records[i].definition,"Evidence")){
        yyjson_val *proof=c.records[i].value;const char *document=text(get(value,"identity"),"program_document_id"),*uri=text(input,"programme_uri");
        bool doc=strstr(text(proof,"source_text"),document)||strstr(text(proof,"supported_claim"),document);
        bool authority=strstr(text(proof,"supported_claim"),uri)||(!strcmp(text(get(proof,"locator"),"kind"),"web_excerpt")&&!strcmp(text(get(proof,"locator"),"url"),uri));
        if(!doc||!authority)status=error(e,BC_INVALID_INPUT,"EPD_PROGRAMME_AUTHORITY_EVIDENCE_BINDING");
    }
    yyjson_mut_doc *doc=status==BC_OK?yyjson_mut_doc_new(NULL):NULL;yyjson_mut_val *root=doc?yyjson_mut_obj(doc):NULL,*refs=doc?yyjson_mut_arr(doc):NULL;
    if(status==BC_OK)status=evidence_review_refs(&c,proofs,doc,refs,e);
    bool ok=root&&refs&&string(doc,root,"id",meta->id)&&string(doc,root,"workspace_id",s->workspace)&&string(doc,root,"project_id",project)&&
        string(doc,root,"created_at",meta->created_at)&&string(doc,root,"created_by",s->subject)&&
        copy(doc,root,"identity",get(value,"identity"))&&copy(doc,root,"identity_key",get(value,"identity_key"))&&
        yyjson_mut_obj_add_val(doc,root,"source_set_ref",pin(doc,value))&&yyjson_mut_obj_add_val(doc,root,"previous_ref",pin(doc,pv))&&
        yyjson_mut_obj_add_val(doc,root,"evidence_review_refs",refs);
    const char *fields[]={"status","checked_at","authority_basis","programme_uri","evidence_refs","reason"};for(size_t i=0;ok&&i<6;i++)ok=copy(doc,root,fields[i],get(input,fields[i]));
    BcJson temporary={0};char hash[65];if(status==BC_OK)status=ok?freeze(s->allocator,doc,root,&temporary,e):error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    if(status==BC_OK)status=bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(temporary.doc),"record",hash,e);
    if(status==BC_OK&&!string(doc,root,"content_hash",hash))status=error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    bc_json_free(&temporary);if(status==BC_OK)status=freeze(s->allocator,doc,root,&created,e);
    if(status==BC_OK)status=bc_schema_validate(schemas,"epd_set_rt","ProgrammeStatus",yyjson_doc_get_root(created.doc),e);
    BcRecordRef next={0};char stored_hash[65];if(status==BC_OK)status=put_record(s,project,"EpdProgrammeStatus",yyjson_doc_get_root(created.doc),&next,stored_hash,e);
    if(status==BC_OK)status=link_value(s,project,&next,"source_set","EpdSourceSet",value,e);
    if(status==BC_OK)status=link_closure(&c,&next,e);
    if(status==BC_OK&&previous.doc)status=link_value(s,project,&next,"previous_status","EpdProgrammeStatus",pv,e);
    BcSlot slot={"base","epd_programme_status",text(value,"identity_key")};BcRecordRef old={"base","EpdProgrammeStatus",text(pv,"id"),text(pv,"content_hash"),"record"};
    if(status==BC_OK)status=bc_store_head_cas(s,project,&slot,previous.doc?&old:NULL,&next,e);
    char checked[37];if(status==BC_OK)status=bc_epd_source_set_store_details(s,schemas,fs,id,out,checked,e);
    yyjson_mut_doc_free(doc);bc_json_free(&set);bc_json_free(&current);bc_json_free(&previous);bc_json_free(&created);closure_free(&c);return status;
}
BcStatus bc_epd_source_set_store_list(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,size_t limit,const char *cursor,BcJson *out,BcError *e){
    if(!s||!schemas||!fs||!out||!uuid_text(project)||!limit||limit>50||(cursor&&!uuid_text(cursor)))return error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_PAGE_ARGUMENT");
    *out=(BcJson){0};BcStatus status=role(s,BC_ROLE_READ,e);char count[24];(void)snprintf(count,sizeof(count),"%zu",limit+1);
    const char *p[]={s->workspace,project,cursor,count};PGresult *rows=NULL;
    if(status==BC_OK)status=query(s,"SELECT record_id::text FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND slot_kind='epd_source_set' AND record_kind='EpdSourceSet' AND($3::uuid IS NULL OR record_id>$3::uuid) ORDER BY record_id LIMIT $4::int FOR SHARE",4,p,&rows,e);
    yyjson_mut_doc *doc=status==BC_OK?yyjson_mut_doc_new(NULL):NULL;yyjson_mut_val *root=doc?yyjson_mut_obj(doc):NULL,*items=doc?yyjson_mut_arr(doc):NULL;
    bool ok=root&&items;int total=status==BC_OK?PQntuples(rows):0;size_t used=0;
    for(int i=0;status==BC_OK&&ok&&i<total&&used<limit;i++,used++){
        BcJson details={0};char scope[37];status=bc_epd_source_set_store_details(s,schemas,fs,PQgetvalue(rows,i,0),&details,scope,e);
        if(status==BC_OK&&strcmp(scope,project))status=error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_SET_SCOPE");
        if(status==BC_OK)ok=yyjson_mut_arr_append(items,yyjson_val_mut_copy(doc,yyjson_doc_get_root(details.doc)));
        bc_json_free(&details);
    }
    yyjson_mut_val *next=doc?((size_t)total>limit?yyjson_mut_strcpy(doc,PQgetvalue(rows,(int)limit-1,0)):yyjson_mut_null(doc)):NULL;
    ok=ok&&next&&yyjson_mut_obj_add_val(doc,root,"items",items)&&yyjson_mut_obj_add_val(doc,root,"next_cursor",next);
    if(status==BC_OK)status=ok?freeze(s->allocator,doc,root,out,e):error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    if(status==BC_OK)status=bc_schema_validate_ex(schemas,"epd_set_rt","SourceSetPage",yyjson_doc_get_root(out->doc),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    PQclear(rows);yyjson_mut_doc_free(doc);if(status!=BC_OK)bc_json_free(out);return status;
}
BcStatus bc_epd_source_set_facts(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *declarations,BcJson *out,BcError *e){
    if(!s||!schemas||!fs||!out||!uuid_text(project)||(declarations&&(!yyjson_is_arr(declarations)||yyjson_arr_size(declarations)>20000)))return error(e,BC_INVALID_INPUT,"EPD_SOURCE_SET_FACTS_ARGUMENT");
    *out=(BcJson){0};BcStatus status=role(s,BC_ROLE_READ,e);char (*identities)[37]=NULL;size_t count=yyjson_arr_size(declarations);
    if(status==BC_OK&&count){identities=bc_alloc(s->allocator,count*sizeof(*identities));if(!identities)status=error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");}
    for(size_t i=0;status==BC_OK&&i<count;i++){
        yyjson_val *declaration=yyjson_arr_get(declarations,i);status=bc_schema_validate(schemas,"base","DeclarationRevision",declaration,e);
        yyjson_mut_doc *d=status==BC_OK?yyjson_mut_doc_new(NULL):NULL;yyjson_mut_val *identity=d?yyjson_mut_obj(d):NULL;
        const char *fields[]={"program_operator_namespace","program_document_id","version"};bool ok=identity!=NULL;
        for(size_t j=0;ok&&j<3;j++)ok=copy(d,identity,fields[j],get(declaration,fields[j]));
        BcJson frozen={0};if(status==BC_OK)status=ok?freeze(s->allocator,d,identity,&frozen,e):error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
        if(status==BC_OK)status=bc_epd_source_set_identity(s->allocator,yyjson_doc_get_root(frozen.doc),identities[i],e);
        bc_json_free(&frozen);yyjson_mut_doc_free(d);
    }
    const char *p[]={s->workspace,project};PGresult *rows=NULL;
    if(status==BC_OK)status=query(s,"SELECT slot_id::text,record_id::text FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND slot_kind='epd_source_set' AND record_kind='EpdSourceSet' ORDER BY slot_id LIMIT 513 FOR SHARE",2,p,&rows,e);
    if(status==BC_OK&&PQntuples(rows)>512)status=error(e,BC_RESOURCE_LIMIT,"EPD_SOURCE_SET_FACTS_LIMIT");
    yyjson_mut_doc *doc=status==BC_OK?yyjson_mut_doc_new(NULL):NULL;yyjson_mut_val *items=doc?yyjson_mut_arr(doc):NULL;bool ok=items!=NULL;
    for(int i=0;status==BC_OK&&ok&&i<PQntuples(rows);i++){
        bool selected=declarations==NULL;
        for(size_t j=0;!selected&&j<count;j++)if(!strcmp(identities[j],PQgetvalue(rows,i,0)))selected=true;
        if(!selected)continue;
        BcJson details={0};char scope[37];status=bc_epd_source_set_store_details(s,schemas,fs,PQgetvalue(rows,i,1),&details,scope,e);
        if(status==BC_OK&&strcmp(scope,project))status=error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_SET_SCOPE");
        if(status==BC_OK)ok=yyjson_mut_arr_append(items,yyjson_val_mut_copy(doc,yyjson_doc_get_root(details.doc)));
        bc_json_free(&details);
    }
    if(status==BC_OK)status=ok?freeze(s->allocator,doc,items,out,e):error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    bc_free(s->allocator,identities);PQclear(rows);yyjson_mut_doc_free(doc);if(status!=BC_OK)bc_json_free(out);return status;
}
static BcStatus capture_validate(BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *capture,BcError *e){
    const char *fields[]={"id","workspace_id","project_id","created_at","created_by","capture_version","declaration_refs","facts","content_hash"};
    if(!yyjson_is_obj(capture)||yyjson_obj_size(capture)!=9)return error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_CAPTURE_SHAPE");
    for(size_t i=0;i<9;i++)if(!get(capture,fields[i]))return error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_CAPTURE_SHAPE");
    if(!uuid_text(text(capture,"id"))||strcmp(text(capture,"workspace_id"),s->workspace)||strcmp(text(capture,"project_id"),project)||strcmp(text(capture,"capture_version"),"epd-source-capture-1")||!yyjson_is_arr(get(capture,"facts"))||yyjson_arr_size(get(capture,"facts"))>512||!yyjson_is_arr(get(capture,"declaration_refs"))||yyjson_arr_size(get(capture,"declaration_refs"))>20000)return error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_CAPTURE_SCOPE");
    BcStatus status=validate(s,schemas,"EpdSourceCapture",capture,NULL,e);
    if(status==BC_OK)status=bc_schema_validate(schemas,"base","UtcTimestamp",get(capture,"created_at"),e);
    yyjson_val *refs=get(capture,"declaration_refs"),*facts=get(capture,"facts");
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(refs);i++)status=bc_schema_validate(schemas,"base","RevisionRef",yyjson_arr_get(refs,i),e);
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(facts);i++)status=bc_schema_validate_ex(schemas,"epd_set_rt","SourceSetDetails",yyjson_arr_get(facts,i),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    return status;
}
BcStatus bc_epd_source_capture_check(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *capture,BcError *e){
    if(!s||!schemas||!fs||!uuid_text(project))return error(e,BC_INVALID_INPUT,"EPD_SOURCE_CAPTURE_ARGUMENT");
    BcStatus status=role(s,BC_ROLE_READ,e);if(status==BC_OK)status=capture_validate(s,schemas,project,capture,e);
    yyjson_mut_doc *doc=status==BC_OK?yyjson_mut_doc_new(NULL):NULL;yyjson_mut_val *values=doc?yyjson_mut_arr(doc):NULL;bool ok=values!=NULL;
    yyjson_val *refs=get(capture,"declaration_refs");
    for(size_t i=0;status==BC_OK&&ok&&i<yyjson_arr_size(refs);i++){
        BcJson declaration={0};status=exact(s,schemas,project,"DeclarationRevision",yyjson_arr_get(refs,i),&declaration,e);
        if(status==BC_OK)ok=yyjson_mut_arr_append(values,yyjson_val_mut_copy(doc,yyjson_doc_get_root(declaration.doc)));
        bc_json_free(&declaration);
    }
    BcJson declarations={0},current={0};if(status==BC_OK)status=ok?freeze(s->allocator,doc,values,&declarations,e):error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    if(status==BC_OK)status=bc_epd_source_set_facts(s,schemas,fs,project,yyjson_doc_get_root(declarations.doc),&current,e);
    if(status==BC_OK&&!equal(get(capture,"facts"),yyjson_doc_get_root(current.doc)))status=error(e,BC_CONFLICT,"EPD_SOURCE_CAPTURE_CHANGED");
    bc_json_free(&declarations);bc_json_free(&current);yyjson_mut_doc_free(doc);return status;
}
BcStatus bc_epd_source_capture_store(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,yyjson_val *declarations,yyjson_val *facts,const BcEpdSourceSetMetadata *meta,BcJson *out,BcError *e){
    if(!s||!schemas||!fs||!out||!uuid_text(project)||!meta||!uuid_text(meta->id)||!meta->created_at||!meta->created_by||!yyjson_is_arr(declarations)||yyjson_arr_size(declarations)>20000||!yyjson_is_arr(facts)||yyjson_arr_size(facts)>512)return error(e,BC_INVALID_INPUT,"EPD_SOURCE_CAPTURE_ARGUMENT");
    *out=(BcJson){0};BcStatus status=role(s,BC_ROLE_EDITOR,e);if(status==BC_OK)status=lock_project(s,project,e);
    yyjson_mut_doc *doc=status==BC_OK?yyjson_mut_doc_new(NULL):NULL;yyjson_mut_val *root=doc?yyjson_mut_obj(doc):NULL,*refs=doc?yyjson_mut_arr(doc):NULL;
    bool ok=root&&refs&&string(doc,root,"id",meta->id)&&string(doc,root,"workspace_id",s->workspace)&&string(doc,root,"project_id",project)&&string(doc,root,"created_at",meta->created_at)&&string(doc,root,"created_by",s->subject)&&string(doc,root,"capture_version","epd-source-capture-1")&&copy(doc,root,"facts",facts)&&yyjson_mut_obj_add_val(doc,root,"declaration_refs",refs);
    for(size_t i=0;status==BC_OK&&ok&&i<yyjson_arr_size(declarations);i++){
        yyjson_val *value=yyjson_arr_get(declarations,i);status=bc_schema_validate(schemas,"base","DeclarationRevision",value,e);bool duplicate=false;
        for(size_t j=0;j<i;j++)if(equal(get(yyjson_arr_get(declarations,j),"id"),get(value,"id")))duplicate=true;
        if(!duplicate&&status==BC_OK)ok=yyjson_mut_arr_append(refs,pin(doc,value));
    }
    BcJson unsealed={0};if(status==BC_OK)status=ok?freeze(s->allocator,doc,root,&unsealed,e):error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    char digest[65];if(status==BC_OK)status=bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(unsealed.doc),"record",digest,e);
    if(status==BC_OK&&!string(doc,root,"content_hash",digest))status=error(e,BC_OUT_OF_MEMORY,"EPD_SOURCE_SET_MEMORY");
    if(status==BC_OK)status=freeze(s->allocator,doc,root,out,e);
    if(status==BC_OK)status=bc_epd_source_capture_check(s,schemas,fs,project,yyjson_doc_get_root(out->doc),e);
    BcRecordRef owner={0};char hash[65];if(status==BC_OK)status=put_record(s,project,"EpdSourceCapture",yyjson_doc_get_root(out->doc),&owner,hash,e);
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(declarations);i++)status=link_value(s,project,&owner,"declaration","DeclarationRevision",yyjson_arr_get(declarations,i),e);
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(facts);i++){
        yyjson_val *fact=yyjson_arr_get(facts,i);const char *names[]={"source_set","review","programme_status"},*kinds[]={"EpdSourceSet","EpdSourceSetReview","EpdProgrammeStatus"};
        for(size_t j=0;status==BC_OK&&j<3;j++)if(yyjson_is_obj(get(fact,names[j])))status=link_value(s,project,&owner,names[j],kinds[j],get(fact,names[j]),e);
    }
    bc_json_free(&unsealed);yyjson_mut_doc_free(doc);if(status!=BC_OK)bc_json_free(out);return status;
}
BcStatus bc_epd_source_capture_link(BcStore *s,const char *project,const BcRecordRef *owner,yyjson_val *capture,BcError *e){
    if(!s||!uuid_text(project)||!owner||!yyjson_is_obj(capture))return error(e,BC_INVALID_INPUT,"EPD_SOURCE_CAPTURE_ARGUMENT");
    return link_value(s,project,owner,"epd_source_capture","EpdSourceCapture",capture,e);
}
BcStatus bc_epd_source_capture_read(BcStore *s,BcSchemaRegistry *schemas,BcArtifactStore *fs,const char *project,const BcRecordRef *owner,BcJson *out,bool *found,BcError *e){
    if(!s||!schemas||!fs||!out||!found||!uuid_text(project)||!owner)return error(e,BC_INVALID_INPUT,"EPD_SOURCE_CAPTURE_ARGUMENT");
    *out=(BcJson){0};*found=false;BcStatus status=role(s,BC_ROLE_READ,e);PGresult *rows=NULL;
    const char *p[]={s->workspace,project,owner->namespace_name,owner->kind,owner->id,owner->hash};
    if(status==BC_OK)status=query(s,"SELECT r.raw_bytes,r.content_hash FROM carbon.record_edges e JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,e.target_id,e.target_hash) WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid AND e.source_namespace=$3 AND e.source_kind=$4 AND e.source_id=$5::uuid AND e.source_hash=$6 AND e.relation='epd_source_capture' AND r.namespace='base' AND r.kind='EpdSourceCapture' LIMIT 2",6,p,&rows,e);
    if(status==BC_OK&&PQntuples(rows)>1)status=error(e,BC_STORAGE_FAILURE,"EPD_SOURCE_CAPTURE_AMBIGUOUS");
    if(status==BC_OK&&PQntuples(rows)==1){status=bytea(s,rows,0,0,out,e);if(status==BC_OK)status=validate(s,schemas,"EpdSourceCapture",yyjson_doc_get_root(out->doc),PQgetvalue(rows,0,1),e);if(status==BC_OK)status=capture_validate(s,schemas,project,yyjson_doc_get_root(out->doc),e);*found=status==BC_OK;}
    yyjson_val *facts=get(yyjson_doc_get_root(out->doc),"facts");
    /* Historical readers retain their captured decisions. They recheck access
     * to both old sets and old programme evidence without substituting heads. */
    for(size_t i=0;status==BC_OK&&i<yyjson_arr_size(facts);i++){
        yyjson_val *fact=yyjson_arr_get(facts,i);bool ignored=false;
        status=set_access(s,schemas,fs,project,get(fact,"source_set"),&ignored,e);
        if(status==BC_OK)status=status_access(s,schemas,fs,project,get(fact,"programme_status"),&ignored,e);
    }
    PQclear(rows);if(status!=BC_OK){bc_json_free(out);*found=false;}return status;
}
