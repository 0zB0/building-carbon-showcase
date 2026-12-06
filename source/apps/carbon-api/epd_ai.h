#ifndef BC_EPD_AI_H
#define BC_EPD_AI_H
#include "internal.h"
BcStatus bc_api_epd_ai(const BcApiConfig *, BcStore *, const BcApiRequest *, const char *,
                       yyjson_val *, BcApiResponse *, BcError *);
#endif
