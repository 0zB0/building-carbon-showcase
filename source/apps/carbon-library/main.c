#define _POSIX_C_SOURCE 200809L
#include "bc/library.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern char **environ;
static BcStatus fail(BcError *e, const char *code) {
    return bc_error(e, BC_INVALID_INPUT, code, "",
                    "Reviewed profile or existing connection reference is invalid");
}
static BcStatus read_file(const char *path, size_t limit, BcString *out, BcError *e) {
    *out = (BcString){0};
    if (!path || path[0] != '/' || strlen(path) > 4095)
        return fail(e, "LIBRARY_ABSOLUTE_PATH_REQUIRED");
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    struct stat metadata;
    if (fd < 0 || fstat(fd, &metadata) || !S_ISREG(metadata.st_mode) || metadata.st_size <= 0 ||
        (uintmax_t)metadata.st_size > limit) {
        if (fd >= 0)
            close(fd);
        return fail(e, "LIBRARY_REFERENCE_UNAVAILABLE");
    }
    char *data = bc_alloc(&bc_system_allocator, limit + 1);
    if (!data) {
        close(fd);
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Allocation failed");
    }
    size_t used = 0;
    bool valid = true;
    while (used <= limit) {
        ssize_t n = read(fd, data + used, limit + 1 - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0) {
            valid = false;
            break;
        }
        if (!n)
            break;
        used += (size_t)n;
    }
    close(fd);
    if (!valid || !used || used > limit || memchr(data, 0, used)) {
        memset(data, 0, limit + 1);
        bc_free(&bc_system_allocator, data);
        return fail(e, "LIBRARY_REFERENCE_INVALID");
    }
    data[used] = 0;
    *out = (BcString){data, used, &bc_system_allocator};
    return BC_OK;
}
static void erase(BcString *s) {
    volatile char *p = s->data;
    for (size_t i = 0; i < s->len; ++i)
        p[i] = 0;
    bc_string_free(s);
}
static bool clear_pg(void) {
    for (char **p = environ; *p;) {
        if (strncmp(*p, "PG", 2)) {
            ++p;
            continue;
        }
        const char *equal = strchr(*p, '=');
        if (!equal)
            return false;
        size_t n = (size_t)(equal - *p);
        char *name = malloc(n + 1);
        if (!name)
            return false;
        memcpy(name, *p, n);
        name[n] = 0;
        int result = unsetenv(name);
        free(name);
        if (result)
            return false;
        p = environ;
    }
    return true;
}
int main(int argc, char **argv) {
    const char *profile = NULL, *ack = NULL, *reference = NULL, *workspace = NULL, *issuer = NULL,
               *subject = NULL;
    bool valid = argc >= 2;
    for (int i = 2; valid && i < argc; i += 2) {
        if (i + 1 >= argc) {
            valid = false;
            break;
        }
        const char **target = !strcmp(argv[i], "--profile")              ? &profile
                              : !strcmp(argv[i], "--profile-sha256")     ? &ack
                              : !strcmp(argv[i], "--database-reference") ? &reference
                              : !strcmp(argv[i], "--workspace")          ? &workspace
                              : !strcmp(argv[i], "--actor-issuer")       ? &issuer
                              : !strcmp(argv[i], "--actor-sub")          ? &subject
                                                                         : NULL;
        if (!target || *target) {
            valid = false;
            break;
        }
        *target = argv[i + 1];
    }
    bool publish = valid && !strcmp(argv[1], "publish");
    if (!valid || (!publish && strcmp(argv[1], "validate")) || !profile || !ack ||
        (publish ? (!reference || !workspace || !issuer || !subject)
                 : (reference || workspace || issuer || subject))) {
        fputs("Usage: carbon-library validate|publish --profile ABSOLUTE_PATH --profile-sha256 SHA256 "
              "[--database-reference EXISTING_ABSOLUTE_PATH --workspace UUID --actor-issuer EXISTING_ISSUER "
              "--actor-sub EXISTING_SUB]\n",
              stderr);
        return 2;
    }
    BcError error = {0};
    BcString bytes = {0}, connection = {0};
    BcJson parsed = {0};
    BcSchemaRegistry *schemas = NULL;
    BcStore store = {0};
    bool inserted = false;
    BcStatus st = read_file(profile, 1024u * 1024u, &bytes, &error);
    char digest[65] = {0};
    if (st == BC_OK)
        st = bc_sha256(bytes.data, bytes.len, digest, &error);
    if (st == BC_OK && (strlen(ack) != 64 || strcmp(ack, digest)))
        st = fail(&error, "LIBRARY_REVIEWED_FILE_HASH_MISMATCH");
    if (st == BC_OK)
        st = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &parsed, &error);
    if (st == BC_OK)
        st = bc_schema_registry_create(&bc_system_allocator, &schemas, &error);
    if (st == BC_OK)
        st = bc_calculation_validate_profile(&bc_system_allocator, schemas, yyjson_doc_get_root(parsed.doc),
                                             &error);
    if (st == BC_OK && publish && !clear_pg())
        st = fail(&error, "LIBRARY_PROCESS_ENVIRONMENT");
    if (st == BC_OK && publish)
        st = read_file(reference, 16384, &connection, &error);
    if (st == BC_OK && publish) {
        while (connection.len &&
               (connection.data[connection.len - 1] == '\n' || connection.data[connection.len - 1] == '\r'))
            connection.data[--connection.len] = 0;
        st = bc_store_open(&bc_system_allocator, connection.data, &store, &error);
    }
    erase(&connection);
    BcActorScope actor = {workspace, issuer, subject};
    if (st == BC_OK && publish)
        st = bc_store_begin(&store, &actor, BC_ROLE_ADMIN, &error);
    if (st == BC_OK && publish)
        st = bc_library_profile_publish(&store, schemas, yyjson_doc_get_root(parsed.doc), &inserted, &error);
    if (st == BC_OK && publish)
        st = bc_store_commit(&store, &error);
    if (st != BC_OK)
        bc_store_rollback(&store);
    printf("{\"status\":\"%s\",\"code\":\"%s\",\"mode\":\"%s\",\"inserted\":%s,\"profile_file_sha256\":\"%"
           "s\",\"calculated_project\":false}\n",
           st == BC_OK ? "PASS" : "FAIL", st == BC_OK ? "OK" : error.code, publish ? "publish" : "validate",
           inserted ? "true" : "false", digest);
    bc_store_close(&store);
    bc_json_free(&parsed);
    bc_string_free(&bytes);
    bc_schema_registry_free(schemas);
    return st == BC_OK ? 0 : 1;
}
