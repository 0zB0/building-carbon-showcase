#define _POSIX_C_SOURCE 200809L
#include "bc/average_v2_source_store.h"
#include "internal.h"
#include <sys/mman.h>
#include <unistd.h>

BcStatus bc_average_v2_source_store_write(BcArtifactStore *store, BcSchemaRegistry *schemas,
                                          yyjson_val *facts, const char *artifact_id,
                                          const BcAverageV2Metadata *metadata,
                                          const BcAverageV2Limits *limits, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!store || !store->allocator || !schemas || !facts || !artifact_id || !metadata || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_STORE_ARGUMENT", "",
                        "Private facts store and exact metadata are required");
    BcAllocator *a = store->allocator;
    BcString bytes = {0};
    BcArtifact artifact = {0};
    BcStatus status = bc_canonical_encode_ex(a, BC_CANONICAL_BASE, facts, "",
                                             BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &bytes, error);
    if (status == BC_OK) {
        status = bc_sha256(bytes.data, bytes.len, artifact.sha256, error);
        artifact.byte_length = bytes.len;
    }
    Av2 w = {
        .a = a, .schemas = schemas, .limits = limits ? *limits : bc_average_v2_limits(), .status = status};
    if (status == BC_OK)
        av2_begin(&w, error);
    yyjson_mut_val *v = ao(&w);
    at(&w, v, "artifact_id", artifact_id);
    at(&w, v, "sha256", artifact.sha256);
    an(&w, v, "byte_length", (size_t)artifact.byte_length);
    at(&w, v, "media_type", "application/vnd.building-carbon.average-source-plan+json");
    at(&w, v, "redistribution", "reference_only");
    yyjson_doc *document = av2_imut(&w, v);
    if (w.status == BC_OK)
        w.status = bc_average_v2_source_index(a, schemas, facts, yyjson_doc_get_root(document), metadata,
                                              limits, out, error);
    BcArtifact stored = {0};
    if (w.status == BC_OK)
        w.status = bc_artifact_put(store, bytes.data, bytes.len, &stored, error);
    if (w.status == BC_OK &&
        (stored.byte_length != artifact.byte_length || strcmp(stored.sha256, artifact.sha256)))
        w.status = bc_error(error, BC_STORAGE_FAILURE, "AVERAGE_V2_FACTS_WRITE", "",
                            "Stored source artifact differs from the exact prepared bytes");
    status = w.status;
    yyjson_doc_free(document);
    yyjson_mut_doc_free(w.doc);
    bc_string_free(&bytes);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
BcStatus bc_average_v2_source_store_open(BcArtifactStore *store, BcSchemaRegistry *schemas, yyjson_val *index,
                                         const BcAverageV2Limits *limits, BcJson *facts,
                                         BcAverageV2Context **out, BcError *error) {
    if (facts)
        *facts = (BcJson){0};
    if (out)
        *out = NULL;
    if (!store || !store->allocator || !schemas || !index || !facts || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_STORE_ARGUMENT", "",
                        "Exact private source store and owned facts output are required");
    Av2 w = {.a = store->allocator,
             .schemas = schemas,
             .limits = limits ? *limits : bc_average_v2_limits(),
             .error = error};
    av2_schema(&w, "average_v2_rt", "SourcePlanIndex", index);
    av2_check_seal(&w, index);
    yyjson_val *pin = af(index, "facts_document");
    BcArtifact artifact = {.byte_length = av2_size(&w, af(pin, "byte_length"))};
    (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", as(af(pin, "sha256")));
    int fd = -1;
    if (w.status == BC_OK)
        w.status = bc_artifact_open_verified(store, &artifact, &fd, error);
    void *mapped = MAP_FAILED;
    if (w.status == BC_OK) {
        mapped = mmap(NULL, (size_t)artifact.byte_length, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED)
            w.status = bc_error(error, BC_STORAGE_FAILURE, "AVERAGE_V2_FACTS_MAP", "",
                                "Verified source facts cannot be mapped");
    }
    if (w.status == BC_OK)
        w.status = bc_calculation_private_parse(store->allocator, mapped, (size_t)artifact.byte_length, facts,
                                                error);
    if (mapped != MAP_FAILED)
        (void)munmap(mapped, (size_t)artifact.byte_length);
    if (fd >= 0)
        (void)close(fd);
    if (w.status == BC_OK)
        w.status = bc_average_v2_open(store->allocator, schemas, yyjson_doc_get_root(facts->doc), index,
                                      limits, out, error);
    if (w.status != BC_OK)
        bc_json_free(facts);
    return w.status;
}
