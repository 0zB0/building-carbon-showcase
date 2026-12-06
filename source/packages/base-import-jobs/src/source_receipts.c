#include "bc/canonical.h"
#include "internal.h"
#include <stdio.h>
#include <string.h>

BcStatus bi_source_retrieval_load(BcStore *s, BcSchemaRegistry *schemas, const char *project,
                                  const char *import, const BcBaseImportSource *source, BcJson *out,
                                  BcError *e) {
    PGresult *r = NULL;
    BcStatus st = bi_sql(
        s,
        "SELECT r.raw_bytes,r.content_hash,e.target_hash FROM carbon.records r LEFT JOIN carbon.record_edges "
        "e "
        "ON(e.workspace_id,e.project_id,e.target_namespace,e.target_kind,e.target_id,e.target_hash)="
        "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash) AND "
        "e.source_namespace='base' AND e.source_kind='SourceImportIntent' AND e.source_id=$3::uuid "
        "AND e.relation='source_retrieval' WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND "
        "r.namespace='base' AND r.kind='SourceRetrievalReceipt' AND r.id=$4::uuid LIMIT 2",
        4, (const char *[]){s->workspace, project, import, source->artifact_id}, NULL, NULL, &r, e);
    if (st == BC_OK && PQntuples(r) > 1)
        st = bi_error(e, BC_STORAGE_FAILURE, "SOURCE_RECEIPT_AMBIGUOUS");
    if (st == BC_OK && PQntuples(r) == 1 && PQgetisnull(r, 0, 2))
        st = bi_error(e, BC_STORAGE_FAILURE, "SOURCE_RECEIPT_CUSTODY_MISSING");
    if (st == BC_OK && PQntuples(r) == 1)
        st = bi_bytea(s, r, 0, 0, out, e);
    yyjson_val *v = yyjson_doc_get_root(out->doc), *meta = yyjson_obj_get(v, "retrieval");
    char hash[65], length[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)source->artifact.byte_length);
    if (st == BC_OK && v)
        st = bc_schema_validate(schemas, "source_rt", "Receipt", v, e);
    if (st == BC_OK && v)
        st = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, v, "record", hash, e);
    BcStringView pinned_length = bc_json_number(yyjson_obj_get(meta, "byte_length"));
    if (st == BC_OK && v &&
        (strcmp(hash, bi_text(v, "content_hash")) || strcmp(hash, PQgetvalue(r, 0, 1)) ||
         strcmp(bi_text(v, "id"), source->artifact_id) ||
         strcmp(bi_text(v, "source_document_id"), source->artifact_id) ||
         strcmp(bi_text(v, "source_content_hash"), source->artifact.sha256) ||
         strcmp(bi_text(v, "workspace_id"), s->workspace) || strcmp(bi_text(v, "project_id"), project) ||
         strcmp(bi_text(meta, "sha256"), source->artifact.sha256) ||
         strcmp(bi_text(meta, "media_type"), source->media_type) || pinned_length.len != strlen(length) ||
         memcmp(pinned_length.data, length, pinned_length.len)))
        st = bi_error(e, BC_STORAGE_FAILURE, "SOURCE_RECEIPT_BINDING_INVALID");
    PQclear(r);
    return st;
}
