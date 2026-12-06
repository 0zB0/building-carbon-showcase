#ifndef BC_API_WHOLE_LIFE_INTERNAL_H
#define BC_API_WHOLE_LIFE_INTERNAL_H
#include "bc/calculation_jobs.h"
#include "bc/scenarios.h"
#include "bc/whole_life.h"
#include "internal.h"
#include "whole_life.h"
const char *wl_text(yyjson_val *, const char *);
yyjson_val *wl_get(yyjson_val *, const char *);
BcStatus wl_sql(BcStore *, const char *, int, const char *const *, PGresult **, BcError *);
BcStatus wl_freeze(yyjson_mut_doc *, BcJson *, BcError *);
BcStatus wl_seal(yyjson_mut_doc *, const char *field, const char *kind, BcJson *, BcError *);
yyjson_mut_val *wl_pin(yyjson_mut_doc *, yyjson_val *);
BcStatus wl_record(BcStore *, const char *, const char *, yyjson_val *, const char *, BcError *);
BcStatus wl_exact(BcStore *, const char *, const char *ns, const char *kind, yyjson_val *pin, BcJson *,
                  BcError *);
BcStatus wl_lookup(BcStore *, const char *kind, const char *id, BcJson *, char[37], BcError *);
BcStatus wl_access(BcStore *, const char *, const char *, yyjson_val *, BcError *);
BcStatus wl_project_lock(BcStore *, const char *, BcJson *, BcError *);
BcStatus wl_response(BcSchemaRegistry *, const char *, BcJson *, unsigned, BcApiResponse *, BcError *);
BcStatus wl_state_sources(BcStore *, yyjson_val *state, const char *project_id, BcJson *policy,
                          BcJson *resources, BcError *);
BcStatus wl_input_access(BcStore *, const char *input_id, char[37], BcError *);
#endif
