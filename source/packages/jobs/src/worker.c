#define _POSIX_C_SOURCE 200809L
#include "quantity_internal.h"
#include <errno.h>
#include <openssl/rand.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    const BcWorkerConfig *config;
    const BcClaimedJob *job;
    yyjson_val *bundle;
    atomic_bool stopped;
    bool done;
    pthread_mutex_t mutex;
    pthread_cond_t wake;
} Heartbeat;
static bool requested_stop(const BcWorkerConfig *config) {return config->stop && atomic_load(config->stop);}
static BcStatus configure(const BcWorkerConfig *config,BcError *e) {
    if(!config || !config->jobs.database_connection || !*config->jobs.database_connection || !jobs_id(config->jobs.workspace_id) ||
        !config->jobs.artifacts || !jobs_id(config->owner_id) || config->jobs.lease_seconds<3 || config->jobs.lease_seconds>3600 ||
        config->jobs.heartbeat_seconds<1 || config->jobs.heartbeat_seconds>60 || config->jobs.heartbeat_seconds>config->jobs.lease_seconds/3 ||
        config->jobs.max_attempts<1 || config->jobs.max_attempts>20 || config->jobs.retry_base_ms>config->jobs.retry_max_ms || config->jobs.retry_max_ms>60000)
        return jobs_error(e,BC_INVALID_INPUT,"WORKER_CONFIGURATION_REQUIRED");
    return BC_OK;
}
static BcStatus lock_worker(BcStore *store,const char *workspace,bool *locked,BcError *e) {
    const char *p[]={workspace};PGresult *r=PQexecParams(store->connection,"SELECT pg_try_advisory_lock(hashtextextended($1::text,1840911))",1,NULL,p,NULL,NULL,0);
    BcStatus status=BC_OK;
    if(!r || PQresultStatus(r)!=PGRES_TUPLES_OK || PQntuples(r)!=1)status=jobs_error(e,BC_STORAGE_FAILURE,"WORKER_LOCK_FAILED");
    else *locked=!strcmp(PQgetvalue(r,0,0),"t");
    PQclear(r);return status;
}
static void *heartbeat(void *context) {
    Heartbeat *h=context;BcStore store={0};BcError error={0};
    BcStatus status=bc_store_open(&bc_system_allocator,h->config->jobs.database_connection,&store,&error);
    while(status==BC_OK) {
        pthread_mutex_lock(&h->mutex);
        struct timespec until;bool clock_ok=clock_gettime(CLOCK_REALTIME,&until)==0;
        if(clock_ok)until.tv_sec+=(time_t)h->config->jobs.heartbeat_seconds;
        int wait_result=0;
        while(clock_ok && !h->done && wait_result!=ETIMEDOUT && wait_result==0)wait_result=pthread_cond_timedwait(&h->wake,&h->mutex,&until);
        bool done=h->done;pthread_mutex_unlock(&h->mutex);
        if(done)break;
        if(!clock_ok || (wait_result && wait_result!=ETIMEDOUT) || requested_stop(h->config)){atomic_store(&h->stopped,true);break;}
        status=jobs_claim_begin(&store,h->job,&error);
        if(status==BC_OK)status=jobs_bundle_acl(&store,h->job->project,h->bundle,&error);
        /* Bundle has already passed the schema/crypto layer. Only the mutable
         * membership/lease and source ACL need a fresh check on this connection. */
        if(status==BC_OK)status=bc_store_heartbeat(&store,h->job,(int)h->config->jobs.lease_seconds,&error);
        if(status==BC_OK)status=bc_store_commit(&store,&error);else bc_store_rollback(&store);
    }
    if(status!=BC_OK)atomic_store(&h->stopped,true);
    bc_store_close(&store);return NULL;
}
typedef struct { BcAllocator *allocator;const BcWorkerConfig *config;Heartbeat *heartbeat;const char *job;char ids[3][37]; } RowContext;
static BcStatus row_ids(void *context,BcStringView item,BcQuantityRowIds *out,BcError *e) {
    RowContext *rows=context;
    if(atomic_load(&rows->heartbeat->stopped) || requested_stop(rows->config))return jobs_error(e,BC_CANCELLED,"WORKER_STOPPED");
    if(item.len>65536 || memchr(item.data,0,item.len))return jobs_error(e,BC_RESOURCE_LIMIT,"SOURCE_ITEM_ID_LIMIT");
    char *name=bc_alloc(rows->allocator,item.len+1);if(!name)return jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    memcpy(name,item.data,item.len);name[item.len]=0;const char *kinds[]={"material_use","quantity","evidence"};BcStatus status=BC_OK;
    for(size_t i=0;i<3 && status==BC_OK;++i)status=jobs_record_id(rows->allocator,rows->job,kinds[i],name,rows->ids[i],e);
    bc_free(rows->allocator,name);if(status==BC_OK)*out=(BcQuantityRowIds){rows->ids[0],rows->ids[1],rows->ids[2]};return status;
}
static BcStatus load_input(BcStore *store,const BcWorkerConfig *config,const BcClaimedJob *job,BcSchemaRegistry *schemas,
    BcJson *bundle,BcString *source,BcJson *previous,BcError *e) {
    BcJson payload={0};BcStatus status=bc_json_parse(store->allocator,job->payload.data,job->payload.len,NULL,&payload,e);
    yyjson_val *v=yyjson_doc_get_root(payload.doc);BcArtifact input={0};
    if(status==BC_OK && (!yyjson_is_obj(v) || yyjson_obj_size(v)!=3 || strcmp(jobs_text(v,"bundle_version"),"quantity-prepare-ref-v1")))status=jobs_error(e,BC_INVALID_INPUT,"JOB_PAYLOAD_VERSION");
    if(status==BC_OK) {
        yyjson_mut_doc *d=jobs_document(store->allocator);yyjson_mut_val *descriptor=d?yyjson_mut_obj(d):NULL;BcJson ref={0};
        bool ok=descriptor && jobs_copy(d,descriptor,"sha256",yyjson_obj_get(v,"sha256")) && jobs_copy(d,descriptor,"byte_length",yyjson_obj_get(v,"byte_length"));
        status=ok?jobs_freeze(store->allocator,d,descriptor,65536,&ref,e):jobs_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(status==BC_OK)status=jobs_artifact_descriptor(yyjson_doc_get_root(ref.doc),&input,e);
        bc_json_free(&ref);yyjson_mut_doc_free(d);
    }
    if(status==BC_OK)status=jobs_json_artifact(store->allocator,config->jobs.artifacts,&input,bundle,e);
    bc_json_free(&payload);v=yyjson_doc_get_root(bundle->doc);
    if(status==BC_OK && strcmp(jobs_text(yyjson_obj_get(v,"metadata"),"job_id"),job->id))status=jobs_error(e,BC_INVALID_INPUT,"JOB_BUNDLE_ID");
    if(status==BC_OK)status=jobs_claim_begin(store,job,e);
    if(status==BC_OK)status=bc_store_job_fence(store,job,e);
    if(status==BC_OK)status=jobs_bundle_validate(store,schemas,job->project,v,false,e);
    if(status==BC_OK)status=jobs_bundle_acl(store,job->project,v,e);
    if(status==BC_OK)status=bc_store_job_progress(store,job,"preparing",0,0,e);
    if(status==BC_OK)status=bc_store_commit(store,e);else bc_store_rollback(store);
    BcArtifact source_ref={0};if(status==BC_OK)status=jobs_artifact_descriptor(yyjson_obj_get(v,"source"),&source_ref,e);
    if(status==BC_OK)status=bc_artifact_read(config->jobs.artifacts,&source_ref,10u*1024u*1024u,source,e);
    yyjson_val *previous_ref=yyjson_obj_get(v,"previous_publication");
    if(status==BC_OK && !yyjson_is_null(previous_ref)) {
        BcArtifact artifact={0};status=jobs_artifact_descriptor(previous_ref,&artifact,e);
        if(status==BC_OK)status=jobs_json_artifact(store->allocator,config->jobs.artifacts,&artifact,previous,e);
        if(status==BC_OK && !bc_json_equal(yyjson_obj_get(v,"previous_inventory"),yyjson_obj_get(yyjson_obj_get(yyjson_doc_get_root(previous->doc),"preview"),"candidate_inventory")))status=jobs_error(e,BC_INVALID_INPUT,"PREVIOUS_PUBLICATION_PIN");
    }
    return status;
}
static BcQuantityPrepareInput prepare_input(yyjson_val *bundle,BcString *source,BcJson *previous,RowContext *rows) {
    yyjson_val *m=yyjson_obj_get(bundle,"metadata");
    return (BcQuantityPrepareInput){.source={source->data,source->len},.options=yyjson_obj_get(bundle,"options"),.inventory_slot=yyjson_obj_get(bundle,"inventory_slot"),
        .support_context=yyjson_obj_get(bundle,"support_context"),.previous_inventory=yyjson_obj_get(bundle,"previous_inventory"),
        .previous_publication=previous->doc?yyjson_obj_get(yyjson_doc_get_root(previous->doc),"publication"):NULL,.dependency_diagnostics=yyjson_obj_get(bundle,"dependency_diagnostics"),
        .metadata={.import_id=jobs_text(m,"import_id"),.job_id=jobs_text(m,"job_id"),.inventory_revision_id=jobs_text(m,"inventory_revision_id"),.dataset_revision_id=jobs_text(m,"dataset_revision_id"),
            .source_artifact_id=jobs_text(m,"source_artifact_id"),.created_at=jobs_text(m,"created_at"),.created_by=jobs_text(m,"created_by"),.expires_at=jobs_text(m,"expires_at"),
            .source_role=jobs_text(m,"source_role"),.supported_claim=jobs_text(m,"supported_claim"),.source_redistribution=jobs_text(m,"source_redistribution"),.row_ids=row_ids,.row_ids_context=rows}};
}
static int backoff(const BcWorkerConfig *config,const BcClaimedJob *job) {
    unsigned value=0;if(RAND_bytes((unsigned char*)&value,sizeof(value))!=1)return (int)config->jobs.retry_base_ms;
    uint64_t upper=config->jobs.retry_base_ms;
    for(int64_t i=1;i<job->generation && upper<config->jobs.retry_max_ms;++i)upper*=2;
    if(upper>config->jobs.retry_max_ms)upper=config->jobs.retry_max_ms;
    return upper?(int)(value%(unsigned)(upper+1)):0;
}
static void record_failure(BcStore *store,const BcWorkerConfig *config,const BcClaimedJob *job,BcStatus failure,const BcError *original) {
    BcError ignored={0};bool retry=failure==BC_STORAGE_FAILURE || failure==BC_OUT_OF_MEMORY || (failure==BC_CONFLICT && !strcmp(original->code,"DB_RETRY_TRANSACTION")) ||
        (failure==BC_CANCELLED && requested_stop(config));
    const char *error_class=retry?"transient":failure==BC_RESOURCE_LIMIT?"limit":!strcmp(original->code,"ARTIFACT_ACCESS_DENIED")?"access":"permanent";
    if(jobs_claim_begin(store,job,&ignored)==BC_OK) {
        if(bc_store_job_fail(store,job,original->code[0]?original->code:"QUANTITY_PREPARE_FAILED",error_class,retry,backoff(config,job),&ignored)==BC_OK)(void)bc_store_commit(store,&ignored);
        else bc_store_rollback(store);
    }
    /* Revoked actors cannot publish even a failure. The queue-only reaper owns
     * terminal cancellation; a lost lease is left for bounded reclaim. */
}
BcStatus bc_worker_once(const BcWorkerConfig *config,bool *worked,BcError *e) {
    BcError local_error={0};if(!e)e=&local_error;
    if(worked)*worked=false;
    BcStatus status=configure(config,e);if(status!=BC_OK || !worked)return status==BC_OK?jobs_error(e,BC_INVALID_INPUT,"WORKER_ARGUMENT"):status;
    if(requested_stop(config))return BC_OK;
    BcAllocator *a=config->allocator?config->allocator:&bc_system_allocator;BcStore store={0};BcClaimedJob job={0};bool found=false,locked=false;
    BcSchemaRegistry *schemas=NULL;BcJson bundle={0},previous={0},output={0};BcString source={0},bytes={0};BcArtifact artifact={0};
    status=bc_store_open(a,config->jobs.database_connection,&store,e);
    bool available=false;
    if(status==BC_OK)status=bc_store_jobs_available(&store,config->jobs.workspace_id,"quantity_prepare",&available,e);
    if(status==BC_OK && available)status=lock_worker(&store,config->jobs.workspace_id,&locked,e);
    size_t reaped=0;if(status==BC_OK && locked)status=bc_store_jobs_reap(&store,config->jobs.workspace_id,100,&reaped,e);
    if(status==BC_OK && locked)status=bc_store_claim_kind(&store,config->jobs.workspace_id,"quantity_prepare",config->owner_id,(int)config->jobs.lease_seconds,&job,&found,e);
    if(status!=BC_OK || !found)goto done;
    *worked=true;if(config->observe)config->observe(config->observe_context,BC_WORKER_CLAIMED);
    status=bc_schema_registry_create(a,&schemas,e);
    if(status==BC_OK)status=load_input(&store,config,&job,schemas,&bundle,&source,&previous,e);
    Heartbeat h={.config=config,.job=&job,.bundle=yyjson_doc_get_root(bundle.doc)};atomic_init(&h.stopped,false);
    bool mutex=false,condition=false,started=false;pthread_t thread;
    if(status==BC_OK){mutex=pthread_mutex_init(&h.mutex,NULL)==0;if(!mutex)status=jobs_error(e,BC_INTERNAL_ERROR,"WORKER_THREAD_FAILED");}
    if(status==BC_OK){condition=pthread_cond_init(&h.wake,NULL)==0;if(!condition)status=jobs_error(e,BC_INTERNAL_ERROR,"WORKER_THREAD_FAILED");}
    if(status==BC_OK){started=pthread_create(&thread,NULL,heartbeat,&h)==0;if(!started)status=jobs_error(e,BC_INTERNAL_ERROR,"WORKER_THREAD_FAILED");}
    RowContext rows={.allocator=a,.config=config,.heartbeat=&h,.job=job.id};
    BcQuantityPrepareInput input=prepare_input(yyjson_doc_get_root(bundle.doc),&source,&previous,&rows);
    if(status==BC_OK)status=bc_quantity_prepare(a,schemas,&input,NULL,&output,e);
    if(status==BC_OK && (atomic_load(&h.stopped)||requested_stop(config)))status=jobs_error(e,BC_CANCELLED,"WORKER_STOPPED");
    if(status==BC_OK && config->observe)config->observe(config->observe_context,BC_WORKER_PREPARED);
    if(status==BC_OK)status=jobs_bytes(a,yyjson_doc_get_root(output.doc),&bytes,e);
    if(status==BC_OK && bytes.len>JOB_BUNDLE_MAX)status=jobs_error(e,BC_RESOURCE_LIMIT,"PREPARED_ARTIFACT_LIMIT");
    if(status==BC_OK)status=bc_artifact_put(config->jobs.artifacts,bytes.data,bytes.len,&artifact,e);
    bc_string_free(&bytes);
    if(status==BC_OK && config->observe)config->observe(config->observe_context,BC_WORKER_ARTIFACT_DURABLE);
    if(status==BC_OK && requested_stop(config))atomic_store(&h.stopped,true);
    if(status==BC_OK)status=jobs_quantity_publish(&store,config,&job,schemas,yyjson_doc_get_root(bundle.doc),yyjson_doc_get_root(output.doc),&artifact,&h.stopped,e);
    if(started){pthread_mutex_lock(&h.mutex);h.done=true;pthread_cond_signal(&h.wake);pthread_mutex_unlock(&h.mutex);(void)pthread_join(thread,NULL);}
    if(condition)pthread_cond_destroy(&h.wake);
    if(mutex)pthread_mutex_destroy(&h.mutex);
    if(status!=BC_OK){BcError original=*e;record_failure(&store,config,&job,status,&original);*e=original;}
done:
    bc_string_free(&bytes);bc_string_free(&source);bc_json_free(&output);bc_json_free(&previous);bc_json_free(&bundle);bc_schema_registry_free(schemas);bc_claimed_job_free(&job);bc_store_close(&store);return status;
}
BcStatus bc_worker_loop(const BcWorkerConfig *config,BcError *e) {
    BcStatus status=configure(config,e);if(status!=BC_OK)return status;
    while(!requested_stop(config)) {
        bool worked=false;status=bc_worker_once(config,&worked,e);
        if(status!=BC_OK && status!=BC_STORAGE_FAILURE && status!=BC_OUT_OF_MEMORY && !worked)return status;
        if(requested_stop(config))break;
        if(!worked || status!=BC_OK){struct timespec wait={.tv_sec=1};while(nanosleep(&wait,&wait)<0 && errno==EINTR && !requested_stop(config)){} }
    }
    return BC_OK;
}
