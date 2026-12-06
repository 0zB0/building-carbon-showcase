#define _POSIX_C_SOURCE 200809L
#include "http.h"
#include <arpa/inet.h>
#include <microhttpd.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

struct BcHttpServer {
    BcHttpConfig config;
    struct MHD_Daemon *daemon;
    pthread_mutex_t body_mutex;
    size_t allocated_body_bytes, body_budget;
};
typedef struct {
    bool initialized, responded;
    unsigned invalid_uri;
    struct timespec started;
    BcIdentityActor actor;
    const char *authorization, *if_match, *idempotency, *content_type, *last_event_id;
    unsigned authorization_count, if_match_count, idempotency_count, content_type_count;
    unsigned content_length_count, transfer_encoding_count, last_event_id_count, header_count;
    size_t header_bytes;
    BcApiQuery queries[32];
    size_t query_count;
    bool invalid_headers, invalid_queries;
    char *body;
    size_t length, capacity;
} Request;

static bool reserve_body(BcHttpServer *server, size_t bytes) {
    (void)pthread_mutex_lock(&server->body_mutex);
    bool available = bytes <= server->body_budget - server->allocated_body_bytes;
    if (available)
        server->allocated_body_bytes += bytes;
    (void)pthread_mutex_unlock(&server->body_mutex);
    return available;
}

static void release_body(BcHttpServer *server, size_t bytes) {
    (void)pthread_mutex_lock(&server->body_mutex);
    server->allocated_body_bytes -= bytes;
    (void)pthread_mutex_unlock(&server->body_mutex);
}

static size_t length_up_to(const char *s, size_t maximum) {
    if (!s)
        return maximum + 1;
    size_t n = 0;
    while (n <= maximum && s[n])
        ++n;
    return n;
}

static void *inspect_uri(void *context, const char *uri, struct MHD_Connection *connection) {
    (void)context;
    (void)connection;
    Request *request = calloc(1, sizeof(*request));
    if (!request)
        return NULL;
    (void)clock_gettime(CLOCK_MONOTONIC, &request->started);
    size_t n = length_up_to(uri, 8192), path_length = 0;
    if (n > 8192)
        request->invalid_uri = 414;
    else
        for (size_t i = 0; i < n; ++i) {
            unsigned char ch = (unsigned char)uri[i];
            if (ch < 32 || ch == 127 || ch == '#')
                request->invalid_uri = 400;
            if (uri[i] == '?' && !path_length)
                path_length = i;
        }
    if (!path_length)
        path_length = n;
    if (path_length > 1024)
        request->invalid_uri = 414;
    else
        for (size_t i = 0; i < path_length; ++i)
            if (uri[i] == '%' || uri[i] == '\\')
                request->invalid_uri = 400;
    return request;
}

static enum MHD_Result headers(void *context, enum MHD_ValueKind kind, const char *key, const char *value) {
    (void)kind;
    Request *r = context;
    size_t name_length = length_up_to(key, 128), value_length = length_up_to(value ? value : "", 32768);
    if (++r->header_count > 100 || name_length > 128 || value_length > 32768 ||
        r->header_bytes > 32768 - (name_length <= 128 ? name_length : 128) ||
        name_length + value_length > 32768 - r->header_bytes) {
        r->invalid_headers = true;
        return MHD_NO;
    }
    r->header_bytes += name_length + value_length;
    if (strcasecmp(key, "Authorization") == 0) {
        r->authorization = value;
        ++r->authorization_count;
    } else if (strcasecmp(key, "If-Match") == 0) {
        r->if_match = value;
        ++r->if_match_count;
    } else if (strcasecmp(key, "Idempotency-Key") == 0) {
        r->idempotency = value;
        ++r->idempotency_count;
    } else if (strcasecmp(key, "Content-Type") == 0) {
        r->content_type = value;
        ++r->content_type_count;
    } else if (strcasecmp(key, "Content-Length") == 0)
        ++r->content_length_count;
    else if (strcasecmp(key, "Transfer-Encoding") == 0)
        ++r->transfer_encoding_count;
    else if (strcasecmp(key, "Last-Event-ID") == 0) {
        r->last_event_id = value;
        ++r->last_event_id_count;
    }
    return MHD_YES;
}

