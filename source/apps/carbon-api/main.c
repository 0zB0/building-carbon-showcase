#define _POSIX_C_SOURCE 200809L
#include "bc/json.h"
#include "http.h"
#include <arpa/inet.h>
#include <curl/curl.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stopping;
static void stop_requested(int signal_number) {
    (void)signal_number;
    stopping = 1;
}

static BcStatus failure(BcError *e, const char *code) {
    return bc_error(e, BC_INVALID_INPUT, code, "",
                    "Runtime configuration or existing reference is unavailable or invalid");
}

static BcStatus read_existing(const char *path, size_t maximum, BcString *out, BcError *e) {
    *out = (BcString){0};
    if (!path || !*path || strlen(path) > 4095)
        return failure(e, "RUNTIME_REFERENCE_REQUIRED");
    int descriptor = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0)
        return failure(e, "RUNTIME_REFERENCE_UNAVAILABLE");
    struct stat metadata;
    if (fstat(descriptor, &metadata) || !S_ISREG(metadata.st_mode) || metadata.st_size <= 0 ||
        (uintmax_t)metadata.st_size > (uintmax_t)maximum) {
        close(descriptor);
        return failure(e, "RUNTIME_REFERENCE_INVALID");
    }
    char *data = bc_alloc(&bc_system_allocator, maximum + 1);
    if (!data) {
        close(descriptor);
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Runtime allocation failed");
    }
    size_t length = 0;
    while (length <= maximum) {
        ssize_t n = read(descriptor, data + length, maximum + 1 - length);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0) {
            bc_free(&bc_system_allocator, data);
            close(descriptor);
            return failure(e, "RUNTIME_REFERENCE_READ");
        }
        if (n == 0)
            break;
        length += (size_t)n;
        if (length > maximum)
            break;
    }
    close(descriptor);
    if (!length || length > maximum || memchr(data, '\0', length)) {
        bc_free(&bc_system_allocator, data);
        return failure(e, "RUNTIME_REFERENCE_INVALID");
    }
    data[length] = '\0';
    *out = (BcString){data, length, &bc_system_allocator};
    return BC_OK;
}

static BcStatus read_json_file(const char *path, BcJson *json, BcError *e) {
    BcString text = {0};
    BcStatus status = read_existing(path, 262144, &text, e);
    if (status == BC_OK) {
        BcJsonLimits limits = {262144, 20000, 32, 8192, 32};
        status = bc_json_parse(&bc_system_allocator, text.data, text.len, &limits, json, e);
    }
    bc_string_free(&text);
    return status;
}

static bool text(yyjson_val *v, size_t maximum) {
    return yyjson_is_str(v) && yyjson_get_len(v) > 0 && yyjson_get_len(v) <= maximum &&
           !memchr(yyjson_get_str(v), '\0', yyjson_get_len(v));
}

static bool unsigned_value(yyjson_val *root, const char *key, unsigned minimum, unsigned maximum,
                           unsigned fallback, unsigned *out) {
    yyjson_val *v = yyjson_obj_get(root, key);
    *out = fallback;
    if (!v)
        return true;
    if (!yyjson_is_raw(v) || !yyjson_get_len(v) || yyjson_get_len(v) > 10)
        return false;
    const char *s = yyjson_get_raw(v);
    unsigned value = 0;
    for (size_t i = 0; i < yyjson_get_len(v); ++i) {
        if (s[i] < '0' || s[i] > '9' || value > maximum / 10 ||
            (value == maximum / 10 && (unsigned)(s[i] - '0') > maximum % 10))
            return false;
        value = value * 10 + (unsigned)(s[i] - '0');
    }
    if (value < minimum || value > maximum)
        return false;
    *out = value;
    return true;
}

static bool uuid(const char *s) {
    if (!s || strlen(s) != 36)
        return false;
    for (size_t i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-')
                return false;
        } else if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    }
    return true;
}

