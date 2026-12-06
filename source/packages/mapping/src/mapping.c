#include "internal.h"

static int id_order(const void *left, const void *right) {
    return strcmp(ms(*(yyjson_val *const *)left), ms(*(yyjson_val *const *)right));
}
static bool bool_member(Map *m, yyjson_mut_val *object, const char *key, bool value) {
    return mput(m, object, key, yyjson_mut_bool(m->doc, value));
}
static bool publication_id(Map *m, const char *kind, yyjson_val *material, yyjson_val *rule,
                           char out[37]) {
    if (m->status != BC_OK) return false;
    m->status = m->metadata->record_id(m->metadata->record_id_context, kind,
                                      ms(mf(material, "id")), ms(mf(rule, "id")), out, m->error);
    if (m->status == BC_OK && strlen(out) != 36)
        (void)mfail(m, BC_INVALID_INPUT, "MAPPING_PUBLICATION_ID", "id",
                    "Publication callback must return an exact domain UUID");
    return m->status == BC_OK;
}
static yyjson_mut_val *metadata(Map *m, const char *id) {
    yyjson_mut_val *result = mobj(m);
    (void)mstring(m, result, "id", id);
    (void)mput(m, result, "workspace_id", mcopy(m, mf(m->sources->project_revision, "workspace_id")));
    (void)mstring(m, result, "created_at", m->metadata->created_at);
    (void)mstring(m, result, "created_by", m->metadata->created_by);
    return result;
}
static void issue(Map *m, yyjson_val *subject, const char *code, const char *detail) {
    yyjson_mut_val *result = mobj(m);
    (void)mstring(m, result, "code", code);
    (void)mstring(m, result, "severity", "blocking");
    (void)mput(m, result, "subject_id", mcopy(m, mf(subject, "id")));
    (void)mstring(m, result, "path", "/decisions");
    (void)mstring(m, result, "detail", detail);
    (void)mstring(m, result, "allowed_next_action",
                  "Dopolnite manjkajoče dokaze ali pravila in pripravite nov predogled.");
    (void)mappend(m, m->issues, result);
}
static yyjson_mut_val *decision(Map *m, const MapEvaluation *evaluation, const char *state,
                                const char *reason) {
    char id[37] = {0};
    (void)publication_id(m, "MappingDecision", evaluation->material, evaluation->rule, id);
    yyjson_mut_val *result = metadata(m, id);
    (void)mput(m, result, "material_use_id", mcopy(m, mf(evaluation->material, "id")));
    (void)mput(m, result, "product_revision", mpin(m, evaluation->product));
    (void)mput(m, result, "mapping_rule_revision", mpin(m, evaluation->rule));
    (void)mput(m, result, "condition_results", evaluation->conditions);
    (void)mstring(m, result, "decision", state);
    (void)mstring(m, result, "reason", reason);
    (void)mseal(m, result, "record", "content_hash");
    return result;
}
static yyjson_mut_val *preview_record(Map *m, bool committable) {
    yyjson_mut_val *result = metadata(m, m->metadata->preview_id);
    (void)mput(m, result, "project_id", mcopy(m, mf(m->sources->project_revision, "project_id")));
    (void)mput(m, result, "project_revision", mpin(m, m->sources->project_revision));
    (void)mput(m, result, "decisions", m->decisions);
    (void)mput(m, result, "issues", m->issues);
    (void)bool_member(m, result, "committable", committable);
    (void)mstring(m, result, "expires_at", m->metadata->expires_at);
    if (m->identity_request) (void)mput(m, result, "library_identity", mcopy(m, mf(m->identity_request, "identity")));
    (void)mseal(m, result, "preview", "preview_hash");
    return result;
}
static BcStatus checked_freeze(Map *m, yyjson_mut_val *value, const char *kind, BcJson *out) {
    (void)mfreeze(m, value, out);
    if (m->status == BC_OK)
        m->status = bc_schema_validate_ex(m->schemas, "base", kind, yyjson_doc_get_root(out->doc), BC_CALCULATION_PRIVATE_SCHEMA_STEPS, m->error);
    if (m->status != BC_OK) bc_json_free(out);
    return m->status;
}
static yyjson_val **sorted_ids(Map *m, yyjson_val *array) {
    size_t bytes = 0, count = yyjson_arr_size(array);
    if (!bc_size_multiply(count, sizeof(yyjson_val *), &bytes)) {
        (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_SIZE_OVERFLOW", "", "Selection size overflow");
        return NULL;
    }
    yyjson_val **ids = m->status == BC_OK ? bc_alloc(m->allocator, bytes ? bytes : 1) : NULL;
    if (!ids && m->status == BC_OK) moom(m);
    for (size_t i = 0; ids && i < count && mstep(m); i++) ids[i] = yyjson_arr_get(array, i);
    if (m->status == BC_OK) qsort(ids, count, sizeof(*ids), id_order);
    return ids;
}
static void request_check(Map *m, yyjson_val *request) {
    if (m->status != BC_OK) return;
    m->status = bc_schema_validate(m->schemas, "base", "MappingPreviewRequest", request, m->error);
    if (m->status == BC_OK && !meq(mf(request, "scenario_revision_id"), mf(m->sources->scenario_revision, "id")))
        (void)mfail(m, BC_INVALID_INPUT, "MAPPING_SCENARIO_PIN", "scenario_revision_id",
                    "Request must pin the exact selected scenario revision");
    size_t count = 0;
    if (m->status == BC_OK &&
        (!bc_size_multiply(yyjson_arr_size(mf(request, "material_use_ids")),
                           m->identity_request ? 1 : yyjson_arr_size(mf(request, "mapping_rule_revision_ids")), &count) ||
         count > m->limits.max_decisions))
        (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_DECISION_LIMIT", "material_use_ids",
                    "Requested material and rule cross product exceeds the decision budget");
    if (m->status == BC_OK && !mis(mf(m->sources->project_revision, "status"), "active"))
        (void)mfail(m, BC_INVALID_INPUT, "MAPPING_PROJECT_INACTIVE", "project_id", "Mapping requires an active project");
}
static BcStatus preview_build(Map *m, yyjson_val *request, BcJson *out) {
    request_check(m, request);
    yyjson_val **materials = NULL, **rules = NULL;
    MapEvaluation *evaluations = NULL;
    size_t material_count = yyjson_arr_size(mf(request, "material_use_ids"));
    size_t rule_count = m->identity_request ? 1 : yyjson_arr_size(mf(request, "mapping_rule_revision_ids")), bytes = 0;
    if (m->status == BC_OK) materials = sorted_ids(m, mf(request, "material_use_ids"));
    if (m->status == BC_OK && !m->identity_request) rules = sorted_ids(m, mf(request, "mapping_rule_revision_ids"));
    if (m->status == BC_OK && !bc_size_multiply(rule_count, sizeof(*evaluations), &bytes))
        (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_SIZE_OVERFLOW", "", "Evaluation size overflow");
    if (m->status == BC_OK) {
        evaluations = bc_alloc(m->allocator, bytes ? bytes : 1);
        if (!evaluations) moom(m);
    }
    m->decisions = marr(m); m->issues = marr(m);
    bool committable = false;
    for (size_t i = 0; i < material_count && mstep(m); i++) {
        yyjson_val *material = mresolve(m, "MaterialUseRevision", materials[i]);
        uint64_t highest = 0; size_t highest_count = 0;
        for (size_t j = 0; j < rule_count && mstep(m); j++) {
            yyjson_val *rule = NULL;
            if (m->identity_request) {
                yyjson_val *generated = yyjson_doc_get_root(m->identity_rules.doc);
                rule = yyjson_arr_get(generated, i);
            } else rule = mresolve(m, "MappingRule", rules[j]);
            mevaluate(m, material, rule, &evaluations[j]);
            MapEvaluation *e = &evaluations[j];
            if (e->potentially_matches) {
                if (!highest_count || e->priority > highest) { highest = e->priority; highest_count = 1; }
                else if (e->priority == highest) highest_count++;
            }
        }
        bool material_ready = false;
        for (size_t j = 0; j < rule_count && mstep(m); j++) {
            MapEvaluation *e = &evaluations[j];
            const char *state = "candidate", *reason = "Predlog zahteva dopolnitev dokazil ali pogojev pred izrecnim sprejemom.";
            if (!e->potentially_matches || e->truth == MAP_INCOMPATIBLE) {
                state = "rejected"; reason = "Pravilo ali tehnične zahteve niso združljive s pregledovanim materialom.";
            } else if (e->priority < highest) {
                state = "rejected"; reason = "Drugo ujemajoče se pravilo ima višjo izrecno prednost.";
            } else if (highest_count > 1) {
                state = "conflict"; reason = "Več različnih pravil iste najvišje prednosti zahteva izrecno razrešitev konflikta.";
            } else if (e->truth == MAP_COMPATIBLE) {
                material_ready = true; committable = true;
                reason = "Pravilo, količina, tehnične zahteve in pregledan faktor so združljivi; sprejem zahteva izrecen pregled uporabnika.";
            }
            (void)mappend(m, m->decisions, decision(m, e, state, reason));
        }
        if (!material_ready && m->status == BC_OK)
            issue(m, material, highest_count > 1 ? "MAPPING_PRIORITY_CONFLICT" : "MAPPING_NOT_COMPATIBLE",
                  highest_count > 1 ? "Material ima več pravil iste najvišje prednosti." : "Material še nima predloga z vsemi razrešenimi pogoji.");
    }
    if (m->status == BC_OK) (void)checked_freeze(m, preview_record(m, committable), "MappingPreview", out);
    bc_free(m->allocator, materials); bc_free(m->allocator, rules); bc_free(m->allocator, evaluations);
    return m->status;
}
BcStatus bc_mapping_preview(BcAllocator *allocator, BcSchemaRegistry *schemas,
                            const BcScenarioSources *sources, yyjson_val *request,
                            const BcMappingMetadata *publication, const BcMappingLimits *limits,
                            BcJson *out, BcError *error) {
    if (!out) return bc_error(error, BC_INVALID_INPUT, "MAPPING_ARGUMENT", "", "Output is required");
    *out = (BcJson){0}; BcMappingPublication result = {0};
    BcStatus status = bc_mapping_preview_publication(allocator, schemas, sources, request, publication, limits, &result, error);
    if (status == BC_OK) { *out = result.preview; result.preview = (BcJson){0}; }
    bc_mapping_publication_free(&result); return status;
}
BcStatus bc_mapping_preview_publication(BcAllocator *allocator, BcSchemaRegistry *schemas,
                                        const BcScenarioSources *sources, yyjson_val *request,
                                        const BcMappingMetadata *publication, const BcMappingLimits *limits,
                                        BcMappingPublication *out, BcError *error) {
    if (!out) return bc_error(error, BC_INVALID_INPUT, "MAPPING_ARGUMENT", "", "Output is required");
    *out = (BcMappingPublication){0}; Map m = {0};
    BcStatus status = mbegin(&m, allocator, schemas, sources, publication, limits, error);
    m.status = status;
    if (status == BC_OK) midentity_prepare(&m, request, NULL);
    if (m.status == BC_OK) (void)preview_build(&m, request, &out->preview);
    if (m.status == BC_OK) { out->rules = m.identity_rules; m.identity_rules = (BcJson){0}; }
    status = m.status;
    if (status != BC_OK) bc_mapping_publication_free(out);
    mfree(&m); return status;
}

BcStatus bc_mapping_source_closure(BcAllocator *allocator, BcSchemaRegistry *schemas,
                                   const BcScenarioSources *sources, yyjson_val *request,
                                   yyjson_val *original_preview, const BcMappingMetadata *publication,
                                   const BcMappingLimits *limits, BcJson *out, BcError *error) {
    if (!out) return bc_error(error, BC_INVALID_INPUT, "MAPPING_ARGUMENT", "", "Output is required");
    *out = (BcJson){0}; Map m = {0}; BcJson preview = {0};
    BcStatus status = mbegin(&m, allocator, schemas, sources, publication, limits, error);
    m.status = status;
    if (m.status == BC_OK) msource_begin(&m);
    if (m.status == BC_OK) midentity_prepare(&m, request, original_preview);
    if (m.status == BC_OK) (void)preview_build(&m, request, &preview);
    yyjson_arr_iter it = yyjson_arr_iter_with(mf(yyjson_doc_get_root(preview.doc), "decisions"));
    yyjson_val *decision;
    while (m.status == BC_OK && (decision = yyjson_arr_iter_next(&it)) && mstep(&m)) {
        BcJson dependencies = {0};
        m.status = bc_scenario_review_context_dependencies(m.review_context, "MappingDecision", decision,
                                                            &dependencies, error);
        msource_hashes(&m, yyjson_doc_get_root(dependencies.doc));
        bc_json_free(&dependencies);
    }
    if (m.status == BC_OK) (void)msource_finish(&m, out);
    status = m.status;
    bc_json_free(&preview); mfree(&m);
    if (status != BC_OK) bc_json_free(out);
    return status;
}

typedef struct { yyjson_val *preview; } OriginalIdentities;
static BcStatus original_id(void *context, const char *kind, const char *material, const char *rule,
                             char out[37], BcError *error) {
    OriginalIdentities *ids = context;
    if (strcmp(kind, "MappingDecision")) return bc_error(error, BC_INVALID_INPUT, "MAPPING_ID_KIND", "", "Unexpected identity kind");
    yyjson_val *found = NULL, *rows = mf(ids->preview, "decisions");
    for (size_t i = 0; i < yyjson_arr_size(rows); i++) {
        yyjson_val *row = yyjson_arr_get(rows, i);
        if (!mis(mf(row, "material_use_id"), material) || !mis(mf(mf(row, "mapping_rule_revision"), "id"), rule)) continue;
        if (found) return bc_error(error, BC_INVALID_INPUT, "MAPPING_PREVIEW_AMBIGUOUS", "decisions", "Preview repeats a material and rule pair");
        found = row;
    }
    if (!found) return bc_error(error, BC_CONFLICT, "MAPPING_PREVIEW_STALE", "decisions", "Original preview identity is absent");
    (void)snprintf(out, 37, "%s", ms(mf(found, "id"))); return BC_OK;
}
static bool compatible(yyjson_val *row) {
    yyjson_val *conditions = mf(row, "condition_results");
    if (!mis(mf(row, "decision"), "candidate") || !yyjson_arr_size(conditions)) return false;
    for (size_t i = 0; i < yyjson_arr_size(conditions); i++)
        if (!mis(mf(yyjson_arr_get(conditions, i), "status"), "compatible")) return false;
    return true;
}
static yyjson_mut_val *accepted_decision(Map *m, yyjson_val *row, yyjson_val *command, char review_id[37]) {
    yyjson_val *material = mresolve(m, "MaterialUseRevision", mf(row, "material_use_id"));
    yyjson_val *rule = mresolve(m, "MappingRule", mf(row, "mapping_rule_revision"));
    yyjson_val *accepted_rule = midentity_accepted_rule(m, rule);
    char id[37] = {0};
    (void)publication_id(m, "MappingDecision", material, rule, id);
    (void)publication_id(m, "ReviewDecision", material, rule, review_id);
    if (m->status == BC_OK && (mis(mf(row, "id"), id) || !strcmp(id, review_id)))
        (void)mfail(m, BC_INVALID_INPUT, "MAPPING_IMMUTABLE_ID_REUSED", "id", "Acceptance requires new distinct immutable decision and review identities");
    yyjson_mut_val *result = metadata(m, id);
    const char *copy[] = {"material_use_id", "product_revision", "mapping_rule_revision", "condition_results"};
    for (size_t i = 0; i < sizeof(copy) / sizeof(copy[0]); i++) (void)mput(m, result, copy[i], mcopy(m, mf(row, copy[i])));
    if (m->identity_request) (void)mput(m, result, "mapping_rule_revision", mpin(m, accepted_rule));
    (void)mstring(m, result, "decision", "accepted");
    (void)mput(m, result, "reason", mcopy(m, mf(command, "reason")));
    (void)mstring(m, result, "review_decision_id", review_id);
    (void)mseal(m, result, "record", "content_hash"); return result;
}
static yyjson_mut_val *accepted_review(Map *m, yyjson_val *subject, const char *id, yyjson_val *command) {
    BcJson dependencies = {0};
    if (m->status == BC_OK)
        m->status = bc_scenario_review_context_dependencies(m->review_context, "MappingDecision", subject,
                      &dependencies, m->error);
    yyjson_mut_val *result = metadata(m, id), *paths = marr(m), *ids = marr(m);
    const char *fields[] = {"/product_revision", "/mapping_rule_revision", "/condition_results", "/decision"};
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
        (void)mappend(m, paths, m->status == BC_OK ? yyjson_mut_strcpy(m->doc, fields[i]) : NULL);
    yyjson_val *hashes = yyjson_doc_get_root(dependencies.doc);
    for (size_t i = 0; i < m->count && mstep(m); i++) {
        MapRecord *record = &m->records[i];
        if (strcmp(record->kind, "Evidence") || !mcontains(hashes, mf(record->value, "content_hash"))) continue;
        yyjson_val *proof = mresolve(m, "Evidence", mf(record->value, "id"));
        if (!mreviewed(m, "Evidence", proof, "evidence_anchor", "evidence_anchor"))
            (void)mfail(m, BC_CONFLICT, "MAPPING_EVIDENCE_NOT_REVIEWED", "evidence_ids", "Every exact mapping evidence dependency requires current anchor approval");
        (void)mappend(m, ids, mcopy(m, mf(proof, "id")));
    }
    if (m->status == BC_OK && !yyjson_mut_arr_size(ids))
        (void)mfail(m, BC_CONFLICT, "MAPPING_REVIEW_EVIDENCE_REQUIRED", "evidence_ids", "Mapping acceptance must bind actual resolved evidence");
    (void)mput(m, result, "subject_id", mcopy(m, mf(subject, "id")));
    (void)mput(m, result, "subject_content_hash", mcopy(m, mf(subject, "content_hash")));
    (void)mput(m, result, "subject_revision", mpin(m, subject));
    (void)mput(m, result, "interpreted_value_hash", mcopy(m, mf(subject, "content_hash")));
    (void)mstring(m, result, "decision", "accepted");
    (void)mput(m, result, "field_paths", paths);
    (void)mput(m, result, "reason", mcopy(m, mf(command, "reason")));
    (void)mput(m, result, "evidence_ids", ids);
    (void)mstring(m, result, "reviewer_id", m->metadata->created_by);
    (void)mstring(m, result, "reviewed_at", m->metadata->checked_at ? m->metadata->checked_at : m->metadata->created_at);
    (void)mput(m, result, "dependency_hashes", mcopy(m, hashes));
    (void)mstring(m, result, "approval_scope", "mapping");
    (void)mstring(m, result, "subject_type", "mapping_decision");
    bc_json_free(&dependencies); return result;
}
BcStatus bc_mapping_commit(BcAllocator *allocator, BcSchemaRegistry *schemas,
                           const BcScenarioSources *sources, yyjson_val *original_request,
                           yyjson_val *preview, yyjson_val *command,
                           const BcMappingMetadata *publication, const BcMappingLimits *limits,
                           BcMappingPublication *out, BcError *error) {
    if (!out) return bc_error(error, BC_INVALID_INPUT, "MAPPING_ARGUMENT", "", "Output is required");
    *out = (BcMappingPublication){0}; Map m = {0}; BcJson repeated = {0};
    BcStatus status = mbegin(&m, allocator, schemas, sources, publication, limits, error);
    m.status = status;
    if (m.status == BC_OK) midentity_prepare(&m, original_request, preview);
    if (status == BC_OK) m.status = bc_schema_validate(schemas, "base", "MappingPreview", preview, error);
    if (m.status == BC_OK) m.status = bc_schema_validate(schemas, "base", "MappingCommitRequest", command, error);
    if (m.status == BC_OK && (!meq(mf(command, "preview_hash"), mf(preview, "preview_hash")) ||
        !meq(mf(preview, "workspace_id"), mf(sources->project_revision, "workspace_id")) ||
        !meq(mf(preview, "project_id"), mf(sources->project_revision, "project_id")) ||
        !meq(mf(mf(preview, "project_revision"), "id"), mf(sources->project_revision, "id")) ||
        !meq(mf(mf(preview, "project_revision"), "content_hash"), mf(sources->project_revision, "content_hash"))))
        (void)mfail(&m, BC_CONFLICT, "MAPPING_PREVIEW_STALE", "preview_hash", "Preview must bind the exact current project revision and request hash");
    const char *checked = publication ? (publication->checked_at ? publication->checked_at : publication->created_at) : NULL;
    if (m.status == BC_OK) {
        yyjson_mut_val *time = yyjson_mut_strcpy(m.doc, checked);
        BcJson time_json = {0}; (void)mfreeze(&m, time, &time_json);
        if (m.status == BC_OK) m.status = bc_schema_validate(schemas, "base", "UtcTimestamp", yyjson_doc_get_root(time_json.doc), error);
        bc_json_free(&time_json);
    }
    if (m.status == BC_OK && !mtime_after(ms(mf(preview, "expires_at")), checked))
        (void)mfail(&m, BC_CONFLICT, "MAPPING_PREVIEW_EXPIRED", "expires_at", "Expired previews require a fresh preparation");
    if (m.status == BC_OK && !yyjson_get_bool(mf(preview, "committable")))
        (void)mfail(&m, BC_CONFLICT, "MAPPING_PREVIEW_BLOCKED", "committable", "Preview has no compatible decision eligible for acceptance");
    char actual_hash[65] = {0};
    if (m.status == BC_OK) m.status = bc_canonical_digest(allocator, BC_CANONICAL_BASE, preview, "preview", actual_hash, error);
    if (m.status == BC_OK && !mis(mf(preview, "preview_hash"), actual_hash))
        (void)mfail(&m, BC_INVALID_INPUT, "MAPPING_PREVIEW_HASH", "preview_hash", "Preview contents do not match their immutable hash");
    if (m.status == BC_OK) {
        OriginalIdentities identities = {preview};
        BcMappingMetadata replay = {ms(mf(preview, "id")), ms(mf(preview, "created_at")),
            ms(mf(preview, "created_by")), ms(mf(preview, "expires_at")), checked, original_id, &identities, publication->epd_source_sets};
        m.status = bc_mapping_preview(allocator, schemas, sources, original_request, &replay, limits, &repeated, error);
        if (m.status == BC_OK && !meq(mf(yyjson_doc_get_root(repeated.doc), "preview_hash"), mf(preview, "preview_hash")))
            (void)mfail(&m, BC_CONFLICT, "MAPPING_PREVIEW_STALE", "preview_hash", "Exact source re-evaluation no longer matches the prepared preview");
    }
    midentity_accept_rules(&m, preview, command);
    m.decisions = marr(&m); m.issues = marr(&m); yyjson_mut_val *reviews = marr(&m);
    yyjson_val *selection = mf(command, "accepted_decision_ids"), *rows = mf(preview, "decisions");
    for (size_t i = 0; i < yyjson_arr_size(selection) && mstep(&m); i++) {
        yyjson_val *row = NULL;
        for (size_t j = 0; j < yyjson_arr_size(rows) && mstep(&m); j++) {
            yyjson_val *candidate = yyjson_arr_get(rows, j);
            if (!meq(mf(candidate, "id"), yyjson_arr_get(selection, i))) continue;
            if (row) { (void)mfail(&m, BC_INVALID_INPUT, "MAPPING_PREVIEW_AMBIGUOUS", "decisions", "Preview decision identity is repeated"); break; }
            row = candidate;
        }
        if (m.status == BC_OK && (!row || !compatible(row)))
            (void)mfail(&m, BC_CONFLICT, "MAPPING_DECISION_BLOCKED", "accepted_decision_ids", "Only explicitly selected compatible candidate decisions may be accepted");
        if (m.status != BC_OK) break;
        char review_id[37] = {0};
        yyjson_mut_val *accepted = accepted_decision(&m, row, command, review_id);
        BcJson subject = {0}; (void)checked_freeze(&m, accepted, "MappingDecision", &subject);
        yyjson_mut_val *review = accepted_review(&m, yyjson_doc_get_root(subject.doc), review_id, command);
        BcJson proof = {0}; (void)checked_freeze(&m, review, "ReviewDecision", &proof);
        (void)mappend(&m, m.decisions, accepted); (void)mappend(&m, reviews, review);
        bc_json_free(&subject); bc_json_free(&proof);
    }
    if (m.status == BC_OK) (void)checked_freeze(&m, preview_record(&m, false), "MappingPreview", &out->preview);
    if (m.status == BC_OK) (void)mfreeze(&m, reviews, &out->reviews);
    if (m.status == BC_OK) { out->rules = m.accepted_rules; m.accepted_rules = (BcJson){0}; }
    status = m.status; bc_json_free(&repeated); mfree(&m);
    if (status != BC_OK) bc_mapping_publication_free(out);
    return status;
}
