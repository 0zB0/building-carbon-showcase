#include "physical_previews.h"
#include "declared_maintenance.h"
#include "physical_sources.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PP_BYTES (256u*1024u*1024u)
#define PP_ITEMS 200000u
static yyjson_val *f(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static const char *s(yyjson_val *v,const char *key){const char *text=yyjson_get_str(f(v,key));return text?text:"";}
static BcStatus fail(BcError *e,BcStatus st,const char *code){return bc_api_error(e,st,code);}
typedef struct {yyjson_mut_doc *doc;BcStatus status;BcError *error;} Pp;
static void memory(Pp *p){if(p->status==BC_OK)p->status=fail(p->error,BC_OUT_OF_MEMORY,"PHYSICAL_PREVIEW_MEMORY");}
static void put(Pp *p,yyjson_mut_val *v,const char *key,yyjson_mut_val *value){if(p->status==BC_OK&&(!v||!value||!yyjson_mut_obj_add_val(p->doc,v,key,value)))memory(p);}
static void copy(Pp *p,yyjson_mut_val *v,const char *key,yyjson_val *value){put(p,v,key,value?yyjson_val_mut_copy(p->doc,value):NULL);}
static void text(Pp *p,yyjson_mut_val *v,const char *key,const char *value){put(p,v,key,yyjson_mut_strcpy(p->doc,value));}
static void append(Pp *p,yyjson_mut_val *a,yyjson_mut_val *value){if(p->status==BC_OK&&(!a||!value||!yyjson_mut_arr_append(a,value)))memory(p);}
static yyjson_mut_val *pin(Pp *p,yyjson_val *value){yyjson_mut_val *v=yyjson_mut_obj(p->doc);copy(p,v,"id",f(value,"id"));copy(p,v,"content_hash",f(value,"content_hash"));return v;}
static yyjson_mut_val *external_pin(Pp *p,yyjson_val *value){char hash[65];if(p->status==BC_OK)p->status=bc_canonical_digest(&bc_system_allocator,BC_CANONICAL_BASE,value,"record",hash,p->error);yyjson_mut_val *v=yyjson_mut_obj(p->doc);copy(p,v,"id",f(value,"id"));if(p->status==BC_OK)text(p,v,"content_hash",hash);return v;}
static BcStatus freeze(yyjson_mut_doc *d,BcJson *out,BcError *e){BcString raw={0};BcStatus st=bc_api_serialize(d,&raw,e);if(st==BC_OK&&raw.len>PP_BYTES)st=fail(e,BC_RESOURCE_LIMIT,"PHYSICAL_PREVIEW_BYTES_LIMIT");if(st==BC_OK)st=bc_calculation_private_parse(&bc_system_allocator,raw.data,raw.len,out,e);
    bc_string_free(&raw);return st;}
static BcStatus array_hash(yyjson_val *rows,char hash[65],BcError *e){BcString raw={0};BcStatus st=bc_canonical_encode_ex(&bc_system_allocator,BC_CANONICAL_BASE,rows,"",PP_BYTES,&raw,e);if(st==BC_OK)st=bc_sha256(raw.data,raw.len,hash,e);bc_string_free(&raw);return st;}
typedef struct {yyjson_val **items;size_t count;const char *key;} PpIndex;
static int id_order(const void *a,const void *b){return strcmp(s(*(yyjson_val *const *)a,"id"),s(*(yyjson_val *const *)b,"id"));}
static int selection_order(const void *a,const void *b){int order=strcmp(s(*(yyjson_val *const *)a,"physical_flow_id"),s(*(yyjson_val *const *)b,"physical_flow_id"));return order?order:strcmp(s(*(yyjson_val *const *)a,"report_set_id"),s(*(yyjson_val *const *)b,"report_set_id"));}
static PpIndex index_rows(Pp *p,yyjson_val *rows,bool selections){PpIndex out={.count=yyjson_arr_size(rows),.key=selections?"physical_flow_id":"id"};if(out.count>PP_ITEMS){p->status=fail(p->error,BC_RESOURCE_LIMIT,"PHYSICAL_PREVIEW_ITEM_LIMIT");return out;}out.items=malloc((out.count?out.count:1)*sizeof(*out.items));if(!out.items){memory(p);return out;}for(size_t i=0;i<out.count;i++)out.items[i]=yyjson_arr_get(rows,i);qsort(out.items,out.count,sizeof(*out.items),selections?selection_order:id_order);return out;}
static size_t lower(PpIndex *index,const char *id){size_t lo=0,hi=index->count;while(lo<hi){size_t mid=lo+(hi-lo)/2;if(strcmp(s(index->items[mid],index->key),id)<0)lo=mid+1;else hi=mid;}return lo;}
static yyjson_val *lookup(PpIndex *index,const char *id){if(!index->items)return NULL;size_t i=lower(index,id);return i<index->count&&!strcmp(s(index->items[i],index->key),id)?index->items[i]:NULL;}
static void add_unique_text(Pp *p,yyjson_mut_val *a,const char *value){for(size_t i=0;i<yyjson_mut_arr_size(a);i++)if(!strcmp(yyjson_mut_get_str(yyjson_mut_arr_get(a,i)),value))return;append(p,a,yyjson_mut_strcpy(p->doc,value));}
static void add_unique_pin(Pp *p,yyjson_mut_val *a,yyjson_val *value){for(size_t i=0;i<yyjson_mut_arr_size(a);i++)if(!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(yyjson_mut_arr_get(a,i),"id")),s(value,"id")))return;append(p,a,pin(p,value));}
static int choice_order(const void *a,const void *b){yyjson_val *av=*(yyjson_val *const *)a,*bv=*(yyjson_val *const *)b;const char *key=f(av,"line_revision")?"line_revision":"flow_revision";int order=strcmp(s(f(av,key),"id"),s(f(bv,key),"id"));if(!order)order=strcmp(s(f(av,key),"content_hash"),s(f(bv,key),"content_hash"));if(!order&&f(av,"snapshot_index_revision"))order=strcmp(s(f(av,"snapshot_index_revision"),"id"),s(f(bv,"snapshot_index_revision"),"id"));return order;}
static BcStatus sort_choices(Pp *p,yyjson_mut_val *root,const char *key){BcJson value={0};BcStatus st=freeze(p->doc,&value,p->error);yyjson_val *rows=f(yyjson_doc_get_root(value.doc),key);size_t count=yyjson_arr_size(rows);yyjson_val **ordered=st==BC_OK?malloc((count?count:1)*sizeof(*ordered)):NULL;if(st==BC_OK&&!ordered)st=fail(p->error,BC_OUT_OF_MEMORY,"PHYSICAL_PREVIEW_MEMORY");for(size_t i=0;st==BC_OK&&i<count;i++)ordered[i]=yyjson_arr_get(rows,i);if(st==BC_OK)qsort(ordered,count,sizeof(*ordered),choice_order);yyjson_mut_val *next=yyjson_mut_arr(p->doc);for(size_t i=0;st==BC_OK&&i<count;i++)if(!yyjson_mut_arr_append(next,yyjson_val_mut_copy(p->doc,ordered[i])))st=fail(p->error,BC_OUT_OF_MEMORY,"PHYSICAL_PREVIEW_MEMORY");if(st==BC_OK){yyjson_mut_obj_remove_key(root,key);if(!yyjson_mut_obj_add_val(p->doc,root,key,next))st=fail(p->error,BC_OUT_OF_MEMORY,"PHYSICAL_PREVIEW_MEMORY");}free(ordered);bc_json_free(&value);return st;}
static size_t size_number(yyjson_val *value){BcStringView raw=bc_json_number(value);size_t out=0;if(!raw.len)return SIZE_MAX;for(size_t i=0;i<raw.len;i++){unsigned char ch=(unsigned char)raw.data[i];if(ch<'0'||ch>'9'||out>(SIZE_MAX-(size_t)(ch-'0'))/10)return SIZE_MAX;out=out*10+(size_t)(ch-'0');}return out;}
static BcStatus get_document(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const char *id,BcJson *out,char project[37],BcError *e){
    *out=(BcJson){0};PGresult *rows=NULL;BcStatus st=bc_api_heavy_guard(store,e);if(st==BC_OK)st=bc_api_db_query(store,"SELECT project_id::text,content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND namespace='base' AND kind='PhysicalPreviewDetails' AND id=$2::uuid ORDER BY project_id LIMIT 2",2,(const char *[]){store->workspace,id},&rows,e);
    if(st==BC_OK&&PQntuples(rows)!=1)st=fail(e,BC_INVALID_INPUT,"PHYSICAL_PREVIEW_NOT_FOUND");
    BcString raw={0};char expected[65]={0};if(st==BC_OK){(void)snprintf(project,37,"%s",PQgetvalue(rows,0,0));(void)snprintf(expected,sizeof(expected),"%s",PQgetvalue(rows,0,1));BcRecordRef ref={"base","PhysicalPreviewDetails",id,expected,"record"};st=bc_store_record_get(store,project,&ref,&raw,e);}PQclear(rows);
    if(st==BC_OK)st=bc_calculation_private_parse(store->allocator,raw.data,raw.len,out,e);
    bc_string_free(&raw);
    yyjson_val *v=yyjson_doc_get_root(out->doc),*index=f(v,"index");char digest[65];
    if(st==BC_OK)st=bc_schema_validate_ex(schemas,"physical_rt","PhysicalPreviewDocument",v,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    if(st==BC_OK)st=bc_canonical_digest_ex(store->allocator,BC_CANONICAL_BASE,v,"record",PP_BYTES,digest,e);
    if(st==BC_OK&&(strcmp(expected,digest)||strcmp(s(v,"content_hash"),digest)||strcmp(s(v,"id"),id)||strcmp(s(v,"project_id"),project)||strcmp(s(index,"id"),id)||strcmp(s(index,"project_id"),project)))st=fail(e,BC_STORAGE_FAILURE,"PHYSICAL_PREVIEW_INTEGRITY");
    if(st==BC_OK)st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,index,"record",digest,e);
    if(st==BC_OK&&strcmp(digest,s(index,"content_hash")))st=fail(e,BC_STORAGE_FAILURE,"PHYSICAL_PREVIEW_INTEGRITY");
    const char *arrays[]={"flows","source_lines"},*hashes[]={"flow_choices_hash","source_line_choices_hash"},*counts[]={"flow_count","source_line_count"};
    for(size_t i=0;st==BC_OK&&i<2;i++){st=array_hash(f(v,arrays[i]),digest,e);if(st==BC_OK&&(strcmp(digest,s(index,hashes[i]))||size_number(f(index,counts[i]))!=yyjson_arr_size(f(v,arrays[i]))))st=fail(e,BC_STORAGE_FAILURE,"PHYSICAL_PREVIEW_ARRAY_INTEGRITY");}
    size_t budget=512u*1024u*1024u;yyjson_val *refs=f(index,"source_snapshot_refs");
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(refs);i++){
        yyjson_val *ref=yyjson_arr_get(refs,i);BcRecordRef pin_ref={"base","CalculationSnapshotIndex",s(ref,"id"),s(ref,"content_hash"),"record"};BcString index_raw={0};st=bc_store_record_get(store,project,&pin_ref,&index_raw,e);bc_string_free(&index_raw);BcJson snap={0};if(st==BC_OK)st=bc_api_physical_snapshot_read(cfg,store,schemas,project,s(ref,"id"),&budget,&snap,e);bc_json_free(&snap);
    }
    if(st!=BC_OK)bc_json_free(out);
    return st;
}
BcStatus bc_api_physical_preview_publish(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const char *project,yyjson_val *request,yyjson_val *preview,const BcScenarioCommandContext *context,const BcScenarioCommandMetadata *metadata,BcError *e){
    Pp p={.doc=yyjson_mut_doc_new(NULL),.status=BC_OK,.error=e};if(!p.doc)return fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_PREVIEW_MEMORY");
    yyjson_mut_val *root=yyjson_mut_obj(p.doc),*index=yyjson_mut_obj(p.doc),*flows=yyjson_mut_arr(p.doc),*lines=yyjson_mut_arr(p.doc),*snapshots=yyjson_mut_arr(p.doc);yyjson_mut_doc_set_root(p.doc,root);
    const char *keys[]={"id","workspace_id","project_id","created_at","created_by"};for(size_t i=0;i<5;i++){copy(&p,root,keys[i],f(preview,keys[i]));copy(&p,index,keys[i],f(preview,keys[i]));}
    put(&p,root,"index",index);put(&p,root,"flows",flows);put(&p,root,"source_lines",lines);put(&p,index,"source_snapshot_refs",snapshots);yyjson_mut_val *preview_pin=yyjson_mut_obj(p.doc);copy(&p,preview_pin,"id",f(preview,"id"));copy(&p,preview_pin,"content_hash",f(preview,"preview_hash"));put(&p,index,"preview_revision",preview_pin);copy(&p,index,"preview_hash",f(preview,"preview_hash"));copy(&p,index,"expires_at",f(preview,"expires_at"));put(&p,index,"project_revision",pin(&p,context->proposed_sources->project_revision));put(&p,index,"methodology_profile_revision",pin(&p,context->proposed_sources->methodology_profile));copy(&p,index,"base_scenario_revision",f(preview,"base_scenario_revision"));
    BcJson inspection={0};BcError inspection_error={0};BcScenarioLimits limits=bc_scenario_limits();limits.max_records=160000u;limits.max_events=200000u;limits.max_reference_checks=2000000u;
    BcStatus inspected=p.status==BC_OK?bc_scenario_command_physical_preview(store->allocator,schemas,request,context,metadata,&limits,&inspection,&inspection_error):p.status;
    if(inspected==BC_OUT_OF_MEMORY||inspected==BC_RESOURCE_LIMIT||inspected==BC_CANCELLED){p.status=inspected;*e=inspection_error;}
    if(p.status==BC_OK&&inspected==BC_OK){
        yyjson_val *v=yyjson_doc_get_root(inspection.doc);PpIndex flow_index=index_rows(&p,f(v,"physical_flows"),false),events=index_rows(&p,f(v,"lifecycle_events"),false),factors=index_rows(&p,f(v,"factor_observations"),false),selections=index_rows(&p,f(v,"factor_selections"),true);
        for(size_t i=0;p.status==BC_OK&&i<flow_index.count;i++){
            yyjson_val *flow=flow_index.items[i],*event=lookup(&events,s(flow,"event_id"));yyjson_mut_val *choice=yyjson_mut_obj(p.doc),*reports=yyjson_mut_arr(p.doc),*impacts=yyjson_mut_arr(p.doc);
            if(!event){p.status=fail(e,BC_STORAGE_FAILURE,"PHYSICAL_PREVIEW_EVENT_MISSING");break;}
            put(&p,choice,"flow_revision",pin(&p,flow));copy(&p,choice,"flow",flow);copy(&p,choice,"event",event);put(&p,choice,"report_set_ids",reports);put(&p,choice,"factor_observation_refs",impacts);
            for(size_t j=lower(&selections,s(flow,"id"));p.status==BC_OK&&j<selections.count&&!strcmp(s(selections.items[j],"physical_flow_id"),s(flow,"id"));j++){
                yyjson_val *selection=selections.items[j];add_unique_text(&p,reports,s(selection,"report_set_id"));yyjson_val *ids=f(selection,"factor_observation_ids");
                for(size_t k=0;p.status==BC_OK&&k<yyjson_arr_size(ids);k++){yyjson_val *impact=lookup(&factors,yyjson_get_str(yyjson_arr_get(ids,k)));if(!impact)p.status=fail(e,BC_STORAGE_FAILURE,"PHYSICAL_PREVIEW_FACTOR_MISSING");else add_unique_pin(&p,impacts,impact);}
            }
            append(&p,flows,choice);
        }
        free(flow_index.items);free(events.items);free(factors.items);free(selections.items);
    }
    if(p.status==BC_OK&&inspected==BC_OK&&yyjson_arr_size(context->proposed_sources->maintenance_bindings)){
        BcRecordRef owner={"base","ChangePreview",s(preview,"id"),s(preview,"preview_hash"),"preview"};
        p.status=bc_api_declared_maintenance_capture(store,schemas,cfg->artifacts,project,
            context->proposed_sources->maintenance_bindings,yyjson_doc_get_root(inspection.doc),&owner,metadata->created_at,e);
    }
    bc_json_free(&inspection);
    PGresult *rows=NULL;yyjson_val *base=context->base_sources->scenario_revision;
    if(p.status==BC_OK)p.status=bc_api_db_query(store,"SELECT snapshot_id::text,index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND scenario_revision_id=$3::uuid AND scenario_hash=$4 ORDER BY snapshot_id LIMIT 17",4,(const char *[]){store->workspace,project,s(base,"id"),s(base,"content_hash")},&rows,e);
    if(p.status==BC_OK&&PQntuples(rows)>16)p.status=fail(e,BC_RESOURCE_LIMIT,"PHYSICAL_PREVIEW_SNAPSHOT_LIMIT");
    size_t budget=512u*1024u*1024u;
    for(int i=0;p.status==BC_OK&&i<PQntuples(rows);i++){
        BcJson snapshot={0};p.status=bc_api_physical_snapshot_read(cfg,store,schemas,project,PQgetvalue(rows,i,0),&budget,&snapshot,e);yyjson_val *snap=yyjson_doc_get_root(snapshot.doc),*bundle=f(snap,"input_bundle");
        yyjson_mut_val *snapshot_ref=yyjson_mut_obj(p.doc);text(&p,snapshot_ref,"id",PQgetvalue(rows,i,0));text(&p,snapshot_ref,"content_hash",PQgetvalue(rows,i,1));append(&p,snapshots,snapshot_ref);
        PpIndex source_flows=index_rows(&p,f(bundle,"physical_flows"),false),source_events=index_rows(&p,f(bundle,"lifecycle_events"),false);yyjson_val *source_lines=f(snap,"lines");
        for(size_t j=0;p.status==BC_OK&&j<yyjson_arr_size(source_lines);j++){
            if(yyjson_mut_arr_size(lines)>=PP_ITEMS){p.status=fail(e,BC_RESOURCE_LIMIT,"PHYSICAL_PREVIEW_ITEM_LIMIT");break;}
            yyjson_val *line=yyjson_arr_get(source_lines,j),*flow=lookup(&source_flows,s(line,"physical_flow_id")),*event=lookup(&source_events,s(line,"event_id"));
            if(!flow||!event){p.status=fail(e,BC_STORAGE_FAILURE,"PHYSICAL_PREVIEW_LINE_SOURCE_MISSING");break;}
            yyjson_mut_val *choice=yyjson_mut_obj(p.doc);put(&p,choice,"line_revision",external_pin(&p,line));copy(&p,choice,"line",line);copy(&p,choice,"flow",flow);copy(&p,choice,"event",event);put(&p,choice,"snapshot_index_revision",yyjson_mut_val_mut_copy(p.doc,snapshot_ref));append(&p,lines,choice);
        }
        free(source_flows.items);free(source_events.items);bc_json_free(&snapshot);
    }
    PQclear(rows);
    if(p.status==BC_OK)p.status=sort_choices(&p,root,"flows");
    if(p.status==BC_OK)p.status=sort_choices(&p,root,"source_lines");
    BcJson pre={0};if(p.status==BC_OK)p.status=freeze(p.doc,&pre,e);char hash[65];yyjson_val *value=yyjson_doc_get_root(pre.doc);
    if(p.status==BC_OK)p.status=array_hash(f(value,"flows"),hash,e);
    if(p.status==BC_OK)text(&p,index,"flow_choices_hash",hash);
    if(p.status==BC_OK)p.status=array_hash(f(value,"source_lines"),hash,e);
    if(p.status==BC_OK)text(&p,index,"source_line_choices_hash",hash);
    if(p.status==BC_OK){put(&p,index,"flow_count",yyjson_mut_uint(p.doc,yyjson_arr_size(f(value,"flows"))));put(&p,index,"source_line_count",yyjson_mut_uint(p.doc,yyjson_arr_size(f(value,"source_lines"))));}
    bc_json_free(&pre);yyjson_mut_doc_set_root(p.doc,index);if(p.status==BC_OK)p.status=bc_api_seal(p.doc,hash,e);yyjson_mut_doc_set_root(p.doc,root);if(p.status==BC_OK)p.status=bc_api_seal(p.doc,hash,e);
    BcJson document={0};if(p.status==BC_OK)p.status=freeze(p.doc,&document,e);value=yyjson_doc_get_root(document.doc);
    if(p.status==BC_OK)p.status=bc_schema_validate_ex(schemas,"physical_rt","PhysicalPreviewDocument",value,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    BcString raw={0};if(p.status==BC_OK)p.status=bc_api_serialize(p.doc,&raw,e);BcRecordRef doc_ref={"base","PhysicalPreviewDetails",s(preview,"id"),hash,"record"};if(p.status==BC_OK)p.status=bc_store_record_put(store,project,&doc_ref,(BcStringView){raw.data,raw.len},e);
    BcRecordRef preview_ref={"base","ChangePreview",s(preview,"id"),s(preview,"preview_hash"),"preview"};if(p.status==BC_OK)p.status=bc_store_link(store,project,&doc_ref,"physical_preview_details",&preview_ref,e);
    yyjson_val *refs=f(f(value,"index"),"source_snapshot_refs");for(size_t i=0;p.status==BC_OK&&i<yyjson_arr_size(refs);i++){yyjson_val *ref=yyjson_arr_get(refs,i);BcRecordRef target={"base","CalculationSnapshotIndex",s(ref,"id"),s(ref,"content_hash"),"record"};p.status=bc_store_link(store,project,&doc_ref,"source_snapshot",&target,e);}
    bc_string_free(&raw);bc_json_free(&document);yyjson_mut_doc_free(p.doc);return p.status;
}
static const char *query(const BcApiRequest *request,const char *key){for(size_t i=0;i<request->query_count;i++)if(!strcmp(request->queries[i].name,key))return request->queries[i].value;return NULL;}
BcStatus bc_api_physical_preview_records(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const BcApiRequest *request,const char *id,BcApiResponse *out,BcError *e){
    if(!bc_api_identifier(id))return fail(e,BC_INVALID_INPUT,"PHYSICAL_PREVIEW_ID_INVALID");
    const char *kind=query(request,"kind");if(!kind||(strcmp(kind,"flow")&&strcmp(kind,"source_line")))return fail(e,BC_INVALID_INPUT,"PHYSICAL_PREVIEW_KIND_INVALID");
    size_t limit=50,offset=0;const char *limit_text=query(request,"limit"),*cursor=query(request,"cursor");
    if(limit_text){char *end=NULL;errno=0;unsigned long parsed=strtoul(limit_text,&end,10);if(errno||!end||*end||!parsed||parsed>200)return fail(e,BC_INVALID_INPUT,"PHYSICAL_PREVIEW_LIMIT_INVALID");limit=(size_t)parsed;}
    BcJson doc={0};char project[37]={0};BcStatus st=get_document(cfg,store,schemas,id,&doc,project,e);yyjson_val *value=yyjson_doc_get_root(doc.doc),*index=f(value,"index");
    if(st==BC_OK&&cursor){char expected[100];int n=snprintf(expected,sizeof(expected),"physical.%s.%s.",kind,s(index,"content_hash"));size_t len=n>0?(size_t)n:0;char *end=NULL;errno=0;unsigned long parsed=0;if(!len||strncmp(cursor,expected,len))st=fail(e,BC_INVALID_INPUT,"PHYSICAL_PREVIEW_CURSOR_INVALID");else{parsed=strtoul(cursor+len,&end,10);if(errno||end==cursor+len||*end||parsed>PP_ITEMS)st=fail(e,BC_INVALID_INPUT,"PHYSICAL_PREVIEW_CURSOR_INVALID");else offset=(size_t)parsed;}}
    yyjson_val *rows=f(value,!strcmp(kind,"flow")?"flows":"source_lines");size_t count=yyjson_arr_size(rows);if(st==BC_OK&&offset>count)st=fail(e,BC_INVALID_INPUT,"PHYSICAL_PREVIEW_CURSOR_INVALID");
    Pp p={.doc=yyjson_mut_doc_new(NULL),.status=st,.error=e};if(!p.doc){bc_json_free(&doc);return fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_PREVIEW_MEMORY");}
    yyjson_mut_val *root=yyjson_mut_obj(p.doc),*items=yyjson_mut_arr(p.doc);yyjson_mut_doc_set_root(p.doc,root);copy(&p,root,"index",index);text(&p,root,"kind",kind);put(&p,root,"items",items);
    size_t end=offset+limit;if(end>count)end=count;for(size_t i=offset;p.status==BC_OK&&i<end;i++)append(&p,items,yyjson_val_mut_copy(p.doc,yyjson_arr_get(rows,i)));
    if(end<count){char next[160];(void)snprintf(next,sizeof(next),"physical.%s.%s.%zu",kind,s(index,"content_hash"),end);text(&p,root,"next_cursor",next);}else put(&p,root,"next_cursor",yyjson_mut_null(p.doc));
    BcJson page={0};if(p.status==BC_OK)p.status=freeze(p.doc,&page,e);if(p.status==BC_OK)p.status=bc_api_json_response_for(schemas,"physical_rt","PhysicalRecordPage",&page,200,out,e);if(p.status==BC_OK)(void)snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",project);
    bc_json_free(&page);bc_json_free(&doc);yyjson_mut_doc_free(p.doc);return p.status;
}
static bool same_pin(yyjson_val *a,yyjson_val *b){return !strcmp(s(a,"id"),s(b,"id"))&&!strcmp(s(a,"content_hash"),s(b,"content_hash"));}
static bool choice_matches(yyjson_val *choice,yyjson_val *wanted){return same_pin(f(choice,"line_revision"),f(wanted,"line_revision"))&&same_pin(f(choice,"snapshot_index_revision"),f(wanted,"snapshot_index_revision"));}
BcStatus bc_api_physical_lifecycle_write(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const BcApiRequest *request,const char *project,yyjson_val *body,BcApiResponse *out,BcError *e){
    if(!bc_api_identifier(project))return fail(e,BC_INVALID_INPUT,"PROJECT_ID_INVALID");
    (void)snprintf(out->authorized_project,sizeof(out->authorized_project),"%s",project);
    BcStatus st=bc_schema_validate(schemas,"physical_rt","PhysicalLifecycleResourceWrite",body,e);bool replayed=false;char request_hash[65];
    if(st==BC_OK)st=bc_api_replay(store,request,"writePhysicalLifecycleResource",project,body,request_hash,&replayed,out,e);
    yyjson_val *preview_ref=f(body,"preview_revision");BcJson details={0};char actual_project[37]={0};
    if(st==BC_OK)st=get_document(cfg,store,schemas,s(preview_ref,"id"),&details,actual_project,e);
    yyjson_val *doc=yyjson_doc_get_root(details.doc),*index=f(doc,"index");
    if(st==BC_OK&&(strcmp(actual_project,project)||!same_pin(preview_ref,f(index,"preview_revision"))))st=fail(e,BC_CONFLICT,"PHYSICAL_PREVIEW_PIN_MISMATCH");
    if(st==BC_OK&&replayed){BcJson receipt={0};st=bc_json_parse(store->allocator,out->body.data,out->body.len,NULL,&receipt,e);if(st==BC_OK)st=bc_api_override_sources_access(cfg,store,schemas,project,f(yyjson_doc_get_root(receipt.doc),"payload"),e);bc_json_free(&receipt);bc_json_free(&details);return st;}
    BcJson current={0};if(st==BC_OK)st=bc_api_project_guard(store,request,project,true,&current,e);
    yyjson_val *current_project=yyjson_doc_get_root(current.doc);
    if(st==BC_OK&&(!same_pin(f(index,"project_revision"),current_project)||strcmp(s(f(index,"methodology_profile_revision"),"id"),s(current_project,"methodology_profile_revision_id"))))st=fail(e,BC_CONFLICT,"PHYSICAL_PREVIEW_CURRENT_INPUT_CHANGED");
    PGresult *rows=NULL;yyjson_val *base=f(index,"base_scenario_revision");
    if(st==BC_OK)st=bc_api_db_query(store,"SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' AND slot_kind='scenario' AND record_kind='ScenarioRevision' AND record_id=$3::uuid AND content_hash=$4 AND $5::timestamptz>clock_timestamp() LIMIT 1",5,(const char *[]){store->workspace,project,s(base,"id"),s(base,"content_hash"),s(index,"expires_at")},&rows,e);
    if(st==BC_OK&&PQntuples(rows)!=1)st=fail(e,BC_CONFLICT,"PHYSICAL_PREVIEW_STALE");
    PQclear(rows);
    yyjson_val *write=f(body,"resource_write"),*plan=f(write,"payload"),*choices=f(body,"source_line_choices"),*instructions=f(plan,"process_overrides"),*available=f(doc,"source_lines"),*flows=f(doc,"flows");
    if(st==BC_OK&&yyjson_arr_size(choices)!=yyjson_arr_size(instructions))st=fail(e,BC_INVALID_INPUT,"PHYSICAL_SOURCE_CHOICE_COUNT");
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(instructions);i++){
        yyjson_val *instruction=yyjson_arr_get(instructions,i),*chosen=NULL,*source=NULL;size_t matches=0;
        if(strcmp(s(instruction,"mode"),"replace_whole_aggregate")){st=fail(e,BC_CAPABILITY_UNAVAILABLE,"AGGREGATE_NOT_DECOMPOSABLE");break;}
        for(size_t j=0;j<yyjson_arr_size(choices);j++)if(!strcmp(s(f(yyjson_arr_get(choices,j),"line_revision"),"id"),s(instruction,"source_contribution_id"))){chosen=yyjson_arr_get(choices,j);matches++;}
        if(matches!=1){st=fail(e,BC_INVALID_INPUT,"PHYSICAL_SOURCE_CHOICE_MISSING");break;}
        for(size_t j=0;j<yyjson_arr_size(available);j++)if(choice_matches(yyjson_arr_get(available,j),chosen))source=yyjson_arr_get(available,j);
        if(!source){st=fail(e,BC_CONFLICT,"PHYSICAL_SOURCE_CHOICE_CHANGED");break;}
        yyjson_val *ids=f(instruction,"replacement_flow_ids");for(size_t j=0;st==BC_OK&&j<yyjson_arr_size(ids);j++){
            const char *id=yyjson_get_str(yyjson_arr_get(ids,j));yyjson_val *selected=NULL;
            for(size_t k=0;k<yyjson_arr_size(flows);k++)if(!strcmp(s(f(yyjson_arr_get(flows,k),"flow_revision"),"id"),id))selected=yyjson_arr_get(flows,k);
            if(!selected||strcmp(s(f(selected,"flow"),"scope_id"),s(f(source,"line"),"scope_id"))||strcmp(s(f(selected,"event"),"time_years"),s(f(source,"line"),"event_time_years"))){st=fail(e,BC_INVALID_INPUT,"PHYSICAL_OVERRIDE_FLOW_CHOICE_MISSING");break;}
        }
    }
    Pp p={.doc=yyjson_mut_doc_new(NULL),.status=st,.error=e};if(!p.doc)p.status=fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_PREVIEW_MEMORY");
    yyjson_mut_val *context=p.doc?yyjson_mut_obj(p.doc):NULL;if(p.doc)yyjson_mut_doc_set_root(p.doc,context);put(&p,context,"details_revision",pin(&p,doc));copy(&p,context,"source_line_choices",choices);
    BcJson selected_context={0};if(p.status==BC_OK)p.status=freeze(p.doc,&selected_context,e);
    BcApiRequest delegated=*request;delegated.method="PUT";
    if(p.status==BC_OK)p.status=bc_api_project_resource_with_physical_choices(cfg,store,schemas,&delegated,project,write,yyjson_doc_get_root(selected_context.doc),out,e);
    if(p.status==BC_OK)p.status=bc_store_idempotency_finish(store,"writePhysicalLifecycleResource",project,request->idempotency_key,request_hash,201,(BcStringView){out->body.data,out->body.len},e);
    bc_json_free(&selected_context);yyjson_mut_doc_free(p.doc);bc_json_free(&current);bc_json_free(&details);return p.status;
}
