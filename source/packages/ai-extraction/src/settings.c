#define _POSIX_C_SOURCE 200809L
#include "bc/ai_extraction.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Owner-provisioned files in the existing read-only access mount. Never write,
 * follow symlinks, read devices/FIFOs, accept arbitrary per-request key paths,
 * or return a key through capabilities. Missing/invalid configuration is closed. */
static bool read_value(const char *directory,const char *name,char *out,size_t capacity) {
    char path[4096];out[0]=0;
    int n=snprintf(path,sizeof(path),"%s/%s",directory,name);
    if(n<0 || (size_t)n>=sizeof(path)) return false;
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0) return false;
    struct stat info;
    bool ok=fstat(fd,&info)==0 && S_ISREG(info.st_mode) && info.st_size>0 &&
            (uintmax_t)info.st_size<(uintmax_t)capacity;
    size_t used=0;
    while(ok && used<capacity-1) {
        ssize_t got=read(fd,out+used,capacity-1-used);
        if(got<0) { ok=false;break; }
        if(!got) break;
        used+=(size_t)got;
    }
    close(fd);
    if(ok && used==(size_t)info.st_size && !memchr(out,0,used)) {
        while(used && (out[used-1]=='\n' || out[used-1]=='\r')) --used;
        out[used]=0;
        if(used && !strpbrk(out,"\r\n")) return true;
    }
    memset(out,0,capacity);return false;
}
static bool flag(const char *directory,const char *env,const char *file,bool fallback) {
    const char *value=getenv(env);
    if(value) return !strcmp(value,"1");
    char bytes[8];
    if(read_value(directory,file,bytes,sizeof(bytes))) return !strcmp(bytes,"1");
    return fallback;
}
bool bc_ai_read_key(BcAiProvider provider,const char *directory,char out[4097]) {
    const char *env=provider==BC_AI_OPENAI?"OPENAI_API_KEY":
                    provider==BC_AI_ANTHROPIC?"ANTHROPIC_API_KEY":NULL;
    out[0]=0;
    if(!env) return false;
    const char *value=getenv(env);
    if(value) {
        size_t n=strlen(value);
        if(!n || n>4096 || strpbrk(value,"\r\n")) return false;
        memcpy(out,value,n+1);return true;
    }
    return read_value(directory,provider==BC_AI_OPENAI?"openai-api-key":"anthropic-api-key",out,4097);
}
void bc_ai_settings(const char *directory,BcAiSettings *out) {
    memset(out,0,sizeof(*out));
    out->cloud_enabled=flag(directory,"BC_AI_ALLOW_CLOUD","ai-cloud-enabled",false);
    out->ocr_enabled=flag(directory,"BC_AI_ENABLE_OCR","ai-ocr-enabled",true);
    /* Private deployment uses fixed TLS pass-through ports. Development can
     * explicitly select direct HTTPS; certificate/hostname checks stay enabled. */
    out->private_cloud_relay=!flag(directory,"BC_AI_CLOUD_DIRECT","ai-cloud-direct",false);
    const char *vars[]={"BC_AI_LOCAL_MODEL","BC_AI_OPENAI_MODEL","BC_AI_ANTHROPIC_MODEL",
                        "BC_AI_OCR_MODEL","BC_AI_MATCH_MODEL"};
    const char *files[]={"ai-local-model","ai-openai-model","ai-anthropic-model","ai-ocr-model","ai-match-model"};
    const char *defaults[]={"qwen3.5:9b-q4_K_M","","","carbon-minicpm-ocr:latest","carbon-qwen38-27b:latest"};
    for(size_t i=0;i<5;i++) {
        const char *value=getenv(vars[i]);
        if(value) {
            if(bc_ai_model_identifier(value)) (void)snprintf(out->models[i],201,"%s",value);
        } else if(!read_value(directory,files[i],out->models[i],201)) {
            (void)snprintf(out->models[i],201,"%s",defaults[i]);
        }
        if(*out->models[i] && !bc_ai_model_identifier(out->models[i])) out->models[i][0]=0;
    }
    out->key_configured[0]=true;
    for(size_t i=1;i<3;i++) {
        char key[4097]={0};out->key_configured[i]=bc_ai_read_key((BcAiProvider)i,directory,key);
        volatile char *wipe=key;for(size_t j=0;j<sizeof(key);j++) wipe[j]=0;
    }
}
