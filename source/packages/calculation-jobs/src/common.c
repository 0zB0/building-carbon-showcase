#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include <string.h>
#include <limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
    BcStatus cj_error(BcError *e,BcStatus s,const char *code){return bc_error(e,s,code,"","Calculation operation could not be completed");
    }
    const char *cj_text(yyjson_val *v,const char *key){yyjson_val *x=yyjson_obj_get(v,key);
    return yyjson_is_str(x)&&!memchr(yyjson_get_str(x),0,yyjson_get_len(x))?yyjson_get_str(x):"";
    }
    bool cj_id(const char *s){if(!s||strlen(s)!=36)return false;
    for(size_t i=0;
    i<36;
    i++){if(i==8||i==13||i==18||i==23){if(s[i]!='-')return false;
    }else if(!((s[i]>='a'&&s[i]<='f')||(s[i]>='0'&&s[i]<='9')))return false;
    }return true;
    }
    bool cj_hash(const char *s){if(!s||strlen(s)!=64)return false;
    for(size_t i=0;
    i<64;
    i++)if(!((s[i]>='a'&&s[i]<='f')||(s[i]>='0'&&s[i]<='9')))return false;
    return true;
    }
    BcStatus cj_sql(BcStore *s,const char *sql,int n,const char *const *p,const int *lengths,const int *formats,PGresult **out,BcError *e){
    *out=NULL;
    if(!s||!s->in_transaction||!s->authorized)return cj_error(e,BC_INVALID_INPUT,"DB_AUTHORIZATION_REQUIRED");
    PGresult *r=PQexecParams(s->connection,sql,n,NULL,p,lengths,formats,0);
    if(!r||(PQresultStatus(r)!=PGRES_TUPLES_OK&&PQresultStatus(r)!=PGRES_COMMAND_OK)){const char *x=r?PQresultErrorField(r,PG_DIAG_SQLSTATE):NULL;
    bool retry=x&&(!strcmp(x,"40001")||!strcmp(x,"40P01")||!strcmp(x,"55P03"));
    PQclear(r);
    return cj_error(e,retry?BC_CONFLICT:BC_STORAGE_FAILURE,retry?"DB_RETRY_TRANSACTION":"DATABASE_UNAVAILABLE");
    }
    *out=r;
    return BC_OK;
    }
    yyjson_mut_doc *cj_doc(BcAllocator *a){yyjson_alc x={a->allocate,a->resize,a->release,a->context};
    return yyjson_mut_doc_new(&x);
    }
    bool cj_string(yyjson_mut_doc *d,yyjson_mut_val *o,const char *k,const char *v){return v&&yyjson_mut_obj_add_strcpy(d,o,k,v);
    }
    bool cj_copy(yyjson_mut_doc *d,yyjson_mut_val *o,const char *k,yyjson_val *v){return v&&yyjson_mut_obj_add_val(d,o,k,yyjson_val_mut_copy(d,v));
    }
    BcStatus cj_bytes(BcAllocator *a,yyjson_val *v,size_t limit,BcString *out,BcError *e){
    *out=(BcString){0};
    yyjson_alc x={a->allocate,a->resize,a->release,a->context};
    size_t n=0;
    char *s=yyjson_val_write_opts(v,0,&x,&n,NULL);
    if(!s)return cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(n>limit){bc_free(a,s);
    return cj_error(e,BC_RESOURCE_LIMIT,"CALCULATION_ARTIFACT_LIMIT");
    }*out=(BcString){s,n,a};
    return BC_OK;
    }
    BcStatus cj_freeze(BcAllocator *a,yyjson_mut_doc *d,yyjson_mut_val *v,size_t limit,BcJson *out,BcError *e){
    *out=(BcJson){0};
    if(!d||!v)return cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_doc_set_root(d,v);
    yyjson_alc x={a->allocate,a->resize,a->release,a->context};
    size_t n=0;
    char *bytes=yyjson_mut_write_opts(d,0,&x,&n,NULL);
    if(!bytes)return cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    BcJsonLimits limits=limit>bc_json_limits().max_bytes?bc_calculation_private_json_limits():bc_json_limits();
    limits.max_bytes=limit;
    BcStatus status=bc_json_parse(a,bytes,n,&limits,out,e);
    bc_free(a,bytes);
    return status;
    }
    BcStatus cj_bytea(BcStore *s,PGresult *r,int row,int col,BcJson *out,BcError *e){size_t n=0;
    unsigned char *b=PQunescapeBytea((unsigned char*)PQgetvalue(r,row,col),&n);
    if(!b)return cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    BcStatus status=bc_json_parse(s->allocator,(char*)b,n,NULL,out,e);
    PQfreemem(b);
    return status;
    }
    BcStatus cj_seal(BcAllocator *a,yyjson_mut_doc *d,const char *member,const char *kind,BcJson *out,BcError *e){BcJson tmp={0};
    BcStatus status=cj_freeze(a,d,yyjson_mut_doc_get_root(d),1048576,&tmp,e);
    char hash[65];
    if(status==BC_OK)status=bc_canonical_digest(a,BC_CANONICAL_BASE,yyjson_doc_get_root(tmp.doc),kind,hash,e);
    bc_json_free(&tmp);
    if(status==BC_OK&&!cj_string(d,yyjson_mut_doc_get_root(d),member,hash))status=cj_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=cj_freeze(a,d,yyjson_mut_doc_get_root(d),1048576,out,e);
    return status;
    }
    BcStatus cj_lock_project(BcStore *s,const char *project,BcError *e){const char *p[]={s->workspace,project};
    PGresult *r=NULL;
    BcStatus status=cj_sql(s,"SELECT 1 FROM carbon.heads h JOIN carbon.projects p ON(p.workspace_id,p.id)=(h.workspace_id,h.project_id) WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind='project' AND h.slot_id=$2::uuid AND NOT p.archived FOR UPDATE OF h",2,p,NULL,NULL,&r,e);
    if(status==BC_OK&&PQntuples(r)!=1)status=cj_error(e,BC_INVALID_INPUT,"PROJECT_NOT_FOUND");
    PQclear(r);
    return status;
    }
    BcStatus cj_actor_begin(BcStore *s,const BcClaimedJob *j,BcError *e){BcActorScope a={j->workspace,j->issuer,j->subject};
    return bc_store_begin(s,&a,BC_ROLE_EDITOR,e);
    }
    BcStatus cj_sources_acl(BcStore *s,const char *project,const char *job,BcError *e){
    const char *p[]={s->workspace,project,job,s->issuer,s->subject};
    PGresult *r=NULL;
    BcStatus status=cj_sql(s,"WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$4 AND actor_sub=$5 AND active FOR SHARE) SELECT count(*),count(*) FILTER(WHERE a.sha256=x.sha256 AND (a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id))) FROM carbon.calculation_job_sources x LEFT JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id)=(x.workspace_id,x.project_id,x.artifact_id) WHERE x.workspace_id=$1::uuid AND x.project_id=$2::uuid AND x.job_id=$3::uuid",5,p,NULL,NULL,&r,e);
    if(status==BC_OK&&strcmp(PQgetvalue(r,0,0),PQgetvalue(r,0,1)))status=cj_error(e,BC_INVALID_INPUT,"SOURCE_ACCESS_DENIED");
    PQclear(r);
    return status;
    }
    BcStatus cj_record(BcStore *s,const char *project,const char *kind,yyjson_val *v,BcError *e){BcString bytes={0};
    BcRecordRef r={"base",kind,cj_text(v,"id"),cj_text(v,"content_hash"),"record"};
    BcStatus status=cj_bytes(s->allocator,v,1048576,&bytes,e);
    if(status==BC_OK)status=bc_store_record_put(s,project,&r,(BcStringView){bytes.data,bytes.len},e);
    bc_string_free(&bytes);
    return status;
    }

