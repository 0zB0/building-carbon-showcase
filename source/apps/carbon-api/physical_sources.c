#define _POSIX_C_SOURCE 200809L
#include "physical_sources.h"
#include "bc/calculation_jobs.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define PHYSICAL_SOURCE_BYTES (512u*1024u*1024u)
static yyjson_val *f(yyjson_val *v,const char *key){return yyjson_obj_get(v,key);}
static const char *s(yyjson_val *v,const char *key){const char *t=yyjson_get_str(f(v,key));return t?t:"";}
static yyjson_val *by_id(yyjson_val *rows,const char *id){yyjson_arr_iter it=yyjson_arr_iter_with(rows);yyjson_val *v;while((v=yyjson_arr_iter_next(&it)))if(!strcmp(s(v,"id"),id))return v;return NULL;}
static BcStatus fail(BcError *e,BcStatus st,const char *code){return bc_api_error(e,st,code);}
static BcStatus snapshot(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const char *project,const char *id,size_t *budget,BcJson *out,BcError *e){
    int fd=-1;uint64_t length=0;char result[65],actual[37];
    BcStatus st=bc_calculation_snapshot_open(store,cfg->artifacts,id,&fd,&length,result,actual,e);
    if(st==BC_OK&&(strcmp(project,actual)||length>BC_CALCULATION_JOB_ARTIFACT_BYTES||length>*budget))st=fail(e,BC_RESOURCE_LIMIT,"PHYSICAL_SOURCE_SNAPSHOT_LIMIT");
    char *bytes=st==BC_OK?bc_alloc(store->allocator,(size_t)length+1):NULL;
    if(st==BC_OK&&!bytes)st=fail(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    size_t got=0;
    while(st==BC_OK&&got<(size_t)length){ssize_t n=pread(fd,bytes+got,(size_t)length-got,(off_t)got);if(n<0&&errno==EINTR)continue;if(n<=0)st=fail(e,BC_STORAGE_FAILURE,"PHYSICAL_SOURCE_SNAPSHOT_READ");else got+=(size_t)n;}
    if(fd>=0)close(fd);
    if(st==BC_OK){*budget-=(size_t)length;st=bc_calculation_private_parse(store->allocator,bytes,(size_t)length,out,e);}
    bc_free(store->allocator,bytes);yyjson_val *v=yyjson_doc_get_root(out->doc);char hash[65];
    if(st==BC_OK)st=bc_schema_validate_ex(schemas,"base","CalculationSnapshot",v,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    if(st==BC_OK)st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,v,"result",hash,e);
    if(st==BC_OK&&(strcmp(hash,result)||strcmp(hash,s(v,"result_hash"))))st=fail(e,BC_STORAGE_FAILURE,"PHYSICAL_SOURCE_SNAPSHOT_HASH");
    if(st!=BC_OK)bc_json_free(out);
    return st;
}
static bool add_record(yyjson_mut_doc *d,yyjson_mut_val *rows,const char *definition,yyjson_val *value){
    yyjson_mut_val *row=yyjson_mut_obj(d);
    return row&&bc_api_put_string(d,row,"definition",definition)&&yyjson_mut_obj_add_val(d,row,"record",yyjson_val_mut_copy(d,value))&&yyjson_mut_arr_append(rows,row);
}
static BcStatus line_identity(BcStore *store,yyjson_val *line,BcError *e){
    static const char *const keys[]={"physical_flow_id","event_id","scope_id","material_use_id","coverage_key","report_set_id","reporting_module_id","method_revision_id","indicator_id","factor_observation_id"};
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *a=d?yyjson_mut_arr(d):NULL;
    BcStatus st=a?BC_OK:fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
    for(size_t i=0;st==BC_OK&&i<10;i++)if(!yyjson_mut_arr_append(a,f(line,keys[i])?yyjson_val_mut_copy(d,f(line,keys[i])):yyjson_mut_null(d)))st=fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
    if(d)yyjson_mut_doc_set_root(d,a);
    BcString bytes={0};BcJson value={0};char hash[65]={0},id[37]={0};
    if(st==BC_OK)st=bc_api_serialize(d,&bytes,e);
    if(st==BC_OK)st=bc_json_parse(store->allocator,bytes.data,bytes.len,NULL,&value,e);
    BcString encoded={0};
    if(st==BC_OK)st=bc_canonical_encode(store->allocator,BC_CANONICAL_JSON,yyjson_doc_get_root(value.doc),"",&encoded,e);
    if(st==BC_OK)st=bc_sha256(encoded.data,encoded.len,hash,e);
    bc_string_free(&encoded);
    if(st==BC_OK){(void)snprintf(id,sizeof(id),"%.8s-%.4s-8%.3s-a%.3s-%.12s",hash,hash+8,hash+13,hash+17,hash+20);if(strcmp(id,s(line,"id"))||strcmp(hash,s(line,"stable_line_key")))st=fail(e,BC_INVALID_INPUT,"PHYSICAL_SOURCE_LINE_IDENTITY");}
    bc_string_free(&bytes);bc_json_free(&value);yyjson_mut_doc_free(d);return st;
}
static yyjson_mut_val *fact_pin(yyjson_mut_doc *d,yyjson_val *v){yyjson_mut_val *pin=yyjson_mut_obj(d);if(!pin||!bc_api_put_string(d,pin,"id",s(v,"id"))||!bc_api_put_string(d,pin,"content_hash",s(v,"content_hash")))return NULL;return pin;}
static yyjson_mut_val *anchor_fact(yyjson_mut_doc *d,yyjson_val *plan,yyjson_val *bundle,yyjson_val *flow,yyjson_val *event,yyjson_val *quantity){
    yyjson_val *materials=f(bundle,"material_uses"),*material=NULL,*mapping=NULL,*mappings=f(bundle,"mapping_decisions"),*product=NULL;
    for(size_t i=0;i<yyjson_arr_size(materials);i++){yyjson_val *v=yyjson_arr_get(materials,i);if(!strcmp(s(v,"physical_scope_id"),s(flow,"scope_id"))&&!strcmp(s(v,"inclusion"),"included")){if(material)return NULL;material=v;}}
    for(size_t i=0;material&&i<yyjson_arr_size(mappings);i++){yyjson_val *v=yyjson_arr_get(mappings,i);if(!strcmp(s(v,"material_use_id"),s(material,"id"))&&!strcmp(s(v,"decision"),"accepted")){if(mapping)return NULL;mapping=v;}}
    if(mapping)product=by_id(f(bundle,"product_revisions"),s(f(mapping,"product_revision"),"id"));
    if(!material||!mapping||!product||!quantity)return NULL;
    yyjson_mut_val *out=yyjson_mut_obj(d);const char *keys[]={"plan_revision","flow_revision","event_revision","quantity_revision","material_use_revision","product_revision","mapping_revision"};yyjson_val *values[]={plan,flow,event,quantity,material,product,mapping};
    for(size_t i=0;i<7;i++){yyjson_mut_val *pin=fact_pin(d,values[i]);if(!pin||!yyjson_mut_obj_add_val(d,out,keys[i],pin))return NULL;}
    return out;
}
static BcStatus validation_add(BcDomainGraph *graph,const char *definition,yyjson_val *record,bool proposed,bool witness,BcError *e){
    const BcDomainEntry *existing=bc_domain_graph_find(graph,"base",definition,s(record,"id"));
    if(existing&&!strcmp(definition,"CalculationLine")){
        char hash[65];BcStatus st=bc_schema_validate(graph->schemas,"base",definition,record,e);
        if(st==BC_OK&&strcmp(s(record,"workspace_id"),graph->store->workspace))st=fail(e,BC_INVALID_INPUT,"DOMAIN_SCOPE_MISMATCH");
        if(st==BC_OK)st=bc_canonical_digest(graph->store->allocator,BC_CANONICAL_BASE,record,"record",hash,e);
        if(st!=BC_OK)return st;
        if(strcmp(hash,existing->hash)){
            /* Request-local exact witness selection replaces publication
             * metadata only here. No persistent record or numeric head moves. */
            BcDomainEntry *entry=(BcDomainEntry *)existing;bc_json_free(&entry->owned);entry->value=record;entry->proposed=false;entry->library=false;entry->physical_witness_only=witness;(void)snprintf(entry->hash,sizeof(entry->hash),"%s",hash);return BC_OK;
        }
    }
    BcStatus st=bc_domain_graph_add(graph,"base",definition,record,proposed,false,e);
    if(st==BC_OK&&witness){BcDomainEntry *entry=(BcDomainEntry *)bc_domain_graph_find(graph,"base",definition,s(record,"id"));entry->physical_witness_only=true;}
    return st;
}
static BcStatus prepare(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const char *project,yyjson_val *plans,const char *owner_kind,BcDomainGraph *graph,bool writing,yyjson_val *choices,BcJson *out,BcError *e){
    *out=(BcJson){0};bool overrides=!strcmp(owner_kind,"LifecyclePlan");
    if(!yyjson_arr_size(plans))return BC_OK;
    if(yyjson_arr_size(plans)>256)return fail(e,BC_RESOURCE_LIMIT,"PHYSICAL_SOURCE_PLAN_LIMIT");
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *root=d?yyjson_mut_obj(d):NULL,*records=d?yyjson_mut_arr(d):NULL,*links=d?yyjson_mut_arr(d):NULL,*facts=d?yyjson_mut_arr(d):NULL;
    BcStatus st=root&&records&&links&&facts&&yyjson_mut_obj_add_val(d,root,"anchor_facts",facts)&&yyjson_mut_obj_add_val(d,root,"records",records)&&yyjson_mut_obj_add_val(d,root,"links",links)?BC_OK:fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
    if(d)yyjson_mut_doc_set_root(d,root);
    size_t budget=PHYSICAL_SOURCE_BYTES,requests=0;
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(plans);i++){
        yyjson_val *plan=yyjson_arr_get(plans,i),*targets=overrides?f(plan,"process_overrides"):NULL;
        st=bc_schema_validate(schemas,"base",owner_kind,plan,e);
        size_t count=overrides?yyjson_arr_size(targets):1;
        if(count&&(!cfg||!cfg->artifacts)){st=fail(e,BC_CAPABILITY_UNAVAILABLE,"PHYSICAL_SOURCE_ARTIFACT_STORE_REQUIRED");break;}
        for(size_t target=0;st==BC_OK&&target<count;target++){
            if(++requests>256){st=fail(e,BC_RESOURCE_LIMIT,"PHYSICAL_SOURCE_PLAN_LIMIT");break;}
            const char *target_id=overrides?s(yyjson_arr_get(targets,target),"source_contribution_id"):s(plan,"physical_flow_id");
            yyjson_val *chosen=NULL;
            for(size_t k=0;choices&&k<yyjson_arr_size(choices);k++)if(!strcmp(s(f(yyjson_arr_get(choices,k),"line_revision"),"id"),target_id)){
                if(chosen){st=fail(e,BC_INVALID_INPUT,"PHYSICAL_SOURCE_CHOICE_DUPLICATE");break;}chosen=yyjson_arr_get(choices,k);
            }
            if(choices&&!chosen){st=fail(e,BC_INVALID_INPUT,"PHYSICAL_SOURCE_CHOICE_MISSING");break;}
            char relation[80];(void)snprintf(relation,sizeof(relation),overrides?"physical_source_line.%s":"physical_source_snapshot",target_id);
            PGresult *rows=NULL;
            const char *args[]={store->workspace,project,s(plan,"id"),s(plan,"content_hash"),owner_kind,target_id,overrides?"id":"physical_flow_id",relation};
            if(chosen)st=bc_api_db_query(store,"SELECT snapshot_id::text,index_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND snapshot_id=$3::uuid AND index_hash=$4 AND namespace='base'",4,(const char *[]){store->workspace,project,s(f(chosen,"snapshot_index_revision"),"id"),s(f(chosen,"snapshot_index_revision"),"content_hash")},&rows,e);
            else st=bc_api_db_query(store,
                "SELECT c.snapshot_id::text,c.index_hash FROM carbon.record_edges e JOIN carbon.calculation_snapshots c "
                "ON(c.workspace_id,c.project_id,c.snapshot_id,c.index_hash)=(e.workspace_id,e.project_id,e.target_id,e.target_hash) "
                "WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid AND e.source_namespace='base' AND e.source_kind=$5 "
                "AND e.source_id=$3::uuid AND e.source_hash=$4 AND(e.relation=$8 OR($5='LifecyclePlan' AND e.relation='physical_source_snapshot')) AND e.target_namespace='base' "
                "AND e.target_kind='CalculationSnapshotIndex' AND c.namespace='base' AND EXISTS(SELECT 1 FROM carbon.calculation_lines l "
                "WHERE(l.workspace_id,l.project_id,l.job_id,l.snapshot_id)=(c.workspace_id,c.project_id,c.job_id,c.snapshot_id) "
                "AND convert_from(l.raw,'UTF8')::jsonb->>$7=$6) ORDER BY c.snapshot_id LIMIT 17",8,args,&rows,e);
            bool captured=!chosen&&st==BC_OK&&PQntuples(rows)>0;
            if(st==BC_OK&&!captured&&!chosen){PQclear(rows);rows=NULL;
                if(!writing)st=fail(e,BC_CONFLICT,"PHYSICAL_SOURCE_CAPTURE_REQUIRED");
                else st=bc_api_db_query(store,
                    "SELECT DISTINCT c.snapshot_id::text,c.index_hash FROM carbon.calculation_lines l JOIN carbon.calculation_snapshots c "
                    "ON(c.workspace_id,c.project_id,c.job_id,c.snapshot_id)=(l.workspace_id,l.project_id,l.job_id,l.snapshot_id) "
                    "WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid AND c.namespace='base' "
                    "AND convert_from(l.raw,'UTF8')::jsonb->>$4=$3 ORDER BY c.snapshot_id::text LIMIT 17",
                    4,(const char *[]){store->workspace,project,target_id,overrides?"id":"physical_flow_id"},&rows,e);
            }
            if(st==BC_OK&&(PQntuples(rows)<1||PQntuples(rows)>16))st=fail(e,PQntuples(rows)>16?BC_RESOURCE_LIMIT:BC_INVALID_INPUT,PQntuples(rows)>16?"PHYSICAL_SOURCE_WITNESS_LIMIT":"PHYSICAL_SOURCE_FLOW_UNRESOLVED");
            BcJson first={0};
            for(int j=0;st==BC_OK&&j<PQntuples(rows);j++){
                BcJson bytes={0};st=snapshot(cfg,store,schemas,project,PQgetvalue(rows,j,0),&budget,&bytes,e);
                yyjson_val *snap=yyjson_doc_get_root(bytes.doc),*bundle=f(snap,"input_bundle");
                yyjson_val *line=overrides?by_id(f(snap,"lines"),target_id):NULL;
                yyjson_val *flow=by_id(f(bundle,"physical_flows"),overrides?s(line,"physical_flow_id"):target_id);
                yyjson_val *event=flow?by_id(f(bundle,"lifecycle_events"),s(flow,"event_id")):NULL;
                yyjson_val *quantity=flow?by_id(f(bundle,"quantity_observations"),s(flow,"quantity_observation_id")):NULL;
                if(st==BC_OK&&(!flow||!event||(!overrides&&!quantity)||(overrides&&!line)))st=fail(e,BC_INVALID_INPUT,"PHYSICAL_SOURCE_FLOW_UNRESOLVED");
                if(st==BC_OK&&overrides)st=line_identity(store,line,e);
                if(st==BC_OK&&chosen){char digest[65];st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,line,"record",digest,e);if(st==BC_OK&&(strcmp(digest,s(f(chosen,"line_revision"),"content_hash"))||strcmp(s(line,"id"),s(f(chosen,"line_revision"),"id"))))st=fail(e,BC_CONFLICT,"PHYSICAL_SOURCE_CHOICE_CHANGED");}
                yyjson_mut_val *source_fact=st==BC_OK&&!overrides?anchor_fact(d,plan,bundle,flow,event,quantity):NULL;
                if(st==BC_OK&&!overrides&&!source_fact)st=fail(e,BC_INVALID_INPUT,"PHYSICAL_SOURCE_PRODUCT_UNRESOLVED");
                yyjson_val *old=yyjson_doc_get_root(first.doc);
                if(st==BC_OK&&old&&((overrides&&!bc_json_equal(f(old,"line"),line))||!bc_json_equal(f(old,"flow"),flow)||!bc_json_equal(f(old,"event"),event)||((f(old,"quantity")||quantity)&&!bc_json_equal(f(old,"quantity"),quantity))))st=fail(e,BC_CONFLICT,"PHYSICAL_SOURCE_FLOW_AMBIGUOUS");
                if(st==BC_OK&&old&&source_fact){yyjson_mut_doc *fact_doc=yyjson_mut_doc_new(NULL);if(!fact_doc)st=fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");else{yyjson_mut_doc_set_root(fact_doc,yyjson_mut_val_mut_copy(fact_doc,source_fact));BcString raw={0};BcJson fact={0};st=bc_api_serialize(fact_doc,&raw,e);if(st==BC_OK)st=bc_json_parse(store->allocator,raw.data,raw.len,NULL,&fact,e);if(st==BC_OK&&!bc_json_equal(f(old,"anchor_fact"),yyjson_doc_get_root(fact.doc)))st=fail(e,BC_CONFLICT,"PHYSICAL_SOURCE_FLOW_AMBIGUOUS");bc_json_free(&fact);bc_string_free(&raw);yyjson_mut_doc_free(fact_doc);}}
                if(st==BC_OK&&!old){
                    yyjson_mut_doc *one=yyjson_mut_doc_new(NULL);yyjson_mut_val *v=one?yyjson_mut_obj(one):NULL;
                    bool ok=v&&yyjson_mut_obj_add_val(one,v,"flow",yyjson_val_mut_copy(one,flow))&&yyjson_mut_obj_add_val(one,v,"event",yyjson_val_mut_copy(one,event));
                    if(quantity)ok=ok&&yyjson_mut_obj_add_val(one,v,"quantity",yyjson_val_mut_copy(one,quantity));
                    if(line)ok=ok&&yyjson_mut_obj_add_val(one,v,"line",yyjson_val_mut_copy(one,line));
                    if(source_fact)ok=ok&&yyjson_mut_obj_add_val(one,v,"anchor_fact",yyjson_mut_val_mut_copy(one,source_fact));
                    if(one)yyjson_mut_doc_set_root(one,v);
                    BcString raw={0};st=ok?bc_api_serialize(one,&raw,e):fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
                    if(st==BC_OK)st=bc_calculation_private_parse(store->allocator,raw.data,raw.len,&first,e);
                    bc_string_free(&raw);yyjson_mut_doc_free(one);
                    if(st==BC_OK&&overrides){if(!add_record(d,records,"CalculationLine",line)||!add_record(d,records,"PhysicalFlow",flow)||!add_record(d,records,"LifecycleEvent",event))st=fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");}
                    else if(st==BC_OK){
                        if(!add_record(d,records,"PhysicalFlow",flow)||!add_record(d,records,"LifecycleEvent",event)||!add_record(d,records,"QuantityObservation",quantity)||!add_record(d,records,"ModuleRegistryRevision",f(f(bundle,"methodology_profile"),"module_registry")))st=fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
                        yyjson_val *ids=f(quantity,"evidence_ids");
                        for(size_t k=0;st==BC_OK&&k<yyjson_arr_size(ids);k++){
                            yyjson_val *anchor=by_id(f(bundle,"evidence"),yyjson_get_str(yyjson_arr_get(ids,k)));
                            if(!anchor)st=fail(e,BC_STORAGE_FAILURE,"PHYSICAL_SOURCE_EVIDENCE_UNRESOLVED");
                            else if(!add_record(d,records,"Evidence",anchor))st=fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
                        }
                    }
                }
                if(st==BC_OK&&!captured){
                    yyjson_mut_val *link=yyjson_mut_obj(d),*owner=yyjson_mut_obj(d),*index=yyjson_mut_obj(d);
                    bool ok=link&&owner&&index&&bc_api_put_string(d,link,"owner_kind",owner_kind)&&bc_api_put_string(d,link,"relation",relation)&&bc_api_put_string(d,owner,"id",s(plan,"id"))&&bc_api_put_string(d,owner,"content_hash",s(plan,"content_hash"))&&bc_api_put_string(d,index,"id",PQgetvalue(rows,j,0))&&bc_api_put_string(d,index,"content_hash",PQgetvalue(rows,j,1))&&yyjson_mut_obj_add_val(d,link,"owner",owner)&&yyjson_mut_obj_add_val(d,link,"snapshot_index",index)&&yyjson_mut_arr_append(links,link);
                    if(!ok)st=fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
                }
                bc_json_free(&bytes);
            }
            if(st==BC_OK&&!overrides&&f(yyjson_doc_get_root(first.doc),"anchor_fact")&&!yyjson_mut_arr_append(facts,yyjson_val_mut_copy(d,f(yyjson_doc_get_root(first.doc),"anchor_fact"))))st=fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
            bc_json_free(&first);PQclear(rows);
        }
    }
    BcString bytes={0};if(st==BC_OK)st=bc_api_serialize(d,&bytes,e);
    if(st==BC_OK)st=bc_calculation_private_parse(store->allocator,bytes.data,bytes.len,out,e);
    bc_string_free(&bytes);yyjson_mut_doc_free(d);
    yyjson_val *values=f(yyjson_doc_get_root(out->doc),"records");
    for(size_t i=0;st==BC_OK&&graph&&i<yyjson_arr_size(values);i++){
        yyjson_val *row=yyjson_arr_get(values,i),*record=f(row,"record");
        /* A historical line is validation provenance. Do not publish direct
         * resource edges to its old numeric dependencies. */
        if(!writing){
            bool existing=bc_domain_graph_find(graph,"base",s(row,"definition"),s(record,"id"))!=NULL;
            yyjson_mut_doc *owned_doc=yyjson_mut_doc_new(NULL);yyjson_mut_val *owned_root=owned_doc?yyjson_val_mut_copy(owned_doc,record):NULL;
            if(owned_doc)yyjson_mut_doc_set_root(owned_doc,owned_root);
            BcString raw={0};BcJson owned={0};
            st=owned_root?bc_api_serialize(owned_doc,&raw,e):fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
            if(st==BC_OK)st=bc_calculation_private_parse(store->allocator,raw.data,raw.len,&owned,e);
            if(st==BC_OK)st=validation_add(graph,s(row,"definition"),yyjson_doc_get_root(owned.doc),false,true,e);
            const BcDomainEntry *current=st==BC_OK?bc_domain_graph_find(graph,"base",s(row,"definition"),s(record,"id")):NULL;
            if(st==BC_OK&&(!existing||current->value==yyjson_doc_get_root(owned.doc))){
                BcDomainEntry *entry=(BcDomainEntry *)bc_domain_graph_find(graph,"base",s(row,"definition"),s(record,"id"));
                entry->owned=owned;owned=(BcJson){0};
            }
            bc_json_free(&owned);bc_string_free(&raw);yyjson_mut_doc_free(owned_doc);continue;
        }
        st=validation_add(graph,s(row,"definition"),record,!overrides,overrides,e);
        if(overrides)continue; /* Witness bytes live in their exact frozen snapshot. */
        yyjson_mut_doc *copy_doc=st==BC_OK?yyjson_mut_doc_new(NULL):NULL;
        yyjson_mut_val *copy_root=copy_doc?yyjson_val_mut_copy(copy_doc,record):NULL;
        if(copy_doc)yyjson_mut_doc_set_root(copy_doc,copy_root);
        BcString raw={0};char hash[65];
        if(st==BC_OK)st=copy_root?bc_api_serialize(copy_doc,&raw,e):fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
        if(st==BC_OK)st=bc_canonical_digest(store->allocator,BC_CANONICAL_BASE,record,"record",hash,e);
        BcRecordRef ref={"base",s(row,"definition"),s(record,"id"),hash,"record"};
        if(st==BC_OK)st=bc_store_record_put(store,project,&ref,(BcStringView){raw.data,raw.len},e);
        bc_string_free(&raw);yyjson_mut_doc_free(copy_doc);
    }
    if(st!=BC_OK)bc_json_free(out);
    return st;
}
BcStatus bc_api_physical_sources_prepare(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *plans,BcDomainGraph *g,BcJson *out,BcError *e){return prepare(cfg,s,schemas,project,plans,"TransportPlan",g,true,NULL,out,e);}
BcStatus bc_api_physical_sources_facts(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *plans,BcJson *out,BcError *e){return prepare(cfg,s,schemas,project,plans,"TransportPlan",NULL,false,NULL,out,e);}
BcStatus bc_api_physical_sources_access(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *plans,BcError *e){BcJson value={0};BcStatus st=prepare(cfg,s,schemas,project,plans,"TransportPlan",NULL,false,NULL,&value,e);bc_json_free(&value);return st;}
static BcStatus override_prepare(const BcApiConfig *cfg,BcStore *store,BcSchemaRegistry *schemas,const char *project,yyjson_val *plan,BcDomainGraph *g,bool writing,yyjson_val *choices,BcJson *out,BcError *e){
    *out=(BcJson){0};if(!yyjson_arr_size(f(plan,"process_overrides")))return BC_OK;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *a=d?yyjson_mut_arr(d):NULL;
    BcStatus st=a&&yyjson_mut_arr_append(a,yyjson_val_mut_copy(d,plan))?BC_OK:fail(e,BC_OUT_OF_MEMORY,"PHYSICAL_SOURCE_MEMORY");
    if(d)yyjson_mut_doc_set_root(d,a);
    BcString bytes={0};BcJson value={0};if(st==BC_OK)st=bc_api_serialize(d,&bytes,e);
    if(st==BC_OK)st=bc_json_parse(store->allocator,bytes.data,bytes.len,NULL,&value,e);
    if(st==BC_OK)st=prepare(cfg,store,schemas,project,yyjson_doc_get_root(value.doc),"LifecyclePlan",g,writing,choices,out,e);
    bc_json_free(&value);bc_string_free(&bytes);yyjson_mut_doc_free(d);return st;
}
BcStatus bc_api_override_sources_prepare(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *plan,BcDomainGraph *g,BcJson *out,BcError *e){if(yyjson_arr_size(f(plan,"process_overrides")))return fail(e,BC_CAPABILITY_UNAVAILABLE,"PHYSICAL_OVERRIDE_WITNESS_REQUIRED");return override_prepare(cfg,s,schemas,project,plan,g,true,NULL,out,e);}
BcStatus bc_api_override_sources_load(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *plan,BcDomainGraph *g,BcError *e){BcJson value={0};BcStatus st=override_prepare(cfg,s,schemas,project,plan,g,false,NULL,&value,e);bc_json_free(&value);return st;}
BcStatus bc_api_override_sources_selected(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *plan,yyjson_val *choices,BcDomainGraph *g,BcJson *out,BcError *e){BcStatus st=override_prepare(cfg,s,schemas,project,plan,g,true,choices,out,e);if(st==BC_OK&&g)g->physical_override_witness=true;return st;}
BcStatus bc_api_physical_snapshot_read(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const char *project,const char *id,size_t *budget,BcJson *out,BcError *e){return snapshot(cfg,s,schemas,project,id,budget,out,e);}
BcStatus bc_api_override_sources_access(const BcApiConfig *cfg,BcStore *s,BcSchemaRegistry *schemas,const char *project,yyjson_val *plan,BcError *e){BcJson value={0};BcStatus st=override_prepare(cfg,s,schemas,project,plan,NULL,false,NULL,&value,e);bc_json_free(&value);return st;}
BcStatus bc_api_physical_sources_publish(BcStore *store,const char *project,yyjson_val *capture,BcError *e){
    yyjson_val *links=f(capture,"links");BcStatus st=BC_OK;
    for(size_t i=0;st==BC_OK&&i<yyjson_arr_size(links);i++){
        yyjson_val *link=yyjson_arr_get(links,i),*owner=f(link,"owner"),*index=f(link,"snapshot_index");
        BcRecordRef source={"base",s(link,"owner_kind"),s(owner,"id"),s(owner,"content_hash"),"record"},target={"base","CalculationSnapshotIndex",s(index,"id"),s(index,"content_hash"),"record"};
        st=bc_store_link(store,project,&source,s(link,"relation"),&target,e);
    }
    return st;
}
