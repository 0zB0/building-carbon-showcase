#ifndef BC_MAINTENANCE_H
#define BC_MAINTENANCE_H
#include "bc/error.h"
#include <libpq-fe.h>
#include <stdbool.h>
#include <stdint.h>

/* Latest reviewed application schema. Exact schema16 archives/databases remain
 * readable with their original storage constraints; no implicit upgrade occurs.
 * This package never executes migrations or role DDL. */
#define BC_MAINTENANCE_SCHEMA_VERSION 18u
#define BC_MAINTENANCE_FORMAT "building-carbon-app-backup-v1"

typedef bool (*BcMaintenanceProgress)(void *context, const char *stage,
                                      const char *backup_id, const char *exported_snapshot);
typedef struct {
    const char *database_reference; /* Existing read-only libpq reference path. */
    const char *artifact_root;
    const char *postgres_bin;       /* Existing directory containing PG18 tools. */
    uint64_t max_objects, max_total_bytes, max_dump_bytes;
    unsigned timeout_seconds;
    BcMaintenanceProgress progress; /* false requests cancellation. */
    void *progress_context;
} BcMaintenanceConfig;
typedef struct {
    char backup_id[37], exported_snapshot[128], manifest_sha256[65];
    uint64_t object_count, reference_count, copied_bytes, replayed_snapshots;
} BcMaintenanceResult;

BcMaintenanceConfig bc_maintenance_config(void);
/* Own one maintenance operation/process. Caller environment must contain no
 * PG* overrides; the CLI removes those before opening the existing reference.
 * Neither reference bytes nor libpq/child stderr enter diagnostics. */
BcStatus bc_maintenance_backup(const BcMaintenanceConfig *, const char *new_package,
                                BcMaintenanceResult *, BcError *);
/* Offline exact-byte integrity. A supplied expected hash binds the manifest to
 * an operator-held reference; local hashes do not authenticate an unknown dump. */
BcStatus bc_maintenance_verify(const char *package, const char *expected_manifest_sha256,
                                BcMaintenanceResult *, BcError *);
/* Target config names an already provisioned, empty, separate application DB
 * and a nonexistent artifact root. Expected manifest SHA is mandatory. Never
 * restores identities/config/secrets, starts the app or releases old fences. */
BcStatus bc_maintenance_restore(const BcMaintenanceConfig *target, const char *package,
                                 const char *expected_manifest_sha256,
                                 BcMaintenanceResult *, BcError *);

/* Future GC handshake, without unlink or automatic GC. On allowed=true a new
 * transaction holds advisory (1840911,14); hold it through ALL reference checks
 * and the last unlink, then end it. Backup fence insertion takes the same lock.
 * Any durable active fence blocks deletion globally in this application DB.
 * Failed/crashed backups retain their fence. No expiry or implicit recovery. */
BcStatus bc_maintenance_gc_guard(PGconn *, bool *allowed, BcError *);
BcStatus bc_maintenance_gc_guard_end(PGconn *, BcError *);
#endif
