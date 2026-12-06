#define _POSIX_C_SOURCE 200809L
#include "bc/maintenance.h"
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern char **environ;
static volatile sig_atomic_t interrupted;
static void stop(int signal_number){(void)signal_number;interrupted=1;}
static bool progress(void *context,const char *stage,const char *id,const char *snapshot){
    (void)context;
    if(interrupted)return false;
    if(!strcmp(stage,"process_poll")||!strcmp(stage,"replay_poll")||!strcmp(stage,"object_copied"))return true;
    /* All three values originate from package constants, an operational UUID
       and pg_export_snapshot(), never a connection reference or secret. */
    printf("{\"event\":\"%s\",\"backup_id\":\"%s\",\"exported_snapshot\":\"%s\"}\n",stage,id?id:"",snapshot?snapshot:"");
    fflush(stdout);return true;
}
static bool clear_pg_environment(void){
    for(char **p=environ;*p;){
        if(strncmp(*p,"PG",2)){++p;continue;}
        const char *equal=strchr(*p,'=');if(!equal)return false;
        size_t length=(size_t)(equal-*p);char *name=malloc(length+1);if(!name)return false;
        memcpy(name,*p,length);name[length]=0;int result=unsetenv(name);free(name);if(result)return false;p=environ;
    }
    return true;
}
int main(int argc,char **argv){
    const char *reference=NULL,*root=NULL,*package=NULL,*bin=NULL,*expected=NULL;
    bool valid=argc>=2&&clear_pg_environment();
    for(int i=2;valid&&i<argc;i+=2){
        if(i+1>=argc){valid=false;break;}
        const char **target=!strcmp(argv[i],"--database-reference")?&reference:
            !strcmp(argv[i],"--artifact-root")?&root:!strcmp(argv[i],"--package")?&package:
            !strcmp(argv[i],"--pg-bin")?&bin:!strcmp(argv[i],"--manifest-sha256")?&expected:NULL;
        if(!target||*target){valid=false;break;}*target=argv[i+1];
    }
    if(!valid||!package||(!strcmp(argv[1],"verify")?(reference||root||bin):(!reference||!root||!bin))||
        (strcmp(argv[1],"backup")&&strcmp(argv[1],"verify")&&strcmp(argv[1],"restore"))){
        fputs("Usage: carbon-maintenance backup|verify|restore --package PATH [--database-reference EXISTING_PATH --artifact-root PATH --pg-bin PATH] [--manifest-sha256 SHA]\n",stderr);return 2;
    }
    struct sigaction action={0};action.sa_handler=stop;(void)sigemptyset(&action.sa_mask);
    if(sigaction(SIGINT,&action,NULL)||sigaction(SIGTERM,&action,NULL)){fputs("MAINTENANCE_SIGNAL_SETUP\n",stderr);return 1;}
    BcMaintenanceConfig cfg=bc_maintenance_config();cfg.database_reference=reference;cfg.artifact_root=root;cfg.postgres_bin=bin;cfg.progress=progress;
    BcMaintenanceResult result={0};BcError error={0};BcStatus status;
    if(!strcmp(argv[1],"backup"))status=bc_maintenance_backup(&cfg,package,&result,&error);
    else if(!strcmp(argv[1],"verify"))status=bc_maintenance_verify(package,expected,&result,&error);
    else status=bc_maintenance_restore(&cfg,package,expected,&result,&error);
    printf("{\"status\":\"%s\",\"code\":\"%s\",\"backup_id\":\"%s\",\"exported_snapshot\":\"%s\",\"manifest_sha256\":\"%s\",\"objects\":%" PRIu64 ",\"references\":%" PRIu64 ",\"copied_bytes\":%" PRIu64 ",\"replayed_snapshots\":%" PRIu64 ",\"identity_backup\":\"outside_app_backup\"}\n",
        status==BC_OK?"PASS":"FAIL",status==BC_OK?"OK":error.code,result.backup_id,result.exported_snapshot,result.manifest_sha256,
        result.object_count,result.reference_count,result.copied_bytes,result.replayed_snapshots);
    return status==BC_OK?0:1;
}
