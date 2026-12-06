#ifndef BC_DOCUMENT_NATIVE_H
#define BC_DOCUMENT_NATIVE_H
#include <stdbool.h>
#include <stddef.h>
#include <yyjson.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    char *bytes;
    size_t length, max_pages, max_records, max_text, text_bytes;
    yyjson_mut_doc *doc;
    yyjson_mut_val *root, *records, *issues;
} DpNative;
bool dn_string(yyjson_mut_doc *, yyjson_mut_val *, const char *, const char *);
bool dn_stringn(yyjson_mut_doc *, yyjson_mut_val *, const char *, const char *, size_t);
bool dn_number(yyjson_mut_doc *, yyjson_mut_val *, const char *, size_t);
bool dn_decimal(yyjson_mut_doc *, yyjson_mut_val *, const char *, double);
bool dn_issue(DpNative *, const char *code, const char *severity, const char *message);
bool dn_hash(const void *, size_t, char[65]);
bool dn_init(DpNative *, int argc, char **argv, const char *kind, const char *name, const char *version);
int dn_end(DpNative *, int exit_code);
#ifdef __cplusplus
}
#endif
#endif