BcStatus cj_sources_verify(BcStore *s,BcArtifactStore *fs,const char *project,const char *job,BcError *e){
 BcStatus status=cj_sources_acl(s,project,job,e);const char *p[]={s->workspace,project,job};PGresult *r=NULL;
 if(status==BC_OK)status=cj_sql(s,"SELECT x.sha256,a.byte_length::text FROM carbon.calculation_job_sources x JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id,a.sha256)=(x.workspace_id,x.project_id,x.artifact_id,x.sha256) WHERE x.workspace_id=$1::uuid AND x.project_id=$2::uuid AND x.job_id=$3::uuid ORDER BY x.artifact_id",3,p,NULL,NULL,&r,e);
 for(int i=0;status==BC_OK&&i<PQntuples(r);i++){BcArtifact a={0};(void)snprintf(a.sha256,sizeof(a.sha256),"%s",PQgetvalue(r,i,0));a.byte_length=strtoull(PQgetvalue(r,i,1),NULL,10);int fd=-1;status=bc_artifact_open_verified(fs,&a,&fd,e);if(fd>=0)(void)close(fd);}
 PQclear(r);return status;
}

/* Cursors are bounded canonical unsigned decimal, never scanf integer input. */
BcStatus cj_cursor(const char *cursor,const char *tag,const char *hash,const char *binding,unsigned maximum,int *after,BcError *e,const char *code){
 *after=-1;
 if(!cursor||!*cursor)return BC_OK;
 char expected[150];int size=snprintf(expected,sizeof(expected),"%s:%s:%s:",tag,hash,binding);
 if(size<0||(size_t)size>=sizeof(expected)||strncmp(cursor,expected,(size_t)size))return cj_error(e,BC_INVALID_INPUT,code);
 const char *number=cursor+(size_t)size;size_t n=strlen(number);
 if(!n||n>6||(n>1&&number[0]=='0'))return cj_error(e,BC_INVALID_INPUT,code);
 unsigned value=0;
 for(size_t i=0;i<n;i++){if(number[i]<'0'||number[i]>'9')return cj_error(e,BC_INVALID_INPUT,code);value=value*10+(unsigned)(number[i]-'0');}
 if(value>=maximum)return cj_error(e,BC_INVALID_INPUT,code);
 *after=(int)value;return BC_OK;
}
