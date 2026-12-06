#ifndef BC_SUPPORT_CONTEXT_H
#define BC_SUPPORT_CONTEXT_H
#include "bc/persistence.h"
#include "bc/schema.h"
/* Publish a reproducible immutable QI support context after a project mutation.
 * Requires the current Editor or Reviewer transaction and serializes on the
 * project head. Reviewer use only refreshes derived immutable context after a
 * separately authorized input review; it cannot accept caller-supplied payloads.
 * Before application_requirements exists there is no complete context to publish. */
BcStatus bc_jobs_support_refresh(BcStore *, BcSchemaRegistry *, const char *, BcError *);
#endif
