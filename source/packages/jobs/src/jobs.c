#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void bc_jobs_response_free(BcJobsResponse *out) {
    if(out){bc_json_free(&out->body);bc_string_free(&out->event_stream);memset(out,0,sizeof(*out));}
}
static bool terminal(const char *state) {return !strcmp(state,"succeeded")||!strcmp(state,"failed")||!strcmp(state,"cancelled");}
static BcStatus job_target(BcStore *s,const char *id,char project[37],char state[16],BcError *e) {
    if(!jobs_id(id))return jobs_error(e,BC_INVALID_INPUT,"JOB_ID_INVALID");
    const char *p[]={s->workspace,id};PGresult *r=NULL;
    BcStatus status=jobs_sql(s,"SELECT project_id::text,status FROM carbon.jobs WHERE workspace_id=$1::uuid "
        "AND id=$2::uuid ORDER BY project_id LIMIT 2",2,p,NULL,NULL,&r,e);
    if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,PQntuples(r)?BC_CONFLICT:BC_INVALID_INPUT,PQntuples(r)?"JOB_ID_AMBIGUOUS":"JOB_NOT_FOUND");
    if(status==BC_OK){memcpy(project,PQgetvalue(r,0,0),37);size_t n=(size_t)PQgetlength(r,0,1);if(n>=16)status=jobs_error(e,BC_STORAGE_FAILURE,"JOB_STORED_STATE");else memcpy(state,PQgetvalue(r,0,1),n+1);}
    PQclear(r);return status;
}
static BcStatus read_job(BcStore *s,BcSchemaRegistry *schemas,const char *project,const char *id,BcJobsResponse *out,BcError *e) {
    const char *p[]={s->workspace,project,id};PGresult *r=NULL;
    const char *sql=
        "SELECT jsonb_strip_nulls(jsonb_build_object("
        "'id',j.id::text,'workspace_id',j.workspace_id::text,'project_id',j.project_id::text,"
        "'created_at',to_char(j.created_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"'),"
        "'created_by',j.actor_sub,'operation',CASE WHEN j.kind='quantity_prepare' THEN 'import_prepare' "
        "WHEN j.kind='quantity_commit' THEN 'import_commit' WHEN j.kind='whole_life_import_prepare' THEN 'import_prepare' WHEN j.kind='whole_life_calculation' THEN 'calculation' ELSE j.kind END,'state',j.status,"
        "'input_hash',j.input_hash,'idempotency_key',j.idempotency_key,"
        "'attempts',coalesce((SELECT jsonb_agg(jsonb_strip_nulls(jsonb_build_object("
        "'attempt',a.attempt,'worker_id',a.owner::text,'fencing_token',a.generation,"
        "'lease_expires_at',to_char(a.lease_until AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"'),"
        "'heartbeat_at',to_char(a.heartbeat_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"'),"
        "'started_at',to_char(a.started_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"'),"
        "'ended_at',to_char(a.ended_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"'),"
        "'error_class',a.error_class,'provider_usage','[]'::jsonb)) ORDER BY a.generation) "
        "FROM carbon.job_attempts a WHERE (a.workspace_id,a.project_id,a.job_id)=(j.workspace_id,j.project_id,j.id)),'[]'::jsonb),"
        "'progress',jsonb_strip_nulls(jsonb_build_object('stage',j.progress_stage,'completed_units',j.completed_units,'total_units',j.total_units)),"
        "'result',CASE WHEN j.status='succeeded' THEN convert_from(j.result,'UTF8')::jsonb ELSE NULL END,"
        "'failure',CASE WHEN j.status='failed' THEN jsonb_build_object('type','urn:building-carbon:job-failure',"
        "'title','Naloga ni uspela','status',422,'code',coalesce(j.error_code,'JOB_FAILED'),"
        "'detail','Naloga se ni varno zaključila.','request_id',j.id::text,'data_path','',"
        "'allowed_next_action','Preglej stanje in pripravi nov zahtevek.') ELSE NULL END,"
        "'cancel_requested_at',to_char(j.cancel_requested_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"'),"
        "'updated_at',to_char(j.updated_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"')))::text "
        "FROM carbon.jobs j WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid";
    BcStatus status=jobs_sql(s,sql,3,p,NULL,NULL,&r,e);
    if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_INVALID_INPUT,"JOB_NOT_FOUND");
    if(status==BC_OK)status=bc_json_parse(s->allocator,PQgetvalue(r,0,0),(size_t)PQgetlength(r,0,0),NULL,&out->body,e);
    PQclear(r);
    if(status==BC_OK)status=bc_schema_validate(schemas,"base","Job",yyjson_doc_get_root(out->body.doc),e);
    BcString bytes={0};
    if(status==BC_OK)status=bc_canonical_encode(s->allocator,BC_CANONICAL_JSON,yyjson_doc_get_root(out->body.doc),"",&bytes,e);
    if(status==BC_OK)status=bc_sha256(bytes.data,bytes.len,out->etag,e);
    bc_string_free(&bytes);if(status==BC_OK)out->status=200;return status;
}
static BcStatus cancel_job(BcStore *s,BcSchemaRegistry *schemas,const BcJobsRequest *request,
    const char *project,const char *state,BcJobsResponse *out,BcError *e) {
    if(s->role!=BC_ROLE_EDITOR)return jobs_error(e,BC_INVALID_INPUT,"DB_EDITOR_REQUIRED");
    if(!request->idempotency_key || !*request->idempotency_key || strlen(request->idempotency_key)>200)return jobs_error(e,BC_INVALID_INPUT,"IDEMPOTENCY_KEY_REQUIRED");
    BcStatus status=bc_schema_validate(schemas,"base","CancelRequest",request->body,e);if(status!=BC_OK)return status;
    yyjson_mut_doc *d=jobs_document(s->allocator);if(!d)return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_val *root=yyjson_mut_obj(d);BcJson frozen={0};BcString bytes={0},saved={0};char hash[65];
    bool ok=root && jobs_string(d,root,"job_id",request->job_id) && jobs_copy(d,root,"body",request->body);
    status=ok?jobs_freeze(s->allocator,d,root,16u*1024u*1024u,&frozen,e):jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=bc_canonical_encode(s->allocator,BC_CANONICAL_JSON,yyjson_doc_get_root(frozen.doc),"",&bytes,e);
    if(status==BC_OK)status=bc_sha256(bytes.data,bytes.len,hash,e);
    bool replayed=false;int code=0;
    if(status==BC_OK)status=bc_store_idempotency(s,"cancelJob",request->job_id,request->idempotency_key,hash,&replayed,&code,&saved,e);
    if(status==BC_OK && replayed) {
        status=bc_json_parse(s->allocator,saved.data,saved.len,NULL,&out->body,e);out->status=(unsigned)code;
        if(status==BC_OK) {
            root=yyjson_val_mut_copy(d,yyjson_doc_get_root(out->body.doc));
            if(!root || !yyjson_mut_obj_put(root,yyjson_mut_str(d,"replayed"),yyjson_mut_bool(d,true)))status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
            else {bc_json_free(&out->body);status=jobs_freeze(s->allocator,d,root,65536,&out->body,e);}
        }
        goto done;
    }
    if(status==BC_OK && terminal(state))status=jobs_error(e,BC_CONFLICT,"JOB_TERMINAL");
    if(status==BC_OK) {
        const char *p[]={s->workspace,project,request->job_id};PGresult *r=NULL;
        status=jobs_sql(s,"UPDATE carbon.jobs SET cancel_requested_at=clock_timestamp() "
            "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND status IN ('queued','running')",3,p,NULL,NULL,&r,e);
        PQclear(r);
    }
    if(status==BC_OK)status=bc_store_job_cancel(s,project,request->job_id,e);
    if(status==BC_OK) {
        const char *p[]={s->workspace,s->issuer,s->subject,project,request->job_id,hash};PGresult *r=NULL;
        status=jobs_sql(s,"INSERT INTO carbon.audit_events(workspace_id,actor_iss,actor_sub,project_id,operation,target_id,content_hash) "
            "VALUES($1::uuid,$2,$3,$4::uuid,'cancelJob',$5,$6)",6,p,NULL,NULL,&r,e);PQclear(r);
    }
    if(status==BC_OK) {
        root=yyjson_mut_obj(d);char url[128],events[128];
        (void)snprintf(url,sizeof(url),"/api/v1/jobs/%s",request->job_id);(void)snprintf(events,sizeof(events),"/api/v1/jobs/%s/events",request->job_id);
        ok=root && jobs_string(d,root,"job_id",request->job_id) && jobs_string(d,root,"state","cancel_requested") && jobs_string(d,root,"job_url",url) &&
            jobs_string(d,root,"events_url",events) && yyjson_mut_obj_add_bool(d,root,"replayed",false);
        if(ok)status=jobs_freeze(s->allocator,d,root,65536,&out->body,e);else status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(status==BC_OK)status=bc_schema_validate(schemas,"base","CancellationAccepted",yyjson_doc_get_root(out->body.doc),e);
        bc_string_free(&bytes);
        if(status==BC_OK)status=jobs_bytes(s->allocator,yyjson_doc_get_root(out->body.doc),&bytes,e);
        if(status==BC_OK)status=bc_store_idempotency_finish(s,"cancelJob",request->job_id,request->idempotency_key,hash,202,(BcStringView){bytes.data,bytes.len},e);
        if(status==BC_OK){out->status=202;memcpy(out->location,url,strlen(url)+1);}
    }
done:
    if(status==BC_OK)(void)snprintf(out->location,sizeof(out->location),"/api/v1/jobs/%s",request->job_id);
    bc_string_free(&bytes);bc_string_free(&saved);bc_json_free(&frozen);yyjson_mut_doc_free(d);return status;
}
static BcStatus cursor_number(const char *value,int64_t *out,BcError *e) {
    *out=0;if(!value)return BC_OK;
    size_t n=strlen(value);uint64_t number=0;if(!n||n>19)return jobs_error(e,BC_CONFLICT,"EVENT_CURSOR_EXPIRED");
    for(size_t i=0;i<n;++i){if(value[i]<'0'||value[i]>'9'||number>((uint64_t)INT64_MAX-(uint64_t)(value[i]-'0'))/10)return jobs_error(e,BC_CONFLICT,"EVENT_CURSOR_EXPIRED");number=number*10+(uint64_t)(value[i]-'0');}
    if(!number)return jobs_error(e,BC_CONFLICT,"EVENT_CURSOR_EXPIRED");
    *out=(int64_t)number;return BC_OK;
}
static BcStatus events(BcStore *s,BcSchemaRegistry *schemas,const BcJobsRequest *request,
    const char *project,const char *state,BcJobsResponse *out,BcError *e) {
    int64_t after=0;BcStatus status=cursor_number(request->last_event_id,&after,e);if(status!=BC_OK)return status;
    size_t limit=request->event_limit?request->event_limit:100;if(limit>100)return jobs_error(e,BC_INVALID_INPUT,"EVENT_LIMIT");
    char cursor[24],count[8];(void)snprintf(cursor,sizeof(cursor),"%" PRId64,after);(void)snprintf(count,sizeof(count),"%zu",limit+1);
    const char *p[]={s->workspace,project,request->job_id,cursor,count};PGresult *r=NULL;
    if(after) {
        status=jobs_sql(s,"SELECT 1 FROM carbon.job_events WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND job_id=$3::uuid AND sequence=$4::bigint",4,p,NULL,NULL,&r,e);
        if(status==BC_OK && PQntuples(r)!=1)status=jobs_error(e,BC_CONFLICT,"EVENT_CURSOR_EXPIRED");
        PQclear(r);r=NULL;
        if(status!=BC_OK)return status;
    }
    status=jobs_sql(s,"SELECT sequence::text,kind,data,to_char(created_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS.US\"Z\"') "
        "FROM carbon.job_events e WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND job_id=$3::uuid AND sequence>$4::bigint ORDER BY e.sequence LIMIT $5::integer",5,p,NULL,NULL,&r,e);
    if(status!=BC_OK)return status;
    size_t capacity=256u*1024u,length=0;char *stream=bc_alloc(s->allocator,capacity);
    if(!stream){PQclear(r);return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");}
    size_t included=0;bool saw_terminal=false;
    for(int row=0;row<PQntuples(r) && included<limit && status==BC_OK;++row) {
        const char *sequence=PQgetvalue(r,row,0),*kind=PQgetvalue(r,row,1);
        const char *event_state=!strcmp(kind,"progress")?"running":kind;
        const char *type=terminal(event_state)?"terminal":!strcmp(kind,"progress")?"progress":"state_changed";
        yyjson_mut_doc *d=jobs_document(s->allocator);if(!d){status=jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");break;}
        yyjson_mut_val *v=yyjson_mut_obj(d);BcJson event={0},data={0};BcString payload={0},raw={0};
        bool ok=v && jobs_string(d,v,"event_id",sequence) && jobs_string(d,v,"job_id",request->job_id) &&
            yyjson_mut_obj_add_uint(d,v,"sequence",(uint64_t)strtoull(sequence,NULL,10)) && jobs_string(d,v,"occurred_at",PQgetvalue(r,row,3)) &&
            jobs_string(d,v,"type",type) && jobs_string(d,v,"state",event_state);
        if(!strcmp(kind,"progress")) {
            status=jobs_bytea(s->allocator,r,row,2,65536,&raw,e);
            if(status==BC_OK)status=bc_json_parse(s->allocator,raw.data,raw.len,NULL,&data,e);
            if(status==BC_OK) {
                yyjson_mut_val *progress=yyjson_mut_obj(d);yyjson_val *source=yyjson_doc_get_root(data.doc);
                ok=ok && progress && jobs_copy(d,progress,"stage",yyjson_obj_get(source,"stage")) && jobs_copy(d,progress,"completed_units",yyjson_obj_get(source,"completed_units"));
                yyjson_val *total=yyjson_obj_get(source,"total_units");if(total && !yyjson_is_null(total))ok=ok && jobs_copy(d,progress,"total_units",total);
                ok=ok && yyjson_mut_obj_add_val(d,v,"progress",progress);
            }
        }
        if(status==BC_OK)status=ok?jobs_freeze(s->allocator,d,v,65536,&event,e):jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(status==BC_OK)status=bc_schema_validate(schemas,"base","JobEvent",yyjson_doc_get_root(event.doc),e);
        if(status==BC_OK)status=jobs_bytes(s->allocator,yyjson_doc_get_root(event.doc),&payload,e);
        if(status==BC_OK) {
            size_t needed=strlen(sequence)+strlen(type)+payload.len+24;
            if(needed>capacity-length){bc_string_free(&payload);bc_string_free(&raw);bc_json_free(&data);bc_json_free(&event);yyjson_mut_doc_free(d);break;}
            int n=snprintf(stream+length,capacity-length,"id: %s\nevent: %s\ndata: %s\n\n",sequence,type,payload.data);
            if(n<0 || (size_t)n>=capacity-length)status=jobs_error(e,BC_RESOURCE_LIMIT,"EVENT_BYTE_LIMIT");
            else {length+=(size_t)n;++included;memcpy(out->last_event_id,sequence,strlen(sequence)+1);if(terminal(event_state))saw_terminal=true;}
        }
        bc_string_free(&payload);bc_string_free(&raw);bc_json_free(&data);bc_json_free(&event);yyjson_mut_doc_free(d);
    }
    if(status==BC_OK) {
        if(!length){const char heartbeat[] = ": keepalive\n\n";memcpy(stream,heartbeat,sizeof(heartbeat));length=sizeof(heartbeat)-1;}
        stream[length]=0;out->event_stream=(BcString){stream,length,s->allocator};out->status=200;
        out->terminal=saw_terminal || (terminal(state) && !PQntuples(r));
    } else bc_free(s->allocator,stream);
    PQclear(r);return status;
}
BcStatus bc_jobs_handle(BcStore *s,BcSchemaRegistry *schemas,const BcJobsRequest *request,BcJobsResponse *out,BcError *e) {
    if(out)memset(out,0,sizeof(*out));
    if(!s || !s->authorized || !s->in_transaction || !schemas || !request || !out)return jobs_error(e,BC_INVALID_INPUT,"DB_AUTHORIZATION_REQUIRED");
    char project[37],state[16];BcStatus status=job_target(s,request->job_id,project,state,e);if(status!=BC_OK)return status;
    if(request->operation==BC_JOB_READ)status=read_job(s,schemas,project,request->job_id,out,e);
    else if(request->operation==BC_JOB_CANCEL)status=cancel_job(s,schemas,request,project,state,out,e);
    else if(request->operation==BC_JOB_EVENTS)status=events(s,schemas,request,project,state,out,e);
    else status=jobs_error(e,BC_CAPABILITY_UNAVAILABLE,"JOB_OPERATION_NOT_IMPLEMENTED");
    if(status!=BC_OK)bc_jobs_response_free(out);
    return status;
}