static BcStatus configure(yyjson_val *runtime, yyjson_val *profile, BcHttpConfig *http,
                          BcIdentityCacheConfig *cache, BcError *e) {
    static const char *const allowed[] = {"server_profile_file",
                                          "workspace_id",
                                          "bind_address",
                                          "port",
                                          "allow_container_bind",
                                          "max_upload_bytes",
                                          "connection_limit",
                                          "per_ip_connection_limit",
                                          "request_timeout_seconds",
                                          "threads",
                                          "artifact_root",
                                          "public_base_url",
                                          "report_spool_root",
                                          "document_parser_spool_root",
                                          "source_fetcher_spool_root"};
    if (!yyjson_is_obj(runtime))
        return failure(e, "RUNTIME_CONFIGURATION");
    yyjson_val *artifact_root = yyjson_obj_get(runtime, "artifact_root");
    if (artifact_root && (!text(artifact_root, 4095) || yyjson_get_str(artifact_root)[0] != '/'))
        return failure(e, "RUNTIME_ARTIFACT_ROOT");
    yyjson_obj_iter it = yyjson_obj_iter_with(runtime);
    yyjson_val *key;
    while ((key = yyjson_obj_iter_next(&it))) {
        bool known = false;
        for (size_t i = 0; i < sizeof(allowed) / sizeof(*allowed); ++i)
            if (yyjson_get_len(key) == strlen(allowed[i]) &&
                memcmp(yyjson_get_str(key), allowed[i], yyjson_get_len(key)) == 0)
                known = true;
        if (!known)
            return failure(e, "RUNTIME_UNKNOWN_FIELD");
    }
    yyjson_val *workspace = yyjson_obj_get(runtime, "workspace_id"),
               *bind = yyjson_obj_get(runtime, "bind_address");
    if (!text(workspace, 36) || !uuid(yyjson_get_str(workspace)) || (bind && !text(bind, 15)))
        return failure(e, "RUNTIME_SCOPE_OR_BIND");
    http->api.workspace_id = yyjson_get_str(workspace);
    yyjson_val *origin = yyjson_obj_get(runtime, "public_base_url");
    if (origin && (!text(origin, 255) || !bc_report_origin_valid(yyjson_get_str(origin))))
        return failure(e, "RUNTIME_PUBLIC_ORIGIN_INVALID");
    http->api.public_base_url = origin ? yyjson_get_str(origin) : NULL;
    yyjson_val *source_spool = yyjson_obj_get(runtime, "source_fetcher_spool_root");
    if (source_spool && (!text(source_spool, 90) || yyjson_get_str(source_spool)[0] != '/'))
        return failure(e, "RUNTIME_SOURCE_FETCHER_SPOOL");
    http->api.source_fetcher_spool_root = source_spool ? yyjson_get_str(source_spool) : NULL;
    http->bind_address = bind ? yyjson_get_str(bind) : "127.0.0.1";
    yyjson_val *allow_bind = yyjson_obj_get(runtime, "allow_container_bind");
    if (allow_bind && !yyjson_is_bool(allow_bind))
        return failure(e, "RUNTIME_BIND");
    http->allow_container_bind = allow_bind && yyjson_get_bool(allow_bind);
    struct in_addr bind_address;
    if (inet_pton(AF_INET, http->bind_address, &bind_address) != 1)
        return failure(e, "RUNTIME_BIND");
    uint32_t bind_host = ntohl(bind_address.s_addr);
    bool loopback = (bind_host >> 24) == 127;
    bool private_bind = (bind_host >> 24) == 10 || (bind_host >> 20) == 0xac1 ||
                        (bind_host >> 16) == 0xc0a8 || bind_host == 0;
    if (!loopback && (!http->allow_container_bind || !private_bind))
        return failure(e, "RUNTIME_BIND");
    unsigned port = 0, upload = 0;
    if (!unsigned_value(runtime, "port", 1, 65535, 8080, &port) ||
        !unsigned_value(runtime, "max_upload_bytes", 1, 16u * 1024u * 1024u, 16u * 1024u * 1024u, &upload) ||
        !unsigned_value(runtime, "connection_limit", 1, 256, 32, &http->connection_limit) ||
        !unsigned_value(runtime, "per_ip_connection_limit", 1, 256, 16, &http->per_ip_connection_limit) ||
        !unsigned_value(runtime, "request_timeout_seconds", 1, 120, 30, &http->request_timeout_seconds) ||
        !unsigned_value(runtime, "threads", 1, 16, 4, &http->threads) ||
        http->per_ip_connection_limit > http->connection_limit)
        return failure(e, "RUNTIME_LIMITS");
    http->port = (uint16_t)port;
    http->api.max_upload_bytes = upload;
    BcSchemaRegistry *registry = NULL;
    BcStatus status = bc_schema_registry_create(&bc_system_allocator, &registry, e);
    if (status == BC_OK)
        status = bc_schema_validate(registry, "server", "ServerProfile", profile, e);
    bc_schema_registry_free(registry);
    if (status != BC_OK)
        return status;
    yyjson_val *oidc = yyjson_obj_get(profile, "oidc"), *jwks = yyjson_obj_get(oidc, "jwks");
    *cache = bc_identity_cache_config_defaults();
    cache->identity.issuer = yyjson_get_str(yyjson_obj_get(oidc, "issuer"));
    cache->identity.audience = yyjson_get_str(yyjson_obj_get(oidc, "audience"));
    cache->identity.spa_client_id = yyjson_get_str(yyjson_obj_get(oidc, "spa_client_id"));
    cache->identity.allowed_algorithms = 0;
    yyjson_val *algorithms = yyjson_obj_get(oidc, "allowed_algorithms");
    for (size_t i = 0; i < yyjson_arr_size(algorithms); ++i) {
        const char *name = yyjson_get_str(yyjson_arr_get(algorithms, i));
        if (strcmp(name, "RS256") == 0)
            cache->identity.allowed_algorithms |= BC_IDENTITY_RS256;
        if (strcmp(name, "ES256") == 0)
            cache->identity.allowed_algorithms |= BC_IDENTITY_ES256;
    }
    unsigned bytes = 0, keys = 0;
    if (!unsigned_value(oidc, "clock_skew_seconds", 0, 60, 30, &cache->identity.clock_skew_seconds) ||
        !unsigned_value(oidc, "max_token_lifetime_seconds", 60, 3600, 3600,
                        &cache->identity.max_token_lifetime_seconds) ||
        !unsigned_value(jwks, "refresh_seconds", 30, 3600, 300, &cache->refresh_seconds) ||
        !unsigned_value(jwks, "max_stale_seconds", 30, 86400, 3600, &cache->max_stale_seconds) ||
        !unsigned_value(jwks, "unknown_kid_refresh_min_interval_seconds", 1, 60, 10,
                        &cache->unknown_kid_refresh_min_interval_seconds) ||
        !unsigned_value(jwks, "request_timeout_ms", 100, 10000, 3000, &cache->request_timeout_ms) ||
        !unsigned_value(jwks, "maximum_response_bytes", 4096, 1048576, 1048576, &bytes) ||
        !unsigned_value(jwks, "max_keys", 1, 100, 100, &keys))
        return failure(e, "RUNTIME_OIDC_LIMITS");
    cache->identity.max_jwks_bytes = bytes;
    cache->identity.max_jwks_keys = keys;
    cache->jwks_uri = yyjson_get_str(yyjson_obj_get(jwks, "uri"));
    http->api.token_clock_skew_seconds = cache->identity.clock_skew_seconds;
    if (!unsigned_value(yyjson_obj_get(profile, "jobs"), "max_attempts", 1, 20, 3,
                        &http->api.max_job_attempts))
        return failure(e, "JOB_PROFILE_INVALID");
    return BC_OK;
}

