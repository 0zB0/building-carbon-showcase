#include "transport_allocations.h"
#include "internal.h"
#include "bc/transport_allocations.h"
#include <stdio.h>
#include <string.h>

typedef struct {const BcApiRequest *request;
bool expired;
} RequestBudget;

static bool cancelled(void *context){RequestBudget *b=context;
BcError error={0};
if(bc_api_deadline_remaining(b->request,NULL,&error)!=BC_OK)b->expired=true;
return b->expired;
}
static bool hash_word(const char *value){if(!value||strlen(value)!=64)return false;
for(size_t i=0;i<64;i++)if(!((value[i]>='0'&&value[i]<='9')||(value[i]>='a'&&value[i]<='f')))return false;
return true;
}
static bool integer(const char *value,size_t maximum,size_t *out){if(!value||!*value||strlen(value)>6||(value[0]=='0'&&value[1]))return false;
size_t n=0;
for(const char *p=value;*p;p++){if(*p<'0'||*p>'9')return false;
n=n*10+(size_t)(*p-'0');
if(n>maximum)return false;
}*out=n;
return true;
}
static const char *text(yyjson_val *v,const char *key){const char *s=yyjson_get_str(yyjson_obj_get(v,key));
return s?s:"";
}
BcStatus bc_api_transport_allocations(const BcApiConfig *config,BcStore *store,BcSchemaRegistry *schemas,const BcApiRequest *request,const char *snapshot,const char *line,BcApiResponse *out,BcError *e){
    if(!config||!config->artifacts||!request||!bc_api_identifier(snapshot)||!hash_word(line)||request->body.len)return bc_api_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_ARGUMENT");
    
    const char *expected=NULL,*cursor=request->cursor;
    size_t limit=50,offset=0;
    bool seen[3]={false};
    
    for(size_t i=0;i<request->query_count;i++){
        const char *name=request->queries[i].name,*value=request->queries[i].value;
        size_t kind;
        
        if(!strcmp(name,"result_hash"))kind=0;
        else if(!strcmp(name,"cursor"))kind=1;
        else if(!strcmp(name,"limit"))kind=2;
        else return bc_api_error(e,BC_INVALID_INPUT,"QUERY_PARAMETER_UNSUPPORTED");
        
        if(seen[kind])return bc_api_error(e,BC_INVALID_INPUT,"DUPLICATE_QUERY");
        seen[kind]=true;
        
        if(kind==0){if(!hash_word(value))return bc_api_error(e,BC_INVALID_INPUT,"RESULT_HASH_INVALID");
        expected=value;
        }
        else if(kind==1){if(!value||!*value||strlen(value)>512)return bc_api_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_CURSOR_INVALID");
        cursor=value;
        }
        else if(!integer(value,200,&limit)||!limit)return bc_api_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_LIMIT_INVALID");
        
    }
    if(!expected)return bc_api_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_RESULT_HASH_REQUIRED");
    
    RequestBudget budget={.request=request};
    BcCalculationLimits limits=bc_calculation_limits();
    limits.cancelled=cancelled;
    limits.cancellation_context=&budget;
    
    BcJson document={0};
    char project[37]={0};
    BcStatus st=bc_transport_allocation_read(store,schemas,config->artifacts,snapshot,line,expected,&limits,&document,project,e);
    
    yyjson_val *value=yyjson_doc_get_root(document.doc),*index=yyjson_obj_get(value,"index"),*rows=yyjson_obj_get(value,"rows");
    const char *view_hash=text(index,"content_hash");
    
    char etag[68];
    (void)snprintf(etag,sizeof(etag),"\"%s\"",view_hash);
    
    if(st==BC_OK&&request->if_match&&strcmp(request->if_match,etag))st=bc_api_error(e,BC_CONFLICT,"IF_MATCH_FAILED");
    
    if(st==BC_OK&&strcmp(text(index,"availability"),"available"))st=bc_api_error(e,BC_CAPABILITY_UNAVAILABLE,"TRANSPORT_ALLOCATION_VIEW_UNAVAILABLE");
    
    if(st==BC_OK&&cursor){char prefix[80];
    int n=snprintf(prefix,sizeof(prefix),"ta1:%s:",view_hash);
    if(n<0||(size_t)n>=sizeof(prefix)||strncmp(cursor,prefix,(size_t)n)||!integer(cursor+(size_t)n,BC_TRANSPORT_ALLOCATION_MAX_ROWS,&offset))st=bc_api_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_CURSOR_INVALID");
    }
    size_t count=yyjson_arr_size(rows);
    if(st==BC_OK&&offset>count)st=bc_api_error(e,BC_INVALID_INPUT,"TRANSPORT_ALLOCATION_CURSOR_INVALID");
    
    yyjson_mut_doc *d=st==BC_OK?yyjson_mut_doc_new(NULL):NULL;
    yyjson_mut_val *root=d?yyjson_mut_obj(d):NULL,*items=d?yyjson_mut_arr(d):NULL;
    
    if(st==BC_OK&&(!d||!root||!items))st=bc_api_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    
    bool ok=root&&items;
    if(d)yyjson_mut_doc_set_root(d,root);
    
    if(st==BC_OK)ok=yyjson_mut_obj_add_val(d,root,"index",yyjson_val_mut_copy(d,index))&&yyjson_mut_obj_add_val(d,root,"rows",items);
    
    size_t end=offset+limit;
    if(end>count)end=count;
    
    for(size_t i=offset;st==BC_OK&&ok&&i<end;i++)ok=yyjson_mut_arr_append(items,yyjson_val_mut_copy(d,yyjson_arr_get(rows,i)));
    
    if(st==BC_OK&&ok&&end<count){char next[100];
    (void)snprintf(next,sizeof(next),"ta1:%s:%zu",view_hash,end);
    ok=bc_api_put_string(d,root,"next_cursor",next);
    }else if(st==BC_OK&&ok)ok=yyjson_mut_obj_add_null(d,root,"next_cursor");
    
    if(st==BC_OK&&!ok)st=bc_api_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    
    if(st==BC_OK)st=bc_api_deadline_remaining(request,NULL,e);
    
    if(st==BC_OK)st=bc_api_mut_response_for(schemas,"physical_rt","TransportAllocationPage",d,200,out,e);
    
    if(st==BC_OK){(void)snprintf(out->etag,sizeof(out->etag),"%s",etag);
    (void)snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",project);
    }
    if(budget.expired&&st==BC_CANCELLED)st=bc_api_deadline_remaining(request,NULL,e);
    
    yyjson_mut_doc_free(d);
    bc_json_free(&document);
    return st;
    
}
