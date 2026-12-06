#include "bc/physical_id.h"
#include <openssl/evp.h>
#include <string.h>
#include <yyjson.h>

BcStatus bc_quantity_physical_id(BcAllocator *a, BcStringView workspace, BcStringView project,
                                 BcStringView inventory, BcStringView item, char out[37], BcError *e) {
    if (!a || !out)
        return bc_error(e, BC_INVALID_INPUT, "IDENTITY_ARGUMENT", "", "Identity output required");
    out[0] = '\0';
    BcStringView values[] = {workspace, project, inventory, item};
    for (size_t i = 0; i < 4; ++i)
        if (!values[i].data || values[i].len > 4096)
            return bc_error(e, BC_RESOURCE_LIMIT, "IDENTITY_INPUT_LIMIT", "",
                            "Identity input exceeds the byte limit");
    yyjson_alc allocator = {a->allocate, a->resize, a->release, a->context};
    yyjson_mut_doc *doc = yyjson_mut_doc_new(&allocator);
    if (!doc)
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Identity allocation failed");
    yyjson_mut_val *array = yyjson_mut_arr(doc);
    BcStatus status = BC_OK;
    if (!array)
        status = bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Identity array allocation failed");
    for (size_t i = 0; i < 4 && status == BC_OK; ++i) {
        yyjson_mut_val *value = yyjson_mut_strncpy(doc, values[i].data, values[i].len);
        if (!value || !yyjson_mut_arr_append(array, value))
            status =
                bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Identity value allocation failed");
    }
    char *encoded = NULL;
    size_t length = 0;
    if (status == BC_OK) {
        yyjson_mut_doc_set_root(doc, array);
        yyjson_write_err failure = {0};
        encoded = yyjson_mut_write_opts(doc, YYJSON_WRITE_LOWERCASE_HEX, &allocator, &length, &failure);
        if (!encoded)
            status = bc_error(
                e, failure.code == YYJSON_WRITE_ERROR_MEMORY_ALLOCATION ? BC_OUT_OF_MEMORY : BC_INVALID_INPUT,
                "IDENTITY_ENCODING_FAILED", "", "Identity name could not be encoded");
    }
    if (status == BC_OK) {
        static const unsigned char url_namespace[] = {0x6b, 0xa7, 0xb8, 0x11, 0x9d, 0xad, 0x11, 0xd1,
                                                      0x80, 0xb4, 0x00, 0xc0, 0x4f, 0xd4, 0x30, 0xc8};
        static const char prefix[] = "building-carbon:quantity-row:v1:";
        unsigned char digest[EVP_MAX_MD_SIZE];
        unsigned int count = 0;
        EVP_MD_CTX *context = EVP_MD_CTX_new();
        if (!context)
            status = bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "UUID digest allocation failed");
        else {
            bool ok = EVP_DigestInit_ex(context, EVP_sha1(), NULL) == 1 &&
                      EVP_DigestUpdate(context, url_namespace, sizeof(url_namespace)) == 1 &&
                      EVP_DigestUpdate(context, prefix, sizeof(prefix) - 1) == 1 &&
                      EVP_DigestUpdate(context, encoded, length) == 1 &&
                      EVP_DigestFinal_ex(context, digest, &count) == 1 && count == 20;
            EVP_MD_CTX_free(context);
            if (!ok)
                status = bc_error(e, BC_CAPABILITY_UNAVAILABLE, "UUID_V5_UNAVAILABLE", "",
                                  "Contract UUIDv5 digest is unavailable");
            else {
                digest[6] = (unsigned char)((digest[6] & 0x0fu) | 0x50u);
                digest[8] = (unsigned char)((digest[8] & 0x3fu) | 0x80u);
                static const char hex[] = "0123456789abcdef";
                size_t index = 0;
                for (size_t i = 0; i < 16; ++i) {
                    if (i == 4 || i == 6 || i == 8 || i == 10)
                        out[index++] = '-';
                    out[index++] = hex[digest[i] >> 4];
                    out[index++] = hex[digest[i] & 15u];
                }
                out[index] = '\0';
            }
        }
    }
    bc_free(a, encoded);
    yyjson_mut_doc_free(doc);
    return status;
}