int main(int argc, char **argv) {
    bool check_only = argc == 4 && strcmp(argv[3], "--check-config") == 0;
    if ((argc != 3 && !check_only) || strcmp(argv[1], "--config") != 0) {
        fputs("usage: carbon-api --config NONSECRET_JSON [--check-config]\n", stderr);
        return 2;
    }
    BcError error = {0};
    BcJson runtime = {0}, profile = {0};
    BcString connection = {0};
    BcIdentityJwksCache *cache = NULL;
    BcHttpServer *server = NULL;
    BcArtifactStore artifacts = {.root_fd = -1, .staging_fd = -1, .objects_fd = -1};
    BcHttpConfig http = {0};
    BcIdentityCacheConfig identity = {0};
    bool curl_initialized = false;
    int exit_status = 1;
    BcStatus status = read_json_file(argv[2], &runtime, &error);
    if (status != BC_OK)
        goto done;
    yyjson_val *root = yyjson_doc_get_root(runtime.doc),
               *profile_ref = yyjson_obj_get(root, "server_profile_file");
    if (!text(profile_ref, 4095)) {
        status = failure(&error, "SERVER_PROFILE_REFERENCE_REQUIRED");
        goto done;
    }
    char profile_path[8192];
    const char *reference = yyjson_get_str(profile_ref);
    if (*reference == '/') {
        if (snprintf(profile_path, sizeof(profile_path), "%s", reference) <= 0) {
            status = failure(&error, "SERVER_PROFILE_REFERENCE");
            goto done;
        }
    } else {
        const char *slash = strrchr(argv[2], '/');
        size_t prefix = slash ? (size_t)(slash - argv[2] + 1) : 0;
        if (prefix + strlen(reference) >= sizeof(profile_path)) {
            status = failure(&error, "SERVER_PROFILE_REFERENCE");
            goto done;
        }
        memcpy(profile_path, argv[2], prefix);
        strcpy(profile_path + prefix, reference);
    }
    status = read_json_file(profile_path, &profile, &error);
    if (status != BC_OK)
        goto done;
    status = configure(root, yyjson_doc_get_root(profile.doc), &http, &identity, &error);
    if (status != BC_OK)
        goto done;
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        status = failure(&error, "HTTPS_INITIALIZATION");
        goto done;
    }
    curl_initialized = true;
    status = bc_identity_jwks_cache_new(&bc_system_allocator, &identity, NULL, NULL, &cache, &error);
    if (status != BC_OK)
        goto done;
    http.identity = cache;
    if (check_only) {
        puts("{\"status\":\"CONFIG_VALID\",\"runtime_readiness\":\"NOT_CHECKED\"}");
        exit_status = 0;
        goto done;
    }
    /* Only an existing owner-designated file is read. Its bytes, path and
     * provider/library error strings never enter logs or command arguments. */
    status = read_existing(getenv("BC_DATABASE_CONNECTION_FILE"), 16384, &connection, &error);
    if (status != BC_OK) {
        status = failure(&error, "DATABASE_CONNECTION_FILE_REQUIRED");
        goto done;
    }
    while (connection.len &&
           (connection.data[connection.len - 1] == '\n' || connection.data[connection.len - 1] == '\r'))
        connection.data[--connection.len] = '\0';
    if (!connection.len) {
        status = failure(&error, "DATABASE_CONNECTION_FILE_EMPTY");
        goto done;
    }
    http.api.database_connection = connection.data;
    yyjson_val *artifact_ref = yyjson_obj_get(root, "artifact_root");
    if (artifact_ref) {
        status =
            bc_artifact_store_open(&bc_system_allocator, yyjson_get_str(artifact_ref), &artifacts, &error);
        if (status != BC_OK)
            goto done;
        http.api.artifacts = &artifacts;
    }
    struct sigaction action = {0};
    action.sa_handler = stop_requested;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGTERM, &action, NULL) || sigaction(SIGINT, &action, NULL)) {
        status = failure(&error, "SIGNAL_INITIALIZATION");
        goto done;
    }
    BcError initial_refresh = {0};
    (void)bc_identity_jwks_cache_refresh(cache, (int64_t)time(NULL), &initial_refresh);
    status = bc_http_start(&http, &server, &error);
    if (status != BC_OK)
        goto done;
    puts("{\"event\":\"http_started\",\"identity_required\":true}");
    fflush(stdout);
    while (!stopping) {
        if (!bc_identity_jwks_cache_ready(cache, (int64_t)time(NULL))) {
            BcError refresh = {0};
            (void)bc_identity_jwks_cache_refresh(cache, (int64_t)time(NULL), &refresh);
        }
        struct timespec pause = {.tv_sec = 0, .tv_nsec = 250000000};
        (void)nanosleep(&pause, NULL);
    }
    exit_status = 0;
done:
    if (exit_status && status != BC_OK)
        fprintf(stderr, "carbon-api: %s\n", error.code[0] ? error.code : "STARTUP_FAILED");
    bc_http_stop(server);
    bc_identity_jwks_cache_free(cache);
    bc_artifact_store_close(&artifacts);
    if (connection.data)
        memset(connection.data, 0, connection.len);
    bc_string_free(&connection);
    bc_json_free(&profile);
    bc_json_free(&runtime);
    if (curl_initialized)
        curl_global_cleanup();
    return exit_status;
}