static enum MHD_Result query(void *context, enum MHD_ValueKind kind, const char *key, const char *value) {
    (void)kind;
    Request *r = context;
    if (!key || !value || length_up_to(key, 64) > 64 || length_up_to(value, 2048) > 2048 ||
        r->query_count >= 32 || strcasecmp(key, "access_token") == 0 ||
        strcasecmp(key, "refresh_token") == 0 || strcasecmp(key, "id_token") == 0 ||
        strcasecmp(key, "authorization") == 0 || strcasecmp(key, "token") == 0) {
        r->invalid_queries = true;
        return MHD_NO;
    }
    for (size_t i = 0; i < r->query_count; ++i)
        if (strcmp(key, r->queries[i].name) == 0) {
            r->invalid_queries = true;
            return MHD_NO;
        }
    r->queries[r->query_count++] = (BcApiQuery){key, value};
    return MHD_YES;
}

static enum MHD_Result send_response(struct MHD_Connection *connection, Request *request,
                                     BcApiResponse *api) {
    struct MHD_Response *response =
        api->has_artifact_fd
            ? MHD_create_response_from_fd64(api->artifact_length, api->artifact_fd)
            : MHD_create_response_from_buffer(api->body.len, api->body.data ? api->body.data : (void *)"",
                                              MHD_RESPMEM_MUST_COPY);
    if (!response) {
        bc_api_response_free(api);
        return MHD_NO;
    }
    api->has_artifact_fd = false; /* response owns the file descriptor */
    enum MHD_Result status = MHD_YES;
    if (MHD_add_response_header(response, "Content-Type",
                                api->content_type[0] ? api->content_type : "application/json") != MHD_YES ||
        MHD_add_response_header(response, "Cache-Control", "no-store") != MHD_YES ||
        MHD_add_response_header(response, "X-Content-Type-Options", "nosniff") != MHD_YES)
        status = MHD_NO;
    if (api->status == 401 && MHD_add_response_header(response, "WWW-Authenticate", "Bearer") != MHD_YES)
        status = MHD_NO;
    if (api->etag[0] && MHD_add_response_header(response, "ETag", api->etag) != MHD_YES)
        status = MHD_NO;
    if (api->location[0] && MHD_add_response_header(response, "Location", api->location) != MHD_YES)
        status = MHD_NO;
    if (api->content_disposition[0] &&
        MHD_add_response_header(response, "Content-Disposition", api->content_disposition) != MHD_YES)
        status = MHD_NO;
    if (api->request_id[0] && MHD_add_response_header(response, "X-Request-ID", api->request_id) != MHD_YES)
        status = MHD_NO;
    if (!strcmp(api->content_type, "text/event-stream") &&
        MHD_add_response_header(response, "X-Accel-Buffering", "no") != MHD_YES)
        status = MHD_NO;
    if (status == MHD_YES)
        status = MHD_queue_response(connection, api->status, response);
    MHD_destroy_response(response);
    bc_api_response_free(api);
    request->responded = true;
    return status;
}

static enum MHD_Result problem(struct MHD_Connection *connection, Request *request, unsigned status,
                               const char *code, const char *detail) {
    BcApiResponse response = {0};
    BcError error = {0};
    if (bc_api_problem(&bc_system_allocator, status, code, detail, &response, &error) != BC_OK)
        return MHD_NO;
    return send_response(connection, request, &response);
}

static bool database_ready(const char *dsn) {
    const char *keywords[] = {"dbname", "connect_timeout", "tcp_user_timeout", "options", NULL};
    const char *values[] = {dsn, "3", "5000", "-c statement_timeout=3000 -c lock_timeout=1000", NULL};
    PGconn *connection = PQconnectdbParams(keywords, values, 1);
    bool ready = connection && PQstatus(connection) == CONNECTION_OK &&
                 PQserverVersion(connection) >= 180000 && PQserverVersion(connection) < 190000;
    PGresult *result = NULL;
    if (ready) {
        result = PQexec(connection, "SELECT count(*)=18 AND min(version)=1 AND max(version)=18 "
                                    "FROM carbon.schema_migrations");
        ready = result && PQresultStatus(result) == PGRES_TUPLES_OK && PQntuples(result) == 1 &&
                strcmp(PQgetvalue(result, 0, 0), "t") == 0;
    }
    PQclear(result);
    PQfinish(connection);
    return ready;
}

