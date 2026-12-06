#ifndef BC_SCENARIO_SUBJECTS_H
#define BC_SCENARIO_SUBJECTS_H
#include "domain_store.h"

/* Called in the scenario publication transaction after both source graphs have
 * been published. No current-resource lookup or full graph load occurs here. */
BcStatus bc_api_scenario_subjects_index(BcStore *, const char *, yyjson_val *,
                                      const BcDomainGraph *, const BcDomainGraph *, BcError *);
BcStatus bc_api_ui_scenario_subjects(BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                   const char *, const char *, BcApiResponse *, BcError *);
#endif
