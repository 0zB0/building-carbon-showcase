#ifndef BC_CALCULATION_JOBS_INTERNAL_H
#define BC_CALCULATION_JOBS_INTERNAL_H
#include "bc/calculation_jobs.h"
#include "bc/epd_source_set_store.h"
#include <stddef.h>
BcStatus cj_error(BcError *,BcStatus,const char *);
const char *cj_text(yyjson_val *,const char *);
bool cj_id(const char *);
bool cj_hash(const char *);
BcStatus cj_sql(BcStore *,const char *,int,const char *const *,const int *,const int *,PGresult **,BcError *);
yyjson_mut_doc *cj_doc(BcAllocator *);
bool cj_string(yyjson_mut_doc *,yyjson_mut_val *,const char *,const char *);
bool cj_copy(yyjson_mut_doc *,yyjson_mut_val *,const char *,yyjson_val *);
BcStatus cj_bytes(BcAllocator *,yyjson_val *,size_t,BcString *,BcError *);
BcStatus cj_freeze(BcAllocator *,yyjson_mut_doc *,yyjson_mut_val *,size_t,BcJson *,BcError *);
BcStatus cj_bytea(BcStore *,PGresult *,int,int,BcJson *,BcError *);
BcStatus cj_seal(BcAllocator *,yyjson_mut_doc *,const char *,const char *,BcJson *,BcError *);
BcStatus cj_lock_project(BcStore *,const char *,BcError *);
BcStatus cj_actor_begin(BcStore *,const BcClaimedJob *,BcError *);
BcStatus cj_sources_acl(BcStore *,const char *,const char *,BcError *);
BcStatus cj_sources_verify(BcStore *,BcArtifactStore *,const char *,const char *,BcError *);
BcStatus cj_reviews_capture(BcStore *,const char *,const char *,yyjson_val *,BcError *);
BcStatus cj_reviews_current(BcStore *,const char *,const char *,BcError *);
BcStatus cj_epd_current(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,yyjson_val *payload,yyjson_val *bundle,BcError *);
BcStatus cj_epd_capture(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,yyjson_val *,const BcCalculationJobMetadata *,BcJson *,BcError *);
BcStatus cj_epd_sources(BcStore *,const char *,const char *,yyjson_val *,BcError *);
BcStatus cj_physical_sources(BcStore *,BcArtifactStore *,const char *,const char *,yyjson_val *,BcError *);
BcStatus cj_physical_current(BcStore *,BcArtifactStore *,const char *,yyjson_val *,BcError *);
BcStatus cj_record(BcStore *,const char *,const char *,yyjson_val *,BcError *);
BcStatus cj_cursor(const char *,const char *,const char *,const char *,unsigned,int *,BcError *,const char *);
BcStatus cj_snapshot_row(BcStore *,const char *,PGresult **,char[37],BcError *);
BcStatus cj_coverage_stage(BcStore *,const BcWorkerConfig *,const BcClaimedJob *,
    yyjson_val *,atomic_bool *,BcError *);
BcStatus cj_coverage_count(BcStore *,const BcClaimedJob *,yyjson_val *,BcError *);
BcStatus cj_publish(BcStore *,const BcWorkerConfig *,const BcClaimedJob *,BcSchemaRegistry *,
 yyjson_val *,yyjson_val *,yyjson_val *,atomic_bool *,BcError *);
#endif
