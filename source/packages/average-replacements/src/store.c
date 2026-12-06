#define _POSIX_C_SOURCE 200809L
#include "store_internal.h"

BcStatus av_query(PGconn *connection, const char *sql, int count, const char *const *parameters,
                  PGresult **out, BcError *e) {
    *out = PQexecParams(connection, sql, count, NULL, parameters, NULL, NULL, 1);
    if (!*out || (PQresultStatus(*out) != PGRES_TUPLES_OK && PQresultStatus(*out) != PGRES_COMMAND_OK)) {
        PQclear(*out);
        *out = NULL;
        return avfail(e, BC_STORAGE_FAILURE, "AVERAGE_DATABASE");
    }
    return BC_OK;
}
static const char *definition(const char *kind) {
    static const char *const kinds[] = {"AverageReplacementSourceAnchor", "AverageReplacementModelRevision",
                                        "AverageReplacementCandidate", "AverageReplacementBinding",
                                        "AverageReplacementSnapshotCapture"};
    static const char *const names[] = {"SourceAnchorPreparation", "ModelRevision", "PreparedCandidate",
                                        "Binding", "SnapshotCapture"};
    for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++)
        if (!strcmp(kind, kinds[i]))
            return names[i];
    return NULL;
}
BcStatus av_validate(BcAllocator *a, BcSchemaRegistry *schemas, const char *kind, yyjson_val *value,
                     const char *workspace, const char *project, const char *expected, BcError *e) {
    const char *name = definition(kind);
    char hash[65];
    BcStatus status = bc_schema_validate(schemas, name ? "average_rt" : "base", name ? name : kind, value, e);
    if (status == BC_OK)
        status = bc_canonical_digest(a, BC_CANONICAL_BASE, value, "record", hash, e);
    if (status == BC_OK && ((expected && strcmp(hash, expected)) ||
                            (avf(value, "content_hash") && strcmp(avs(value, "content_hash"), hash)) ||
                            (avf(value, "workspace_id") && strcmp(avs(value, "workspace_id"), workspace)) ||
                            (avf(value, "project_id") && strcmp(avs(value, "project_id"), project))))
        status = avfail(e, BC_STORAGE_FAILURE, "AVERAGE_RECORD_INTEGRITY");
    return status;
}
BcStatus av_get(PGconn *connection, BcAllocator *a, BcSchemaRegistry *schemas, const char *workspace,
                const char *project, const BcRecordRef *ref, BcJson *out, BcError *e) {
    *out = (BcJson){0};
    PGresult *rows = NULL;
    BcStatus status = av_query(
        connection,
        "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
        "namespace=$3 AND kind=$4 AND id=$5::uuid AND content_hash=$6 AND octet_length(raw_bytes)<=16777216",
        6, (const char *[]){workspace, project, ref->namespace_name, ref->kind, ref->id, ref->hash}, &rows,
        e);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = avfail(e, BC_STORAGE_FAILURE, "AVERAGE_RECORD_MISSING");
    if (status == BC_OK)
        status = bc_json_parse(a, PQgetvalue(rows, 0, 0), (size_t)PQgetlength(rows, 0, 0), NULL, out, e);
    PQclear(rows);
    yyjson_val *value = yyjson_doc_get_root(out->doc);
    bool index = !strcmp(ref->kind, "CalculationSnapshotIndex") ||
                 !strcmp(ref->kind, "ExtendedCalculationSnapshotIndex");
    if (status == BC_OK && !index) {
        const char *name = definition(ref->kind), *family = name ? "average_rt" : ref->namespace_name;
        if (!strcmp(ref->kind, "InputAcceptanceReview"))
            family = "whole_life_rt";
        status = bc_schema_validate(schemas, family, name ? name : ref->kind, value, e);
    }
    char hash[65];
    if (status == BC_OK)
        status = bc_canonical_digest(
            a, !strcmp(ref->namespace_name, "whole_life") ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE,
            value, "record", hash, e);
    if (status == BC_OK && (strcmp(ref->hash, hash) || strcmp(ref->id, avs(value, "id")) ||
                            (avf(value, "workspace_id") && strcmp(workspace, avs(value, "workspace_id"))) ||
                            (avf(value, "project_id") && strcmp(project, avs(value, "project_id")))))
        status = avfail(e, BC_STORAGE_FAILURE, "AVERAGE_RECORD_INTEGRITY");
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
static bool size_equals(yyjson_val *value, const char *digits) {
    BcStringView raw = bc_json_number(value);
    return raw.len == strlen(digits) && !memcmp(raw.data, digits, raw.len);
}
BcStatus av_sources(PGconn *connection, BcArtifactStore *fs, const char *workspace, const char *project,
                    const BcStore *actor, yyjson_val *values, BcError *e) {
    if (!fs)
        return avfail(e, BC_STORAGE_FAILURE, "AVERAGE_ARTIFACT_STORE_REQUIRED");
    yyjson_val *value;
    yyjson_arr_iter it = yyjson_arr_iter_with(values);
    BcStatus status = BC_OK;
    uint64_t checked_bytes = 0;
    while (status == BC_OK && (value = yyjson_arr_iter_next(&it))) {
        PGresult *rows = NULL;
        const char *p[] = {workspace,
                           project,
                           avs(value, "artifact_id"),
                           avs(value, "sha256"),
                           actor ? actor->issuer : "",
                           actor ? actor->subject : ""};
        const char *sql =
            actor ? "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
                    "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND "
                    "active FOR SHARE) SELECT a.byte_length::text,a.media_type,a.redistribution FROM "
                    "carbon.artifacts a WHERE a.workspace_id=$1::uuid AND a.project_id=$2::uuid AND "
                    "a.id=$3::uuid AND a.sha256=$4 AND(a.visibility='workspace_members' OR EXISTS(SELECT 1 "
                    "FROM grants g WHERE g.artifact_id=a.id)) FOR SHARE OF a"
                  : "SELECT byte_length::text,media_type,redistribution FROM carbon.artifacts WHERE "
                    "workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid AND sha256=$4";
        status = av_query(connection, sql, actor ? 6 : 4, p, &rows, e);
        if (status == BC_OK && PQntuples(rows) != 1)
            status = avfail(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
        BcArtifact artifact = {0};
        if (status == BC_OK) {
            char *end = NULL;
            errno = 0;
            unsigned long long length = strtoull(PQgetvalue(rows, 0, 0), &end, 10);
            if (errno || !end || *end || !length || length > 16777216u ||
                !size_equals(avf(value, "byte_length"), PQgetvalue(rows, 0, 0)) ||
                strcmp(avs(value, "media_type"), PQgetvalue(rows, 0, 1)) ||
                strcmp(avs(value, "redistribution"), PQgetvalue(rows, 0, 2)))
                status = avfail(e, BC_INVALID_INPUT, "AVERAGE_SOURCE_METADATA");
            else {
                artifact.byte_length = (uint64_t)length;
                if (artifact.byte_length > UINT64_C(268435456) - checked_bytes)
                    status = avfail(e, BC_RESOURCE_LIMIT, "AVERAGE_SOURCE_WORK_LIMIT");
                else
                    checked_bytes += artifact.byte_length;
                (void)snprintf(artifact.sha256, sizeof(artifact.sha256), "%s", avs(value, "sha256"));
            }
        }
        int fd = -1;
        if (status == BC_OK)
            status = bc_artifact_open_verified(fs, &artifact, &fd, e);
        if (fd >= 0)
            (void)close(fd);
        PQclear(rows);
    }
    return status;
}
BcStatus av_heads(BcStore *store, const char *project, yyjson_val *values, BcError *e) {
    yyjson_val *value;
    yyjson_arr_iter it = yyjson_arr_iter_with(values);
    BcStatus status = BC_OK;
    while (status == BC_OK && (value = yyjson_arr_iter_next(&it))) {
        yyjson_val *ref = avf(value, "revision");
        PGresult *rows = NULL;
        status = av_query(store->connection,
                          "SELECT 'present'::text FROM carbon.heads WHERE workspace_id=$1::uuid AND "
                          "project_id=$2::uuid AND namespace=$3 AND slot_kind=$4 AND slot_id=$5::uuid AND "
                          "record_kind=$6 AND record_id=$7::uuid AND content_hash=$8 FOR SHARE",
                          8,
                          (const char *[]){store->workspace, project, avs(value, "namespace"),
                                           avs(value, "slot_kind"), avs(value, "slot_id"), avs(value, "kind"),
                                           avs(ref, "id"), avs(ref, "content_hash")},
                          &rows, e);
        if (status == BC_OK && PQntuples(rows) != 1)
            status = avfail(e, BC_CONFLICT, "AVERAGE_SOURCE_CAPTURE_CHANGED");
        PQclear(rows);
    }
    return status;
}
static bool covered(yyjson_val *heads, const char *kind, const char *slot, const char *slot_id,
                    yyjson_val *value, const char *hash) {
    yyjson_val *head;
    yyjson_arr_iter it = yyjson_arr_iter_with(heads);
    while ((head = yyjson_arr_iter_next(&it))) {
        yyjson_val *ref = avf(head, "revision");
        if (!strcmp(avs(head, "namespace"), "base") && !strcmp(avs(head, "kind"), kind) &&
            (!slot || !strcmp(avs(head, "slot_kind"), slot)) &&
            (!slot_id || !strcmp(avs(head, "slot_id"), slot_id)) &&
            !strcmp(avs(ref, "id"), avs(value, "id")) && !strcmp(avs(ref, "content_hash"), hash))
            return true;
    }
    return false;
}
static BcStatus exact_value(BcStore *store, BcSchemaRegistry *schemas, const char *project, const char *kind,
                            yyjson_val *value, BcError *e) {
    char hash[65];
    BcStatus status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, value, "record", hash, e);
    BcJson actual = {0};
    BcRecordRef ref = {"base", kind, avs(value, "id"), hash, "record"};
    if (status == BC_OK)
        status =
            av_get(store->connection, store->allocator, schemas, store->workspace, project, &ref, &actual, e);
    bc_json_free(&actual);
    return status;
}
static BcStatus review_coverage(BcStore *store, yyjson_val *heads, yyjson_val *reviews, BcError *e) {
    yyjson_val *review;
    yyjson_arr_iter it = yyjson_arr_iter_with(reviews);
    while ((review = yyjson_arr_iter_next(&it))) {
        const char *type = avs(review, "subject_type"),
                   *kind = !strcmp(type, "quantity_observation") ? "QuantityObservation"
                           : !strcmp(type, "impact_observation") ? "ImpactObservation"
                           : !strcmp(type, "mapping_decision")   ? "MappingDecision"
                           : !strcmp(type, "evidence_anchor")    ? "Evidence"
                                                                 : "MethodologyProfileRevision";
        char hash[65], slot[100];
        BcStatus status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, review, "record", hash, e);
        (void)snprintf(slot, sizeof(slot), "review.%s", kind);
        if (status != BC_OK)
            return status;
        if (!covered(heads, "ReviewDecision", slot, avs(review, "subject_id"), review, hash))
            return avfail(e, BC_INVALID_INPUT, "AVERAGE_REVIEW_CAPTURE_REQUIRED");
    }
    return BC_OK;
}
BcStatus av_context(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *project,
                    yyjson_val *context, bool current, BcError *e) {
    const char *names[] = {"project_revision",    "methodology_profile", "lifecycle_resource_revision",
                           "lifecycle_plan",      "material_use",        "quantity_observation",
                           "product_revision",    "mapping_decision",    "original_impact",
                           "original_declaration"};
    const char *kinds[] = {"Project",
                           "MethodologyProfileRevision",
                           "RevisionedResource",
                           "LifecyclePlan",
                           "MaterialUseRevision",
                           "QuantityObservation",
                           "ProductRevision",
                           "MappingDecision",
                           "ImpactObservation",
                           "DeclarationRevision"};
    BcStatus status = bc_schema_validate(schemas, "average_rt", "SourceContext", context, e);
    for (size_t i = 0; status == BC_OK && i < sizeof(names) / sizeof(names[0]); i++)
        status = exact_value(store, schemas, project, kinds[i], avf(context, names[i]), e);
    const char *arrays[] = {"evidence", "review_decisions"}, *defs[] = {"Evidence", "ReviewDecision"};
    for (size_t i = 0; status == BC_OK && i < 2; i++) {
        yyjson_val *v;
        yyjson_arr_iter it = yyjson_arr_iter_with(avf(context, arrays[i]));
        while (status == BC_OK && (v = yyjson_arr_iter_next(&it)))
            status = exact_value(store, schemas, project, defs[i], v, e);
    }
    if (status == BC_OK)
        status = av_sources(store->connection, fs, store->workspace, project, store,
                            avf(context, "source_artifacts"), e);
    if (status == BC_OK && current) {
        yyjson_val *heads = avf(context, "current_heads"), *root = avf(context, "project_revision"),
                   *resource = avf(context, "lifecycle_resource_revision"),
                   *mapping = avf(context, "mapping_decision");
        if (!covered(heads, "Project", "project", project, root, avs(root, "content_hash")) ||
            !covered(heads, "RevisionedResource", "resource.lifecycle_plan", project, resource,
                     avs(resource, "content_hash")) ||
            !covered(heads, "MappingDecision", "mapping", avs(avf(context, "material_use"), "id"), mapping,
                     avs(mapping, "content_hash")))
            status = avfail(e, BC_INVALID_INPUT, "AVERAGE_SOURCE_HEAD_REQUIRED");
        if (status == BC_OK)
            status = review_coverage(store, heads, avf(context, "review_decisions"), e);
        if (status == BC_OK)
            status = av_heads(store, project, heads, e);
    }
    return status;
}
BcStatus av_put(BcStore *store, const char *project, const char *kind, yyjson_val *value, BcError *e) {
    BcString raw = {0};
    BcStatus status = bc_canonical_encode(store->allocator, BC_CANONICAL_BASE, value, "", &raw, e);
    BcRecordRef ref = {"base", kind, avs(value, "id"), avs(value, "content_hash"), "record"};
    if (status == BC_OK)
        status = bc_store_record_put(store, project, &ref, (BcStringView){raw.data, raw.len}, e);
    bc_string_free(&raw);
    return status;
}
BcStatus av_link(BcStore *store, const char *project, const BcRecordRef *owner, const char *relation,
                 const char *kind, yyjson_val *value, BcError *e) {
    char hash[65];
    BcStatus status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, value, "record", hash, e);
    BcRecordRef target = {"base", kind, avs(value, "id"), hash, "record"};
    if (status == BC_OK)
        status = bc_store_link(store, project, owner, relation, &target, e);
    return status;
}
static BcStatus context_links(BcStore *store, const char *project, const BcRecordRef *owner,
                              yyjson_val *context, BcError *e) {
    const char *names[] = {"project_revision",    "methodology_profile", "lifecycle_resource_revision",
                           "lifecycle_plan",      "material_use",        "quantity_observation",
                           "product_revision",    "mapping_decision",    "original_impact",
                           "original_declaration"};
    const char *kinds[] = {"Project",
                           "MethodologyProfileRevision",
                           "RevisionedResource",
                           "LifecyclePlan",
                           "MaterialUseRevision",
                           "QuantityObservation",
                           "ProductRevision",
                           "MappingDecision",
                           "ImpactObservation",
                           "DeclarationRevision"};
    BcStatus status = BC_OK;
    for (size_t i = 0; status == BC_OK && i < sizeof(names) / sizeof(names[0]); i++)
        status = av_link(store, project, owner, "source", kinds[i], avf(context, names[i]), e);
    const char *arrays[] = {"evidence", "review_decisions"}, *defs[] = {"Evidence", "ReviewDecision"};
    for (size_t i = 0; status == BC_OK && i < 2; i++) {
        yyjson_val *v;
        yyjson_arr_iter it = yyjson_arr_iter_with(avf(context, arrays[i]));
        while (status == BC_OK && (v = yyjson_arr_iter_next(&it)))
            status = av_link(store, project, owner, "source", defs[i], v, e);
    }
    return status;
}
static BcStatus proof_source(BcStore *store, BcArtifactStore *fs, const char *project, yyjson_val *proposal,
                             BcError *e) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *rows = doc ? yyjson_mut_arr(doc) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, rows);
    BcStatus status =
        rows && yyjson_mut_arr_append(rows, yyjson_val_mut_copy(doc, avf(proposal, "source_document")))
            ? BC_OK
            : avfail(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    yyjson_doc *immutable = status == BC_OK ? yyjson_mut_doc_imut_copy(doc, NULL) : NULL;
    if (status == BC_OK && !immutable)
        status = avfail(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    if (status == BC_OK)
        status = av_sources(store->connection, fs, store->workspace, project, store,
                            yyjson_doc_get_root(immutable), e);
    yyjson_doc_free(immutable);
    yyjson_mut_doc_free(doc);
    return status;
}
BcStatus bc_average_replacement_proposal_publish(BcStore *store, BcSchemaRegistry *schemas,
                                                 BcArtifactStore *fs, const char *project,
                                                 yyjson_val *proposal, BcError *e) {
    BcStatus status = bc_store_require_role(store, BC_ROLE_EDITOR, e);
    if (status == BC_OK)
        status = av_validate(store->allocator, schemas, "AverageReplacementCandidate", proposal,
                             store->workspace, project, NULL, e);
    if (status == BC_OK)
        status = bc_average_replacement_validate_proposal(store->allocator, schemas, proposal, NULL, e);
    yyjson_val *model = avf(proposal, "model"), *context = avf(model, "source_context"),
               *anchor = avf(context, "source_anchor");
    if (status == BC_OK)
        status = av_context(store, schemas, fs, project, context, true, e);
    if (status == BC_OK)
        status = proof_source(store, fs, project, proposal, e);
    if (status == BC_OK)
        status = av_put(store, project, "AverageReplacementSourceAnchor", anchor, e);
    BcRecordRef ar = {"base", "AverageReplacementSourceAnchor", avs(anchor, "id"),
                      avs(anchor, "content_hash"), "record"};
    if (status == BC_OK)
        status = context_links(store, project, &ar, context, e);
    if (status == BC_OK)
        status = av_put(store, project, "AverageReplacementModelRevision", model, e);
    BcRecordRef mr = {"base", "AverageReplacementModelRevision", avs(model, "id"), avs(model, "content_hash"),
                      "record"};
    if (status == BC_OK)
        status = av_link(store, project, &mr, "source", "AverageReplacementSourceAnchor", anchor, e);
    if (status == BC_OK)
        status = context_links(store, project, &mr, context, e);
    if (status == BC_OK)
        status = av_put(store, project, "AverageReplacementCandidate", proposal, e);
    BcRecordRef pr = {"base", "AverageReplacementCandidate", avs(proposal, "id"),
                      avs(proposal, "content_hash"), "record"};
    if (status == BC_OK)
        status = av_link(store, project, &pr, "source", "AverageReplacementModelRevision", model, e);
    return status;
}
BcStatus bc_average_replacement_proposal_read(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                              const char *project, const BcRecordRef *ref, bool current,
                                              BcJson *out, BcError *e) {
    *out = (BcJson){0};
    BcStatus status = bc_store_require_role(store, store->role, e);
    if (status == BC_OK)
        status = av_get(store->connection, store->allocator, schemas, store->workspace, project, ref, out, e);
    yyjson_val *v = yyjson_doc_get_root(out->doc);
    if (status == BC_OK)
        status = bc_average_replacement_validate_proposal(store->allocator, schemas, v, NULL, e);
    if (status == BC_OK)
        status = av_context(store, schemas, fs, project, avf(avf(v, "model"), "source_context"), current, e);
    if (status == BC_OK)
        status = proof_source(store, fs, project, v, e);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
static BcStatus binding_records(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                const char *project, yyjson_val *binding, bool current, BcError *e) {
    BcStatus status = av_validate(store->allocator, schemas, "AverageReplacementBinding", binding,
                                  store->workspace, project, NULL, e);
    yyjson_val *proposal = avf(binding, "proposal"), *model = avf(proposal, "model");
    BcRecordRef ref = {"base", "AverageReplacementCandidate", avs(proposal, "id"),
                       avs(proposal, "content_hash"), "record"};
    BcJson actual = {0};
    if (status == BC_OK)
        status = bc_average_replacement_proposal_read(store, schemas, fs, project, &ref, false, &actual, e);
    bc_json_free(&actual);
    if (status == BC_OK)
        status = bc_average_replacement_validate_binding(store->allocator, schemas, binding, NULL, e);
    const char *fields[] = {"product_revision", "mapping_decision", "derived_impact",
                            "engineering_declaration", "source_evidence"};
    const char *kinds[] = {"ProductRevision", "MappingDecision", "ImpactObservation", "DeclarationRevision",
                           "Evidence"};
    yyjson_val *accepted = avf(binding, "accepted_records");
    for (size_t i = 0; status == BC_OK && i < sizeof(fields) / sizeof(fields[0]); i++)
        status = exact_value(store, schemas, project, kinds[i], avf(accepted, fields[i]), e);
    yyjson_val *review;
    yyjson_arr_iter it = yyjson_arr_iter_with(avf(binding, "review_decisions"));
    while (status == BC_OK && (review = yyjson_arr_iter_next(&it)))
        status = exact_value(store, schemas, project, "ReviewDecision", review, e);
    if (status == BC_OK)
        status = av_sources(store->connection, fs, store->workspace, project, store,
                            avf(binding, "source_artifacts"), e);
    /* The source proof itself and every original source artifact must survive
     * ordinary adoption. A caller cannot approve an arbitrary empty subset. */
    yyjson_val *source = avf(model, "source_context");
    const char *arrays[] = {"source_artifacts"};
    for (size_t a = 0; status == BC_OK && a < 1; a++) {
        yyjson_val *wanted;
        yyjson_arr_iter required = yyjson_arr_iter_with(avf(source, arrays[a]));
        while (status == BC_OK && (wanted = yyjson_arr_iter_next(&required))) {
            bool found = false;
            yyjson_val *v;
            yyjson_arr_iter rows = yyjson_arr_iter_with(avf(binding, "source_artifacts"));
            while ((v = yyjson_arr_iter_next(&rows)))
                if (aveq(v, wanted))
                    found = true;
            if (!found)
                status = avfail(e, BC_INVALID_INPUT, "AVERAGE_SOURCE_CAPTURE_REQUIRED");
        }
    }
    bool proof_found = false;
    yyjson_val *v;
    it = yyjson_arr_iter_with(avf(binding, "source_artifacts"));
    while ((v = yyjson_arr_iter_next(&it)))
        if (aveq(v, avf(proposal, "source_document")))
            proof_found = true;
    if (status == BC_OK && !proof_found)
        status = avfail(e, BC_INVALID_INPUT, "AVERAGE_SOURCE_CAPTURE_REQUIRED");
    if (status == BC_OK && current) {
        yyjson_val *heads = avf(binding, "current_heads"), *selection = avf(binding, "selection"),
                   *mapping = avf(accepted, "mapping_decision");
        bool resource_found = false, project_found = false;
        it = yyjson_arr_iter_with(heads);
        while ((v = yyjson_arr_iter_next(&it))) {
            if (!strcmp(avs(v, "namespace"), "base") && !strcmp(avs(v, "kind"), "Project") &&
                !strcmp(avs(v, "slot_kind"), "project") && !strcmp(avs(v, "slot_id"), project))
                project_found = true;
            if (!strcmp(avs(v, "namespace"), "base") && !strcmp(avs(v, "kind"), "RevisionedResource") &&
                !strcmp(avs(v, "slot_kind"), "resource.lifecycle_plan") &&
                aveq(avf(v, "revision"), avf(selection, "lifecycle_resource_revision")))
                resource_found = true;
        }
        if (!project_found || !resource_found ||
            !covered(heads, "MappingDecision", "mapping", avs(avf(selection, "material_use_revision"), "id"),
                     mapping, avs(mapping, "content_hash")))
            status = avfail(e, BC_INVALID_INPUT, "AVERAGE_SOURCE_HEAD_REQUIRED");
        if (status == BC_OK)
            status = review_coverage(store, heads, avf(binding, "review_decisions"), e);
        if (status == BC_OK)
            status = av_heads(store, project, heads, e);
    }
    return status;
}
static BcStatus binding_edge(PGconn *connection, const char *workspace, const char *project,
                             yyjson_val *binding, BcError *e) {
    yyjson_val *resource = avf(avf(binding, "selection"), "lifecycle_resource_revision");
    PGresult *rows = NULL;
    BcStatus status =
        av_query(connection,
                 "SELECT 'present'::text FROM carbon.record_edges WHERE workspace_id=$1::uuid AND "
                 "project_id=$2::uuid AND source_namespace='base' AND source_kind='RevisionedResource' "
                 "AND source_id=$3::uuid AND source_hash=$4 AND relation='average_replacement_binding' "
                 "AND target_namespace='base' AND target_kind='AverageReplacementBinding' "
                 "AND target_id=$5::uuid AND target_hash=$6",
                 6,
                 (const char *[]){workspace, project, avs(resource, "id"), avs(resource, "content_hash"),
                                  avs(binding, "id"), avs(binding, "content_hash")},
                 &rows, e);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = avfail(e, BC_STORAGE_FAILURE, "AVERAGE_BINDING_RESOURCE_EDGE_REQUIRED");
    PQclear(rows);
    return status;
}
static BcStatus reserve_binding(BcStore *store, BcSchemaRegistry *schemas, const char *project,
                                yyjson_val *binding, BcError *e) {
    yyjson_val *selection = avf(binding, "selection"),
               *resource = avf(selection, "lifecycle_resource_revision"),
               *material = avf(selection, "material_use_revision");
    PGresult *rows = NULL;
    BcStatus status = av_query(
        store->connection,
        "SELECT "
        "pg_advisory_xact_lock(hashtextextended('carbon.average.binding.v1:'||$1||':'||$2||':'||$3||':'||$4,"
        "1840912))::text",
        4, (const char *[]){store->workspace, project, avs(resource, "id"), avs(material, "id")}, &rows, e);
    PQclear(rows);
    rows = NULL;
    if (status == BC_OK)
        status = av_query(
            store->connection,
            "SELECT e.target_id::text,e.target_hash FROM carbon.record_edges e WHERE e.workspace_id=$1::uuid "
            "AND e.project_id=$2::uuid AND e.source_namespace='base' AND e.source_kind='RevisionedResource' "
            "AND e.source_id=$3::uuid AND e.source_hash=$4 AND e.relation='average_replacement_binding' AND "
            "e.target_namespace='base' AND e.target_kind='AverageReplacementBinding' ORDER BY e.target_id "
            "LIMIT 129",
            4,
            (const char *[]){store->workspace, project, avs(resource, "id"), avs(resource, "content_hash")},
            &rows, e);
    if (status == BC_OK && PQntuples(rows) > 128)
        status = avfail(e, BC_RESOURCE_LIMIT, "AVERAGE_BINDING_LIMIT");
    bool same_binding = false;
    for (int i = 0; status == BC_OK && i < PQntuples(rows); i++) {
        BcRecordRef ref = {"base", "AverageReplacementBinding", PQgetvalue(rows, i, 0),
                           PQgetvalue(rows, i, 1), "record"};
        BcJson existing = {0};
        status = av_get(store->connection, store->allocator, schemas, store->workspace, project, &ref,
                        &existing, e);
        yyjson_val *value = yyjson_doc_get_root(existing.doc);
        if (status == BC_OK && !strcmp(avs(value, "id"), avs(binding, "id")) &&
            !strcmp(avs(value, "content_hash"), avs(binding, "content_hash")))
            same_binding = true;
        if (status == BC_OK &&
            !strcmp(avs(avf(avf(value, "selection"), "material_use_revision"), "id"), avs(material, "id")) &&
            (strcmp(avs(value, "id"), avs(binding, "id")) ||
             strcmp(avs(value, "content_hash"), avs(binding, "content_hash"))))
            status = avfail(e, BC_CONFLICT, "AVERAGE_BINDING_ALREADY_BOUND");
        bc_json_free(&existing);
    }
    if (status == BC_OK && PQntuples(rows) >= 128 && !same_binding)
        status = avfail(e, BC_RESOURCE_LIMIT, "AVERAGE_BINDING_LIMIT");
    PQclear(rows);
    return status;
}
BcStatus bc_average_replacement_binding_publish(BcStore *store, BcSchemaRegistry *schemas,
                                                BcArtifactStore *fs, const char *project, yyjson_val *binding,
                                                yyjson_val *base_context, BcError *e) {
    BcStatus status = bc_store_require_role(store, BC_ROLE_EDITOR, e);
    if (status == BC_OK)
        status = bc_store_require_role(store, BC_ROLE_REVIEWER, e);
    if (status == BC_OK)
        status = binding_records(store, schemas, fs, project, binding, true, e);
    BcJson projection = {0};
    if (status == BC_OK)
        status = bc_average_replacement_project(store->allocator, schemas, binding, base_context, NULL, NULL,
                                                &projection, e);
    bc_json_free(&projection);
    if (status == BC_OK)
        status = reserve_binding(store, schemas, project, binding, e);
    if (status == BC_OK)
        status = av_put(store, project, "AverageReplacementBinding", binding, e);
    BcRecordRef owner = {"base", "AverageReplacementBinding", avs(binding, "id"),
                         avs(binding, "content_hash"), "record"};
    if (status == BC_OK)
        status = av_link(store, project, &owner, "source", "AverageReplacementCandidate",
                         avf(binding, "proposal"), e);
    const char *fields[] = {"product_revision", "mapping_decision", "derived_impact",
                            "engineering_declaration", "source_evidence"};
    const char *kinds[] = {"ProductRevision", "MappingDecision", "ImpactObservation", "DeclarationRevision",
                           "Evidence"};
    for (size_t i = 0; status == BC_OK && i < sizeof(fields) / sizeof(fields[0]); i++)
        status = av_link(store, project, &owner, "source", kinds[i],
                         avf(avf(binding, "accepted_records"), fields[i]), e);
    yyjson_val *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(avf(binding, "review_decisions"));
    while (status == BC_OK && (v = yyjson_arr_iter_next(&it)))
        status = av_link(store, project, &owner, "source", "ReviewDecision", v, e);
    it = yyjson_arr_iter_with(avf(binding, "current_heads"));
    while (status == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        yyjson_val *pin = avf(v, "revision");
        BcRecordRef target = {avs(v, "namespace"), avs(v, "kind"), avs(pin, "id"), avs(pin, "content_hash"),
                              "record"};
        status = bc_store_link(store, project, &owner, "source", &target, e);
    }
    yyjson_val *resource = avf(avf(binding, "selection"), "lifecycle_resource_revision");
    BcRecordRef parent = {"base", "RevisionedResource", avs(resource, "id"), avs(resource, "content_hash"),
                          "record"};
    if (status == BC_OK)
        status = bc_store_link(store, project, &parent, "average_replacement_binding", &owner, e);
    return status;
}
BcStatus bc_average_replacement_binding_read(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                             const char *project, const BcRecordRef *ref, bool current,
                                             BcJson *out, BcError *e) {
    *out = (BcJson){0};
    BcStatus status = bc_store_require_role(store, store->role, e);
    if (status == BC_OK)
        status = av_get(store->connection, store->allocator, schemas, store->workspace, project, ref, out, e);
    if (status == BC_OK)
        status = binding_records(store, schemas, fs, project, yyjson_doc_get_root(out->doc), current, e);
    if (status == BC_OK)
        status = binding_edge(store->connection, store->workspace, project, yyjson_doc_get_root(out->doc), e);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
static BcStatus freeze(BcAllocator *a, yyjson_mut_doc *doc, BcJson *out, BcError *e) {
    size_t length = 0;
    char *raw = doc ? yyjson_mut_write(doc, 0, &length) : NULL;
    if (!raw)
        return avfail(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    BcStatus status = bc_json_parse(a, raw, length, NULL, out, e);
    free(raw);
    return status;
}
BcStatus bc_average_replacement_bindings_load(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                              const char *project, yyjson_val *resources, BcJson *out,
                                              BcError *e) {
    *out = (BcJson){0};
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *values = doc ? yyjson_mut_arr(doc) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, values);
    BcStatus status =
        values ? bc_store_require_role(store, store->role, e) : avfail(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    yyjson_val *resource;
    yyjson_arr_iter it = yyjson_arr_iter_with(resources);
    while (status == BC_OK && (resource = yyjson_arr_iter_next(&it))) {
        if (strcmp(avs(resource, "resource_type"), "lifecycle_plan"))
            continue;
        PGresult *rows = NULL;
        status = av_query(
            store->connection,
            "SELECT target_id::text,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid AND "
            "project_id=$2::uuid AND source_namespace='base' AND source_kind='RevisionedResource' AND "
            "source_id=$3::uuid AND source_hash=$4 AND relation='average_replacement_binding' AND "
            "target_namespace='base' AND target_kind='AverageReplacementBinding' ORDER BY target_id LIMIT "
            "129",
            4,
            (const char *[]){store->workspace, project, avs(resource, "id"), avs(resource, "content_hash")},
            &rows, e);
        if (status == BC_OK && PQntuples(rows) > 128)
            status = avfail(e, BC_RESOURCE_LIMIT, "AVERAGE_BINDING_LIMIT");
        for (int i = 0; status == BC_OK && i < PQntuples(rows); i++) {
            BcRecordRef ref = {"base", "AverageReplacementBinding", PQgetvalue(rows, i, 0),
                               PQgetvalue(rows, i, 1), "record"};
            BcJson binding = {0};
            status =
                bc_average_replacement_binding_read(store, schemas, fs, project, &ref, false, &binding, e);
            if (status == BC_OK &&
                !aveq(avf(avf(yyjson_doc_get_root(binding.doc), "selection"), "lifecycle_resource_revision"),
                      resource)) {
                yyjson_val *selected =
                    avf(avf(yyjson_doc_get_root(binding.doc), "selection"), "lifecycle_resource_revision");
                if (strcmp(avs(selected, "id"), avs(resource, "id")) ||
                    strcmp(avs(selected, "content_hash"), avs(resource, "content_hash")))
                    status = avfail(e, BC_STORAGE_FAILURE, "AVERAGE_BINDING_RESOURCE_PIN");
            }
            if (status == BC_OK &&
                !yyjson_mut_arr_append(values, yyjson_val_mut_copy(doc, yyjson_doc_get_root(binding.doc))))
                status = avfail(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
            bc_json_free(&binding);
        }
        PQclear(rows);
    }
    if (status == BC_OK)
        status = freeze(store->allocator, doc, out, e);
    yyjson_mut_doc_free(doc);
    return status;
}

typedef struct {
    BcRecordRef ref;
    BcJson doc;
} CapturedRecord;
static int captured_order(const void *left, const void *right) {
    const CapturedRecord *a = left, *b = right;
    int order = strcmp(a->ref.namespace_name, b->ref.namespace_name);
    if (!order)
        order = strcmp(a->ref.kind, b->ref.kind);
    if (!order)
        order = strcmp(a->ref.id, b->ref.id);
    return order;
}
static CapturedRecord *captured_find(CapturedRecord *rows, size_t count, const char *ns, const char *kind,
                                     const char *id) {
    CapturedRecord key = {.ref = {ns, kind, id, "", "record"}};
    return bsearch(&key, rows, count, sizeof(*rows), captured_order);
}
static BcStatus captured_required(BcAllocator *a, CapturedRecord *rows, size_t count, const char *ns,
                                  const char *kind, yyjson_val *value, BcError *e) {
    CapturedRecord *record = captured_find(rows, count, ns, kind, avs(value, "id"));
    char hash[65];
    const char *wanted = avs(value, "content_hash");
    BcStatus status = BC_OK;
    if (!*wanted) {
        status =
            bc_canonical_digest(a, !strcmp(ns, "whole_life") ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE,
                                value, "record", hash, e);
        wanted = hash;
    }
    if (status == BC_OK && (!record || strcmp(record->ref.hash, wanted)))
        status = avfail(e, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_RECORD_PIN_REQUIRED");
    return status;
}
static bool review_in(yyjson_val *reviews, yyjson_val *value) {
    yyjson_val *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(reviews);
    while ((v = yyjson_arr_iter_next(&it)))
        if (aveq(avf(v, "id"), avf(value, "id")))
            return true;
    return false;
}
static BcStatus rebuild_anchor(BcAllocator *a, BcSchemaRegistry *schemas, CapturedRecord *rows, size_t count,
                               yyjson_val *context, yyjson_val *artifacts, BcError *e) {
    yyjson_val *anchor = avf(context, "source_anchor"), *selection = avf(anchor, "source_selection");
    BcScenarioRecord *source = bc_alloc(a, (count ? count : 1) * sizeof(*source));
    if (!source)
        return avfail(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    size_t used = 0;
    for (size_t i = 0; i < count; i++) {
        if (strcmp(rows[i].ref.namespace_name, "base") || definition(rows[i].ref.kind))
            continue;
        yyjson_val *value = yyjson_doc_get_root(rows[i].doc.doc);
        if (!strcmp(rows[i].ref.kind, "MappingDecision") &&
            strcmp(rows[i].ref.id, avs(avf(context, "mapping_decision"), "id")))
            continue;
        if (!strcmp(rows[i].ref.kind, "ReviewDecision") &&
            !review_in(avf(context, "review_decisions"), value))
            continue;
        source[used++] = (BcScenarioRecord){rows[i].ref.kind, value};
    }
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *values = doc ? yyjson_mut_arr(doc) : NULL;
    if (doc)
        yyjson_mut_doc_set_root(doc, values);
    BcStatus status = values ? BC_OK : avfail(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    yyjson_val *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(artifacts);
    while (status == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        yyjson_mut_val *value = yyjson_mut_obj(doc);
        if (!value || !yyjson_mut_obj_add_strcpy(doc, value, "artifact_id", avs(v, "artifact_id")) ||
            !yyjson_mut_obj_add_strcpy(doc, value, "content_hash", avs(v, "sha256")) ||
            !yyjson_mut_obj_add_strcpy(doc, value, "media_type", avs(v, "media_type")) ||
            !yyjson_mut_obj_add_strcpy(doc, value, "redistribution", avs(v, "redistribution")) ||
            !yyjson_mut_arr_append(values, value))
            status = avfail(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    }
    BcJson descriptors = {0}, expected = {0}, closure = {0};
    if (status == BC_OK)
        status = freeze(a, doc, &descriptors, e);
    yyjson_mut_doc_free(doc);
    yyjson_val *model_ref = avf(selection, "active_model_revision");
    CapturedRecord *model = yyjson_is_obj(model_ref)
                                ? captured_find(rows, count, "base", "ModelRevision", avs(model_ref, "id"))
                                : NULL;
    BcScenarioSources input = {.project_revision = avf(context, "project_revision"),
                               .methodology_profile = avf(context, "methodology_profile"),
                               .scenario_revision = NULL,
                               .records = source,
                               .record_count = used,
                               .source_artifacts = yyjson_doc_get_root(descriptors.doc),
                               .active_model_revision = model ? yyjson_doc_get_root(model->doc.doc) : NULL};
    BcScenarioMetadata metadata = {avs(anchor, "id"), avs(anchor, "created_at"), avs(anchor, "created_by"),
                                   "building-carbon-initial-source-anchor/1.0.0"};
    if (status == BC_OK)
        status = bc_scenario_prepare_initial_anchor(
            a, schemas, &input, selection, avf(anchor, "material_use_revision"),
            avf(anchor, "original_factor_revision"), &metadata, NULL, &expected, &closure, e);
    if (status == BC_OK &&
        strcmp(avs(anchor, "content_hash"), avs(yyjson_doc_get_root(expected.doc), "content_hash")))
        status = avfail(e, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_ANCHOR_DERIVATION");
    bc_json_free(&descriptors);
    bc_json_free(&expected);
    bc_json_free(&closure);
    bc_free(a, source);
    return status;
}
static BcStatus required_artifacts(yyjson_val *all, yyjson_val *required, BcError *e) {
    yyjson_val *wanted;
    yyjson_arr_iter it = yyjson_arr_iter_with(required);
    while ((wanted = yyjson_arr_iter_next(&it))) {
        bool found = false;
        yyjson_val *v;
        yyjson_arr_iter rows = yyjson_arr_iter_with(all);
        while ((v = yyjson_arr_iter_next(&rows)))
            if (aveq(wanted, v))
                found = true;
        if (!found)
            return avfail(e, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_SOURCE_PIN_REQUIRED");
    }
    return BC_OK;
}
BcStatus av_capture_records(PGconn *connection, BcAllocator *a, BcSchemaRegistry *schemas,
                            BcArtifactStore *fs, const char *workspace, const char *project,
                            yyjson_val *capture, const BcStore *actor, BcError *e) {
    BcStatus status =
        av_validate(a, schemas, "AverageReplacementSnapshotCapture", capture, workspace, project, NULL, e);
    yyjson_val *pins = avf(capture, "record_pins");
    size_t count = yyjson_arr_size(pins), used = 0;
    CapturedRecord *rows = status == BC_OK ? bc_alloc(a, (count ? count : 1) * sizeof(*rows)) : NULL;
    if (status == BC_OK && !rows)
        status = avfail(e, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY");
    if (rows)
        memset(rows, 0, count * sizeof(*rows));
    size_t bytes = 0;
    yyjson_val *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(pins);
    while (status == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        if (strcmp(avs(v, "hash_kind"), "record") || !strcmp(avs(v, "kind"), "PhysicalFlow") ||
            !strcmp(avs(v, "kind"), "LifecycleEvent")) {
            status = avfail(e, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_RECORD_KIND");
            break;
        }
        CapturedRecord *row = &rows[used++];
        row->ref = (BcRecordRef){avs(v, "namespace"), avs(v, "kind"), avs(v, "id"), avs(v, "content_hash"),
                                 "record"};
        status = av_get(connection, a, schemas, workspace, project, &row->ref, &row->doc, e);
        if (status == BC_OK) {
            size_t length = yyjson_doc_get_read_size(row->doc.doc);
            if (length > 134217728u - bytes)
                status = avfail(e, BC_RESOURCE_LIMIT, "AVERAGE_CAPTURE_BYTE_LIMIT");
            else
                bytes += length;
        }
    }
    if (status == BC_OK) {
        qsort(rows, count, sizeof(*rows), captured_order);
        for (size_t i = 1; i < count; i++)
            if (!captured_order(&rows[i - 1], &rows[i]))
                status = avfail(e, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_RECORD_DUPLICATE");
    }
    yyjson_val *binding;
    it = yyjson_arr_iter_with(avf(capture, "bindings"));
    while (status == BC_OK && (binding = yyjson_arr_iter_next(&it))) {
        yyjson_val *proposal = avf(binding, "proposal"), *model = avf(proposal, "model"),
                   *context = avf(model, "source_context"), *anchor = avf(context, "source_anchor");
        const char *private_kinds[] = {"AverageReplacementBinding", "AverageReplacementCandidate",
                                       "AverageReplacementModelRevision", "AverageReplacementSourceAnchor"};
        yyjson_val *private_values[] = {binding, proposal, model, anchor};
        for (size_t i = 0; status == BC_OK && i < 4; i++)
            status = captured_required(a, rows, count, "base", private_kinds[i], private_values[i], e);
        if (status == BC_OK)
            status = bc_average_replacement_validate_binding(a, schemas, binding, NULL, e);
        if (status == BC_OK)
            status = binding_edge(connection, workspace, project, binding, e);
        const char *fields[] = {"project_revision",    "methodology_profile", "lifecycle_resource_revision",
                                "lifecycle_plan",      "material_use",        "quantity_observation",
                                "product_revision",    "mapping_decision",    "original_impact",
                                "original_declaration"};
        const char *kinds[] = {"Project",
                               "MethodologyProfileRevision",
                               "RevisionedResource",
                               "LifecyclePlan",
                               "MaterialUseRevision",
                               "QuantityObservation",
                               "ProductRevision",
                               "MappingDecision",
                               "ImpactObservation",
                               "DeclarationRevision"};
        for (size_t i = 0; status == BC_OK && i < sizeof(fields) / sizeof(fields[0]); i++)
            status = captured_required(a, rows, count, "base", kinds[i], avf(context, fields[i]), e);
        const char *arrays[] = {"evidence", "review_decisions"}, *types[] = {"Evidence", "ReviewDecision"};
        for (size_t group = 0; status == BC_OK && group < 2; group++) {
            yyjson_val *value;
            yyjson_arr_iter values = yyjson_arr_iter_with(avf(context, arrays[group]));
            while (status == BC_OK && (value = yyjson_arr_iter_next(&values)))
                status = captured_required(a, rows, count, "base", types[group], value, e);
        }
        const char *accepted[] = {"product_revision", "mapping_decision", "derived_impact",
                                  "engineering_declaration", "source_evidence"};
        const char *accepted_kinds[] = {"ProductRevision", "MappingDecision", "ImpactObservation",
                                        "DeclarationRevision", "Evidence"};
        for (size_t i = 0; status == BC_OK && i < 5; i++)
            status = captured_required(a, rows, count, "base", accepted_kinds[i],
                                       avf(avf(binding, "accepted_records"), accepted[i]), e);
        yyjson_val *review;
        yyjson_arr_iter reviews = yyjson_arr_iter_with(avf(binding, "review_decisions"));
        while (status == BC_OK && (review = yyjson_arr_iter_next(&reviews)))
            status = captured_required(a, rows, count, "base", "ReviewDecision", review, e);
        yyjson_val *head;
        yyjson_arr_iter heads = yyjson_arr_iter_with(avf(binding, "current_heads"));
        while (status == BC_OK && (head = yyjson_arr_iter_next(&heads)))
            status = captured_required(a, rows, count, avs(head, "namespace"), avs(head, "kind"),
                                       avf(head, "revision"), e);
        if (status == BC_OK)
            status =
                required_artifacts(avf(capture, "source_artifacts"), avf(binding, "source_artifacts"), e);
        if (status == BC_OK)
            status =
                required_artifacts(avf(capture, "source_artifacts"), avf(context, "source_artifacts"), e);
        if (status == BC_OK)
            status = rebuild_anchor(a, schemas, rows, count, context, avf(capture, "source_artifacts"), e);
    }
    if (status == BC_OK)
        status = av_sources(connection, fs, workspace, project, actor, avf(capture, "source_artifacts"), e);
    for (size_t i = 0; i < used; i++)
        bc_json_free(&rows[i].doc);
    bc_free(a, rows);
    return status;
}
BcStatus bc_average_replacement_capture_records_validate(PGconn *connection, BcAllocator *a,
                                                         BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                                         const char *workspace, const char *project,
                                                         yyjson_val *capture, BcError *e) {
    return av_capture_records(connection, a, schemas, fs, workspace, project, capture, NULL, e);
}
BcStatus bc_average_replacement_capture_read(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *fs,
                                             const char *project, const BcRecordRef *index, BcJson *out,
                                             bool *found, BcError *e) {
    *out = (BcJson){0};
    *found = false;
    PGresult *rows = NULL;
    BcStatus status = bc_store_require_role(store, store->role, e);
    if (status == BC_OK)
        status = av_query(
            store->connection,
            "SELECT target_id::text,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND source_namespace=$3 AND source_kind=$4 AND source_id=$5::uuid "
            "AND source_hash=$6 AND relation='average_replacement_capture' AND target_namespace='base' "
            "AND target_kind='AverageReplacementSnapshotCapture' LIMIT 2",
            6,
            (const char *[]){store->workspace, project, index->namespace_name, index->kind, index->id,
                             index->hash},
            &rows, e);
    if (status == BC_OK && PQntuples(rows) > 1)
        status = avfail(e, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_AMBIGUOUS");
    if (status == BC_OK && PQntuples(rows) == 1) {
        BcRecordRef ref = {"base", "AverageReplacementSnapshotCapture", PQgetvalue(rows, 0, 0),
                           PQgetvalue(rows, 0, 1), "record"};
        status =
            av_get(store->connection, store->allocator, schemas, store->workspace, project, &ref, out, e);
        if (status == BC_OK)
            status = av_capture_records(store->connection, store->allocator, schemas, fs, store->workspace,
                                        project, yyjson_doc_get_root(out->doc), store, e);
        if (status == BC_OK)
            *found = true;
    }
    PQclear(rows);
    if (status != BC_OK)
        bc_json_free(out);
    return status;
}
