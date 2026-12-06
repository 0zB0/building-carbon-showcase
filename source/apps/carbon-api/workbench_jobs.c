#define _GNU_SOURCE
#define _GNU_SOURCE
#include "workbench.h"
#include "workbench_fds.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define WB_JOB "workbench_pdf_prepare"
#define WB_RESULT_MEDIA "application/vnd.building-carbon.workbench-result+json"
static const char *txt(yyjson_val *v, const char *k) { const char *s=yyjson_get_str(yyjson_obj_get(v,k)); return s?s:""; }
static BcStatus err(BcError *e,BcStatus st,const char *code) { return bc_api_error(e,st,code); }
static const char *processor(void) {
    const char *p=getenv("BC_WORKBENCH_PROCESSOR"),*spool=getenv("BC_WORKBENCH_SPOOL"),
        *binary=getenv("BC_WORKBENCH_AI_BINARY"),*node=getenv("BC_WORKBENCH_NODE");
    struct stat st;
    if(!p || p[0]!='/' || !spool || spool[0]!='/' || !binary || binary[0]!='/' || !node || node[0]!='/' ||
       lstat(spool,&st) || !S_ISDIR(st.st_mode) || st.st_uid!=getuid() || (st.st_mode&0077) ||
       access(p,R_OK) || access(binary,X_OK) || access(node,X_OK)) return NULL;
    return p;
}
static BcStatus respond(yyjson_mut_doc *d,const char *project,unsigned status,BcApiResponse *out,BcError *e) {
    BcStatus st=bc_api_serialize(d,&out->body,e);
    if(st==BC_OK) { out->status=status;snprintf(out->content_type,sizeof(out->content_type),"application/json");
        snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",project); }
    return st;
}
static BcStatus source(BcStore *s,const char *project,yyjson_val *pin,BcArtifact *artifact,BcError *e) {
    const char *id=txt(pin,"artifact_id"),*hash=txt(pin,"content_hash");
    if(!bc_api_identifier(id) || strlen(hash)!=64 || strspn(hash,"0123456789abcdef")!=64)
        return err(e,BC_INVALID_INPUT,"WORKBENCH_SOURCE_PIN_INVALID");
    PGresult *r=NULL;
    BcStatus st=bc_api_db_query(s,
        "SELECT byte_length::text FROM carbon.artifacts a WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND id=$3::uuid AND sha256=$4 AND media_type='application/pdf' AND byte_length<=16777216 AND "
        "(visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE "
        "g.workspace_id=a.workspace_id AND g.project_id=a.project_id AND g.artifact_id=a.id "
        "AND g.actor_iss=$5 AND g.actor_sub=$6 AND g.active))",6,
        (const char *[]){s->workspace,project,id,hash,s->issuer,s->subject},&r,e);
    if(st==BC_OK && PQntuples(r)!=1) st=err(e,BC_INVALID_INPUT,"SOURCE_ACCESS_DENIED");
    if(st==BC_OK && artifact) { snprintf(artifact->sha256,sizeof(artifact->sha256),"%s",hash);
        artifact->byte_length=strtoull(PQgetvalue(r,0,0),NULL,10); }
    PQclear(r);return st;
}
static BcStatus active(BcStore *s,const char *project,BcJson *p,BcError *e) {
    BcStatus st=bc_api_get_project(s,project,p,e);
    if(st==BC_OK && strcmp(txt(yyjson_doc_get_root(p->doc),"status"),"active")) st=err(e,BC_CONFLICT,"PROJECT_NOT_ACTIVE");
    return st;
}
BcStatus bc_api_workbench_jobs(const BcApiConfig *cfg,BcStore *s,const BcApiRequest *req,
    const char *project,yyjson_val *body,BcApiResponse *out,BcError *e) {
    (void)cfg;
    BcJson current={0}; BcStatus st=bc_api_get_project(s,project,&current,e);
    if(st!=BC_OK) return st;
    bool write=!strcmp(req->method,"POST");
    if(write && (!processor() || strcmp(txt(yyjson_doc_get_root(current.doc),"status"),"active")))
        st=err(e,BC_CAPABILITY_UNAVAILABLE,"WORKBENCH_PROCESSING_UNAVAILABLE");
    char job[37]={0},request_hash[65]={0};bool replay=false;
    yyjson_val *pin=yyjson_obj_get(body,"artifact");
    if(st==BC_OK && write && (!yyjson_is_obj(body) || yyjson_obj_size(body)!=1)) st=err(e,BC_INVALID_INPUT,"WORKBENCH_PROCESS_REQUEST_INVALID");
    if(st==BC_OK && write) st=source(s,project,pin,NULL,e);
    if(st==BC_OK && write) st=bc_api_replay(s,req,"startWorkbenchProcessing",req->path,body,request_hash,&replay,out,e);
    if(st==BC_OK && replay) goto done;
    if(st==BC_OK && write) {
        st=bc_api_new_id(job,e);
        yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL;
        if(d) yyjson_mut_doc_set_root(d,v);
        bool ok=v && bc_api_put_string(d,v,"project_id",project) && bc_api_put_string(d,v,"job_id",job) &&
            bc_api_put_string(d,v,"source_artifact_id",txt(pin,"artifact_id")) &&
            bc_api_put_string(d,v,"source_hash",txt(pin,"content_hash")) && bc_api_copy_member(d,v,"artifact",body);
        BcString bytes={0};char hash[65]={0};
        if(st==BC_OK) st=ok?bc_api_serialize(d,&bytes,e):err(e,BC_OUT_OF_MEMORY,"WORKBENCH_MEMORY");
        if(st==BC_OK) st=bc_sha256(bytes.data,bytes.len,hash,e);
        if(st==BC_OK) st=bc_store_enqueue(s,project,job,WB_JOB,(BcStringView){bytes.data,bytes.len},hash,3,e);
        bc_string_free(&bytes);yyjson_mut_doc_free(d);
    }
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL,*jobs=d?yyjson_mut_arr(d):NULL,
        *refs=d?yyjson_mut_arr(d):NULL;
    if(d) yyjson_mut_doc_set_root(d,v);
    bool ok=v&&jobs&&refs&&bc_api_put_string(d,v,"project_id",project)&&yyjson_mut_obj_add_val(d,v,"jobs",jobs)&&
        yyjson_mut_obj_add_val(d,v,"artifacts",refs)&&yyjson_mut_obj_add_bool(d,v,"available",processor()!=NULL);
    PGresult *rows=NULL;
    if(st==BC_OK) st=bc_api_db_query(s,
        "SELECT id::text,status,payload,result,COALESCE(error_code,''),COALESCE(progress_stage,''),"
        "COALESCE(completed_units,0)::text,COALESCE(total_units,0)::text,attempts::text FROM carbon.jobs WHERE workspace_id=$1::uuid "
        "AND project_id=$2::uuid AND kind=$3 AND actor_iss=$4 AND actor_sub=$5 AND ($6::uuid IS NULL OR id=$6::uuid) "
        "ORDER BY created_at DESC,id DESC LIMIT 100",6,
        (const char *[]){s->workspace,project,WB_JOB,s->issuer,s->subject,*job?job:NULL},&rows,e);
    for(int i=0;st==BC_OK && ok && i<PQntuples(rows);i++) {
        BcJson payload={0},result={0};st=bc_api_bytea_json(rows,i,2,&payload,e);
        yyjson_val *p=yyjson_doc_get_root(payload.doc),*a=yyjson_obj_get(p,"artifact");
        if(st==BC_OK) st=source(s,project,a,NULL,e);
        yyjson_mut_val *j=yyjson_mut_obj(d);
        ok=j && bc_api_put_string(d,j,"id",PQgetvalue(rows,i,0)) && bc_api_put_string(d,j,"state",PQgetvalue(rows,i,1)) &&
            bc_api_put_string(d,j,"error_code",PQgetvalue(rows,i,4)) && bc_api_put_string(d,j,"stage",PQgetvalue(rows,i,5)) &&
            yyjson_mut_obj_add_uint(d,j,"completed",strtoull(PQgetvalue(rows,i,6),NULL,10)) &&
            yyjson_mut_obj_add_uint(d,j,"total",strtoull(PQgetvalue(rows,i,7),NULL,10)) &&
            yyjson_mut_obj_add_uint(d,j,"attempts",strtoull(PQgetvalue(rows,i,8),NULL,10)) &&
            bc_api_copy_member(d,j,"artifact",p) && yyjson_mut_arr_append(refs,yyjson_val_mut_copy(d,a));
        if(st==BC_OK && !PQgetisnull(rows,i,3)) {
            st=bc_api_bytea_json(rows,i,3,&result,e);
            yyjson_val *a_result=yyjson_obj_get(yyjson_doc_get_root(result.doc),"artifact");
            ok=ok && yyjson_mut_obj_add_val(d,j,"result_artifact",yyjson_val_mut_copy(d,a_result)) &&
                yyjson_mut_arr_append(refs,yyjson_val_mut_copy(d,a_result));
        }
        ok=ok && yyjson_mut_arr_append(jobs,j);
        bc_json_free(&payload);bc_json_free(&result);
    }
    PQclear(rows);
    if(st==BC_OK) st=ok?respond(d,project,write?202:200,out,e):err(e,BC_OUT_OF_MEMORY,"WORKBENCH_MEMORY");
    if(st==BC_OK && write) st=bc_store_idempotency_finish(s,"startWorkbenchProcessing",req->path,req->idempotency_key,
        request_hash,202,(BcStringView){out->body.data,out->body.len},e);
    yyjson_mut_doc_free(d);
done:
    snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",project);
    bc_json_free(&current);return st;
}

static BcStatus actor(BcStore *s,const BcClaimedJob *j,BcError *e) {
    BcActorScope scope={j->workspace,j->issuer,j->subject};return bc_store_begin(s,&scope,BC_ROLE_EDITOR,e);
}
static BcStatus file_write(const char *path,BcStringView bytes,BcError *e) {
    int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0) return err(e,BC_STORAGE_FAILURE,"WORKBENCH_FILE_WRITE");
    size_t n=0;while(n<bytes.len) { ssize_t k=write(fd,bytes.data+n,bytes.len-n);
        if(k<0 && errno==EINTR) continue;
        if(k<=0) {close(fd);return err(e,BC_STORAGE_FAILURE,"WORKBENCH_FILE_WRITE");} n+=(size_t)k; }
    int rc=fsync(fd);int closed=close(fd);return rc||closed?err(e,BC_STORAGE_FAILURE,"WORKBENCH_FILE_WRITE"):BC_OK;
}
static BcStatus file_read(const char *path,size_t max,BcString *out,BcError *e) {
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);struct stat info;
    if(fd<0) return err(e,BC_STORAGE_FAILURE,"WORKBENCH_FILE_READ");
    if(fstat(fd,&info) || !S_ISREG(info.st_mode) || info.st_size<1 || (uintmax_t)info.st_size>max) {close(fd);return err(e,BC_RESOURCE_LIMIT,"WORKBENCH_FILE_BOUND");}
    size_t size=(size_t)info.st_size;char *bytes=bc_alloc(&bc_system_allocator,size+1);
    if(!bytes){close(fd);return err(e,BC_OUT_OF_MEMORY,"WORKBENCH_MEMORY");}
    size_t n=0;while(n<size){ssize_t k=read(fd,bytes+n,size-n);if(k<0&&errno==EINTR)continue;
        if(k<=0){bc_free(&bc_system_allocator,bytes);close(fd);return err(e,BC_STORAGE_FAILURE,"WORKBENCH_FILE_READ");}n+=(size_t)k;}
    close(fd);bytes[size]=0;*out=(BcString){bytes,size,&bc_system_allocator};return BC_OK;
}
static BcStatus pulse(BcStore *s,const BcWorkerConfig *c,const BcClaimedJob *j,yyjson_val *pin,
    const char *directory,BcError *e) {
    BcStatus st=actor(s,j,e);BcJson project={0};
    if(st==BC_OK) st=active(s,j->project,&project,e);
    if(st==BC_OK) st=source(s,j->project,pin,NULL,e);
    if(st==BC_OK) st=bc_store_heartbeat(s,j,(int)c->jobs.lease_seconds,e);
    char path[4096];snprintf(path,sizeof(path),"%s/progress.json",directory);
    BcString bytes={0};BcJson progress={0};BcError ignored={0};
    if(st==BC_OK && file_read(path,4096,&bytes,&ignored)==BC_OK && bc_json_parse(s->allocator,bytes.data,bytes.len,NULL,&progress,&ignored)==BC_OK) {
        yyjson_val *p=yyjson_doc_get_root(progress.doc);const char *stage=txt(p,"stage");
        BcStringView completed=bc_json_number(yyjson_obj_get(p,"completed")),total=bc_json_number(yyjson_obj_get(p,"total"));
        if((!strcmp(stage,"layout") || !strcmp(stage,"ocr") || !strcmp(stage,"checking")) && completed.data && total.data && completed.len<4 && total.len<4)
            st=bc_store_job_progress(s,j,stage,strtoll(completed.data,NULL,10),strtoll(total.data,NULL,10),e);
    }
    bc_string_free(&bytes);bc_json_free(&progress);bc_json_free(&project);
    if(st==BC_OK) st=bc_store_commit(s,e);else bc_store_rollback(s);return st;
}
static BcStatus process(BcStore *s,const BcWorkerConfig *c,const BcClaimedJob *j,yyjson_val *pin,
    const char *directory,BcError *e) {
    const char *program=processor();if(!program) return err(e,BC_CAPABILITY_UNAVAILABLE,"WORKBENCH_PROCESSING_UNAVAILABLE");
    const char *binary=getenv("BC_WORKBENCH_AI_BINARY"),*node=getenv("BC_WORKBENCH_NODE"),*libs=getenv("LD_LIBRARY_PATH");
    char binenv[4096],nodeenv[4096],libenv[8192];
    if(snprintf(binenv,sizeof(binenv),"BC_WORKBENCH_AI_BINARY=%s",binary)>=(int)sizeof(binenv) ||
       snprintf(nodeenv,sizeof(nodeenv),"BC_WORKBENCH_NODE=%s",node)>=(int)sizeof(nodeenv) ||
       snprintf(libenv,sizeof(libenv),"LD_LIBRARY_PATH=%s",libs?libs:"")>=(int)sizeof(libenv)) return err(e,BC_RESOURCE_LIMIT,"WORKBENCH_CONFIG_BOUND");
    pid_t child=fork();if(child<0) return err(e,BC_INTERNAL_ERROR,"WORKBENCH_PROCESS_START");
    if(!child) {
        (void)setpgid(0,0);(void)prctl(PR_SET_PDEATHSIG,SIGKILL);
        int null=open("/dev/null",O_RDWR);if(null>=0){(void)dup2(null,0);(void)dup2(null,1);(void)dup2(null,2);if(null>2)close(null);}
        /* No DB descriptors or environment secrets cross into the parser. */
        if(bc_workbench_close_fds()!=0) _exit(126);
        char *const argv[]={"/usr/bin/python3",(char *)program,(char *)directory,NULL};
        char *const env[]={"PATH=/usr/bin:/bin","BC_AI_ALLOW_CLOUD=0","OLLAMA_NO_CLOUD=1",binenv,nodeenv,libenv,NULL};
        execve(argv[0],argv,env);_exit(127);
    }
    (void)setpgid(child,child);
    BcStatus st=BC_OK;time_t began=time(NULL),last=0;int status=0;bool done=false;
    while(st==BC_OK && !done) {
        pid_t got=waitpid(child,&status,WNOHANG);
        if(got==child){done=true;break;}
        if(got<0 && errno!=EINTR){st=err(e,BC_INTERNAL_ERROR,"WORKBENCH_PROCESS_WAIT");break;}
        time_t now=time(NULL);
        if((c->stop&&atomic_load(c->stop)) || now-began>1200){st=err(e,BC_CANCELLED,"WORKBENCH_PROCESS_INTERRUPTED");break;}
        if(now-last>=(time_t)c->jobs.heartbeat_seconds){st=pulse(s,c,j,pin,directory,e);last=now;}
        struct timespec pause={0,100000000};(void)nanosleep(&pause,NULL);
    }
    if(!done){(void)kill(-child,SIGKILL);while(waitpid(child,&status,0)<0&&errno==EINTR){}}
    if(st==BC_OK && (!WIFEXITED(status)||WEXITSTATUS(status))) st=err(e,BC_INTERNAL_ERROR,"WORKBENCH_LOCAL_PROCESS_FAILED");
    return st;
}
BcStatus bc_api_workbench_worker_once(const BcWorkerConfig *c,bool *worked,BcError *e) {
    *worked=false;if(!processor() || (c->stop&&atomic_load(c->stop))) return BC_OK;
    BcStore s={0};BcClaimedJob j={0};BcJson payload={0},project={0};BcString input={0},output={0};
    BcStatus st=bc_store_open(&bc_system_allocator,c->jobs.database_connection,&s,e);
    bool available=false,locked=false,found=false;
    if(st==BC_OK) st=bc_store_jobs_available(&s,c->jobs.workspace_id,WB_JOB,&available,e);
    if(st==BC_OK && available) {
        PGresult *r=PQexecParams(s.connection,"SELECT pg_try_advisory_lock(hashtextextended($1::text,1840911))",1,NULL,(const char *[]){c->jobs.workspace_id},NULL,NULL,0);
        if(!r||PQresultStatus(r)!=PGRES_TUPLES_OK)st=err(e,BC_STORAGE_FAILURE,"WORKBENCH_LOCK_FAILED");
        else locked=!strcmp(PQgetvalue(r,0,0),"t");
        PQclear(r);
    }
    if(st==BC_OK && locked) st=bc_store_claim_kind(&s,c->jobs.workspace_id,WB_JOB,c->owner_id,(int)c->jobs.lease_seconds,&j,&found,e);
    if(st!=BC_OK || !found) goto done;
    *worked=true;
    st=bc_json_parse(s.allocator,j.payload.data,j.payload.len,NULL,&payload,e);
    yyjson_val *p=yyjson_doc_get_root(payload.doc),*pin=yyjson_obj_get(p,"artifact");BcArtifact artifact={0};
    if(st==BC_OK && (strcmp(txt(p,"job_id"),j.id)||strcmp(txt(p,"project_id"),j.project))) st=err(e,BC_INVALID_INPUT,"WORKBENCH_JOB_PIN_MISMATCH");
    if(st==BC_OK) st=actor(&s,&j,e);
    if(st==BC_OK) st=bc_store_job_fence(&s,&j,e);
    if(st==BC_OK) st=active(&s,j.project,&project,e);
    if(st==BC_OK) st=source(&s,j.project,pin,&artifact,e);
    if(st==BC_OK) st=bc_artifact_read(c->jobs.artifacts,&artifact,16u*1024u*1024u,&input,e);
    if(st==BC_OK) st=bc_store_commit(&s,e);else bc_store_rollback(&s);
    char directory[4000],path[4096];
    if(st==BC_OK && snprintf(directory,sizeof(directory),"%s/%s",getenv("BC_WORKBENCH_SPOOL"),j.id)>=(int)sizeof(directory)-32) st=err(e,BC_RESOURCE_LIMIT,"WORKBENCH_CONFIG_BOUND");
    struct stat info;
    if(st==BC_OK && mkdir(directory,0700) && errno!=EEXIST) st=err(e,BC_STORAGE_FAILURE,"WORKBENCH_SPOOL_CREATE");
    if(st==BC_OK && (lstat(directory,&info)||!S_ISDIR(info.st_mode)||info.st_uid!=getuid()||(info.st_mode&0077))) st=err(e,BC_INVALID_INPUT,"WORKBENCH_SPOOL_INVALID");
    if(st==BC_OK){snprintf(path,sizeof(path),"%s/source.pdf",directory);st=file_write(path,(BcStringView){input.data,input.len},e);}
    if(st==BC_OK){snprintf(path,sizeof(path),"%s/request.json",directory);st=file_write(path,(BcStringView){j.payload.data,j.payload.len},e);}
    if(st==BC_OK) st=process(&s,c,&j,pin,directory,e);
    if(st==BC_OK){snprintf(path,sizeof(path),"%s/result.json",directory);st=file_read(path,8u*1024u*1024u,&output,e);}
    yyjson_doc *candidate=st==BC_OK?yyjson_read(output.data,output.len,0):NULL;
    yyjson_val *cv=candidate?yyjson_doc_get_root(candidate):NULL;
    if(st==BC_OK && (!cv||strcmp(txt(cv,"source_hash"),artifact.sha256)||strcmp(txt(cv,"source_artifact_id"),txt(pin,"artifact_id"))||
        strcmp(txt(cv,"job_id"),j.id)||!yyjson_is_true(yyjson_obj_get(cv,"candidate_only"))||
        !yyjson_is_int(yyjson_obj_get(cv,"cloud_calls"))||yyjson_get_sint(yyjson_obj_get(cv,"cloud_calls"))!=0 ||
        !yyjson_is_arr(yyjson_obj_get(cv,"proposals")))) st=err(e,BC_INVALID_INPUT,"WORKBENCH_RESULT_INVALID");
    int64_t page_count=yyjson_get_sint(yyjson_obj_get(cv,"pageCount"));
    yyjson_doc_free(candidate);
    if(st==BC_OK) st=actor(&s,&j,e);
    if(st==BC_OK) st=bc_store_job_fence(&s,&j,e);
    bc_json_free(&project);
    if(st==BC_OK) st=active(&s,j.project,&project,e);
    if(st==BC_OK) st=source(&s,j.project,pin,NULL,e);
    char id[37]={0};BcArtifact result={0};
    if(st==BC_OK) st=bc_api_new_id(id,e);
    if(st==BC_OK) st=bc_artifact_put(c->jobs.artifacts,output.data,output.len,&result,e);
    PGresult *r=NULL;char length[32];snprintf(length,sizeof(length),"%zu",output.len);
    if(st==BC_OK) st=bc_api_db_query(&s,
        "INSERT INTO carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,parent_namespace,parent_kind,parent_id) "
        "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,$6,'base','Project',$7::uuid) RETURNING 1",7,
        (const char *[]){j.workspace,j.project,id,result.sha256,length,WB_RESULT_MEDIA,txt(yyjson_doc_get_root(project.doc),"id")},&r,e);
    PQclear(r);r=NULL;
    if(st==BC_OK) st=bc_api_db_query(&s,"INSERT INTO carbon.artifact_grants(workspace_id,project_id,artifact_id,actor_iss,actor_sub) VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5) RETURNING 1",5,
        (const char *[]){j.workspace,j.project,id,j.issuer,j.subject},&r,e);
    PQclear(r);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL,*a=d?yyjson_mut_obj(d):NULL;
    if(d)yyjson_mut_doc_set_root(d,v);
    bool ok=v&&a&&bc_api_put_string(d,a,"artifact_id",id)&&bc_api_put_string(d,a,"content_hash",result.sha256)&&
        bc_api_put_string(d,a,"media_type",WB_RESULT_MEDIA)&&yyjson_mut_obj_add_uint(d,a,"byte_length",result.byte_length)&&yyjson_mut_obj_add_val(d,v,"artifact",a);
    BcString receipt={0};
    if(st==BC_OK) st=ok?bc_api_serialize(d,&receipt,e):err(e,BC_OUT_OF_MEMORY,"WORKBENCH_MEMORY");
    if(st==BC_OK) st=bc_store_job_progress(&s,&j,"completed",page_count,page_count,e);
    if(st==BC_OK) st=bc_store_job_finish(&s,&j,(BcStringView){receipt.data,receipt.len},e);
    if(st==BC_OK) st=bc_store_commit(&s,e);else bc_store_rollback(&s);
    bc_string_free(&receipt);yyjson_mut_doc_free(d);
    if(st!=BC_OK) {
        BcError original=*e,ignored={0};bc_store_rollback(&s);
        if(actor(&s,&j,&ignored)==BC_OK) {
            bool retry=c->stop&&atomic_load(c->stop);
            if(bc_store_job_fail(&s,&j,original.code,retry?"transient":"permanent",retry,1000,&ignored)==BC_OK)(void)bc_store_commit(&s,&ignored);
            else bc_store_rollback(&s);
        }
        *e=original;
    }
done:
    bc_string_free(&input);bc_string_free(&output);bc_json_free(&payload);bc_json_free(&project);bc_claimed_job_free(&j);bc_store_close(&s);return st;
}
