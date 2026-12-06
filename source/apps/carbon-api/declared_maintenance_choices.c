#include "declared_maintenance_choices.h"
#include "internal.h"
#include "whole_life_resources.h"
#include "bc/canonical.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {const char *query,*resource,*array,*definition,*label;} ChoiceKind;
static const ChoiceKind kinds[]={
    {"aggregate","lifecycle_inputs","declared_aggregations","DeclaredEventAggregation","Agregat servisov"},
    {"equipment","systems_equipment","equipment","EquipmentInstance","Vgrajena oprema"},
    {"event","lifecycle_inputs","events","LifecycleEventExtension","Servisni dogodek"},
    {"factor","project_context","factors","FactorRevision","Izvorni faktor"},
};
typedef struct {const char *id;yyjson_val *value;} Member;
static yyjson_val *get(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static const char *text(yyjson_val *v,const char *key){const char *p=yyjson_get_str(get(v,key));return p?p:"";}
static BcStatus fail(BcError *e,BcStatus status,const char *code){return bc_api_error(e,status,code);}
static int member_order(const void *a,const void *b){return strcmp(((const Member *)a)->id,((const Member *)b)->id);}
static BcStatus exact(BcStore *s,BcSchemaRegistry *schemas,const char *project,const char *kind,
                      const char *id,const char *hash,BcJson *out,BcError *e){
    BcRecordRef ref={"whole_life",kind,id,hash,"record"};BcString raw={0};
    BcStatus st=bc_store_record_get(s,project,&ref,&raw,e);
    if(st==BC_OK&&raw.len>16777216u)st=fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_CHOICE_RECORD_LIMIT");
    if(st==BC_OK)st=bc_json_parse(s->allocator,raw.data,raw.len,NULL,out,e);
    bc_string_free(&raw);yyjson_val *v=yyjson_doc_get_root(out->doc);char actual[65];
    if(st==BC_OK)st=bc_schema_validate(schemas,!strcmp(kind,"InputAcceptanceReview")?"whole_life_rt":"whole_life",kind,v,e);
    if(st==BC_OK)st=bc_canonical_digest(s->allocator,BC_CANONICAL_WHOLE_LIFE,v,"record",actual,e);
    if(st==BC_OK&&(strcmp(id,text(v,"id"))||strcmp(hash,actual)||
        (get(v,"workspace_id")&&strcmp(s->workspace,text(v,"workspace_id")))||
        (get(v,"project_id")&&strcmp(project,text(v,"project_id")))))
        st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CHOICE_RECORD_INTEGRITY");
    if(st!=BC_OK)bc_json_free(out);
    return st;
}
static yyjson_mut_val *pin(yyjson_mut_doc *d,const char *id,const char *hash){
    yyjson_mut_val *v=yyjson_mut_obj(d);
    return v&&bc_api_put_string(d,v,"id",id)&&bc_api_put_string(d,v,"content_hash",hash)?v:NULL;
}
static BcStatus source_files(const BcApiConfig *cfg,BcStore *s,const BcApiRequest *req,
                             const char *project,const BcRecordRef *root,BcError *e){
    BcStatus st=bc_api_whole_life_record_access(s,project,root,e);PGresult *rows=NULL;
    if(st==BC_OK)st=bc_api_db_query(s,
        "WITH RECURSIVE selected(namespace,kind,id,hash) AS(SELECT namespace,kind,id,content_hash "
        "FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 UNION "
        "SELECT x.target_namespace,x.target_kind,x.target_id,x.target_hash FROM carbon.record_edges x "
        "JOIN selected p ON(p.namespace,p.kind,p.id,p.hash)=(x.source_namespace,x.source_kind,x.source_id,x.source_hash) "
        "WHERE x.workspace_id=$1::uuid AND x.project_id=$2::uuid), sources(id,hash) AS("
        "SELECT p.artifact_id,p.sha256 FROM selected x JOIN carbon.whole_life_record_sources p "
        "ON(p.workspace_id,p.project_id,p.namespace,p.record_kind,p.record_id,p.record_hash)="
        "($1::uuid,$2::uuid,x.namespace,x.kind,x.id,x.hash) UNION SELECT "
        "(r.projection->>'source_document_id')::uuid,r.projection->>'source_content_hash' FROM selected x "
        "JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "($1::uuid,$2::uuid,x.namespace,x.kind,x.id,x.hash) WHERE r.namespace='base' AND r.kind='Evidence') "
        "SELECT x.hash,a.byte_length::text FROM sources x LEFT JOIN carbon.artifacts a "
        "ON(a.workspace_id,a.project_id,a.id,a.sha256)=($1::uuid,$2::uuid,x.id,x.hash) "
        "ORDER BY x.id,x.hash LIMIT 20001",6,
        (const char *[]){s->workspace,project,root->namespace_name,root->kind,root->id,root->hash},&rows,e);
    if(st==BC_OK&&PQntuples(rows)>20000)st=fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_CHOICE_SOURCE_LIMIT");
    for(int i=0;st==BC_OK&&i<PQntuples(rows);i++){
        uint64_t remaining=0;st=bc_api_deadline_remaining(req,&remaining,e);
        char *end=NULL;errno=0;unsigned long long n=PQgetisnull(rows,i,1)?0:strtoull(PQgetvalue(rows,i,1),&end,10);
        if(st==BC_OK&&(!end||*end||errno||!n||n>16777216u||strlen(PQgetvalue(rows,i,0))!=64))
            st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CHOICE_SOURCE_METADATA");
        BcArtifact artifact={.byte_length=(uint64_t)n};
        (void)snprintf(artifact.sha256,sizeof(artifact.sha256),"%s",PQgetvalue(rows,i,0));int fd=-1;
        if(st==BC_OK)st=bc_artifact_open_verified(cfg->artifacts,&artifact,&fd,e);
        if(fd>=0)(void)close(fd);
    }
    PQclear(rows);return st;
}
static BcStatus accepted(BcStore *s,BcSchemaRegistry *schemas,const char *project,
                         const ChoiceKind *kind,yyjson_val *value,const char *hash,
                         const char *review_kind,const char *review_id,const char *review_hash,
                         BcJson *review,BcError *e){
    BcStatus st=exact(s,schemas,project,review_kind,review_id,review_hash,review,e);
    yyjson_val *v=yyjson_doc_get_root(review->doc),*subject=NULL;
    if(st==BC_OK&&strcmp(text(v,"decision"),"accepted"))st=fail(e,BC_CONFLICT,"MAINTENANCE_CHOICE_REVIEW_CHANGED");
    if(st==BC_OK&&!strcmp(review_kind,"InputAcceptanceReview")){
        subject=get(v,"subject");
        if(strcmp(text(subject,"namespace"),"whole_life")||strcmp(text(subject,"definition"),kind->definition)||
           strcmp(text(get(subject,"revision"),"id"),text(value,"id"))||
           strcmp(text(get(subject,"revision"),"content_hash"),hash))
            st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CHOICE_REVIEW_SUBJECT");
    }else if(st==BC_OK){
        subject=get(v,"reviewed_subject");
        if(strcmp(text(subject,"definition"),kind->definition)||strcmp(text(subject,"id"),text(value,"id")))
            st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CHOICE_REVIEW_SUBJECT");
    }
    if(st==BC_OK&&strcmp(text(value,"review_state"),"accepted"))st=fail(e,BC_CONFLICT,"MAINTENANCE_CHOICE_REVIEW_CHANGED");
    yyjson_mut_doc *d=st==BC_OK?yyjson_mut_doc_new(NULL):NULL;
    yyjson_mut_val *copy=d?yyjson_val_mut_copy(d,value):NULL;
    if(d)yyjson_mut_doc_set_root(d,copy);
    if(st==BC_OK&&!copy)st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_CHOICE_MEMORY");
    if(copy)yyjson_mut_obj_remove_key(copy,"review_ref");
    yyjson_doc *interpreted=copy?yyjson_mut_doc_imut_copy(d,NULL):NULL;char interpreted_hash[65];
    if(st==BC_OK&&!interpreted)st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_CHOICE_MEMORY");
    if(st==BC_OK)st=bc_canonical_digest(s->allocator,BC_CANONICAL_WHOLE_LIFE,
        yyjson_doc_get_root(interpreted),"record",interpreted_hash,e);
    if(st==BC_OK&&strcmp(interpreted_hash,text(v,"interpreted_value_hash")))
        st=fail(e,BC_CONFLICT,"MAINTENANCE_CHOICE_REVIEW_CHANGED");
    yyjson_doc_free(interpreted);yyjson_mut_doc_free(d);
    return st;
}
BcStatus bc_api_declared_maintenance_choices(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,
    const BcApiRequest *req,const char *project,BcApiResponse *out,BcError *e){
    if(!cfg||!cfg->artifacts||!s||!s->authorized||!schemas||!req||!bc_api_identifier(project)||req->limit>200)
        return fail(e,BC_INVALID_INPUT,"MAINTENANCE_CHOICE_ARGUMENT");
    const char *query_kind=NULL;bool seen[3]={false};
    for(size_t i=0;i<req->query_count;i++){
        const char *name=req->queries[i].name;size_t at;
        if(!strcmp(name,"kind")){at=0;query_kind=req->queries[i].value;}
        else if(!strcmp(name,"cursor"))at=1;
        else if(!strcmp(name,"limit"))at=2;
        else return fail(e,BC_INVALID_INPUT,"QUERY_PARAMETER_UNSUPPORTED");
        if(seen[at])return fail(e,BC_INVALID_INPUT,"DUPLICATE_QUERY");
        seen[at]=true;
    }
    const ChoiceKind *kind=NULL;
    for(size_t i=0;query_kind&&i<sizeof(kinds)/sizeof(kinds[0]);i++)if(!strcmp(query_kind,kinds[i].query))kind=kinds+i;
    if(!kind)return fail(e,BC_INVALID_INPUT,"MAINTENANCE_CHOICE_KIND_REQUIRED");
    BcJson project_doc={0},resource={0};BcStatus st=bc_api_get_project(s,project,&project_doc,e);bc_json_free(&project_doc);
    char slot[128];(void)snprintf(slot,sizeof(slot),"resource.%s",kind->resource);PGresult *head=NULL;
    if(st==BC_OK)st=bc_api_db_query(s,"SELECT h.record_id::text,h.content_hash FROM carbon.heads h WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='whole_life' AND slot_kind=$3 "
        "AND slot_id=$2::uuid AND record_kind='ExtensionResourceRevision' FOR SHARE",3,
        (const char *[]){s->workspace,project,slot},&head,e);
    bool found=st==BC_OK&&PQntuples(head)==1;
    if(st==BC_OK&&PQntuples(head)>1)st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CHOICE_RESOURCE_AMBIGUOUS");
    char resource_id[37]={0},resource_hash[65]={0};
    if(st==BC_OK&&found){
        (void)snprintf(resource_id,sizeof(resource_id),"%s",PQgetvalue(head,0,0));
        (void)snprintf(resource_hash,sizeof(resource_hash),"%s",PQgetvalue(head,0,1));
        st=exact(s,schemas,project,"ExtensionResourceRevision",resource_id,resource_hash,&resource,e);
    }PQclear(head);
    yyjson_val *resource_value=yyjson_doc_get_root(resource.doc);
    if(st==BC_OK&&found&&strcmp(text(resource_value,"resource_type"),kind->resource))st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CHOICE_RESOURCE_KIND");
    BcRecordRef owner={"whole_life","ExtensionResourceRevision",resource_id,resource_hash,"record"};
    if(st==BC_OK&&found)st=source_files(cfg,s,req,project,&owner,e);
    char prefix[180],after[37]="00000000-0000-0000-0000-000000000000";
    (void)snprintf(prefix,sizeof(prefix),"mcs1:%s:%s:%s:",kind->query,resource_id,resource_hash);
    if(st==BC_OK&&req->cursor){size_t n=strlen(prefix),length=strlen(req->cursor);
        if(!found||length!=n+36||strncmp(req->cursor,prefix,n)||!bc_api_identifier(req->cursor+n))
            st=fail(e,BC_CONFLICT,"MAINTENANCE_CHOICE_CURSOR_STALE");
        else memcpy(after,req->cursor+n,37);
    }
    yyjson_val *values=get(get(resource_value,"payload"),kind->array);size_t count=yyjson_arr_size(values);
    if(st==BC_OK&&count>20000)st=fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_CHOICE_MEMBER_LIMIT");
    Member *members=st==BC_OK&&count?calloc(count,sizeof(*members)):NULL;
    if(st==BC_OK&&count&&!members)st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_CHOICE_MEMORY");
    for(size_t i=0;st==BC_OK&&i<count;i++){
        yyjson_val *v=yyjson_arr_get(values,i);if(!bc_api_identifier(text(v,"id")))st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CHOICE_MEMBER_ID");
        else members[i]=(Member){text(v,"id"),v};
    }
    if(st==BC_OK&&count>1){qsort(members,count,sizeof(*members),member_order);
        for(size_t i=1;i<count;i++)if(!strcmp(members[i-1].id,members[i].id)){st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CHOICE_MEMBER_DUPLICATE");break;}}
    size_t limit=req->limit?req->limit:50;char fetch[8];(void)snprintf(fetch,sizeof(fetch),"%zu",limit+1);PGresult *rows=NULL;
    if(st==BC_OK&&found)st=bc_api_db_query(s,
        "SELECT edge.target_id::text,edge.target_hash,h.record_kind,h.record_id::text,h.content_hash "
        "FROM carbon.record_edges edge JOIN carbon.heads h ON(h.workspace_id,h.project_id,h.namespace,h.slot_kind,h.slot_id)="
        "(edge.workspace_id,edge.project_id,'whole_life','review.'||edge.target_kind,edge.target_id) "
        "JOIN carbon.records review ON(review.workspace_id,review.project_id,review.namespace,review.kind,review.id,review.content_hash)="
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) "
        "WHERE edge.workspace_id=$1::uuid AND edge.project_id=$2::uuid AND edge.source_namespace='whole_life' "
        "AND edge.source_kind='ExtensionResourceRevision' AND edge.source_id=$3::uuid AND edge.source_hash=$4 "
        "AND edge.relation='entity' AND edge.target_namespace='whole_life' AND edge.target_kind=$5 "
        "AND edge.target_id>$6::uuid AND h.record_kind IN('InputAcceptanceReview','InputReviewDecision') "
        "AND convert_from(review.canonical_bytes,'UTF8')::jsonb->>'decision'='accepted' "
        "ORDER BY edge.target_id LIMIT $7::integer FOR SHARE OF h",7,
        (const char *[]){s->workspace,project,resource_id,resource_hash,kind->definition,after,fetch},&rows,e);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *v=d?yyjson_mut_obj(d):NULL,*items=d?yyjson_mut_arr(d):NULL;
    if(d)yyjson_mut_doc_set_root(d,v);
    bool ok=v&&items&&bc_api_put_string(d,v,"workspace_id",s->workspace)&&bc_api_put_string(d,v,"project_id",project)&&
        bc_api_put_string(d,v,"kind",kind->query)&&bc_api_put_string(d,v,"resource_type",kind->resource)&&
        yyjson_mut_obj_add_val(d,v,"resource_revision",found?pin(d,resource_id,resource_hash):yyjson_mut_null(d))&&yyjson_mut_obj_add_val(d,v,"items",items);
    size_t available=rows?(size_t)PQntuples(rows):0,included=available<limit?available:limit;
    for(size_t i=0;st==BC_OK&&ok&&i<included;i++){
        Member key={PQgetvalue(rows,(int)i,0),NULL},*member=count?bsearch(&key,members,count,sizeof(*members),member_order):NULL;char hash[65];
        if(!member){st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CHOICE_MEMBER_MISSING");break;}
        st=bc_canonical_digest(s->allocator,BC_CANONICAL_WHOLE_LIFE,member->value,"record",hash,e);
        if(st==BC_OK&&strcmp(hash,PQgetvalue(rows,(int)i,1)))st=fail(e,BC_STORAGE_FAILURE,"MAINTENANCE_CHOICE_MEMBER_INTEGRITY");
        BcJson review={0};
        if(st==BC_OK)st=accepted(s,schemas,project,kind,member->value,hash,PQgetvalue(rows,(int)i,2),
            PQgetvalue(rows,(int)i,3),PQgetvalue(rows,(int)i,4),&review,e);
        if(st==BC_OK){
            BcRecordRef review_ref={"whole_life",PQgetvalue(rows,(int)i,2),PQgetvalue(rows,(int)i,3),PQgetvalue(rows,(int)i,4),"record"};
            st=source_files(cfg,s,req,project,&review_ref,e);
        }
        if(st!=BC_OK){bc_json_free(&review);break;}
        yyjson_mut_val *item=yyjson_mut_obj(d),*selection=yyjson_mut_obj(d),*acceptance=yyjson_mut_obj(d);
        const char *label=text(member->value,"name");if(!*label||strlen(label)>200)label=kind->label;
        ok=ok&&item&&selection&&acceptance&&bc_api_put_string(d,item,"label",label)&&
            bc_api_put_string(d,selection,"definition",kind->definition)&&
            yyjson_mut_obj_add_val(d,selection,"revision",pin(d,member->id,hash))&&
            yyjson_mut_obj_add_val(d,selection,"resource_revision",pin(d,resource_id,resource_hash))&&
            bc_api_put_string(d,acceptance,"kind",PQgetvalue(rows,(int)i,2))&&
            yyjson_mut_obj_add_val(d,acceptance,"revision",pin(d,PQgetvalue(rows,(int)i,3),PQgetvalue(rows,(int)i,4)))&&
            yyjson_mut_obj_add_val(d,selection,"acceptance_revision",acceptance)&&yyjson_mut_obj_add_val(d,item,"selection",selection)&&
            yyjson_mut_obj_add_val(d,item,"value",yyjson_val_mut_copy(d,member->value))&&yyjson_mut_arr_append(items,item);
        bc_json_free(&review);
    }
    if(st==BC_OK&&available>included){char cursor[220];(void)snprintf(cursor,sizeof(cursor),"%s%s",prefix,PQgetvalue(rows,(int)included-1,0));ok=ok&&bc_api_put_string(d,v,"next_cursor",cursor);}
    else ok=ok&&yyjson_mut_obj_add_null(d,v,"next_cursor");
    BcString bytes={0};BcJson page={0};
    if(st==BC_OK&&!ok)st=fail(e,BC_OUT_OF_MEMORY,"MAINTENANCE_CHOICE_MEMORY");
    if(st==BC_OK)st=bc_api_serialize(d,&bytes,e);
    if(st==BC_OK&&bytes.len>4194304u)st=fail(e,BC_RESOURCE_LIMIT,"MAINTENANCE_CHOICE_PAGE_LIMIT");
    if(st==BC_OK)st=bc_json_parse(s->allocator,bytes.data,bytes.len,NULL,&page,e);
    if(st==BC_OK)st=bc_api_json_response_for(schemas,"maintenance_rt","SourceSelectionPage",&page,200,out,e);
    if(st==BC_OK)(void)snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",project);
    bc_json_free(&page);bc_string_free(&bytes);yyjson_mut_doc_free(d);PQclear(rows);free(members);bc_json_free(&resource);return st;
}