static enum MHD_Result health(BcHttpServer *server, struct MHD_Connection *connection, Request *request,
                              bool ready_check) {
    bool ready =
        !ready_check || (server->config.api.artifacts && server->config.api.artifacts->root_fd >= 0 &&
                         bc_identity_jwks_cache_ready(server->config.identity, (int64_t)time(NULL)) &&
                         database_ready(server->config.api.database_connection));
    const char *body = ready ? "{\"status\":\"ok\"}" : "{\"status\":\"unavailable\"}";
    struct MHD_Response *response =
        MHD_create_response_from_buffer(strlen(body), (void *)body, MHD_RESPMEM_PERSISTENT);
    if (!response)
        return MHD_NO;
    (void)MHD_add_response_header(response, "Content-Type", "application/json");
    (void)MHD_add_response_header(response, "Cache-Control", "no-store");
    enum MHD_Result status = MHD_queue_response(connection, ready ? 200u : 503u, response);
    MHD_destroy_response(response);
    request->responded = true;
    return status;
}

static enum MHD_Result handle(void *context, struct MHD_Connection *connection, const char *url,
                              const char *method, const char *version, const char *upload,
                              size_t *upload_size, void **request_context) {
    (void)version;
    BcHttpServer *server = context;
    Request *r = *request_context;
    if (!r)
        return MHD_NO;
    if (r->responded) {
        *upload_size = 0;
        return MHD_YES;
    }
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0 ||
        now.tv_sec < r->started.tv_sec ||
        now.tv_sec - r->started.tv_sec > (time_t)server->config.request_timeout_seconds ||
        (now.tv_sec - r->started.tv_sec == (time_t)server->config.request_timeout_seconds &&
         now.tv_nsec >= r->started.tv_nsec)) {
        /* MHD cannot queue a response from an upload-data callback. */
        if (*upload_size)
            return MHD_NO;
        return problem(connection, r, 408, "REQUEST_TIMEOUT", "Request deadline exceeded");
    }
    if (!r->initialized) {
        r->initialized = true;
        if (r->invalid_uri)
            return problem(connection, r, r->invalid_uri, "REQUEST_URI",
                           "Request URI is invalid or exceeds its limit");
        if (!url || !method || length_up_to(url, 1024) > 1024 || length_up_to(method, 16) > 16)
            return problem(connection, r, 400, "REQUEST_PATH", "Request method or path is invalid");
        (void)MHD_get_connection_values(connection, MHD_HEADER_KIND, headers, r);
        (void)MHD_get_connection_values(connection, MHD_GET_ARGUMENT_KIND, query, r);
        if (r->invalid_headers || r->authorization_count > 1 || r->if_match_count > 1 ||
            r->idempotency_count > 1 || r->content_type_count > 1 || r->last_event_id_count > 1 ||
            r->content_length_count > 1 || r->transfer_encoding_count > 1 ||
            (r->content_length_count && r->transfer_encoding_count) ||
            (r->idempotency && length_up_to(r->idempotency, 200) > 200) ||
            (r->if_match && length_up_to(r->if_match, 128) > 128) ||
            (r->last_event_id && length_up_to(r->last_event_id, 200) > 200))
            return problem(connection, r, 400, "REQUEST_HEADERS",
                           "Request contains ambiguous or excessive headers");
        if (r->invalid_queries)
            return problem(connection, r, 400, "REQUEST_QUERY", "Request query is invalid or ambiguous");
        bool live = strcmp(url, "/health/live") == 0, ready = strcmp(url, "/health/ready") == 0;
        if (live || ready) {
            if (strcmp(method, "GET") != 0 || r->query_count)
                return problem(connection, r, 405, "METHOD_NOT_ALLOWED",
                               "Health accepts GET without a query");
            return health(server, connection, r, ready);
        }
        if (strcmp(method, "GET") && strcmp(method, "POST") && strcmp(method, "PUT") &&
            strcmp(method, "PATCH") && strcmp(method, "DELETE"))
            return problem(connection, r, 405, "METHOD_NOT_ALLOWED", "HTTP method is not supported");
        if (r->authorization_count != 1 || !r->authorization || strlen(r->authorization) < 8 ||
            strncasecmp(r->authorization, "Bearer ", 7) != 0)
            return problem(connection, r, 401, "AUTHENTICATION_REQUIRED",
                           "A valid configured access token is required");
        BcError error = {0};
        BcStatus authenticated = bc_identity_verify_cached(
            server->config.identity, &bc_system_allocator, r->authorization,
            r->authorization ? strlen(r->authorization) : 0, (int64_t)time(NULL), &r->actor, &error);
        if (authenticated != BC_OK)
            return problem(connection, r, authenticated == BC_CAPABILITY_UNAVAILABLE ? 503u : 401u,
                           "AUTHENTICATION_REQUIRED", "A valid configured access token is required");
        const char *declared = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Content-Length");
        if (declared) {
            size_t length = 0;
            for (const unsigned char *p = (const unsigned char *)declared; *p; ++p) {
                size_t digit = (size_t)(*p - '0');
                if (*p < '0' || *p > '9' || length > server->config.api.max_upload_bytes / 10 ||
                    (length == server->config.api.max_upload_bytes / 10 &&
                     digit > server->config.api.max_upload_bytes % 10))
                    return problem(connection, r, 413, "REQUEST_BODY_LIMIT",
                                   "Request body exceeds its byte limit");
                length = length * 10 + (*p - '0');
            }
        }
        return MHD_YES;
    }
    if (*upload_size) {
        if (*upload_size > server->config.api.max_upload_bytes - r->length)
            return MHD_NO; /* Completion releases the bounded request body. */
        size_t needed = r->length + *upload_size;
        if (needed > r->capacity) {
            size_t capacity = r->capacity ? r->capacity
                                          : (server->config.api.max_upload_bytes < 4096
                                                 ? server->config.api.max_upload_bytes
                                                 : 4096);
            while (capacity < needed)
                capacity = capacity > server->config.api.max_upload_bytes / 2
                               ? server->config.api.max_upload_bytes
                               : capacity * 2;
            size_t additional = capacity - r->capacity;
            if (!reserve_body(server, additional))
                return problem(connection, r, 503, "REQUEST_MEMORY_LIMIT",
                               "Concurrent request body memory limit reached");
            char *grown = realloc(r->body, capacity);
            if (!grown) {
                release_body(server, additional);
                return problem(connection, r, 503, "RESOURCE_LIMIT", "Request allocation failed");
            }
            r->body = grown;
            r->capacity = capacity;
        }
        memcpy(r->body + r->length, upload, *upload_size);
        r->length += *upload_size;
        *upload_size = 0;
        return MHD_YES;
    }
    BcApiRequest api = {.method = method,
                        .path = url,
                        .if_match = r->if_match,
                        .idempotency_key = r->idempotency,
                        .content_type = r->content_type,
                        .last_event_id = r->last_event_id,
                        .queries = r->queries,
                        .query_count = r->query_count,
                        .limit = 50,
                        .body = {r->body, r->length},
                        .actor = &r->actor,
                        .deadline_monotonic_ms =
                            (uint64_t)r->started.tv_sec * 1000u +
                            (uint64_t)r->started.tv_nsec / 1000000u +
                            (uint64_t)server->config.request_timeout_seconds * 1000u};
    for (size_t i = 0; i < r->query_count; ++i) {
        if (strcmp(r->queries[i].name, "cursor") == 0)
            api.cursor = r->queries[i].value;
        if (strcmp(r->queries[i].name, "limit") == 0) {
            const char *value = r->queries[i].value;
            size_t parsed = 0;
            if (!*value)
                return problem(connection, r, 400, "PAGINATION_LIMIT", "Pagination limit is invalid");
            for (const unsigned char *p = (const unsigned char *)value; *p; ++p) {
                if (*p < '0' || *p > '9' || parsed > 1000)
                    return problem(connection, r, 400, "PAGINATION_LIMIT", "Pagination limit is invalid");
                parsed = parsed * 10 + (*p - '0');
            }
            if (!parsed || parsed > 200)
                return problem(connection, r, 400, "PAGINATION_LIMIT",
                               "Pagination limit must be between 1 and 200");
            api.limit = parsed;
        }
    }
    BcApiResponse response = {0};
    BcError error = {0};
    if (bc_api_handle(&server->config.api, &api, &response, &error) != BC_OK) {
        bc_api_response_free(&response);
        return problem(connection, r, 500, "INTERNAL_ERROR", "Request could not be completed");
    }
    return send_response(connection, r, &response);
}

