#ifndef BC_WEB_SOURCE_H
#define BC_WEB_SOURCE_H
#include "internal.h"
BcStatus bi_web_parse(BcAllocator *, BcSchemaRegistry *, const char *, const BcBaseImportMetadata *,
                      const BcBaseImportSource *, BcStringView, yyjson_val *, yyjson_mut_doc *,
                      yyjson_mut_val *, yyjson_mut_val *, BcError *);
#endif
