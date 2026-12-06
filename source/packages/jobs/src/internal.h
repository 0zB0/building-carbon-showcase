#ifndef BC_JOBS_INTERNAL_H
#define BC_JOBS_INTERNAL_H
#include "bc/jobs.h"
#include <pthread.h>
#include <stdint.h>
BcStatus jobs_error(BcError *,BcStatus,const char *);
bool jobs_id(const char *);
bool jobs_hash(const char *);
bool jobs_same(yyjson_val *,yyjson_val *,const char *);
bool jobs_pin(yyjson_val *,yyjson_val *);
const char *jobs_text(yyjson_val *,const char *);
BcStatus jobs_sql(BcStore *,const char *,int,const char *const *,const int *,const int *,PGresult **,BcError *);
yyjson_mut_doc *jobs_document(BcAllocator *);
bool jobs_string(yyjson_mut_doc *,yyjson_mut_val *,const char *,const char *);
bool jobs_copy(yyjson_mut_doc *,yyjson_mut_val *,const char *,yyjson_val *);
BcStatus jobs_freeze(BcAllocator *,yyjson_mut_doc *,yyjson_mut_val *,size_t,BcJson *,BcError *);
BcStatus jobs_bytes(BcAllocator *,yyjson_val *,BcString *,BcError *);
BcStatus jobs_bytea(BcAllocator *,PGresult *,int,int,size_t,BcString *,BcError *);
BcStatus jobs_new_id(char[37],BcError *);
BcStatus jobs_time(int,char[32],BcError *);
BcStatus jobs_record_id(BcAllocator *,const char *,const char *,const char *,char[37],BcError *);
BcStatus jobs_lock_project(BcStore *,const char *,BcError *);
BcStatus jobs_record(BcStore *,const char *,const char *,const char *,yyjson_val *,const char *,BcError *);
BcStatus jobs_artifact_descriptor(yyjson_val *,BcArtifact *,BcError *);
#endif
