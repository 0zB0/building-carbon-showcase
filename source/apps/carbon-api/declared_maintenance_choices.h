#ifndef BC_API_DECLARED_MAINTENANCE_CHOICES_H
#define BC_API_DECLARED_MAINTENANCE_CHOICES_H
#include "api.h"
/* Current exact source membership and accepted immutable review pins. This is
 * a bounded read view; publication still validates the selected exact refs. */
BcStatus bc_api_declared_maintenance_choices(const BcApiConfig *,BcStore *,BcSchemaRegistry *,
    const BcApiRequest *,const char *project,BcApiResponse *,BcError *);
#endif
