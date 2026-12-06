/* Native developer/operator CLI. This does not expose an HTTP service. */
#include "bc/canonical.h"
#include "bc/decimal.h"
#include "bc/physical_id.h"
#include "bc/schema.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failure(const BcError *e) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) {
        fputs("{\"status\":\"out_of_memory\"}\n", stderr);
        return 2;
    }
    yyjson_mut_val *out = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, out);
    (void)yyjson_mut_obj_add_strcpy(doc, out, "status", bc_status_name(e->status));
    (void)yyjson_mut_obj_add_strcpy(doc, out, "code", e->code);
    (void)yyjson_mut_obj_add_strcpy(doc, out, "path", e->path);
    (void)yyjson_mut_obj_add_strcpy(doc, out, "message", e->message);
    char *json = yyjson_mut_write(doc, 0, NULL);
    if (json) {
        fprintf(stderr, "%s\n", json);
        free(json);
    }
    yyjson_mut_doc_free(doc);
    return e->status == BC_INVALID_INPUT ? 1 : 2;
}
static BcStatus read_input(const char *path, BcString *out, BcError *e) {
    *out = (BcString){0};
    bool owns_file = strcmp(path, "-") != 0;
    FILE *f = owns_file ? fopen(path, "rb") : stdin;
    if (!f)
        return bc_error(e, BC_STORAGE_FAILURE, "INPUT_READ_FAILED", "", "Cannot open input");
    size_t capacity = 4096, len = 0;
    char *data = malloc(capacity);
    if (!data) {
        if (owns_file)
            fclose(f);
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Input allocation failed");
    }
    BcStatus status = BC_OK;
    for (;;) {
        if (capacity == len) {
            if (capacity >= 16u * 1024u * 1024u) {
                int extra = fgetc(f);
                if (extra != EOF)
                    status =
                        bc_error(e, BC_RESOURCE_LIMIT, "INPUT_BYTE_LIMIT", "", "Input exceeds byte limit");
                else if (ferror(f))
                    status = bc_error(e, BC_STORAGE_FAILURE, "INPUT_READ_FAILED", "", "Input read failed");
                break;
            }
            capacity *= 2;
            char *next = realloc(data, capacity);
            if (!next) {
                status = bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Input allocation failed");
                break;
            }
            data = next;
        }
        size_t n = fread(data + len, 1, capacity - len, f);
        len += n;
        if (!n) {
            if (ferror(f))
                status = bc_error(e, BC_STORAGE_FAILURE, "INPUT_READ_FAILED", "", "Input read failed");
            break;
        }
    }
    if (owns_file) {
        fclose(f);
    }
    if (status != BC_OK) {
        free(data);
        return status;
    }
    *out = (BcString){data, len, &bc_system_allocator};
    return BC_OK;
}
static BcCanonicalProfile profile(const char *name) {
    if (strcmp(name, "base") == 0)
        return BC_CANONICAL_BASE;
    if (strcmp(name, "whole_life") == 0)
        return BC_CANONICAL_WHOLE_LIFE;
    if (strcmp(name, "quantity") == 0)
        return BC_CANONICAL_QUANTITY;
    if (strcmp(name, "json") == 0 || strcmp(name, "server") == 0)
        return BC_CANONICAL_JSON;
    return (BcCanonicalProfile)-1;
}
int main(int argc, char **argv) {
    BcError error = {0};
    BcStatus status = BC_OK;
    BcAllocator *allocator = &bc_system_allocator;
    if (argc == 6 && strcmp(argv[1], "quantity-id") == 0) {
        char identity[37];
        status = bc_quantity_physical_id(allocator, (BcStringView){argv[2], strlen(argv[2])},
                                         (BcStringView){argv[3], strlen(argv[3])},
                                         (BcStringView){argv[4], strlen(argv[4])},
                                         (BcStringView){argv[5], strlen(argv[5])}, identity, &error);
        if (status == BC_OK)
            printf("%s\n", identity);
        return status == BC_OK ? 0 : failure(&error);
    }
    if (argc >= 2 && strcmp(argv[1], "decimal") == 0) {
        if (argc != 5) {
            fputs("usage: carbon-core decimal add|sub|mul|div LEFT RIGHT\n", stderr);
            return 2;
        }
        BcDecimalOperation operation = strcmp(argv[2], "add") == 0   ? BC_DECIMAL_ADD
                                       : strcmp(argv[2], "sub") == 0 ? BC_DECIMAL_SUBTRACT
                                       : strcmp(argv[2], "mul") == 0 ? BC_DECIMAL_MULTIPLY
                                       : strcmp(argv[2], "div") == 0 ? BC_DECIMAL_DIVIDE
                                                                     : (BcDecimalOperation)-1;
        BcString out = {0};
        uint32_t flags = 0;
        status = bc_decimal_calculate(allocator, operation, BC_DECIMAL_STRICT_V1,
                                      (BcStringView){argv[3], strlen(argv[3])},
                                      (BcStringView){argv[4], strlen(argv[4])}, &out, &flags, &error);
        if (status == BC_OK) {
            printf("{\"value\":\"%s\",\"flags\":%u}\n", out.data, flags);
        }
        bc_string_free(&out);
        return status == BC_OK ? 0 : failure(&error);
    }
    bool validate = argc == 5 && strcmp(argv[1], "validate") == 0,
         canonical = argc == 4 && strcmp(argv[1], "canonical") == 0,
         hash = argc == 5 && strcmp(argv[1], "hash") == 0,
         pattern = argc == 4 && strcmp(argv[1], "pattern") == 0;
    if (!validate && !canonical && !hash && !pattern) {
        fputs("usage: carbon-core validate FAMILY DEFINITION FILE | canonical FAMILY FILE | hash FAMILY KIND "
              "FILE | pattern PATTERN FILE | decimal OP LEFT RIGHT\n",
              stderr);
        return 2;
    }
    BcString input = {0};
    BcJson parsed = {0};
    status = read_input(argv[argc - 1], &input, &error);
    if (status == BC_OK)
        status = bc_json_parse(allocator, input.data, input.len, NULL, &parsed, &error);
    BcSchemaRegistry *registry = NULL;
    if (status == BC_OK && (validate || pattern))
        status = bc_schema_registry_create(allocator, &registry, &error);
    if (status == BC_OK && validate) {
        status = bc_schema_validate(registry, argv[2], argv[3], yyjson_doc_get_root(parsed.doc), &error);
        if (status == BC_OK)
            puts("{\"status\":\"PASS\",\"scope\":\"structural_schema_only\"}");
    }
    if (status == BC_OK && pattern) {
        yyjson_val *root = yyjson_doc_get_root(parsed.doc);
        if (!yyjson_is_str(root))
            status = bc_error(&error, BC_INVALID_INPUT, "PATTERN_STRING_REQUIRED", "",
                              "Pattern input must be a string");
        else {
            bool matched = false;
            status = bc_schema_pattern(registry, argv[2], bc_json_string(root), &matched, &error);
            if (status == BC_OK)
                printf("{\"matched\":%s}\n", matched ? "true" : "false");
        }
    }
    if (status == BC_OK && canonical) {
        BcString out = {0};
        status = bc_canonical_encode(allocator, profile(argv[2]), yyjson_doc_get_root(parsed.doc), "", &out,
                                     &error);
        if (status == BC_OK) {
            (void)fwrite(out.data, 1, out.len, stdout);
            putchar('\n');
        }
        bc_string_free(&out);
    }
    if (status == BC_OK && hash) {
        char out[65];
        status = bc_canonical_digest(allocator, profile(argv[2]), yyjson_doc_get_root(parsed.doc), argv[3],
                                     out, &error);
        if (status == BC_OK)
            printf("%s\n", out);
    }
    bc_schema_registry_free(registry);
    bc_json_free(&parsed);
    bc_string_free(&input);
    return status == BC_OK ? 0 : failure(&error);
}
