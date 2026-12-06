#define _POSIX_C_SOURCE 200809L
#include "api.h"
#include "bc/base_import_jobs.h"
#include "bc/calculation_jobs.h"
#include "bc/jobs.h"
#include "bc/whole_life_jobs.h"
BcStatus bc_api_report_worker_once(const BcWorkerConfig *, bool *, BcError *);
BcStatus bc_whole_life_import_worker_once(const BcWorkerConfig *, bool *, BcError *);
/* Mapping service freezes exact authorized source graphs before invoking its
 * pure package; this is the root-owned native worker adapter. */
BcStatus bc_api_mapping_worker_once(const BcWorkerConfig *, bool *, BcError *);
BcStatus bc_api_workbench_worker_once(const BcWorkerConfig *, bool *, BcError *);
#include <errno.h>
#include <fcntl.h>
#include <openssl/rand.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static BcStatus failure(BcError *e, const char *code) {
    return bc_error(e, BC_INVALID_INPUT, code, "", "Worker configuration or existing reference is invalid");
}
static bool text(yyjson_val *v, size_t maximum) {
    return yyjson_is_str(v) && yyjson_get_len(v) > 0 && yyjson_get_len(v) <= maximum &&
           !memchr(yyjson_get_str(v), 0, yyjson_get_len(v));
}
static const char *string(yyjson_val *v, const char *key) {
    return yyjson_get_str(yyjson_obj_get(v, key));
}
static BcStatus read_existing(const char *path, size_t maximum, BcString *out, BcError *e) {
    *out = (BcString){0};
    if (!path || !*path || strlen(path) > 4095)
        return failure(e, "RUNTIME_REFERENCE_REQUIRED");
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return failure(e, "RUNTIME_REFERENCE_UNAVAILABLE");
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        (uintmax_t)st.st_size > (uintmax_t)maximum) {
        close(fd);
        return failure(e, "RUNTIME_REFERENCE_INVALID");
    }
    char *bytes = bc_alloc(&bc_system_allocator, maximum + 1);
    if (!bytes) {
        close(fd);
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Allocation failed");
    }
    size_t n = 0;
    while (n <= maximum) {
        ssize_t count = read(fd, bytes + n, maximum + 1 - n);
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0) {
            bc_free(&bc_system_allocator, bytes);
            close(fd);
            return failure(e, "RUNTIME_REFERENCE_READ");
        }
        if (!count)
            break;
        n += (size_t)count;
    }
    close(fd);
    if (!n || n > maximum || memchr(bytes, 0, n)) {
        bc_free(&bc_system_allocator, bytes);
        return failure(e, "RUNTIME_REFERENCE_INVALID");
    }
    bytes[n] = 0;
    *out = (BcString){bytes, n, &bc_system_allocator};
    return BC_OK;
}
static BcStatus read_json(const char *path, BcJson *out, BcError *e) {
    BcString bytes = {0};
    BcStatus status = read_existing(path, 262144, &bytes, e);
    BcJsonLimits limits = {262144, 20000, 32, 8192, 32};
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, &limits, out, e);
    bc_string_free(&bytes);
    return status;
}
static bool number(yyjson_val *v, unsigned minimum, unsigned maximum, unsigned *out) {
    BcStringView raw = bc_json_number(v);
    unsigned n = 0;
    if (!raw.data || !raw.len || raw.len > 10)
        return false;
    for (size_t i = 0; i < raw.len; ++i) {
        if (raw.data[i] < '0' || raw.data[i] > '9' || n > (maximum - (unsigned)(raw.data[i] - '0')) / 10)
            return false;
        n = n * 10 + (unsigned)(raw.data[i] - '0');
    }
    if (n < minimum || n > maximum)
        return false;
    *out = n;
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
static BcStatus configure(yyjson_val *runtime, yyjson_val *profile, BcWorkerConfig *config, BcError *e) {
    const char *allowed[] = {"server_profile_file",
                             "workspace_id",
                             "artifact_root",
                             "bind_address",
                             "port",
                             "allow_container_bind",
                             "max_upload_bytes",
                             "connection_limit",
                             "per_ip_connection_limit",
                             "request_timeout_seconds",
                             "threads",
                             "public_base_url",
                             "report_spool_root",
                             "document_parser_spool_root",
                             "source_fetcher_spool_root"};
    size_t i, n;
    yyjson_val *key, *value;
    if (!yyjson_is_obj(runtime))
        return failure(e, "RUNTIME_CONFIG_OBJECT_REQUIRED");
    yyjson_obj_foreach(runtime, i, n, key, value) {
        bool known = false;
        for (size_t k = 0; k < sizeof(allowed) / sizeof(allowed[0]); ++k)
            if (!strcmp(yyjson_get_str(key), allowed[k]))
                known = true;
        if (!known)
            return failure(e, "RUNTIME_CONFIG_UNKNOWN_MEMBER");
    }
    yyjson_val *workspace = yyjson_obj_get(runtime, "workspace_id"),
               *root = yyjson_obj_get(runtime, "artifact_root");
    if (!text(workspace, 36) || !uuid(yyjson_get_str(workspace)) || !text(root, 4095) ||
        yyjson_get_str(root)[0] != '/')
        return failure(e, "WORKER_SCOPE_OR_STORAGE_REQUIRED");
    BcSchemaRegistry *schemas = NULL;
    BcStatus status = bc_schema_registry_create(&bc_system_allocator, &schemas, e);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "server", "ServerProfile", profile, e);
    bc_schema_registry_free(schemas);
    if (status != BC_OK)
        return status;
    yyjson_val *origin = yyjson_obj_get(runtime, "public_base_url"),
               *spool = yyjson_obj_get(runtime, "report_spool_root");
    if (origin && (!text(origin, 255) || !bc_report_origin_valid(yyjson_get_str(origin))))
        return failure(e, "WORKER_PUBLIC_ORIGIN_INVALID");
    if (spool && (!text(spool, 4095) || yyjson_get_str(spool)[0] != '/'))
        return failure(e, "WORKER_REPORT_SPOOL_INVALID");
    config->public_base_url = origin ? yyjson_get_str(origin) : NULL;
    config->report_spool_root = spool ? yyjson_get_str(spool) : NULL;
    yyjson_val *parser_spool = yyjson_obj_get(runtime, "document_parser_spool_root");
    if (parser_spool && (!text(parser_spool, 4095) || yyjson_get_str(parser_spool)[0] != '/'))
        return failure(e, "WORKER_DOCUMENT_PARSER_SPOOL_INVALID");
    config->document_parser_spool_root = parser_spool ? yyjson_get_str(parser_spool) : NULL;
    /* Shared runtime document only. Retrieval is an API-side isolated helper;
     * the worker receives no network/spool mount or fetch capability. */
    yyjson_val *source_spool = yyjson_obj_get(runtime, "source_fetcher_spool_root");
    if (source_spool && (!text(source_spool, 90) || yyjson_get_str(source_spool)[0] != '/'))
        return failure(e, "RUNTIME_SOURCE_FETCHER_SPOOL");
    yyjson_val *jobs = yyjson_obj_get(profile, "jobs");
    config->jobs.workspace_id = yyjson_get_str(workspace);
    if (!number(yyjson_obj_get(jobs, "lease_seconds"), 3, 3600, &config->jobs.lease_seconds) ||
        !number(yyjson_obj_get(jobs, "heartbeat_seconds"), 1, 60, &config->jobs.heartbeat_seconds) ||
        !number(yyjson_obj_get(jobs, "max_attempts"), 1, 20, &config->jobs.max_attempts) ||
        !number(yyjson_obj_get(jobs, "retry_base_ms"), 0, 60000, &config->jobs.retry_base_ms) ||
        !number(yyjson_obj_get(jobs, "retry_max_ms"), 0, 60000, &config->jobs.retry_max_ms) ||
        config->jobs.heartbeat_seconds > config->jobs.lease_seconds / 3 ||
        config->jobs.retry_base_ms > config->jobs.retry_max_ms)
        return failure(e, "WORKER_JOB_PROFILE_INVALID");
    /* Only local exact-kind quantity, mapping, calculation and source-import callbacks are
     * dispatched. Provider/AI queue kinds remain unclaimed. */
    return BC_OK;
}
typedef struct {
    atomic_bool *stop;
    sigset_t signals;
} StopContext;
static void *wait_signal(void *context) {
    StopContext *s = context;
    int signal_number = 0;
    if (sigwait(&s->signals, &signal_number) == 0)
        atomic_store(s->stop, true);
    return NULL;
}
static BcStatus owner_id(char out[37], BcError *e) {
    unsigned char bytes[16];
    if (RAND_bytes(bytes, sizeof(bytes)) != 1)
        return failure(e, "WORKER_OWNER_ID_FAILED");
    bytes[6] = (unsigned char)((bytes[6] & 15u) | 64u);
    bytes[8] = (unsigned char)((bytes[8] & 63u) | 128u);
    size_t n = 0;
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            out[n++] = '-';
        out[n++] = hex[bytes[i] >> 4];
        out[n++] = hex[bytes[i] & 15u];
    }
    out[n] = 0;
    return BC_OK;
}
typedef BcStatus (*WorkerOnce)(const BcWorkerConfig *, bool *, BcError *);
static BcStatus dispatch_once(const BcWorkerConfig *config, size_t *next, bool *worked, BcError *e) {
    static const WorkerOnce workers[] = {bc_worker_once,
                                         bc_api_mapping_worker_once,
                                         bc_calculation_worker_once,
                                         bc_base_import_worker_once,
                                         bc_api_report_worker_once,
                                         bc_whole_life_calculation_worker_once,
                                         bc_whole_life_import_worker_once,
                                         bc_api_workbench_worker_once};
    const size_t count = sizeof(workers) / sizeof(workers[0]);
    *worked = false;
    for (size_t i = 0; i < count; i++) {
        if (config->stop && atomic_load(config->stop))
            return BC_OK;
        size_t selected = (*next + i) % count;
        bool claimed = false;
        BcStatus status = workers[selected](config, &claimed, e);
        if (claimed) {
            *next = (selected + 1) % count;
            *worked = true;
            return status;
        }
        if (status != BC_OK)
            return status;
    }
    *next = (*next + 1) % count;
    return BC_OK;
}
static BcStatus dispatch_loop(const BcWorkerConfig *config, BcError *e) {
    size_t next = 0;
    while (!(config->stop && atomic_load(config->stop))) {
        bool worked = false;
        BcStatus status = dispatch_once(config, &next, &worked, e);
        if (status != BC_OK && !worked && status != BC_STORAGE_FAILURE && status != BC_OUT_OF_MEMORY)
            return status;
        if (config->stop && atomic_load(config->stop))
            break;
        if (!worked || status != BC_OK) {
            struct timespec wait = {.tv_sec = 1};
            while (nanosleep(&wait, &wait) < 0 && errno == EINTR &&
                   !(config->stop && atomic_load(config->stop))) {
            }
        }
    }
    return BC_OK;
}
int main(int argc, char **argv) {
    bool once = false, check = false;
    if (argc < 3 || strcmp(argv[1], "--config")) {
        fputs("usage: carbon-worker --config NONSECRET_JSON [--concurrency 1] [--once|--check-config]\n",
              stderr);
        return 2;
    }
    for (int i = 3; i < argc; ++i) {
        if (!strcmp(argv[i], "--once"))
            once = true;
        else if (!strcmp(argv[i], "--check-config"))
            check = true;
        else if (!strcmp(argv[i], "--concurrency") && i + 1 < argc && !strcmp(argv[i + 1], "1"))
            ++i;
        else {
            fputs("WORKER_ARGUMENT_INVALID\n", stderr);
            return 2;
        }
    }
    BcJson runtime = {0}, profile = {0};
    BcString connection = {0};
    BcError error = {0};
    BcWorkerConfig config = {0};
    BcArtifactStore artifacts = {.root_fd = -1, .staging_fd = -1, .objects_fd = -1};
    BcStatus status = read_json(argv[2], &runtime, &error);
    yyjson_val *root = yyjson_doc_get_root(runtime.doc),
               *reference = yyjson_obj_get(root, "server_profile_file");
    char profile_path[8192];
    if (status == BC_OK && !text(reference, 4095))
        status = failure(&error, "SERVER_PROFILE_REFERENCE_REQUIRED");
    if (status == BC_OK) {
        const char *path = yyjson_get_str(reference);
        size_t prefix = 0;
        if (path[0] != '/') {
            const char *slash = strrchr(argv[2], '/');
            prefix = slash ? (size_t)(slash - argv[2] + 1) : 0;
        }
        if (prefix + strlen(path) >= sizeof(profile_path))
            status = failure(&error, "SERVER_PROFILE_REFERENCE_INVALID");
        else {
            memcpy(profile_path, argv[2], prefix);
            strcpy(profile_path + prefix, path);
            status = read_json(profile_path, &profile, &error);
        }
    }
    if (status == BC_OK)
        status = configure(root, yyjson_doc_get_root(profile.doc), &config, &error);
    if (status == BC_OK && check) {
        puts("{\"status\":\"CONFIG_VALID\",\"runtime_readiness\":\"NOT_CHECKED\",\"concurrency\":1}");
        goto done;
    }
    if (status == BC_OK)
        status = read_existing(getenv("BC_DATABASE_CONNECTION_FILE"), 16384, &connection, &error);
    if (status == BC_OK) {
        while (connection.len &&
               (connection.data[connection.len - 1] == '\n' || connection.data[connection.len - 1] == '\r'))
            connection.data[--connection.len] = 0;
        if (!connection.len)
            status = failure(&error, "DATABASE_CONNECTION_FILE_EMPTY");
    }
    if (status == BC_OK)
        status =
            bc_artifact_store_open(&bc_system_allocator, string(root, "artifact_root"), &artifacts, &error);
    char owner[37];
    if (status == BC_OK)
        status = owner_id(owner, &error);
    atomic_bool stop;
    atomic_init(&stop, false);
    config.jobs.database_connection = connection.data;
    config.jobs.artifacts = &artifacts;
    config.owner_id = owner;
    config.stop = &stop;
    pthread_t signal_thread;
    bool started = false;
    StopContext signals = {.stop = &stop};
    sigemptyset(&signals.signals);
    sigaddset(&signals.signals, SIGTERM);
    sigaddset(&signals.signals, SIGINT);
    if (status == BC_OK && pthread_sigmask(SIG_BLOCK, &signals.signals, NULL))
        status = failure(&error, "WORKER_SIGNAL_FAILED");
    if (status == BC_OK) {
        started = pthread_create(&signal_thread, NULL, wait_signal, &signals) == 0;
        if (!started)
            status = failure(&error, "WORKER_SIGNAL_FAILED");
    }
    if (status == BC_OK) {
        BcStore store = {0};
        status = bc_store_open(&bc_system_allocator, connection.data, &store, &error);
        PGresult *r = status == BC_OK
                          ? PQexec(store.connection, "SELECT count(*)=18 AND min(version)=1 AND max(version)=18 "
                                                     "FROM carbon.schema_migrations")
                          : NULL;
        if (status == BC_OK && (!r || PQresultStatus(r) != PGRES_TUPLES_OK || PQntuples(r) != 1 ||
                                strcmp(PQgetvalue(r, 0, 0), "t")))
            status = failure(&error, "WORKER_SCHEMA_NOT_READY");
        PQclear(r);
        bc_store_close(&store);
    }
    if (status == BC_OK) {
        bool worked = false;
        size_t next = 0;
        status = once ? dispatch_once(&config, &next, &worked, &error) : dispatch_loop(&config, &error);
    }
    if (started) {
        (void)pthread_kill(signal_thread, SIGTERM);
        (void)pthread_join(signal_thread, NULL);
    }
done:
    if (status != BC_OK)
        fprintf(stderr, "{\"status\":\"FAILED\",\"code\":\"%s\"}\n", error.code);
    bc_artifact_store_close(&artifacts);
    bc_string_free(&connection);
    bc_json_free(&profile);
    bc_json_free(&runtime);
    return status == BC_OK ? 0 : 1;
}