static void complete(void *context, struct MHD_Connection *connection, void **request_context,
                     enum MHD_RequestTerminationCode reason) {
    (void)connection;
    (void)reason;
    BcHttpServer *server = context;
    Request *r = *request_context;
    if (r) {
        free(r->body);
        release_body(server, r->capacity);
        free(r);
        *request_context = NULL;
    }
}

BcStatus bc_http_start(const BcHttpConfig *config, BcHttpServer **out, BcError *error) {
    if (out)
        *out = NULL;
    if (!out || !config || !config->identity || !config->api.database_connection ||
        !config->api.workspace_id || !config->bind_address || !config->api.max_upload_bytes ||
        config->api.max_upload_bytes > 16u * 1024u * 1024u || config->threads < 1 || config->threads > 16 ||
        !config->connection_limit || config->connection_limit > 256 || !config->per_ip_connection_limit ||
        config->per_ip_connection_limit > config->connection_limit || !config->request_timeout_seconds ||
        config->request_timeout_seconds > 120)
        return bc_error(error, BC_INVALID_INPUT, "HTTP_CONFIGURATION", "", "HTTP configuration is invalid");
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons(config->port);
    if (inet_pton(AF_INET, config->bind_address, &address.sin_addr) != 1)
        return bc_error(error, BC_INVALID_INPUT, "HTTP_BIND", "",
                        "HTTP bind address must be an explicit IPv4 address");
    uint32_t host = ntohl(address.sin_addr.s_addr);
    bool loopback = (host >> 24) == 127;
    bool private_address = (host >> 24) == 10 || (host >> 20) == 0xac1 || (host >> 16) == 0xc0a8 || host == 0;
    if (!loopback && (!config->allow_container_bind || !private_address))
        return bc_error(error, BC_INVALID_INPUT, "HTTP_BIND", "",
                        "Non-loopback bind requires explicit private-container configuration");
    BcHttpServer *server = calloc(1, sizeof(*server));
    if (!server)
        return bc_error(error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "HTTP allocation failed");
    server->config = *config;
    server->body_budget = config->api.max_upload_bytes * config->threads;
    if (server->body_budget > 64u * 1024u * 1024u)
        server->body_budget = 64u * 1024u * 1024u;
    if (pthread_mutex_init(&server->body_mutex, NULL) != 0) {
        free(server);
        return bc_error(error, BC_CAPABILITY_UNAVAILABLE, "HTTP_START_FAILED", "",
                        "HTTP resource lock could not start");
    }
    server->daemon = MHD_start_daemon(
        MHD_USE_INTERNAL_POLLING_THREAD, config->port, NULL, NULL, handle, server, MHD_OPTION_SOCK_ADDR_LEN,
        (socklen_t)sizeof(address), (const struct sockaddr *)&address, MHD_OPTION_CONNECTION_LIMIT,
        config->connection_limit, MHD_OPTION_PER_IP_CONNECTION_LIMIT, config->per_ip_connection_limit,
        MHD_OPTION_CONNECTION_TIMEOUT, config->request_timeout_seconds, MHD_OPTION_THREAD_POOL_SIZE,
        config->threads, MHD_OPTION_CONNECTION_MEMORY_LIMIT, (size_t)65536, MHD_OPTION_URI_LOG_CALLBACK,
        inspect_uri, server, MHD_OPTION_NOTIFY_COMPLETED, complete, server, MHD_OPTION_END);
    if (!server->daemon) {
        (void)pthread_mutex_destroy(&server->body_mutex);
        free(server);
        return bc_error(error, BC_CAPABILITY_UNAVAILABLE, "HTTP_START_FAILED", "",
                        "HTTP listener could not start");
    }
    *out = server;
    return BC_OK;
}

void bc_http_stop(BcHttpServer *server) {
    if (server) {
        MHD_stop_daemon(server->daemon);
        (void)pthread_mutex_destroy(&server->body_mutex);
        free(server);
    }
}
unsigned bc_http_port(const BcHttpServer *server) {
    const union MHD_DaemonInfo *info =
        server ? MHD_get_daemon_info(server->daemon, MHD_DAEMON_INFO_BIND_PORT) : NULL;
    return info ? info->port : 0;
}
