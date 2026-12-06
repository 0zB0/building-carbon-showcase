#ifndef BC_API_REVIEW_CONTEXT_H
#define BC_API_REVIEW_CONTEXT_H
#include "bc/scenarios.h"
#include "domain_store.h"

typedef struct BcApiReviewContext BcApiReviewContext;
typedef struct {
    const char *id, *created_at, *created_by;
} BcApiReviewMetadata;
const char *bc_api_review_kind(const char *subject_type, const char **approval_scope);
BcStatus bc_api_review_context_create(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const char *project,
                                      const BcDomainGraph *, const BcScenarioLimits *, BcApiReviewContext **,
                                      BcError *);
void bc_api_review_context_free(BcApiReviewContext *);
BcStatus bc_api_review_context_prepare(BcApiReviewContext *, yyjson_val *request, const BcApiReviewMetadata *,
                                       BcJson *decision, BcError *);
/* check_previous=false retains the existing single-review head behavior.
 * Batch callers require an exact explicit nullable previous review pin. */
BcStatus bc_api_review_context_publish(BcApiReviewContext *, yyjson_val *request, yyjson_val *decision,
                                       bool check_previous, yyjson_val *previous_review, char review_hash[65],
                                       BcError *);
/* Historical immutable receipt inspection: real subject/review tuples and
 * current artifact permissions/bytes, without reactivating any review head. */
BcStatus bc_api_review_historical(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const char *project,
                                  const BcScenarioLimits *, yyjson_val *review_ref, yyjson_val *decision,
                                  BcError *);
BcStatus bc_api_review_receipt_historical(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                          const char *project, const BcScenarioLimits *,
                                          yyjson_val *receipt_items, BcError *);

#endif
