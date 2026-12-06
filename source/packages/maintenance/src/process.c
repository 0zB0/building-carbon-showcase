#define _GNU_SOURCE
#include "internal.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;
static void discard_notice(void *context,const char *message){(void)context;(void)message;}

PGresult *mt_query(PGconn *c,const char *sql,int count,const char *const *values,BcError *e){
    PGresult *r=count?PQexecParams(c,sql,count,NULL,values,NULL,NULL,0):PQexec(c,sql);
    if(!r||(PQresultStatus(r)!=PGRES_TUPLES_OK&&PQresultStatus(r)!=PGRES_COMMAND_OK)){
        PQclear(r);(void)mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_DATABASE_OPERATION");return NULL;
    }
    return r;
}
PGconn *mt_connect(const char *path,BcError *e){
    for(char **p=environ;*p;++p)
        if(!strncmp(*p,"PG",2)){(void)mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PG_ENVIRONMENT_NOT_CLEAN");return NULL;}
    if(!path||path[0]!='/'||strlen(path)>4095){(void)mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REFERENCE_REQUIRED");return NULL;}
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NONBLOCK);struct stat st;
    if(fd<0||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>16384){
        if(fd>=0)close(fd);
        (void)mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REFERENCE_UNAVAILABLE");return NULL;
    }
    char secret[16385];size_t used=0;bool valid=true;
    while(used<16384){ssize_t n=read(fd,secret+used,16384-used);if(n<0&&errno==EINTR)continue;
        if(n<0){valid=false;break;}if(!n)break;used+=(size_t)n;}
    close(fd);secret[used]=0;
    if(!valid||!used||memchr(secret,0,used)){explicit_bzero(secret,sizeof(secret));(void)mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REFERENCE_INVALID");return NULL;}
    while(used&&(secret[used-1]=='\n'||secret[used-1]=='\r'))secret[--used]=0;
    char *diagnostic=NULL;PQconninfoOption *options=PQconninfoParse(secret,&diagnostic);
    explicit_bzero(secret,sizeof(secret));PQfreemem(diagnostic);
    if(!options){(void)mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_REFERENCE_INVALID");return NULL;}
    const char *keys[128],*values[128];size_t count=0;bool timeout=false;
    for(PQconninfoOption *p=options;p->keyword;++p){
        if(!p->val)continue;
        if(count>=125){PQconninfoFree(options);(void)mt_fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_REFERENCE_LIMIT");return NULL;}
        keys[count]=p->keyword;values[count++]=p->val;
        timeout=timeout||!strcmp(p->keyword,"connect_timeout");
    }
    if(!timeout){keys[count]="connect_timeout";values[count++]="10";}
    keys[count]=NULL;values[count]=NULL;
    PGconn *c=PQconnectdbParams(keys,values,0);PQconninfoFree(options);
    if(!c||PQstatus(c)!=CONNECTION_OK||PQserverVersion(c)<180000||PQserverVersion(c)>=190000){
        PQfinish(c);(void)mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_PG18_CONNECTION_FAILED");return NULL;
    }
    (void)PQsetNoticeProcessor(c,discard_notice,NULL);
    return c;
}
static void environment_free(char **values){
    if(!values)return;
    for(size_t i=0;values[i];++i){explicit_bzero(values[i],strlen(values[i]));free(values[i]);}
    free(values);
}
static char **child_environment(PGconn *connection){
    PQconninfoOption *options=PQconninfo(connection);
    if(!options)return NULL;
    char **values=calloc(132,sizeof(*values));size_t count=0;bool ok=values!=NULL;
    for(PQconninfoOption *p=options;ok&&p->keyword;++p){
        if(!p->envvar||!p->val||!p->val[0])continue;
        if(count>=125){ok=false;break;}
        size_t n=strlen(p->envvar)+strlen(p->val)+2;
        values[count]=malloc(n);
        if(!values[count]){ok=false;break;}
        (void)snprintf(values[count],n,"%s=%s",p->envvar,p->val);++count;
    }
    const char *names[]={"HOME","LD_LIBRARY_PATH"};
    for(size_t i=0;ok&&i<sizeof(names)/sizeof(names[0]);++i){const char *v=getenv(names[i]);if(!v)continue;
        size_t n=strlen(names[i])+strlen(v)+2;values[count]=malloc(n);
        if(!values[count]){ok=false;break;}(void)snprintf(values[count],n,"%s=%s",names[i],v);++count;}
    if(ok){values[count++]=strdup("LC_ALL=C");ok=values[count-1]!=NULL;}
    PQconninfoFree(options);
    if(!ok){environment_free(values);return NULL;}return values;
}
static uint64_t milliseconds(void){
    struct timespec now;if(clock_gettime(CLOCK_MONOTONIC,&now))return 0;
    return(uint64_t)now.tv_sec*1000+(uint64_t)now.tv_nsec/1000000;
}
BcStatus mt_run_pg(PGconn *connection,const BcMaintenanceConfig *cfg,bool restore,const char *snapshot,int data_fd,BcError *e){
    if(!cfg->postgres_bin||cfg->postgres_bin[0]!='/'||strlen(cfg->postgres_bin)>4000)
        return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PG_TOOLS_REQUIRED");
    MtRoot bin={.fd=-1};BcStatus status=mt_root(cfg->postgres_bin,false,&bin,e);
    if(status!=BC_OK)return status;
    const char *name=restore?"pg_restore":"pg_dump";
    int executable=openat(bin.fd,name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);struct stat st;
    if(executable<0||fstat(executable,&st)||!S_ISREG(st.st_mode)||(st.st_mode&0022)||!(st.st_mode&0111)){
        if(executable>=0)close(executable);
        mt_root_close(&bin);return mt_fail(e,BC_INVALID_INPUT,"MAINTENANCE_PG_TOOLS_INVALID");}
    mt_root_close(&bin);
    char **env=child_environment(connection);
    if(!env){close(executable);return mt_fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_PROCESS_MEMORY");}
    /* Omitting --file streams the custom archive to our exclusive output FD.
       pg_dump treats --file=- as a literal filename, not standard output. */
    char *dump_args[]={"pg_dump","--format=custom","--schema=carbon","--no-owner","--no-privileges","--no-password","--snapshot",(char *)snapshot,NULL};
    /* Non-NULL empty dbname selects restore-to-DB mode; libpq resolves its
       actual database only from this private child environment. */
    char *restore_args[]={"pg_restore","--dbname=","--single-transaction","--exit-on-error","--no-owner","--no-privileges","--no-password",NULL};
    pid_t child=fork();
    if(child==0){
        (void)setpgid(0,0);
        int nullfd=open("/dev/null",O_RDWR);
        if(nullfd<0||dup2(nullfd,STDERR_FILENO)<0||dup2(restore?data_fd:nullfd,STDIN_FILENO)<0||dup2(restore?nullfd:data_fd,STDOUT_FILENO)<0)_exit(126);
        if(nullfd>2)close(nullfd);
        fexecve(executable,restore?restore_args:dump_args,env);_exit(127);
    }
    close(executable);environment_free(env);
    if(child<0)return mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_PROCESS_START");
    (void)setpgid(child,child);
    uint64_t start=milliseconds(),limit=(uint64_t)cfg->timeout_seconds*1000;
    int exit_status=0;
    for(;;){
        pid_t done=waitpid(child,&exit_status,WNOHANG);
        if(done==child)break;
        if(done<0&&errno!=EINTR){status=mt_fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_PROCESS_WAIT");break;}
        struct stat current;bool cancel=cfg->progress&&!cfg->progress(cfg->progress_context,"process_poll",NULL,snapshot);
        if(cancel||milliseconds()-start>limit||(!restore&&(fstat(data_fd,&current)||current.st_size<0||(uint64_t)current.st_size>cfg->max_dump_bytes))){
            status=mt_fail(e,cancel?BC_CANCELLED:BC_RESOURCE_LIMIT,cancel?"MAINTENANCE_CANCELLED":"MAINTENANCE_PROCESS_LIMIT");break;}
        struct timespec pause={0,50000000};(void)nanosleep(&pause,NULL);
    }
    if(status!=BC_OK){
        (void)kill(-child,SIGTERM);uint64_t deadline=milliseconds()+1000;
        while(waitpid(child,&exit_status,WNOHANG)==0&&milliseconds()<deadline){struct timespec pause={0,10000000};(void)nanosleep(&pause,NULL);}
        if(waitpid(child,&exit_status,WNOHANG)==0){(void)kill(-child,SIGKILL);while(waitpid(child,&exit_status,0)<0&&errno==EINTR){}}
        return status;
    }
    if(!WIFEXITED(exit_status)||WEXITSTATUS(exit_status)!=0)
        return mt_fail(e,BC_STORAGE_FAILURE,restore?"MAINTENANCE_RESTORE_PROCESS_FAILED":"MAINTENANCE_DUMP_PROCESS_FAILED");
    return BC_OK;
}
