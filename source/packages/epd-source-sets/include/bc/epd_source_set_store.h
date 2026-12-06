#ifndef BC_EPD_SOURCE_SET_STORE_H
#define BC_EPD_SOURCE_SET_STORE_H
#include "bc/epd_source_sets.h"
#include "bc/persistence.h"
#include "bc/artifact.h"

/* Private BASE kinds EpdSourceSet, EpdSourceSetReview, EpdProgrammeStatus and
 * EpdSourceCapture. Caller owns an authorized transaction and Project CAS/lock.
 * These operations never commit or manufacture an application identity. */
BcStatus bc_epd_source_set_store_create(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,
                                       yyjson_val *,const BcEpdSourceSetMetadata *,BcJson *,BcError *);
BcStatus bc_epd_source_set_store_details(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,
                                        BcJson *,char project_id[37],BcError *);
BcStatus bc_epd_source_set_details_access(BcStore *,BcSchemaRegistry *,BcArtifactStore *,yyjson_val *,
                                         char project_id[37],BcError *);
BcStatus bc_epd_source_set_store_list(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,
                                     size_t,const char *,BcJson *,BcError *);
BcStatus bc_epd_source_set_store_review(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,
                                       yyjson_val *,const char *,const BcEpdSourceSetMetadata *,BcJson *,BcError *);
BcStatus bc_epd_programme_status_store(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,
                                      yyjson_val *,const char *,const BcEpdSourceSetMetadata *,BcJson *,BcError *);
/* Facts remain separate from every frozen numerical DTO. Capturing and checking
 * reads exact immutable rows and current heads/grants/bytes; no resolve-latest
 * substitution is allowed for a capture that already exists. */
BcStatus bc_epd_source_set_facts(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,
                                yyjson_val *declarations,BcJson *,BcError *);
BcStatus bc_epd_source_capture_store(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,
                                    yyjson_val *declarations,yyjson_val *facts,
                                    const BcEpdSourceSetMetadata *,BcJson *,BcError *);
BcStatus bc_epd_source_capture_check(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,
                                    yyjson_val *,BcError *);
BcStatus bc_epd_source_capture_link(BcStore *,const char *,const BcRecordRef *,yyjson_val *,BcError *);
BcStatus bc_epd_source_capture_read(BcStore *,BcSchemaRegistry *,BcArtifactStore *,const char *,
                                    const BcRecordRef *,BcJson *,bool *,BcError *);
#endif
