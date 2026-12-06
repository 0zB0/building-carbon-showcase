#include "bc/canonical.h"
#include "bc/whole_life_import.h"
#include <string.h>
static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
static BcStatus fail(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "",
                    "Whole-life canonical import cannot safely prepare the exact uploaded payload");
}
BcStatus bc_whole_life_import_prepare(BcAllocator *a, BcSchemaRegistry *schemas, BcStringView source,
                                      yyjson_val *options, const BcWholeLifeImportMetadata *m, BcJson *out,
                                      char candidate_hash[65], BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (candidate_hash)
        candidate_hash[0] = 0;
    if (!a || !schemas || !m || !out || !candidate_hash || !m->import_id || !m->project_id ||
        !m->source_artifact_id || !m->source_sha256 || !m->expires_at || !source.data || !source.len ||
        source.len > BC_WHOLE_LIFE_IMPORT_BYTES)
        return fail(e, BC_INVALID_INPUT, "EXT_IMPORT_ARGUMENT");
    BcStatus st = bc_schema_validate(schemas, "whole_life", "ExtensionImportOptions", options, e);
    if (st == BC_OK && strcmp(text(options, "format_id"), "canonical_extension_json"))
        st = fail(e, BC_CAPABILITY_UNAVAILABLE, "ADAPTER_UNAVAILABLE");
    if (st == BC_OK && strcmp(text(options, "external_processing"), "forbidden"))
        st = fail(e, BC_CAPABILITY_UNAVAILABLE, "EXTERNAL_PROCESSING_DISABLED");
    char sha[65];
    if (st == BC_OK)
        st = bc_sha256(source.data, source.len, sha, e);
    if (st == BC_OK && strcmp(sha, m->source_sha256))
        st = fail(e, BC_INVALID_INPUT, "EXT_IMPORT_SOURCE_INTEGRITY");
    BcJson candidate = {0};
    BcJsonLimits limits = bc_json_limits();
    limits.max_bytes = BC_WHOLE_LIFE_IMPORT_BYTES;
    if (st == BC_OK)
        st = bc_json_parse(a, source.data, source.len, &limits, &candidate, e);
    yyjson_val *payload = yyjson_doc_get_root(candidate.doc);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtensionResourcePayload", payload, e);
    if (st == BC_OK && strcmp(text(options, "resource_type"), text(payload, "resource_type")))
        st = fail(e, BC_INVALID_INPUT, "RESOURCE_TYPE_MISMATCH");
    if (st == BC_OK)
        st = bc_canonical_digest(a, BC_CANONICAL_WHOLE_LIFE, payload, "record", candidate_hash, e);
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    yyjson_mut_doc *d = st == BC_OK ? yyjson_mut_doc_new(&alc) : NULL;
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *ref = d ? yyjson_mut_obj(d) : NULL,
                   *pin = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && ref && pin && yyjson_mut_obj_add_strcpy(d, v, "id", m->import_id) &&
              yyjson_mut_obj_add_strcpy(d, v, "project_id", m->project_id) &&
              yyjson_mut_obj_add_str(d, v, "state", "prepared") &&
              yyjson_mut_obj_add_str(d, ref, "definition", "SourceArtifact") &&
              yyjson_mut_obj_add_strcpy(d, pin, "id", m->source_artifact_id) &&
              yyjson_mut_obj_add_strcpy(d, pin, "content_hash", m->source_sha256) &&
              yyjson_mut_obj_add_val(d, ref, "revision", pin) &&
              yyjson_mut_obj_add_val(d, v, "source_artifact_ref", ref) &&
              yyjson_mut_obj_add_val(d, v, "options", yyjson_val_mut_copy(d, options)) &&
              yyjson_mut_obj_add_val(d, v, "candidate", yyjson_val_mut_copy(d, payload)) &&
              yyjson_mut_obj_add_val(d, v, "issues", yyjson_mut_arr(d)) &&
              yyjson_mut_obj_add_strcpy(d, v, "expires_at", m->expires_at);
    BcJson unhashed = {0};
    char hash[65];
    if (st == BC_OK) {
        yyjson_doc *raw = ok ? yyjson_mut_val_imut_copy(v, &alc) : NULL;
        if (raw)
            unhashed = (BcJson){raw, a};
        else
            st = fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    }
    if (st == BC_OK)
        st = bc_canonical_digest(a, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(unhashed.doc), "preview",
                                 hash, e);
    if (st == BC_OK && !yyjson_mut_obj_add_strcpy(d, v, "preview_hash", hash))
        st = fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (st == BC_OK) {
        yyjson_doc *raw = yyjson_mut_val_imut_copy(v, &alc);
        if (raw)
            *out = (BcJson){raw, a};
        else
            st = fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    }
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "ExtensionImportPreview",
                                yyjson_doc_get_root(out->doc), e);
    bc_json_free(&unhashed);
    bc_json_free(&candidate);
    yyjson_mut_doc_free(d);
    if (st != BC_OK) {
        bc_json_free(out);
        candidate_hash[0] = 0;
    }
    return st;
}
