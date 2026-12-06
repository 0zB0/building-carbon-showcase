#ifndef BC_MAINTENANCE_INTERNAL_H
#define BC_MAINTENANCE_INTERNAL_H
#include "bc/maintenance.h"
#include "bc/artifact.h"
#include "bc/calculation.h"
#include "bc/whole_life.h"
#include <sys/stat.h>

#define MT_MANIFEST_BYTES (64u * 1024u * 1024u)
#define MT_REFERENCES 1000000u
#define MT_OBJECTS 1000000u

typedef struct {
    int fd;
    char path[4096];
    struct stat st;
} MtRoot;
typedef struct {
    MtRoot root;
    BcJson manifest;
    yyjson_val *value;
    BcMaintenanceResult result;
} MtPackage;

BcStatus mt_fail(BcError *, BcStatus, const char *);
PGresult *mt_query(PGconn *, const char *, int, const char *const *, BcError *);
PGconn *mt_connect(const char *reference, BcError *);
bool mt_hash(const char *);
bool mt_u64(const char *, uint64_t *);
const char *mt_text(yyjson_val *, const char *);
bool mt_number(yyjson_val *, uint64_t *);
BcStatus mt_root(const char *, bool create, MtRoot *, BcError *);
void mt_root_close(MtRoot *);
bool mt_related(const char *, const char *);
BcStatus mt_new_file(int, const char *, int *, BcError *);
BcStatus mt_write(int, const void *, size_t, BcError *);
BcStatus mt_digest_fd(int, uint64_t limit, char[65], uint64_t *, BcError *);
BcStatus mt_read_file(int, const char *, size_t, BcString *, BcError *);
BcStatus mt_copy_object(MtRoot *, MtRoot *, const BcArtifact *, BcError *);
BcStatus mt_json_file(int, const char *, yyjson_mut_doc *, BcError *);
BcStatus mt_package(const char *, const char *, MtPackage *, BcError *);
void mt_package_close(MtPackage *);
BcStatus mt_run_pg(PGconn *, const BcMaintenanceConfig *, bool restore,
                    const char *snapshot, int data_fd, BcError *);
BcStatus mt_references(PGconn *, BcJson *, BcError *);
bool mt_schema_version_known(uint64_t);
BcStatus mt_schema(PGconn *, uint64_t *actual_version, BcError *);
BcStatus mt_schema_fingerprint(PGconn *, char[65], BcError *);
BcStatus mt_registry_hash(char[65], BcError *);
BcStatus mt_registry_compatible(const char *, yyjson_val *references, bool *, BcError *);
bool mt_reference_source_known(const char *);
BcStatus mt_replay(PGconn *, MtRoot *, const BcMaintenanceConfig *, uint64_t *, BcError *);
#endif
