#include "internal.h"

BcMappingLimits bc_mapping_limits(void) { return (BcMappingLimits){100000, 10000, 2000000, NULL, NULL}; }
void bc_mapping_publication_free(BcMappingPublication *p) {
    if (p) { bc_json_free(&p->preview); bc_json_free(&p->reviews); bc_json_free(&p->rules); memset(p, 0, sizeof(*p)); }
}
BcStatus mfreeze(Map *m, yyjson_mut_val *root, BcJson *out) {
    *out = (BcJson){0};
    if (m->status != BC_OK) return m->status;
    yyjson_mut_doc_set_root(m->doc, root);
    yyjson_alc allocator = malc(m->allocator);
    size_t n = 0;
    char *bytes = yyjson_mut_write_opts(m->doc, 0, &allocator, &n, NULL);
    if (!bytes) { moom(m); return m->status; }
    BcJsonLimits limits = bc_json_limits(); limits.max_bytes = 64u * 1024u * 1024u; limits.max_nodes = 2000000;
    BcStatus status = bc_json_parse(m->allocator, bytes, n, &limits, out, m->error);
    bc_free(m->allocator, bytes);
    if (status != BC_OK) m->status = status;
    return m->status;
}
BcStatus mseal(Map *m, yyjson_mut_val *root, const char *kind, const char *member) {
    BcJson frozen = {0}; char hash[65];
    BcStatus status = mfreeze(m, root, &frozen);
    if (status == BC_OK) status = bc_canonical_digest(m->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(frozen.doc), kind, hash, m->error);
    if (status != BC_OK) m->status = status;
    else (void)mstring(m, root, member, hash);
    bc_json_free(&frozen); return m->status;
}
static size_t key_hash(const char *kind, const char *id, size_t mask) {
    uint64_t hash = UINT64_C(14695981039346656037);
    const char *parts[] = {kind, id};
    for (size_t i = 0; i < 2; i++) {
        for (const unsigned char *p = (const unsigned char *)parts[i]; *p; p++) hash = (hash ^ *p) * UINT64_C(1099511628211);
        hash = (hash ^ 255u) * UINT64_C(1099511628211);
    }
    return (size_t)(hash & (uint64_t)mask);
}
static MapRecord *lookup(Map *m, const char *kind, const char *id, size_t *slot) {
    if (!m->index || !kind || !id) return NULL;
    size_t index = key_hash(kind, id, m->index_size - 1);
    for (size_t i = 0; i < m->index_size && mstep(m); i++, index = (index + 1) & (m->index_size - 1)) {
        if (!m->index[index]) { if (slot) *slot = index; return NULL; }
        MapRecord *record = &m->records[m->index[index] - 1];
        if (!strcmp(record->kind, kind) && mis(mf(record->value, "id"), id)) { if (slot) *slot = index; return record; }
    }
    (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_INDEX_LIMIT", "", "Mapping source index exceeded its bound"); return NULL;
}
MapRecord *mrecord(Map *m, const char *kind, const char *id) {
    MapRecord *record = lookup(m, kind, id, NULL);
    if (record && m->source_trace) record->source_used = true;
    return record;
}
void minsert(Map *m, const char *kind, yyjson_val *value) {
    if (!mstep(m)) return;
    yyjson_val *id = mf(value, "id");
    if (!kind || !yyjson_is_obj(value) || !yyjson_is_str(id) || yyjson_get_len(id) != 36 || strlen(ms(id)) != 36) {
        (void)mfail(m, BC_INVALID_INPUT, "MAPPING_SOURCE_IDENTITY", "records", "Each typed source requires an exact immutable identity"); return;
    }
    size_t slot = 0;
    MapRecord *existing = lookup(m, kind, ms(id), &slot);
    if (existing) {
        if (!meq(existing->value, value)) (void)mfail(m, BC_INVALID_INPUT, "MAPPING_SOURCE_AMBIGUOUS", kind, "An immutable identity has different source contents");
        return;
    }
    if (m->status != BC_OK) return;
    if (m->count >= m->capacity) { (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_RECORD_LIMIT", "records", "Source collection exceeds its record bound"); return; }
    m->records[m->count] = (MapRecord){.kind = kind, .value = value}; m->index[slot] = ++m->count;
}
yyjson_val *mresolve(Map *m, const char *kind, yyjson_val *pin) {
    if (!mstep(m)) return NULL;
    yyjson_val *id = yyjson_is_obj(pin) ? mf(pin, "id") : pin;
    MapRecord *record = yyjson_is_str(id) ? lookup(m, kind, ms(id), NULL) : NULL;
    if (!record && m->status == BC_OK) (void)mfail(m, BC_INVALID_INPUT, "MAPPING_SOURCE_MISSING", kind, "The exact selected dependency is unavailable");
    if (!record || m->status != BC_OK) return NULL;
    if (!record->sealed) {
        m->status = bc_schema_validate(m->schemas, "base", kind, record->value, m->error);
        if (m->status == BC_OK && !meq(mf(record->value, "workspace_id"), mf(m->sources->project_revision, "workspace_id")))
            (void)mfail(m, BC_INVALID_INPUT, "MAPPING_SOURCE_SCOPE", kind, "Source workspace differs from the current project");
        yyjson_val *hash = mf(record->value, "content_hash");
        if (m->status == BC_OK && hash) {
            char digest[65]; m->status = bc_canonical_digest(m->allocator, BC_CANONICAL_BASE, record->value, "record", digest, m->error);
            if (m->status == BC_OK && !mis(hash, digest)) (void)mfail(m, BC_INVALID_INPUT, "MAPPING_SOURCE_HASH", kind, "Source contents do not match their immutable digest");
        }
        record->sealed = m->status == BC_OK;
    }
    if (m->status == BC_OK && yyjson_is_obj(pin) && (!meq(mf(pin, "id"), mf(record->value, "id")) || !meq(mf(pin, "content_hash"), mf(record->value, "content_hash"))))
        (void)mfail(m, BC_INVALID_INPUT, "MAPPING_SOURCE_PIN", kind, "Selected revision pin does not match the exact source");
    if (m->status == BC_OK && m->source_trace) record->source_used = true;
    return m->status == BC_OK ? record->value : NULL;
}
static int source_entry_order(const void *left, const void *right) {
    const MapSourceEntry *a = left, *b = right;
    int order = strcmp(a->key, b->key);
    if (!order) order = strcmp(a->record->kind, b->record->kind);
    if (!order) order = strcmp(ms(mf(a->record->value, "id")), ms(mf(b->record->value, "id")));
    return order;
}
static size_t source_first(MapSourceEntry *entries, size_t count, const char *key) {
    size_t left = 0, right = count;
    while (left < right) {
        size_t middle = left + (right - left) / 2;
        if (strcmp(entries[middle].key, key) < 0) left = middle + 1;
        else right = middle;
    }
    return left;
}
void msource_begin(Map *m) {
    size_t bytes = 0;
    if (m->status != BC_OK) return;
    if (!bc_size_multiply(m->count, sizeof(MapSourceEntry), &bytes)) {
        (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_SOURCE_SIZE", "records", "Source tracing index size overflow"); return;
    }
    m->source_hashes = bc_alloc(m->allocator, bytes ? bytes : 1);
    m->source_quantities = bc_alloc(m->allocator, bytes ? bytes : 1);
    if (!m->source_hashes || !m->source_quantities) { moom(m); return; }
    for (size_t i = 0; i < m->count && mstep(m); i++) {
        MapRecord *record = &m->records[i];
        yyjson_val *hash = mf(record->value, "content_hash");
        if (yyjson_is_str(hash)) m->source_hashes[m->source_hash_count++] = (MapSourceEntry){ms(hash), record};
        if (!strcmp(record->kind, "QuantitySelection"))
            m->source_quantities[m->source_quantity_count++] = (MapSourceEntry){ms(mf(record->value, "material_use_id")), record};
    }
    if (m->status == BC_OK) {
        qsort(m->source_hashes, m->source_hash_count, sizeof(MapSourceEntry), source_entry_order);
        qsort(m->source_quantities, m->source_quantity_count, sizeof(MapSourceEntry), source_entry_order);
        m->source_trace = true;
    }
}
void msource_hashes(Map *m, yyjson_val *hashes) {
    if (!m->source_trace || m->status != BC_OK) return;
    yyjson_arr_iter it = yyjson_arr_iter_with(hashes); yyjson_val *hash;
    while ((hash = yyjson_arr_iter_next(&it)) && mstep(m)) {
        const char *key = ms(hash);
        for (size_t i = source_first(m->source_hashes, m->source_hash_count, key);
             i < m->source_hash_count && !strcmp(m->source_hashes[i].key, key) && mstep(m); i++) {
            MapRecord *record = m->source_hashes[i].record;
            record->source_used = true;
            if (!strcmp(record->kind, "Evidence") && record->approval)
                (void)mresolve(m, "ReviewDecision", mf(record->approval, "id"));
        }
    }
}
yyjson_val *msource_quantity(Map *m, yyjson_val *material) {
    const char *key = ms(mf(material, "id")); yyjson_val *selected = NULL;
    for (size_t i = source_first(m->source_quantities, m->source_quantity_count, key);
         i < m->source_quantity_count && !strcmp(m->source_quantities[i].key, key) && mstep(m); i++) {
        MapRecord *record = m->source_quantities[i].record;
        if (selected && !meq(selected, record->value)) {
            (void)mfail(m, BC_INVALID_INPUT, "MAPPING_QUANTITY_AMBIGUOUS", "QuantitySelection", "Only one effective exact quantity selection is allowed for a material"); return NULL;
        }
        selected = mresolve(m, "QuantitySelection", mf(record->value, "id"));
    }
    return mresolve(m, "QuantityObservation", selected ? mf(selected, "quantity_observation_id") : mf(material, "quantity_observation_id"));
}
BcStatus msource_finish(Map *m, BcJson *out) {
    yyjson_mut_val *root = mobj(m), *records = marr(m), *witnesses = marr(m);
    (void)mstring(m, root, "version", "mapping-source-closure-v1");
    for (size_t i = 0; i < m->sources->record_count && mstep(m); i++) {
        const BcScenarioRecord *source = &m->sources->records[i];
        MapRecord *record = lookup(m, source->definition, ms(mf(source->value, "id")), NULL);
        if (!record || !record->source_used || !meq(source->value, record->value)) continue;
        yyjson_mut_val *row = mobj(m);
        (void)mstring(m, row, "definition", source->definition);
        (void)mput(m, row, "record", mcopy(m, source->value));
        (void)mappend(m, records, row);
        bool quantity = !strcmp(source->definition, "MaterialUseRevision");
        bool factors = !strcmp(source->definition, "ProductRevision");
        if (!quantity && !factors) continue;
        yyjson_mut_val *witness = mobj(m), *pins = marr(m);
        (void)mstring(m, witness, "kind", quantity ? "quantity_selection_candidates" : "product_factor_candidates");
        (void)mput(m, witness, "subject_revision", mpin(m, source->value));
        if (quantity) {
            const char *key = ms(mf(source->value, "id"));
            for (size_t j = source_first(m->source_quantities, m->source_quantity_count, key);
                 j < m->source_quantity_count && !strcmp(m->source_quantities[j].key, key) && mstep(m); j++)
                (void)mappend(m, pins, mpin(m, m->source_quantities[j].record->value));
        } else {
            for (size_t j = 0; j < m->count && mstep(m); j++) {
                MapRecord *candidate = &m->records[j];
                if (!strcmp(candidate->kind, "ImpactObservation") && meq(mf(candidate->value, "product_variant_id"), mf(source->value, "product_variant_id")))
                    (void)mappend(m, pins, mpin(m, candidate->value));
            }
        }
        (void)mput(m, witness, "record_revisions", pins);
        (void)mappend(m, witnesses, witness);
    }
    (void)mput(m, root, "records", records);
    (void)mput(m, root, "membership_witnesses", witnesses);
    return mfreeze(m, root, out);
}
yyjson_mut_val *mpin(Map *m, yyjson_val *record) {
    yyjson_mut_val *pin = mobj(m); (void)mput(m, pin, "id", mcopy(m, mf(record, "id"))); (void)mput(m, pin, "content_hash", mcopy(m, mf(record, "content_hash"))); return pin;
}
bool mcontains(yyjson_val *array, yyjson_val *value) {
    for (size_t i = 0; i < yyjson_arr_size(array); i++) if (meq(yyjson_arr_get(array, i), value)) return true;
    return false;
}
static void evidence_ids(Map *m, yyjson_mut_val *out, yyjson_val *source) {
    for (size_t i = 0; i < yyjson_arr_size(source) && mstep(m); i++) {
        yyjson_val *id = yyjson_arr_get(source, i); bool found = false;
        for (size_t j = 0; j < yyjson_mut_arr_size(out) && mstep(m); j++) {
            yyjson_mut_val *v = yyjson_mut_arr_get(out, j);
            if (yyjson_mut_get_len(v) == yyjson_get_len(id) && !memcmp(yyjson_mut_get_str(v), ms(id), yyjson_get_len(id))) { found = true; break; }
        }
        if (!found) (void)mappend(m, out, mcopy(m, id));
    }
}
void mcollect_evidence(Map *m, yyjson_mut_val *out, yyjson_val *source, size_t depth) {
    if (!source || !mstep(m)) return;
    if (depth > 64) { (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_EVIDENCE_DEPTH", "", "Nested evidence exceeds its depth bound"); return; }
    if (yyjson_is_obj(source)) {
        evidence_ids(m, out, mf(source, "evidence_ids"));
        yyjson_obj_iter it = yyjson_obj_iter_with(source); yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&it))) mcollect_evidence(m, out, yyjson_obj_iter_get_val(key), depth + 1);
    } else if (yyjson_is_arr(source)) {
        for (size_t i = 0; i < yyjson_arr_size(source) && mstep(m); i++) mcollect_evidence(m, out, yyjson_arr_get(source, i), depth + 1);
    }
}
yyjson_mut_val *mcondition(Map *m, const char *id, const char *status, const char *reason, yyjson_val *first, yyjson_val *second) {
    yyjson_mut_val *result = mobj(m), *evidence = marr(m);
    (void)mstring(m, result, "requirement_id", id); (void)mstring(m, result, "status", status); (void)mstring(m, result, "reason", reason);
    evidence_ids(m, evidence, first); evidence_ids(m, evidence, second); (void)mput(m, result, "evidence_ids", evidence); return result;
}
bool mreviewed(Map *m, const char *kind, yyjson_val *subject, const char *type, const char *scope) {
    if (!subject || !mstep(m)) return false;
    MapRecord *source = lookup(m, kind, ms(mf(subject, "id")), NULL);
    if (source && source->review) return source->review > 0;
    if (source && source->approval_ambiguous) { (void)mfail(m, BC_INVALID_INPUT, "MAPPING_REVIEW_AMBIGUOUS", kind, "Only one current exact review per subject and scope is allowed"); return false; }
    yyjson_val *review = source && source->approval ? mresolve(m, "ReviewDecision", mf(source->approval, "id")) : NULL;
    if (review && (!mis(mf(review, "subject_type"), type) || !mis(mf(review, "approval_scope"), scope))) review = NULL;
    bool valid = review && mis(mf(review, "decision"), "accepted") && meq(mf(review, "subject_content_hash"), mf(subject, "content_hash")) && meq(mf(mf(review, "subject_revision"), "id"), mf(subject, "id")) && meq(mf(mf(review, "subject_revision"), "content_hash"), mf(subject, "content_hash")) && meq(mf(review, "interpreted_value_hash"), mf(subject, "content_hash"));
    BcJson dependencies = {0};
    if (valid && m->status == BC_OK) {
        m->status = bc_scenario_review_context_dependencies(m->review_context, kind, subject, &dependencies, m->error);
        yyjson_val *expected = yyjson_doc_get_root(dependencies.doc), *given = mf(review, "dependency_hashes");
        msource_hashes(m, expected);
        valid = m->status == BC_OK && yyjson_arr_size(expected) == yyjson_arr_size(given);
        for (size_t i = 0; valid && i < yyjson_arr_size(expected) && mstep(m); i++) valid = mcontains(given, yyjson_arr_get(expected, i));
        if (valid && strcmp(kind, "Evidence") && m->source_trace) {
            yyjson_arr_iter expected_it = yyjson_arr_iter_with(expected); yyjson_val *expected_hash;
            while (valid && (expected_hash = yyjson_arr_iter_next(&expected_it)) && mstep(m)) {
                const char *key = ms(expected_hash);
                for (size_t i = source_first(m->source_hashes, m->source_hash_count, key);
                     valid && i < m->source_hash_count && !strcmp(m->source_hashes[i].key, key) && mstep(m); i++) {
                    MapRecord *item = m->source_hashes[i].record;
                    if (!strcmp(item->kind, "Evidence")) valid = mreviewed(m, "Evidence", mresolve(m, "Evidence", mf(item->value, "id")), "evidence_anchor", "evidence_anchor");
                }
            }
        } else if (valid && strcmp(kind, "Evidence")) for (size_t i = 0; valid && i < m->count && mstep(m); i++) {
            MapRecord *item = &m->records[i];
            if (!strcmp(item->kind, "Evidence") && mcontains(expected, mf(item->value, "content_hash"))) valid = mreviewed(m, "Evidence", mresolve(m, "Evidence", mf(item->value, "id")), "evidence_anchor", "evidence_anchor");
        }
    }
    bc_json_free(&dependencies);
    if (source && m->status == BC_OK) source->review = valid ? 1 : -1;
    return valid && m->status == BC_OK;
}
bool mtime_after(const char *left, const char *right) {
    if (!left || !right || strlen(left) < 20 || strlen(right) < 20 || left[strlen(left) - 1] != 'Z' || right[strlen(right) - 1] != 'Z') return false;
    int prefix = memcmp(left, right, 19); if (prefix) return prefix > 0;
    size_t a = left[19] == '.' ? strlen(left) - 21 : 0, b = right[19] == '.' ? strlen(right) - 21 : 0;
    for (size_t i = 0; i < (a > b ? a : b); i++) {
        char x = i < a ? left[20 + i] : '0', y = i < b ? right[20 + i] : '0';
        if (x != y) return x > y;
    }
    return false;
}
static BcStatus categorical_step(void *context) {
    Map *m = context;
    (void)mstep(m);
    return m->status;
}
BcStatus mbegin(Map *m, BcAllocator *a, BcSchemaRegistry *schemas, const BcScenarioSources *sources, const BcMappingMetadata *metadata, const BcMappingLimits *limits, BcError *error) {
    if (!m || !a || !schemas || !sources || !metadata || !metadata->preview_id || !metadata->created_at || !metadata->created_by || !metadata->expires_at || !metadata->record_id || (!sources->records && sources->record_count)) return bc_error(error, BC_INVALID_INPUT, "MAPPING_ARGUMENT", "", "Exact typed sources and publication metadata are required");
    *m = (Map){.allocator = a, .schemas = schemas, .sources = sources, .metadata = metadata, .limits = limits ? *limits : bc_mapping_limits(), .error = error};
    if (sources->record_count > m->limits.max_records || sources->record_count > SIZE_MAX - 2) return mfail(m, BC_RESOURCE_LIMIT, "MAPPING_RECORD_LIMIT", "records", "Mapping source collection exceeds its bound");
    size_t extra = 0;
    if (!bc_size_multiply(m->limits.max_decisions, 2, &extra) || extra > SIZE_MAX - sources->record_count - 2)
        return mfail(m, BC_RESOURCE_LIMIT, "MAPPING_SIZE_OVERFLOW", "", "Generated identity rule capacity overflow");
    m->capacity = sources->record_count + 2 + extra; m->index_size = 8;
    if (m->capacity > SIZE_MAX / 2) return mfail(m, BC_RESOURCE_LIMIT, "MAPPING_SIZE_OVERFLOW", "", "Mapping source index size overflow");
    while (m->index_size < m->capacity * 2) { if (m->index_size > SIZE_MAX / 2) return mfail(m, BC_RESOURCE_LIMIT, "MAPPING_SIZE_OVERFLOW", "", "Mapping source index size overflow"); m->index_size *= 2; }
    size_t bytes = 0;
    if (!bc_size_multiply(m->capacity, sizeof(*m->records), &bytes)) return mfail(m, BC_RESOURCE_LIMIT, "MAPPING_SIZE_OVERFLOW", "", "Mapping source size overflow");
    m->records = bc_alloc(a, bytes); size_t index_bytes = 0;
    if (!bc_size_multiply(m->index_size, sizeof(*m->index), &index_bytes)) return mfail(m, BC_RESOURCE_LIMIT, "MAPPING_SIZE_OVERFLOW", "", "Mapping index size overflow");
    m->index = bc_alloc(a, index_bytes); if (!m->records || !m->index) { moom(m); return m->status; } memset(m->index, 0, index_bytes);
    yyjson_alc allocator = malc(a); m->doc = yyjson_mut_doc_new(&allocator); if (!m->doc) { moom(m); return m->status; }
    const char *times[] = {metadata->created_at, metadata->expires_at, metadata->checked_at ? metadata->checked_at : metadata->created_at};
    for (size_t i = 0; i < 3 && m->status == BC_OK; i++) {
        yyjson_mut_val *time = yyjson_mut_strcpy(m->doc, times[i]);
        if (!time) { moom(m); break; }
        BcJson parsed = {0}; (void)mfreeze(m, time, &parsed);
        if (m->status == BC_OK) m->status = bc_schema_validate(schemas, "base", "UtcTimestamp", yyjson_doc_get_root(parsed.doc), error);
        bc_json_free(&parsed);
    }
    if (m->status == BC_OK && (!mtime_after(metadata->expires_at, metadata->created_at) || !mtime_after(metadata->expires_at, times[2])))
        (void)mfail(m, BC_CONFLICT, "MAPPING_PREVIEW_EXPIRED", "expires_at", "Preparation and acceptance require an unexpired publication window");
    if (m->status == BC_OK) m->status = bc_schema_validate(schemas, "base", "Project", sources->project_revision, error);
    if (m->status == BC_OK) m->status = bc_schema_validate_ex(schemas, "base", "ScenarioRevision", sources->scenario_revision, BC_CALCULATION_PRIVATE_SCHEMA_STEPS, error);
    if (m->status == BC_OK && (!meq(mf(sources->project_revision, "project_id"), mf(sources->scenario_revision, "project_id")) || !meq(mf(sources->project_revision, "workspace_id"), mf(sources->scenario_revision, "workspace_id")))) (void)mfail(m, BC_INVALID_INPUT, "MAPPING_SCENARIO_SCOPE", "scenario_revision_id", "Scenario and current project must share exact workspace and project identities");
    const char *kinds[] = {"Project", "ScenarioRevision"}; yyjson_val *roots[] = {sources->project_revision, sources->scenario_revision};
    for (size_t i = 0; i < 2 && m->status == BC_OK; i++) {
        char hash[65];
        /* ScenarioRevision is a generated immutable source, already admitted
         * with the private schema policy above; its complete DAG may exceed
         * the public canonical-output bound. Project keeps its default. */
        m->status = i == 1
            ? bc_canonical_digest_ex(a, BC_CANONICAL_BASE, roots[i], "record",
                BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, error)
            : bc_canonical_digest(a, BC_CANONICAL_BASE, roots[i], "record", hash, error);
        if (m->status == BC_OK && !mis(mf(roots[i], "content_hash"), hash)) (void)mfail(m, BC_INVALID_INPUT, "MAPPING_SOURCE_HASH", kinds[i], "Selected root contents do not match their immutable digest");
    }
    if (m->status == BC_OK && (yyjson_arr_size(mf(sources->scenario_revision, "changes")) ||
        yyjson_is_obj(mf(sources->scenario_revision, "parent_revision")))) {
        BcScenarioMetadata selected = {metadata->preview_id, metadata->created_at, metadata->created_by,
                                       "exact-mapping-source-closure-v1"};
        BcScenarioLimits selected_limits = bc_scenario_limits();
        selected_limits.max_records = m->limits.max_records;
        selected_limits.max_reference_checks = m->limits.max_reference_checks;
        selected_limits.cancelled = m->limits.cancelled;
        selected_limits.cancellation_context = m->limits.cancellation_context;
        m->status = bc_scenario_describe_base(a, schemas, sources, &selected, &selected_limits, &m->effective, error);
    }
    for (size_t i = 0; i < sources->record_count && mstep(m); i++)
        if (meffective_record(m, sources->records[i].definition, sources->records[i].value))
            minsert(m, sources->records[i].definition, sources->records[i].value);
    minsert(m, "MethodologyProfileRevision", sources->methodology_profile);
    minsert(m, "ModuleRegistryRevision", mf(sources->methodology_profile, "module_registry"));
    yyjson_val *profile = mresolve(m, "MethodologyProfileRevision", mf(sources->project_revision, "methodology_profile_revision_id"));
    if (m->status == BC_OK && profile != sources->methodology_profile && !meq(profile, sources->methodology_profile)) (void)mfail(m, BC_INVALID_INPUT, "MAPPING_PROFILE_PIN", "methodology_profile_revision_id", "The exact project methodology profile is required");
    if (m->status == BC_OK)
        m->status = bc_categorical_order_registry(sources->methodology_profile, &m->categorical,
                                                  categorical_step, m, error);
    const char *types[] = {"evidence_anchor", "quantity_observation", "impact_observation", "mapping_decision", "methodology_profile_revision"};
    const char *review_kinds[] = {"Evidence", "QuantityObservation", "ImpactObservation", "MappingDecision", "MethodologyProfileRevision"};
    const char *scopes[] = {"evidence_anchor", "quantity_value", "impact_value", "mapping", "methodology_profile"};
    for (size_t i = 0; i < m->count && mstep(m); i++) {
        MapRecord *r = &m->records[i];
        if (strcmp(r->kind, "ReviewDecision")) continue;
        for (size_t j = 0; j < 5 && mstep(m); j++) {
            if (!mis(mf(r->value, "subject_type"), types[j]) || !mis(mf(r->value, "approval_scope"), scopes[j])) continue;
            MapRecord *subject = lookup(m, review_kinds[j], ms(mf(r->value, "subject_id")), NULL);
            if (!subject) continue;
            if (subject->approval && !meq(subject->approval, r->value)) subject->approval_ambiguous = true;
            subject->approval = r->value;
        }
    }
    mrefresh_reviews(m);
    return m->status;
}
void mrefresh_reviews(Map *m) {
    if (m->status != BC_OK) return;
    size_t typed_bytes = 0;
    if (!bc_size_multiply(m->count, sizeof(*m->typed_records), &typed_bytes)) {
        (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_SIZE_OVERFLOW", "", "Mapping typed source size overflow"); return;
    }
    bc_scenario_review_context_free(m->review_context); m->review_context = NULL;
    bc_free(m->allocator, m->typed_records); m->typed_records = NULL;
    m->typed_records = bc_alloc(m->allocator, typed_bytes ? typed_bytes : 1);
    if (!m->typed_records) { moom(m); return; }
    for (size_t i = 0; i < m->count; i++) m->typed_records[i] = (BcScenarioRecord){m->records[i].kind, m->records[i].value};
    BcScenarioLimits review_limits = bc_scenario_limits();
    review_limits.max_records = m->limits.max_records + (m->limits.max_records <= SIZE_MAX - 2 ? 2 : 0);
    review_limits.max_reference_checks = m->limits.max_reference_checks;
    review_limits.cancelled = m->limits.cancelled;
    review_limits.cancellation_context = m->limits.cancellation_context;
    if (m->status == BC_OK)
        m->status = bc_scenario_review_context_create(m->allocator, m->schemas, m->typed_records, m->count,
                         m->sources->source_artifacts, &review_limits, &m->review_context, m->error);
}
void mfree(Map *m) {
    if (!m) return;
    bc_scenario_review_context_free(m->review_context);
    bc_json_free(&m->effective); bc_json_free(&m->identity_rules); bc_json_free(&m->accepted_rules);
    yyjson_mut_doc_free(m->doc); bc_free(m->allocator, m->records); bc_free(m->allocator, m->index); bc_free(m->allocator, m->typed_records); m->doc = NULL; m->records = NULL; m->index = NULL; m->typed_records = NULL;
    bc_free(m->allocator, m->source_hashes); bc_free(m->allocator, m->source_quantities);
}
