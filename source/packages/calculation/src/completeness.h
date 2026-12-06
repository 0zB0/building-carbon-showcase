#ifndef BC_COMPLETENESS_INTERNAL_H
#define BC_COMPLETENESS_INTERNAL_H
#include "bc/completeness.h"
#include "bc/canonical.h"
#include <string.h>

/* Pure native implementation details. Public ownership and trust boundaries
 * are in bc/completeness.h; neither header adds a frozen transport field. */
#define BC_COMPLETENESS_DECLARATION_BYTES (4u * 1024u * 1024u)
#define BC_COMPLETENESS_CATEGORY_LIMIT 128u
#define BC_COMPLETENESS_MEMBER_LIMIT 10000u
#endif
