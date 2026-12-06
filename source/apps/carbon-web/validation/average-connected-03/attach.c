#define _POSIX_C_SOURCE 200809L
#ifndef BC_BROWSER_TEST_TRANSPORT
#error "This trusted-actor loopback transport is BUILD_TESTING only."
#endif
#include "internal.h"
#include "bc/calculation_jobs.h"
#include "bc/base_import_jobs.h"
#include "bc/library.h"
#include "bc/whole_life_jobs.h"
#include "reports.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <microhttpd.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* No identity verifier, JWT, key or login endpoint. This executable injects one
 * fixed test actor into the actual handlers in a new peer-only test database.
 * Header values never select identity. It cannot bind a non-loopback socket. */
#define TEST_WORKSPACE "04ae09ef-69d6-546f-aa29-f0d9fb28570c"
#define TEST_ISSUER "https://identity.example.invalid/test"
#define TEST_SUBJECT "fixture-editor"
#define BODY_MAX (16u * 1024u * 1024u)
static volatile sig_atomic_t stopped;
typedef struct { BcApiConfig api; atomic_bool stop; BcWorkerConfig worker; } Server;
typedef struct {
    bool initialized, responded, invalid;
    const char *if_match, *key, *content_type, *last_event_id;
    unsigned if_match_count, key_count, content_count, last_count, auth_count, headers;
    size_t header_bytes, length, capacity, query_count;
    char *body;
    BcApiQuery queries[32];
} Request;
static void stop_signal(int signal_number) { (void)signal_number; stopped = 1; }
static void fail(const char *message) { fprintf(stderr, "BROWSER_TEST_HARNESS %s\n", message); exit(1); }
static void checked(BcStatus status, BcError *e) { if (status != BC_OK) fail(e->code); }
static BcString read_file(const char *path, size_t limit) {
    if (!path || path[0] != '/') fail("ABSOLUTE_INPUT_REFERENCE_REQUIRED");
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    struct stat stat_value;
    if (fd < 0 || fstat(fd, &stat_value) || !S_ISREG(stat_value.st_mode) || stat_value.st_size <= 0 || (uint64_t)stat_value.st_size > limit)
        fail("BOUNDED_REGULAR_INPUT_REQUIRED");
    size_t length = (size_t)stat_value.st_size, offset = 0;
    char *bytes = malloc(length + 1); if (!bytes) fail("MEMORY");
    while (offset < length) { ssize_t n = read(fd, bytes + offset, length - offset); if (n < 0 && errno == EINTR) continue; if (n <= 0) fail("INPUT_READ"); offset += (size_t)n; }
    if (close(fd)) fail("INPUT_CLOSE");
    bytes[length] = 0;
    return (BcString){bytes, length, &bc_system_allocator};
}
static void trusted_seed(const char *reference, const char *fixture, char **connection) {
    (void)fixture;
    BcString dsn = read_file(reference, 8192);
    while (dsn.len && (dsn.data[dsn.len - 1] == '\n' || dsn.data[dsn.len - 1] == '\r')) dsn.data[--dsn.len] = 0;
    char *parse_error = NULL;
    PQconninfoOption *options = PQconninfoParse(dsn.data, &parse_error);
    if (!options) { PQfreemem(parse_error); fail("PEER_DATABASE_REFERENCE_INVALID"); }
    struct passwd *user = getpwuid(getuid());
    if (!user || getuid() == 0) fail("EXISTING_NONROOT_OS_IDENTITY_REQUIRED");
    bool socket = false, database = false, same_user = false;
    for (PQconninfoOption *p = options; p->keyword; p++) if (p->val && p->val[0]) {
        if (!strcmp(p->keyword, "host")) {
            socket = p->val[0] == '/' && !strchr(p->val, ',') && strstr(p->val, "/physical-connected-") != NULL;
            struct stat owned;
            if (lstat(p->val, &owned) || !S_ISDIR(owned.st_mode) || owned.st_uid != geteuid() || (owned.st_mode & 0777) != 0700) socket = false;
        } else if (!strcmp(p->keyword, "dbname")) database = !strcmp(p->val, "postgres");
        else if (!strcmp(p->keyword, "user")) same_user = !strcmp(p->val, user->pw_name);
        else if (strcmp(p->keyword, "port") && strcmp(p->keyword, "connect_timeout")) fail("UNEXPECTED_PEER_DATABASE_OPTION");
    }
    PQconninfoFree(options);
    if (!socket || !database || !same_user) fail("EXISTING_PRIVATE_PHYSICAL_PEER_DATABASE_REQUIRED");
    BcStore store = {0}; BcError e = {0};
    checked(bc_store_open(&bc_system_allocator, dsn.data, &store, &e), &e);
    PGresult *rows = PQexec(store.connection, "BEGIN TRANSACTION READ ONLY");
    if (!rows || PQresultStatus(rows) != PGRES_COMMAND_OK) fail("ATTACH_READ_ONLY_REQUIRED");
    PQclear(rows);
    const char *parameters[] = {TEST_WORKSPACE, TEST_ISSUER, TEST_SUBJECT};
    rows = PQexecParams(store.connection,
        "SELECT current_setting('listen_addresses'),current_setting('transaction_read_only'),"
        "(SELECT count(*) FROM carbon.workspaces WHERE id=$1::uuid)::text,"
        "(SELECT count(*) FROM carbon.memberships WHERE workspace_id=$1::uuid AND actor_iss=$2 AND actor_sub=$3 "
        "AND active AND ARRAY['reader','editor','reviewer']::text[] <@ roles)::text,"
        "(SELECT count(*) FROM carbon.projects WHERE workspace_id=$1::uuid AND id='649e5c9d-e932-4684-b68e-bca563a17ae2'::uuid AND NOT archived)::text",
        3, NULL, parameters, NULL, NULL, 0);
    if (!rows || PQresultStatus(rows) != PGRES_TUPLES_OK || PQntuples(rows) != 1 ||
        PQgetvalue(rows, 0, 0)[0] || strcmp(PQgetvalue(rows, 0, 1), "on") ||
        strcmp(PQgetvalue(rows, 0, 2), "1") || strcmp(PQgetvalue(rows, 0, 3), "1") || strcmp(PQgetvalue(rows, 0, 4), "1") ||
        PQserverVersion(store.connection) < 180000 || PQserverVersion(store.connection) >= 190000)
        fail("EXACT_EXISTING_PRIVATE_AVERAGE_SOURCE_AUTHORITY_REQUIRED");
    PQclear(rows);
    rows = PQexec(store.connection, "ROLLBACK");
    if (!rows || PQresultStatus(rows) != PGRES_COMMAND_OK) fail("ATTACH_READ_ONLY_ROLLBACK");
    PQclear(rows); bc_store_close(&store); *connection = dsn.data;
}
static enum MHD_Result header(void *context, enum MHD_ValueKind kind, const char *key, const char *value) {
    (void)kind; Request *r = context;
    size_t k = key ? strnlen(key, 129) : 129, n = value ? strnlen(value, 8193) : 0;
    if (++r->headers > 100 || k > 128 || n > 8192 || k + n > 32768 - r->header_bytes) { r->invalid = true; return MHD_NO; }
    r->header_bytes += k + n;
    if (!strcasecmp(key, "If-Match")) { r->if_match = value; r->if_match_count++; }
    else if (!strcasecmp(key, "Idempotency-Key")) { r->key = value; r->key_count++; }
    else if (!strcasecmp(key, "Content-Type")) { r->content_type = value; r->content_count++; }
    else if (!strcasecmp(key, "Last-Event-ID")) { r->last_event_id = value; r->last_count++; }
    else if (!strcasecmp(key, "Authorization")) r->auth_count++;
    return MHD_YES;
}
static enum MHD_Result query(void *context, enum MHD_ValueKind kind, const char *key, const char *value) {
    (void)kind; Request *r = context;
    if (!key || !value || strnlen(key, 65) > 64 || strnlen(value, 2049) > 2048 || r->query_count >= 32 || !strcasecmp(key, "access_token")) { r->invalid = true; return MHD_NO; }
    for (size_t i = 0; i < r->query_count; i++) if (!strcmp(key, r->queries[i].name)) { r->invalid = true; return MHD_NO; }
    r->queries[r->query_count++] = (BcApiQuery){key,value}; return MHD_YES;
}
static enum MHD_Result send_response(struct MHD_Connection *connection, Request *request, BcApiResponse *api) {
    struct MHD_Response *response = api->has_artifact_fd ? MHD_create_response_from_fd64(api->artifact_length, api->artifact_fd) : MHD_create_response_from_buffer(api->body.len, api->body.data ? api->body.data : (void *)"", MHD_RESPMEM_MUST_COPY);
    if (!response) { bc_api_response_free(api); return MHD_NO; }
    api->has_artifact_fd = false;
    enum MHD_Result result = MHD_add_response_header(response, "Content-Type", api->content_type);
    if (MHD_add_response_header(response, "Cache-Control", "no-store") != MHD_YES || MHD_add_response_header(response, "X-Content-Type-Options", "nosniff") != MHD_YES || MHD_add_response_header(response, "X-Building-Carbon-Test-Transport", "trusted-actor-loopback-only") != MHD_YES) result = MHD_NO;
    if (api->etag[0] && MHD_add_response_header(response, "ETag", api->etag) != MHD_YES) result = MHD_NO;
    if (api->location[0] && MHD_add_response_header(response, "Location", api->location) != MHD_YES) result = MHD_NO;
    if (api->request_id[0] && MHD_add_response_header(response, "X-Request-ID", api->request_id) != MHD_YES) result = MHD_NO;
    if (api->content_disposition[0] && MHD_add_response_header(response, "Content-Disposition", api->content_disposition) != MHD_YES) result = MHD_NO;
    if (result == MHD_YES) result = MHD_queue_response(connection, api->status, response);
    MHD_destroy_response(response); bc_api_response_free(api); request->responded = true; return result;
}
static enum MHD_Result problem(struct MHD_Connection *connection, Request *request, unsigned status, const char *code) {
    BcApiResponse response = {0}; BcError e = {0};
    if (bc_api_problem(&bc_system_allocator, status, code, "Isolated browser test transport rejected request", &response, &e) != BC_OK) return MHD_NO;
    return send_response(connection, request, &response);
}
static enum MHD_Result handle(void *context, struct MHD_Connection *connection, const char *url, const char *method,
                               const char *version, const char *upload, size_t *upload_size, void **request_context) {
    (void)version; Server *server = context; Request *r = *request_context;
    if (!r) { r = calloc(1, sizeof(*r)); if (!r) return MHD_NO; *request_context = r; }
    if (r->responded) { *upload_size = 0; return MHD_YES; }
    if (!r->initialized) {
        r->initialized = true;
        if (!url || strnlen(url, 1025) > 1024 || strncmp(url, "/api/v1/", 8) || strchr(url, '\\')) return problem(connection, r, 400, "TEST_PATH_INVALID");
        (void)MHD_get_connection_values(connection, MHD_HEADER_KIND, header, r);
        (void)MHD_get_connection_values(connection, MHD_GET_ARGUMENT_KIND, query, r);
        if (r->invalid || r->if_match_count > 1 || r->key_count > 1 || r->content_count > 1 || r->last_count > 1 || r->auth_count != 1)
            return problem(connection, r, 400, "TEST_HEADERS_OR_QUERY_INVALID");
        return MHD_YES;
    }
    if (*upload_size) {
        if (*upload_size > BODY_MAX - r->length) return problem(connection, r, 413, "TEST_BODY_LIMIT");
        size_t need = r->length + *upload_size;
        if (need > r->capacity) {
            size_t capacity = r->capacity ? r->capacity : 4096;
            while (capacity < need) capacity = capacity > BODY_MAX / 2 ? BODY_MAX : capacity * 2;
            char *value = realloc(r->body, capacity); if (!value) return problem(connection, r, 503, "TEST_MEMORY_LIMIT");
            r->body = value; r->capacity = capacity;
        }
        memcpy(r->body + r->length, upload, *upload_size); r->length += *upload_size; *upload_size = 0; return MHD_YES;
    }
    BcIdentityActor actor = {0};
    (void)snprintf(actor.issuer, sizeof(actor.issuer), "%s", TEST_ISSUER);
    (void)snprintf(actor.subject, sizeof(actor.subject), "%s", TEST_SUBJECT);
    actor.expires_at = (int64_t)time(NULL) + 3600;
    BcApiRequest request = {.method=method,.path=url,.if_match=r->if_match,.idempotency_key=r->key,.content_type=r->content_type,
        .last_event_id=r->last_event_id,.queries=r->queries,.query_count=r->query_count,.limit=50,.body={r->body,r->length},.actor=&actor};
    for (size_t i = 0; i < r->query_count; i++) {
        if (!strcmp(r->queries[i].name, "cursor")) request.cursor = r->queries[i].value;
        if (!strcmp(r->queries[i].name, "limit")) {
            const char *value = r->queries[i].value; unsigned limit = 0;
            if (!*value) return problem(connection, r, 400, "TEST_PAGE_LIMIT");
            for (; *value; value++) { if (*value < '0' || *value > '9' || limit > 200) return problem(connection, r, 400, "TEST_PAGE_LIMIT"); limit = limit * 10 + (unsigned)(*value - '0'); }
            if (!limit || limit > 200) return problem(connection, r, 400, "TEST_PAGE_LIMIT");
            request.limit = limit;
        }
    }
    BcApiResponse response = {0}; BcError e = {0};
    if (bc_api_handle(&server->api, &request, &response, &e) != BC_OK) { bc_api_response_free(&response); return problem(connection, r, 500, "TEST_HANDLER_FAILURE"); }
    return send_response(connection, r, &response);
}
static void complete(void *context, struct MHD_Connection *connection, void **request_context, enum MHD_RequestTerminationCode reason) {
    (void)context; (void)connection; (void)reason; Request *r = *request_context;
    if (r) { free(r->body); free(r); *request_context = NULL; }
}
static void *worker(void *context) {
    Server *server = context;
    BcStatus (*const kinds[])(const BcWorkerConfig *, bool *, BcError *) = {bc_worker_once,bc_api_mapping_worker_once,bc_calculation_worker_once,bc_base_import_worker_once,bc_api_report_worker_once,bc_whole_life_calculation_worker_once};
    while (!atomic_load(&server->stop)) {
        bool active = false;
        for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]) && !atomic_load(&server->stop); i++) {
            bool worked = false; BcError e = {0}; BcStatus status = kinds[i](&server->worker, &worked, &e); active = active || worked;
            if (status != BC_OK) fprintf(stderr, "BROWSER_TEST_WORKER %s\n", e.code);
        }
        if (!active) { struct timespec delay = {0,100000000}; (void)nanosleep(&delay, NULL); }
    }
    return NULL;
}
int main(int argc, char **argv) {
    const char *reference=NULL,*artifact_root=NULL,*fixture=NULL,*ready=NULL,*spool=NULL,*origin=NULL,*parser_spool=NULL,*source_spool=NULL; unsigned port=0;
    for (int i=1;i<argc;i+=2) {
        if (i+1>=argc) fail("EXACT_TEST_ARGUMENTS_REQUIRED");
        if (!strcmp(argv[i],"--database-reference") && !reference) reference=argv[i+1];
        else if (!strcmp(argv[i],"--artifact-root") && !artifact_root) artifact_root=argv[i+1];
        else if (!strcmp(argv[i],"--fixture") && !fixture) fixture=argv[i+1];
        else if (!strcmp(argv[i],"--ready-file") && !ready) ready=argv[i+1];
        else if (!strcmp(argv[i],"--report-spool-root") && !spool) spool=argv[i+1];
        else if (!strcmp(argv[i],"--document-parser-spool-root") && !parser_spool) parser_spool=argv[i+1];
        else if (!strcmp(argv[i],"--source-fetcher-spool-root") && !source_spool) source_spool=argv[i+1];
        else if (!strcmp(argv[i],"--public-base-url") && !origin) origin=argv[i+1];
        else if (!strcmp(argv[i],"--port") && !port) { char *end=NULL; errno=0; unsigned long value=strtoul(argv[i+1],&end,10); if(errno||!end||*end||value<1024||value>65535)fail("TEST_PORT_INVALID"); port=(unsigned)value; }
        else fail("UNKNOWN_TEST_ARGUMENT");
    }
    if (!reference||!artifact_root||artifact_root[0]!='/'||!fixture||!ready||ready[0]!='/'||!port) fail("EXACT_TEST_ARGUMENTS_REQUIRED");
    if (parser_spool && parser_spool[0]!='/') fail("EXACT_TEST_PARSER_SPOOL_REQUIRED");
    if (source_spool && (source_spool[0]!='/' || strlen(source_spool)>90)) fail("EXACT_TEST_SOURCE_SPOOL_REQUIRED");
    if ((spool && (!origin || spool[0] != '/')) || (origin && (!spool || strcmp(origin,"http://127.0.0.1:5174")))) fail("EXACT_LOCAL_REPORT_ORIGIN_AND_SPOOL_REQUIRED");
    char *dsn=NULL; trusted_seed(reference,fixture,&dsn);
    BcArtifactStore artifacts={0}; BcError e={0}; checked(bc_artifact_store_open(&bc_system_allocator,artifact_root,&artifacts,&e),&e);
    Server server={.api={.database_connection=dsn,.workspace_id=TEST_WORKSPACE,.max_upload_bytes=BODY_MAX,.token_clock_skew_seconds=0,.artifacts=&artifacts,.max_job_attempts=3,.public_base_url=origin,.source_fetcher_spool_root=source_spool}};
    atomic_init(&server.stop,false);
    server.worker=(BcWorkerConfig){.jobs={.database_connection=dsn,.workspace_id=TEST_WORKSPACE,.artifacts=&artifacts,.lease_seconds=15,.heartbeat_seconds=2,.max_attempts=3,.retry_base_ms=10,.retry_max_ms=100},.owner_id="648bc468-4399-46ba-81d3-337d37cc43bf",.stop=&server.stop,.report_spool_root=spool,.public_base_url=origin,.document_parser_spool_root=parser_spool};
    struct sigaction action={0}; action.sa_handler=stop_signal; (void)sigemptyset(&action.sa_mask); if(sigaction(SIGINT,&action,NULL)||sigaction(SIGTERM,&action,NULL))fail("SIGNAL_SETUP");
    struct sockaddr_in address={0}; address.sin_family=AF_INET; address.sin_port=htons((uint16_t)port); address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    struct MHD_Daemon *daemon=MHD_start_daemon(MHD_USE_INTERNAL_POLLING_THREAD,(uint16_t)port,NULL,NULL,handle,&server,
        MHD_OPTION_SOCK_ADDR_LEN,(socklen_t)sizeof(address),(const struct sockaddr*)&address,
        MHD_OPTION_CONNECTION_LIMIT,64u,MHD_OPTION_PER_IP_CONNECTION_LIMIT,64u,MHD_OPTION_THREAD_POOL_SIZE,2u,
        MHD_OPTION_CONNECTION_TIMEOUT,30u,MHD_OPTION_CONNECTION_MEMORY_LIMIT,(size_t)65536,
        MHD_OPTION_NOTIFY_COMPLETED,complete,&server,MHD_OPTION_END);
    if(!daemon)fail("LOOPBACK_LISTENER_FAILED");
    pthread_t thread; if(pthread_create(&thread,NULL,worker,&server))fail("TEST_WORKER_START");
    int fd=open(ready,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600); if(fd<0)fail("TEST_READY_REFERENCE");
    char status[512]; int size=snprintf(status,sizeof(status),"{\"test_transport\":true,\"port\":%u,\"workspace_id\":\"%s\",\"subject\":\"%s\",\"boundary\":\"fixed existing average-source actor; read-only attach without bootstrap; no OIDC\"}\n",port,TEST_WORKSPACE,TEST_SUBJECT);
    if(size<=0||(size_t)size>=sizeof(status)||write(fd,status,(size_t)size)!=size||fsync(fd)||close(fd))fail("TEST_READY_WRITE");
    while(!stopped){struct timespec delay={0,100000000};(void)nanosleep(&delay,NULL);}
    atomic_store(&server.stop,true); MHD_stop_daemon(daemon); (void)pthread_join(thread,NULL);
    bc_artifact_store_close(&artifacts); free(dsn); return 0;
}
