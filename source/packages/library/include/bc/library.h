#ifndef BC_LIBRARY_H
#define BC_LIBRARY_H
#include "bc/calculation.h"
#include "bc/persistence.h"

/* Explicit operator command only; never called by startup. Borrow an existing
 * transaction and existing memberships. Both workspace_admin and reviewer are
 * required. Publishes one immutable exact profile or replays identical bytes.
 * It creates no workspace, role, identity, database, credential or project.
 * The caller commits/rolls back the complete transaction. */
BcStatus bc_library_profile_publish(BcStore *, BcSchemaRegistry *, yyjson_val *, bool *, BcError *);
#endif
