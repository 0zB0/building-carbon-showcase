#include "pg_internal.h"

typedef struct {
    char kind[101], hash[65];
    BcJson value;
} ReadRecord;
typedef struct {
    BcRecordRef ref;
    yyjson_val *value;
} ReadView;
typedef struct {
    BcJson binding;
    V2Candidate *candidate;
    yyjson_val *anchor, *witness;
} ReadBinding;
typedef struct {
    const char *subject, *scope, *review;
} ReadReview;
struct BcAverageV2ReadContext {
    V2Pg p;
    ReadRecord *records;
    size_t record_count;
    V2Plan *plans;
    size_t plan_count;
    V2Candidate *candidates;
    size_t candidate_count;
    ReadBinding *bindings;
    size_t binding_count;
    BcScenarioRecord *adoption_sources;
    BcJson artifacts;
    BcJson exact_artifacts;
    BcJson current_project;
    ReadView *views;
    size_t view_count;
    ReadReview *review_choices;
    size_t review_choice_count;
    char workspace[37], project[37], issuer[2049], subject[801], transaction[64];
    bool current_ready;
};
static int record_compare(const void *left, const void *right) {
    const ReadRecord *a = left, *b = right;
    int order = strcmp(a->kind, b->kind);
    return order ? order
                 : strcmp(as(af(yyjson_doc_get_root(a->value.doc), "id")),
                          as(af(yyjson_doc_get_root(b->value.doc), "id")));
}
static ReadRecord *record_lookup(BcAverageV2ReadContext *c, const char *kind, yyjson_val *pin) {
    const char *id = as(af(pin, "id"));
    size_t low = 0, high = c->record_count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        int order = strcmp(c->records[mid].kind, kind);
        if (!order)
            order = strcmp(as(af(yyjson_doc_get_root(c->records[mid].value.doc), "id")), id);
        if (order < 0)
            low = mid + 1;
        else
            high = mid;
    }
    if (low == c->record_count || strcmp(c->records[low].kind, kind) ||
        !ai(af(yyjson_doc_get_root(c->records[low].value.doc), "id"), id) ||
        !ai(af(pin, "content_hash"), c->records[low].hash))
        return NULL;
    return &c->records[low];
}
static BcStatus records_load(BcAverageV2ReadContext *c, yyjson_val *pins) {
    V2Pg *p = &c->p;
    BcString raw = {0};
    BcStatus status = bc_canonical_encode(p->allocator, BC_CANONICAL_JSON, pins, "", &raw, p->error);
    PGresult *rows = NULL;
    char byte_limit[32];
    (void)snprintf(byte_limit, sizeof(byte_limit), "%llu",
                   (unsigned long long)(p->record_bytes < p->limits.max_source_bytes
                                            ? p->limits.max_source_bytes - p->record_bytes
                                            : 0));
    if (status == BC_OK)
        status = v2pg_query(
            p,
            "WITH wanted AS MATERIALIZED(SELECT * FROM jsonb_to_recordset($3::jsonb) AS x(id "
            "uuid,content_hash text)), "
            "roots AS MATERIALIZED(SELECT r.* FROM wanted w JOIN carbon.records r ON r.workspace_id=$1::uuid "
            "AND r.project_id=$2::uuid AND r.namespace='base' AND r.kind=$4 AND r.id=w.id AND "
            "r.content_hash=w.content_hash), "
            "refs AS(SELECT namespace,kind,id,content_hash FROM roots UNION SELECT "
            "e.target_namespace,e.target_kind,e.target_id,e.target_hash "
            "FROM roots r JOIN carbon.record_edges e ON e.workspace_id=r.workspace_id AND "
            "e.project_id=r.project_id "
            "AND e.source_namespace=r.namespace AND e.source_kind=r.kind AND e.source_id=r.id AND "
            "e.source_hash=r.content_hash "
            "WHERE e.relation IN('source','native_proof')), measured AS MATERIALIZED( "
            "SELECT r.kind,r.id,r.content_hash,r.raw_bytes,sum(octet_length(r.raw_bytes)) OVER() AS "
            "total_bytes "
            "FROM refs x JOIN carbon.records r ON "
            "r.workspace_id=$1::uuid "
            "AND r.project_id=$2::uuid AND r.namespace=x.namespace AND r.kind=x.kind AND r.id=x.id AND "
            "r.content_hash=x.content_hash "
            "WHERE x.namespace='base') SELECT kind,content_hash,CASE WHEN total_bytes<=$5::bigint "
            "AND octet_length(raw_bytes)<=16777216 THEN raw_bytes ELSE NULL END FROM measured "
            "ORDER BY kind,id LIMIT 160001",
            5, (const char *[]){p->workspace, p->project, raw.data, BC_AVERAGE_V2_BINDING_KIND, byte_limit},
            &rows);
    bc_string_free(&raw);
    size_t count = status == BC_OK ? (size_t)PQntuples(rows) : 0, bytes = 0;
    if (status == BC_OK &&
        (count > p->limits.source.max_records || !bc_size_multiply(count, sizeof(*c->records), &bytes)))
        status = v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
    if (status == BC_OK) {
        c->records = bc_alloc(p->allocator, bytes ? bytes : 1);
        if (!c->records)
            status = v2pg_fail(p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
        else
            memset(c->records, 0, bytes);
    }
    for (size_t i = 0; i < count && status == BC_OK; ++i) {
        ReadRecord *record = &c->records[c->record_count++];
        const char *kind = PQgetvalue(rows, (int)i, 0), *expected = PQgetvalue(rows, (int)i, 1);
        if (strlen(kind) > 100 || PQgetisnull(rows, (int)i, 2) || PQgetlength(rows, (int)i, 2) > 16777216) {
            status = v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
            break;
        }
        (void)snprintf(record->kind, sizeof(record->kind), "%s", kind);
        status = v2pg_record_bytes(p, (size_t)PQgetlength(rows, (int)i, 2));
        if (status == BC_OK)
            status = bc_json_parse(p->allocator, PQgetvalue(rows, (int)i, 2),
                                   (size_t)PQgetlength(rows, (int)i, 2), NULL, &record->value, p->error);
        yyjson_val *value = yyjson_doc_get_root(record->value.doc);
        const char *definition = v2pg_definition(kind);
        if (status == BC_OK)
            status = bc_schema_validate_ex(p->schemas, definition ? "average_v2_rt" : "base",
                                           definition ? definition : kind, value,
                                           BC_CALCULATION_PRIVATE_SCHEMA_STEPS, p->error);
        if (status == BC_OK)
            status = bc_canonical_digest_ex(p->allocator, BC_CANONICAL_BASE, value, "record",
                                            BC_CALCULATION_PRIVATE_CANONICAL_BYTES, record->hash, p->error);
        if (status == BC_OK && (strcmp(record->hash, expected) ||
                                (af(value, "content_hash") && !ai(af(value, "content_hash"), record->hash)) ||
                                (af(value, "workspace_id") && !ai(af(value, "workspace_id"), p->workspace)) ||
                                (af(value, "project_id") && !ai(af(value, "project_id"), p->project))))
            status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_RECORD_INTEGRITY");
    }
    PQclear(rows);
    if (status == BC_OK)
        qsort(c->records, c->record_count, sizeof(*c->records), record_compare);
    return status;
}
static yyjson_val *plan_pin(V2Plan *plan) {
    return yyjson_doc_get_root(plan->index.doc);
}
static V2Plan *plan_find(BcAverageV2ReadContext *c, yyjson_val *pin) {
    size_t low = 0, high = c->plan_count;
    const char *id = as(af(pin, "id"));
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (strcmp(as(af(plan_pin(&c->plans[mid]), "id")), id) < 0)
            low = mid + 1;
        else
            high = mid;
    }
    if (low < c->plan_count && ap(pin, plan_pin(&c->plans[low])))
        return &c->plans[low];
    return NULL;
}
static V2Candidate *candidate_find(BcAverageV2ReadContext *c, yyjson_val *pin) {
    size_t low = 0, high = c->candidate_count;
    const char *id = as(af(pin, "id"));
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (strcmp(as(af(yyjson_doc_get_root(c->candidates[mid].candidate.doc), "id")), id) < 0)
            low = mid + 1;
        else
            high = mid;
    }
    if (low < c->candidate_count && ap(pin, yyjson_doc_get_root(c->candidates[low].candidate.doc)))
        return &c->candidates[low];
    return NULL;
}
static int pin_compare(const void *left, const void *right) {
    return strcmp(as(af(*(yyjson_val *const *)left, "id")), as(af(*(yyjson_val *const *)right, "id")));
}
static BcStatus groups_open(BcAverageV2ReadContext *c, yyjson_val *binding_pins) {
    size_t count = yyjson_arr_size(binding_pins), bytes = 0;
    if (!bc_size_multiply(count * 3, sizeof(yyjson_val *), &bytes))
        return v2pg_fail(&c->p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
    yyjson_val **storage = bc_alloc(c->p.allocator, bytes);
    if (!storage)
        return v2pg_fail(&c->p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    yyjson_val **roots = storage, **candidates = storage + count, **plans = storage + count * 2;
    yyjson_arr_iter it = yyjson_arr_iter_with(binding_pins);
    yyjson_val *pin;
    size_t used = 0;
    BcStatus status = BC_OK;
    while ((pin = yyjson_arr_iter_next(&it)) && status == BC_OK) {
        ReadRecord *row = record_lookup(c, BC_AVERAGE_V2_BINDING_KIND, pin);
        if (!row) {
            status = v2pg_fail(&c->p, BC_STORAGE_FAILURE, "AVERAGE_V2_BINDING_MISSING");
            break;
        }
        yyjson_val *binding = yyjson_doc_get_root(row->value.doc);
        roots[used] = pin;
        candidates[used] = af(binding, "candidate_revision");
        ReadRecord *proposal = record_lookup(c, BC_AVERAGE_V2_CANDIDATE_KIND, candidates[used]);
        if (!proposal) {
            status = v2pg_fail(&c->p, BC_STORAGE_FAILURE, "AVERAGE_V2_CANDIDATE_MISSING");
            break;
        }
        plans[used++] = af(af(yyjson_doc_get_root(proposal->value.doc), "model"), "source_plan_revision");
    }
    if (status == BC_OK) {
        qsort(roots, count, sizeof(*roots), pin_compare);
        qsort(candidates, count, sizeof(*candidates), pin_compare);
        qsort(plans, count, sizeof(*plans), pin_compare);
        for (size_t i = 1; i < count; ++i)
            if (!pin_compare(&roots[i - 1], &roots[i]))
                status = v2pg_fail(&c->p, BC_INVALID_INPUT, "AVERAGE_V2_DUPLICATE_BINDING");
    }
    for (size_t i = 0; i < count && status == BC_OK; ++i) {
        if (i && !pin_compare(&plans[i - 1], &plans[i])) {
            if (!ae(plans[i - 1], plans[i]))
                status = v2pg_fail(&c->p, BC_STORAGE_FAILURE, "AVERAGE_V2_SOURCE_ID_CONFLICT");
            continue;
        }
        BcRecordRef ref = v2pg_pin_ref(BC_AVERAGE_V2_PLAN_KIND, plans[i]);
        status = v2pg_plan_open(&c->p, &ref, &c->plans[c->plan_count]);
        if (status == BC_OK)
            ++c->plan_count;
    }
    for (size_t i = 0; i < count && status == BC_OK; ++i) {
        if (i && !pin_compare(&candidates[i - 1], &candidates[i])) {
            if (!ae(candidates[i - 1], candidates[i]))
                status = v2pg_fail(&c->p, BC_STORAGE_FAILURE, "AVERAGE_V2_SOURCE_ID_CONFLICT");
            continue;
        }
        ReadRecord *proposal = record_lookup(c, BC_AVERAGE_V2_CANDIDATE_KIND, candidates[i]);
        yyjson_val *model = af(yyjson_doc_get_root(proposal->value.doc), "model");
        V2Plan *plan = plan_find(c, af(model, "source_plan_revision"));
        if (!plan) {
            status = v2pg_fail(&c->p, BC_STORAGE_FAILURE, "AVERAGE_V2_PLAN_REFERENCE");
            break;
        }
        BcRecordRef ref = v2pg_pin_ref(BC_AVERAGE_V2_CANDIDATE_KIND, candidates[i]);
        status = v2pg_candidate_open_shared(&c->p, &ref, plan, &c->candidates[c->candidate_count]);
        if (status == BC_OK)
            ++c->candidate_count;
    }
    bc_free(c->p.allocator, storage);
    return status;
}
static int source_compare(const void *left, const void *right) {
    const BcScenarioRecord *a = left, *b = right;
    int order = strcmp(a->definition, b->definition);
    return order ? order : strcmp(as(af(a->value, "id")), as(af(b->value, "id")));
}
static int review_compare(const void *left, const void *right) {
    const ReadReview *a = left, *b = right;
    int order = strcmp(a->subject, b->subject);
    return order ? order : strcmp(a->scope, b->scope);
}
static BcStatus review_choices(BcAverageV2ReadContext *c) {
    size_t bytes = 0;
    if (!bc_size_multiply(c->binding_count * 3, sizeof(*c->review_choices), &bytes))
        return v2pg_fail(&c->p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
    c->review_choices = bc_alloc(c->p.allocator, bytes ? bytes : 1);
    if (!c->review_choices)
        return v2pg_fail(&c->p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    for (size_t i = 0; i < c->binding_count; ++i) {
        yyjson_arr_iter it =
            yyjson_arr_iter_with(af(yyjson_doc_get_root(c->bindings[i].binding.doc), "review_decision_refs"));
        yyjson_val *pin;
        size_t count = 0;
        while ((pin = yyjson_arr_iter_next(&it))) {
            if (++count > 3)
                return v2pg_fail(&c->p, BC_INVALID_INPUT, "AVERAGE_V2_REVIEW_SET");
            ReadRecord *row = record_lookup(c, "ReviewDecision", pin);
            if (!row)
                return v2pg_fail(&c->p, BC_STORAGE_FAILURE, "AVERAGE_V2_REVIEW_MISSING");
            yyjson_val *review = yyjson_doc_get_root(row->value.doc);
            c->review_choices[c->review_choice_count++] = (ReadReview){
                as(af(review, "subject_id")), as(af(review, "approval_scope")), as(af(review, "id"))};
        }
    }
    qsort(c->review_choices, c->review_choice_count, sizeof(*c->review_choices), review_compare);
    size_t used = 0;
    for (size_t i = 0; i < c->review_choice_count; ++i) {
        if (used && !review_compare(&c->review_choices[used - 1], &c->review_choices[i])) {
            if (strcmp(c->review_choices[used - 1].review, c->review_choices[i].review))
                return v2pg_fail(&c->p, BC_INVALID_INPUT, "AVERAGE_V2_REVIEW_AMBIGUOUS");
            continue;
        }
        c->review_choices[used++] = c->review_choices[i];
    }
    c->review_choice_count = used;
    return BC_OK;
}
static bool selected_review(BcAverageV2ReadContext *c, yyjson_val *review) {
    ReadReview key = {as(af(review, "subject_id")), as(af(review, "approval_scope")), NULL};
    ReadReview *chosen =
        bsearch(&key, c->review_choices, c->review_choice_count, sizeof(*c->review_choices), review_compare);
    return !chosen || ai(af(review, "id"), chosen->review);
}
typedef struct {
    const char *id, *hash;
    yyjson_val *value;
    bool evidence;
} ReadArtifact;
static int artifact_compare(const void *left, const void *right) {
    const ReadArtifact *a = left, *b = right;
    int order = strcmp(a->id, b->id);
    /* Existing exact metadata wins over Evidence-only references. */
    return order ? order : (int)a->evidence - (int)b->evidence;
}
static ReadArtifact artifact_ref(yyjson_val *pin) {
    bool evidence = af(pin, "source_document_id") != NULL;
    return (ReadArtifact){
        as(af(pin, evidence ? "source_document_id" : "artifact_id")),
        as(af(pin, evidence ? "source_content_hash" : (af(pin, "sha256") ? "sha256" : "content_hash"))), pin,
        evidence};
}
static BcStatus adoption_build(BcAverageV2ReadContext *c) {
    V2Pg *p = &c->p;
    size_t count = c->record_count;
    for (size_t i = 0; i < c->plan_count; ++i) {
        if (count > 320000 || c->plans[i].pure->entry_count > 320000 - count)
            return v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
        count += c->plans[i].pure->entry_count;
    }
    size_t bytes = 0;
    if (!bc_size_multiply(count, sizeof(*c->adoption_sources), &bytes))
        return v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
    c->adoption_sources = bc_alloc(p->allocator, bytes ? bytes : 1);
    if (!c->adoption_sources)
        return v2pg_fail(p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    size_t used = 0;
    for (size_t i = 0; i < c->plan_count; ++i)
        for (size_t j = 0; j < c->plans[i].pure->entry_count; ++j) {
            Av2Entry *entry = &c->plans[i].pure->entries[j];
            if (!strcmp(entry->definition, "ReviewDecision") && !selected_review(c, entry->value))
                continue;
            c->adoption_sources[used++] = (BcScenarioRecord){entry->definition, entry->value};
        }
    for (size_t i = 0; i < c->record_count; ++i) {
        ReadRecord *record = &c->records[i];
        if (v2pg_definition(record->kind))
            continue;
        yyjson_val *value = yyjson_doc_get_root(record->value.doc);
        if (!strcmp(record->kind, "ReviewDecision") && !selected_review(c, value))
            continue;
        c->adoption_sources[used++] = (BcScenarioRecord){record->kind, value};
    }
    qsort(c->adoption_sources, used, sizeof(*c->adoption_sources), source_compare);
    size_t unique = 0;
    for (size_t i = 0; i < used; ++i) {
        if (unique && !source_compare(&c->adoption_sources[unique - 1], &c->adoption_sources[i])) {
            char first[65], second[65];
            BcStatus status = v2pg_step(p);
            if (status == BC_OK)
                status = bc_canonical_digest_ex(p->allocator, BC_CANONICAL_BASE,
                    c->adoption_sources[unique - 1].value, "record", BC_CALCULATION_PRIVATE_CANONICAL_BYTES,
                    first, p->error);
            if (status == BC_OK)
                status = bc_canonical_digest_ex(p->allocator, BC_CANONICAL_BASE,
                    c->adoption_sources[i].value, "record", BC_CALCULATION_PRIVATE_CANONICAL_BYTES,
                    second, p->error);
            if (status != BC_OK)
                return status;
            /* Both copies have already passed exact raw-record/schema/seal
             * checks. Compare their full BASE identity, including ordered
             * arrays, while preserving designated canonical set semantics. */
            if (strcmp(first, second))
                return v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_SOURCE_ID_CONFLICT");
            continue;
        }
        c->adoption_sources[unique++] = c->adoption_sources[i];
    }
    /* Sources include additional exact review evidence introduced by ordinary
     * adoption after SourcePlan preparation. Resolve its real metadata once;
     * never assume a generated document makes all underlying files allowed. */
    Av2 w = v2pg_work(p);
    av2_begin(&w, p->error);
    yyjson_mut_val *artifacts = aa(&w), *exact_artifacts = aa(&w);
    size_t capacity = c->candidate_count + unique + c->plan_count;
    for (size_t i = 0; i < c->plan_count; ++i)
        capacity += yyjson_arr_size(af(yyjson_doc_get_root(c->plans[i].facts.doc), "source_artifacts"));
    size_t artifact_bytes = 0;
    if (capacity > 480000 || !bc_size_multiply(capacity, sizeof(ReadArtifact), &artifact_bytes))
        (void)av2_fail(&w, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT",
                       "Artifact closure exceeds its finite bound");
    ReadArtifact *pins =
        w.status == BC_OK ? bc_alloc(p->allocator, artifact_bytes ? artifact_bytes : 1) : NULL;
    if (!pins && w.status == BC_OK)
        (void)av2_fail(&w, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY", "Artifact pin allocation failed");
    size_t pin_count = 0;
    for (size_t i = 0; i < c->plan_count && w.status == BC_OK; ++i) {
        yyjson_arr_iter it =
            yyjson_arr_iter_with(af(yyjson_doc_get_root(c->plans[i].facts.doc), "source_artifacts"));
        yyjson_val *pin;
        while ((pin = yyjson_arr_iter_next(&it)))
            pins[pin_count++] = artifact_ref(pin);
        pins[pin_count++] = artifact_ref(af(yyjson_doc_get_root(c->plans[i].index.doc), "facts_document"));
    }
    for (size_t i = 0; i < c->candidate_count && w.status == BC_OK; ++i)
        pins[pin_count++] =
            artifact_ref(af(yyjson_doc_get_root(c->candidates[i].candidate.doc), "source_document"));
    for (size_t i = 0; i < unique && w.status == BC_OK; ++i)
        if (!strcmp(c->adoption_sources[i].definition, "Evidence"))
            pins[pin_count++] = artifact_ref(c->adoption_sources[i].value);
    if (w.status == BC_OK)
        qsort(pins, pin_count, sizeof(*pins), artifact_compare);
    for (size_t i = 0; i < pin_count && av2_step(&w); ++i) {
        if (i && !strcmp(pins[i - 1].id, pins[i].id)) {
            if (strcmp(pins[i - 1].hash, pins[i].hash))
                (void)av2_fail(&w, BC_STORAGE_FAILURE, "AVERAGE_V2_SOURCE_ID_CONFLICT",
                               "Artifact identities differ");
            continue;
        }
        BcJson metadata = {0};
        w.status = v2pg_source_artifact(p, pins[i].value, &metadata);
        yyjson_val *actual = yyjson_doc_get_root(metadata.doc);
        yyjson_mut_val *pin = ao(&w);
        av2_copy(&w, pin, "artifact_id", af(actual, "artifact_id"));
        av2_copy(&w, pin, "content_hash", af(actual, "sha256"));
        av2_copy(&w, pin, "media_type", af(actual, "media_type"));
        av2_copy(&w, pin, "redistribution", af(actual, "redistribution"));
        av2_append(&w, artifacts, pin);
        av2_append(&w, exact_artifacts, ac(&w, actual));
        bc_json_free(&metadata);
    }
    bc_free(p->allocator, pins);
    if (w.status == BC_OK) {
        c->exact_artifacts.doc = av2_imut(&w, exact_artifacts);
        c->exact_artifacts.allocator = p->allocator;
    }
    BcStatus status = av2_finish(&w, artifacts, NULL, &c->artifacts);
    if (status == BC_OK)
        status = v2pg_adoption(p, c->adoption_sources, unique, yyjson_doc_get_root(c->artifacts.doc));
    return status;
}
BcStatus v2pg_binding_validate(V2Pg *p, yyjson_val *binding, V2Candidate *candidate, bool current) {
    BcRecordRef anchor_ref = v2pg_pin_ref(BC_AVERAGE_V2_ANCHOR_KIND, af(binding, "source_anchor_revision")),
                witness_ref = v2pg_pin_ref(BC_AVERAGE_V2_WITNESS_KIND, af(binding, "rsl_witness_revision"));
    BcJson anchor = {0}, witness = {0};
    BcStatus status = v2pg_get(p, &anchor_ref, &anchor);
    if (status == BC_OK)
        status = v2pg_get(p, &witness_ref, &witness);
    if (status == BC_OK)
        status = v2pg_native_anchor(p, &candidate->plan, yyjson_doc_get_root(anchor.doc));
    if (status == BC_OK)
        status = bc_average_v2_validate_binding(
            candidate->plan.pure, p->adoption, binding, yyjson_doc_get_root(anchor.doc),
            yyjson_doc_get_root(witness.doc), yyjson_doc_get_root(candidate->candidate.doc), p->error);
    if (status == BC_OK)
        status = v2pg_binding_owner(p, binding, false);
    if (status == BC_OK && current)
        status = v2pg_witness_current(p, yyjson_doc_get_root(witness.doc));
    bc_json_free(&anchor);
    bc_json_free(&witness);
    return status;
}
void bc_average_v2_store_bindings_close(BcAverageV2ReadContext *c) {
    if (!c)
        return;
    BcAllocator *a = c->p.allocator;
    v2pg_done(&c->p);
    for (size_t i = 0; i < c->binding_count; ++i)
        bc_json_free(&c->bindings[i].binding);
    for (size_t i = 0; i < c->candidate_count; ++i)
        v2pg_candidate_free(&c->candidates[i]);
    for (size_t i = 0; i < c->plan_count; ++i)
        v2pg_plan_free(&c->plans[i]);
    for (size_t i = 0; i < c->record_count; ++i)
        bc_json_free(&c->records[i].value);
    bc_json_free(&c->artifacts);
    bc_json_free(&c->exact_artifacts);
    bc_json_free(&c->current_project);
    bc_free(a, c->adoption_sources);
    bc_free(a, c->records);
    bc_free(a, c->plans);
    bc_free(a, c->candidates);
    bc_free(a, c->bindings);
    bc_free(a, c->views);
    bc_free(a, c->review_choices);
    bc_free(a, c);
}
static BcStatus view_add(BcAverageV2ReadContext *c, const char *kind, yyjson_val *value, const char *hash) {
    ReadView *view = &c->views[c->view_count++];
    view->value = value;
    view->ref = (BcRecordRef){"base", kind, as(af(value, "id")), hash, "record"};
    return BC_OK;
}
static int head_compare(const void *left, const void *right) {
    const V2HeadPin *a = left, *b = right;
    int order = strcmp(a->slot, b->slot);
    if (!order) order = strcmp(a->slot_id, b->slot_id);
    if (!order) order = strcmp(a->kind, b->kind);
    if (!order) order = strcmp(a->id, b->id);
    return order ? order : strcmp(a->hash, b->hash);
}
static BcStatus current_transaction(V2Pg *p, char out[64]) {
    PGresult *rows = NULL;
    BcStatus status = v2pg_query(p, "SELECT pg_current_xact_id()::text", 0, NULL, &rows);
    if (status == BC_OK && (PQntuples(rows) != 1 || PQgetisnull(rows, 0, 0) ||
                            !PQgetlength(rows, 0, 0) || PQgetlength(rows, 0, 0) >= 64))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_TRANSACTION_REQUIRED");
    if (status == BC_OK)
        (void)snprintf(out, 64, "%s", PQgetvalue(rows, 0, 0));
    PQclear(rows);
    return status;
}
static BcStatus recheck_page(BcAverageV2ReadContext *c, size_t offset, size_t count, bool owners) {
    V2Pg *p = &c->p;
    Av2 w = v2pg_work(p);
    av2_begin(&w, p->error);
    yyjson_mut_val *pins = aa(&w);
    for (size_t i = offset; i < offset + count && av2_step(&w); ++i) {
        yyjson_mut_val *pin = ao(&w);
        if (owners) {
            yyjson_val *binding = yyjson_doc_get_root(c->bindings[i].binding.doc),
                       *selection = af(binding, "selection"),
                       *resource = af(selection, "lifecycle_resource_revision");
            av2_copy(&w, pin, "resource_id", af(resource, "id"));
            av2_copy(&w, pin, "resource_hash", af(resource, "content_hash"));
            av2_copy(&w, pin, "material_id", af(af(selection, "material_use_revision"), "id"));
            av2_copy(&w, pin, "binding_id", af(binding, "id"));
            av2_copy(&w, pin, "binding_hash", af(binding, "content_hash"));
        } else {
            V2HeadPin *head = &p->head_pins[i];
            at(&w, pin, "slot", head->slot);
            at(&w, pin, "slot_id", head->slot_id);
            at(&w, pin, "kind", head->kind);
            at(&w, pin, "id", head->id);
            at(&w, pin, "hash", head->hash);
        }
        av2_append(&w, pins, pin);
    }
    BcJson document = {0};
    BcStatus status = av2_finish(&w, pins, NULL, &document);
    BcString raw = {0};
    if (status == BC_OK)
        status = bc_canonical_encode(p->allocator, BC_CANONICAL_JSON,
                                      yyjson_doc_get_root(document.doc), "", &raw, p->error);
    PGresult *rows = NULL;
    const char *heads_sql =
        "WITH wanted AS MATERIALIZED(SELECT * FROM jsonb_to_recordset($3::jsonb) "
        "AS x(slot text,slot_id uuid,kind text,id uuid,hash text)), locked AS MATERIALIZED("
        "SELECT h.record_id FROM wanted w JOIN carbon.heads h ON h.workspace_id=$1::uuid "
        "AND h.project_id=$2::uuid AND h.namespace='base' AND h.slot_kind=w.slot AND h.slot_id=w.slot_id "
        "AND h.record_kind=w.kind AND h.record_id=w.id AND h.content_hash=w.hash FOR SHARE OF h) "
        "SELECT count(*)::text FROM locked";
    /* One scoped Resource edge set per internal page. A per-MU correlated
     * scan re-read all 10k edges 200 times; grouping preserves the original
     * exactly-one target witness, including duplicate/wrong-target refusal. */
    const char *owners_sql =
        "WITH wanted AS MATERIALIZED(SELECT * FROM jsonb_to_recordset($3::jsonb) AS x(resource_id uuid,resource_h"
        "ash text,material_id uuid,binding_id uuid,binding_hash text)), resources AS MATERIALIZED(SELECT DISTINCT"
        " resource_id,resource_hash FROM wanted), actual AS MATERIALIZED(SELECT r.resource_id,r.resource_hash,e.r"
        "elation,e.target_id,e.target_hash FROM resources r CROSS JOIN LATERAL(SELECT relation,target_id,target_h"
        "ash FROM carbon.record_edges WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='b"
        "ase' AND source_kind='RevisionedResource' AND source_id=r.resource_id AND source_hash=r.resource_hash AN"
        "D left(relation,19)='average_v2_binding.' AND target_namespace='base' AND target_kind='AverageReplacemen"
        "tBindingV2' OFFSET 0) e), checked AS(SELECT w.resource_id,w.resource_hash,w.material_id,w.binding_id,w.b"
        "inding_hash,count(a.target_id) AS n,bool_and(a.target_id=w.binding_id AND a.target_hash=w.binding_hash) "
        "AS valid FROM wanted w LEFT JOIN actual a ON a.resource_id=w.resource_id AND a.resource_hash=w.resource_"
        "hash AND a.relation='average_v2_binding.'||w.material_id::text GROUP BY w.resource_id,w.resource_hash,w."
        "material_id,w.binding_id,w.binding_hash) SELECT count(*)::text FROM checked WHERE n=1 AND valid";
    if (status == BC_OK)
        status = v2pg_query(p, owners ? owners_sql : heads_sql, 3,
                             (const char *[]){p->workspace, p->project, raw.data}, &rows);
    char expected[32];
    (void)snprintf(expected, sizeof(expected), "%zu", count);
    if (status == BC_OK && (PQntuples(rows) != 1 || strcmp(PQgetvalue(rows, 0, 0), expected)))
        status = v2pg_fail(p, owners ? BC_STORAGE_FAILURE : BC_CONFLICT,
                            owners ? "AVERAGE_V2_BINDING_OWNER_EDGE" : "AVERAGE_V2_CURRENT_SOURCE_CHANGED");
    PQclear(rows);
    bc_string_free(&raw);
    bc_json_free(&document);
    return status;
}
BcStatus bc_average_v2_store_bindings_require_transaction(BcAverageV2ReadContext *c, BcStore *store,
                                                          BcSchemaRegistry *schemas, BcArtifactStore *files,
                                                          const char *project, BcError *error) {
    if (!c || !store || !schemas || !files || !project || !c->current_ready || c->p.captured ||
        c->p.store != store || c->p.connection != store->connection || c->p.schemas != schemas ||
        c->p.files != files || !store->authorized || !store->in_transaction ||
        PQtransactionStatus(store->connection) != PQTRANS_INTRANS ||
        strcmp(c->workspace, store->workspace) || strcmp(c->project, project) ||
        strcmp(c->issuer, store->issuer) || strcmp(c->subject, store->subject))
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_REUSE_CONTEXT", "",
                        "The same current native Reader and owner transaction are required");
    V2Pg *p = &c->p;
    p->error = error;
    BcStatus status = bc_store_require_role(store, BC_ROLE_EDITOR, error);
    char transaction[64] = {0};
    if (status == BC_OK)
        status = current_transaction(p, transaction);
    if (status == BC_OK && strcmp(transaction, c->transaction))
        status = v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_REUSE_TRANSACTION");
    return status;
}
BcStatus bc_average_v2_store_bindings_recheck(BcAverageV2ReadContext *c, BcStore *store,
                                              BcSchemaRegistry *schemas, BcArtifactStore *files,
                                              const char *project, BcError *error) {
    BcStatus status = bc_average_v2_store_bindings_require_transaction(c, store, schemas, files, project,
                                                                      error);
    if (status != BC_OK)
        return status;
    V2Pg *p = &c->p;
    for (size_t i = 0; i < p->head_count && status == BC_OK; i += 200) {
        size_t count = p->head_count - i;
        status = recheck_page(c, i, count > 200 ? 200 : count, false);
    }
    for (size_t i = 0; i < c->binding_count && status == BC_OK; i += 200) {
        size_t count = c->binding_count - i;
        status = recheck_page(c, i, count > 200 ? 200 : count, true);
    }
    if (status == BC_OK)
        status = v2pg_artifacts(p, yyjson_doc_get_root(c->exact_artifacts.doc));
    return status;
}
/* Load <=200 exact owner witnesses once; consume each status at its
 * original native guard point so later bad rows cannot mask earlier failures. */
typedef struct {
    unsigned char counts[200];
    bool matches[200];
} ReadOwnerPage;
static BcStatus owner_page_load(BcAverageV2ReadContext *c,size_t offset,size_t count,ReadOwnerPage *page) {
    V2Pg *p=&c->p;
    if(!count||count>200||offset>c->binding_count||count>c->binding_count-offset)
        return v2pg_fail(p,BC_INVALID_INPUT,"AVERAGE_V2_READ_ORDINAL");
    memset(page,0,sizeof(*page));
    Av2 w=v2pg_work(p);av2_begin(&w,p->error);yyjson_mut_val *pins=aa(&w);
    for(size_t i=offset;i<offset+count&&av2_step(&w);++i) {
        yyjson_val *binding=yyjson_doc_get_root(c->bindings[i].binding.doc),
            *selection=af(binding,"selection"),*resource=af(selection,"lifecycle_resource_revision");
        yyjson_mut_val *pin=ao(&w);an(&w,pin,"ordinal",i);
        av2_copy(&w,pin,"resource_id",af(resource,"id"));
        av2_copy(&w,pin,"resource_hash",af(resource,"content_hash"));
        av2_copy(&w,pin,"material_id",af(af(selection,"material_use_revision"),"id"));
        av2_copy(&w,pin,"binding_id",af(binding,"id"));
        av2_copy(&w,pin,"binding_hash",af(binding,"content_hash"));
        av2_append(&w,pins,pin);
    }
    BcJson document={0};BcStatus status=av2_finish(&w,pins,NULL,&document);BcString raw={0};
    if(status==BC_OK)status=bc_canonical_encode(p->allocator,BC_CANONICAL_JSON,
        yyjson_doc_get_root(document.doc),"",&raw,p->error);
    PGresult *rows=NULL;
    if(status==BC_OK)status=v2pg_query(p,
        "WITH wanted AS MATERIALIZED(SELECT * FROM jsonb_to_recordset($3::jsonb) AS x(ordinal integer,"
        "resource_id uuid,resource_hash text,material_id text,binding_id text,binding_hash text)), "
        "resources AS MATERIALIZED(SELECT DISTINCT resource_id,resource_hash FROM wanted), "
        "actual AS MATERIALIZED(SELECT r.resource_id,r.resource_hash,e.relation,e.target_id,e.target_hash "
        "FROM resources r CROSS JOIN LATERAL(SELECT relation,target_id,target_hash FROM carbon.record_edges "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND source_namespace='base' "
        "AND source_kind='RevisionedResource' AND source_id=r.resource_id AND source_hash=r.resource_hash "
        "AND left(relation,19)='average_v2_binding.' AND target_namespace='base' "
        "AND target_kind='AverageReplacementBindingV2' OFFSET 0) e) "
        "SELECT w.ordinal::text,least(count(a.target_id),2)::text,"
        "coalesce(bool_and(a.target_id::text=w.binding_id AND a.target_hash=w.binding_hash),false)::text "
        "FROM wanted w LEFT JOIN actual a ON a.resource_id=w.resource_id AND a.resource_hash=w.resource_hash "
        "AND a.relation='average_v2_binding.'||w.material_id GROUP BY w.ordinal,w.resource_id,"
        "w.resource_hash,w.material_id,w.binding_id,w.binding_hash ORDER BY w.ordinal",
        3,(const char *[]){p->workspace,p->project,raw.data},&rows);
    if(status==BC_OK&&PQntuples(rows)!=(int)count)
        status=v2pg_fail(p,BC_STORAGE_FAILURE,"AVERAGE_V2_BINDING_OWNER_EDGE");
    for(size_t i=0;i<count&&status==BC_OK;++i) {
        status=v2pg_step(p);
        if(status!=BC_OK)break;
        char ordinal[32];(void)snprintf(ordinal,sizeof(ordinal),"%zu",offset+i);
        const char *n=PQgetvalue(rows,(int)i,1),*matched=PQgetvalue(rows,(int)i,2);
        if(strcmp(PQgetvalue(rows,(int)i,0),ordinal)||n[1]||*n<'0'||*n>'2'||
            (strcmp(matched,"true")&&strcmp(matched,"false")))
            status=v2pg_fail(p,BC_STORAGE_FAILURE,"AVERAGE_V2_BINDING_OWNER_EDGE");
        else {page->counts[i]=(unsigned char)(*n-'0');page->matches[i]=!strcmp(matched,"true");}
    }
    PQclear(rows);bc_string_free(&raw);bc_json_free(&document);return status;
}
static BcStatus bindings_open(V2Pg *prepared, yyjson_val *pins, bool current, BcAverageV2ReadContext **out) {
    BcAllocator *allocator = prepared->allocator;
    BcError *error = prepared->error;
    const char *project = prepared->project;
    if (out)
        *out = NULL;
    if (!pins || !out || !yyjson_is_arr(pins) || !yyjson_arr_size(pins) || yyjson_arr_size(pins) > 10000)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_READ_ARGUMENT", "",
                        "Exact bounded binding refs are required");
    BcAverageV2ReadContext *c = bc_alloc(allocator, sizeof(*c));
    if (!c)
        return bc_error(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY", "", "Read context allocation failed");
    memset(c, 0, sizeof(*c));
    c->p = *prepared;
    (void)snprintf(c->workspace, sizeof(c->workspace), "%s", prepared->workspace);
    (void)snprintf(c->project, sizeof(c->project), "%s", prepared->project);
    (void)snprintf(c->issuer, sizeof(c->issuer), "%s", prepared->issuer ? prepared->issuer : "");
    (void)snprintf(c->subject, sizeof(c->subject), "%s", prepared->subject ? prepared->subject : "");
    c->p.workspace = c->workspace;
    c->p.project = c->project;
    c->p.issuer = c->issuer;
    c->p.subject = c->subject;
    c->p.remember_heads = current && !prepared->captured;
    BcStatus status = BC_OK;
    if (c->p.remember_heads)
        status = current_transaction(&c->p, c->transaction);
    size_t count = yyjson_arr_size(pins), bytes = 0;
    if (!bc_size_multiply(count, sizeof(*c->bindings), &bytes))
        status = v2pg_fail(&c->p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
    if (status == BC_OK) {
        c->bindings = bc_alloc(allocator, bytes);
        c->plans = bc_alloc(allocator, count * sizeof(*c->plans));
        c->candidates = bc_alloc(allocator, count * sizeof(*c->candidates));
        if (!c->bindings || !c->plans || !c->candidates)
            status = v2pg_fail(&c->p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
        else {
            memset(c->bindings, 0, bytes);
            memset(c->plans, 0, count * sizeof(*c->plans));
            memset(c->candidates, 0, count * sizeof(*c->candidates));
        }
    }
    if (status == BC_OK)
        status = records_load(c, pins);
    if (status == BC_OK)
        status = groups_open(c, pins);
    yyjson_arr_iter it = yyjson_arr_iter_with(pins);
    yyjson_val *pin;
    while (status == BC_OK && (pin = yyjson_arr_iter_next(&it))) {
        ReadRecord *record = record_lookup(c, BC_AVERAGE_V2_BINDING_KIND, pin);
        if (!record) {
            status = v2pg_fail(&c->p, BC_STORAGE_FAILURE, "AVERAGE_V2_BINDING_MISSING");
            break;
        }
        yyjson_val *binding = yyjson_doc_get_root(record->value.doc),
                   *candidate_pin = af(binding, "candidate_revision");
        V2Candidate *candidate = candidate_find(c, candidate_pin);
        if (!candidate)
            status = v2pg_fail(&c->p, BC_STORAGE_FAILURE, "AVERAGE_V2_CANDIDATE_MISSING");
        ReadRecord *anchor =
                       record_lookup(c, BC_AVERAGE_V2_ANCHOR_KIND, af(binding, "source_anchor_revision")),
                   *witness =
                       record_lookup(c, BC_AVERAGE_V2_WITNESS_KIND, af(binding, "rsl_witness_revision"));
        if (status == BC_OK && (!anchor || !witness))
            status = v2pg_fail(&c->p, BC_STORAGE_FAILURE, "AVERAGE_V2_BINDING_PROOF_MISSING");
        if (status == BC_OK) {
            ReadBinding *entry = &c->bindings[c->binding_count++];
            BcJsonLimits private_limits = bc_calculation_private_json_limits();
            BcString raw = {0};
            status = bc_canonical_encode(allocator, BC_CANONICAL_BASE, binding, "", &raw, error);
            if (status == BC_OK)
                status = bc_json_parse(allocator, raw.data, raw.len, &private_limits, &entry->binding, error);
            bc_string_free(&raw);
            entry->candidate = candidate;
            entry->anchor = yyjson_doc_get_root(anchor->value.doc);
            entry->witness = yyjson_doc_get_root(witness->value.doc);
        }
    }
    if (status == BC_OK)
        status = review_choices(c);
    if (status == BC_OK)
        status = adoption_build(c);
    if (status == BC_OK && current) {
        PGresult *head = NULL;
        status = v2pg_query(&c->p,
                            "SELECT record_id::text,content_hash FROM carbon.heads WHERE "
                            "workspace_id=$1::uuid AND project_id=$2::uuid "
                            "AND namespace='base' AND slot_kind='project' AND slot_id=$2::uuid AND "
                            "record_kind='Project' FOR SHARE",
                            2, (const char *[]){c->p.workspace, project}, &head);
        if (status == BC_OK && PQntuples(head) != 1)
            status = v2pg_fail(&c->p, BC_CONFLICT, "AVERAGE_V2_CURRENT_SOURCE_CHANGED");
        if (status == BC_OK) {
            BcRecordRef ref = {"base", "Project", PQgetvalue(head, 0, 0), PQgetvalue(head, 0, 1), "record"};
            status = v2pg_get(&c->p, &ref, &c->current_project);
        }
        PQclear(head);
        if (status == BC_OK)
            status = v2pg_head(&c->p, "project", project, "Project",
                                yyjson_doc_get_root(c->current_project.doc));
    }
    ReadOwnerPage owner_page={0};
    for (size_t i = 0; i < c->binding_count && status == BC_OK; ++i) {
        ReadBinding *entry = &c->bindings[i];
        yyjson_val *binding = yyjson_doc_get_root(entry->binding.doc), *selection = af(binding, "selection");
        yyjson_val *project_now = yyjson_doc_get_root(c->current_project.doc),
                   *project_then =
                       af(yyjson_doc_get_root(entry->candidate->plan.facts.doc), "project_revision");
        if (current &&
            (!ae(af(project_now, "reference_period"), af(project_then, "reference_period")) ||
             !ae(af(project_now, "assessment_start_year"), af(project_then, "assessment_start_year")) ||
             !ae(af(project_now, "methodology_profile_revision_id"),
                 af(af(selection, "methodology_profile_revision"), "id"))))
            status = v2pg_fail(&c->p, BC_CONFLICT, "AVERAGE_V2_CURRENT_SOURCE_CHANGED");
        if (status == BC_OK)
            status = v2pg_native_anchor(&c->p, &entry->candidate->plan, entry->anchor);
        if (status == BC_OK)
            status = bc_average_v2_validate_binding(
                entry->candidate->plan.pure, c->p.adoption, binding, entry->anchor, entry->witness,
                yyjson_doc_get_root(entry->candidate->candidate.doc), error);
        if(status==BC_OK&&i%200==0) {
            size_t owner_count=c->binding_count-i;
            status=owner_page_load(c,i,owner_count>200?200:owner_count,&owner_page);
        }
        if(status==BC_OK&&owner_page.counts[i%200]!=1)
            status=v2pg_fail(&c->p,BC_STORAGE_FAILURE,"AVERAGE_V2_BINDING_OWNER_EDGE");
        if(status==BC_OK&&!owner_page.matches[i%200])
            status=v2pg_fail(&c->p,BC_CONFLICT,"AVERAGE_V2_MATERIAL_ALREADY_BOUND");
        if (status == BC_OK && current)
            status = v2pg_head(&c->p, "resource.lifecycle_plan", project, "RevisionedResource",
                               af(selection, "lifecycle_resource_revision"));
        if (status == BC_OK && current)
            status = v2pg_head(&c->p, "mapping", as(af(af(selection, "material_use_revision"), "id")),
                               "MappingDecision", af(selection, "mapping_revision"));
        const char *names[] = {"evidence_revision", "impact_revision", "mapping_revision"};
        const char *kinds[] = {"Evidence", "ImpactObservation", "MappingDecision"};
        const char *scopes[] = {"evidence_anchor", "impact_value", "mapping"};
        const char *types[] = {"evidence_anchor", "impact_observation", "mapping_decision"};
        for (size_t j = 0; j < 3 && status == BC_OK && current; ++j) {
            yyjson_val *subject = NULL, *review = NULL;
            status = v2pg_adopted(&c->p, kinds[j], af(selection, names[j]), &subject);
            if (status == BC_OK)
                status = v2pg_approval(&c->p, kinds[j], subject, scopes[j], types[j], true, &review);
        }
        if (status == BC_OK && current)
            status = v2pg_witness_current(&c->p, entry->witness);
    }
    size_t views = c->record_count;
    for (size_t i = 0; i < c->plan_count; ++i)
        views += c->plans[i].pure->entry_count + 1;
    views += c->candidate_count * 4;
    if (status == BC_OK && (views > 320000 || !bc_size_multiply(views, sizeof(*c->views), &bytes)))
        status = v2pg_fail(&c->p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
    if (status == BC_OK) {
        c->views = bc_alloc(allocator, bytes ? bytes : 1);
        if (!c->views)
            status = v2pg_fail(&c->p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    }
    if (status == BC_OK) {
        for (size_t i = 0; i < c->record_count; ++i)
            (void)view_add(c, c->records[i].kind, yyjson_doc_get_root(c->records[i].value.doc),
                           c->records[i].hash);
        for (size_t i = 0; i < c->plan_count; ++i) {
            yyjson_val *index = plan_pin(&c->plans[i]);
            (void)view_add(c, BC_AVERAGE_V2_PLAN_KIND, index, as(af(index, "content_hash")));
            for (size_t j = 0; j < c->plans[i].pure->entry_count; ++j) {
                Av2Entry *entry = &c->plans[i].pure->entries[j];
                (void)view_add(c, entry->definition, entry->value, entry->hash);
            }
        }
        for (size_t i = 0; i < c->candidate_count; ++i) {
            V2Candidate *candidate = &c->candidates[i];
            const char *kinds[] = {BC_AVERAGE_V2_CANDIDATE_KIND, BC_AVERAGE_V2_MODEL_KIND,
                                   BC_AVERAGE_V2_ANCHOR_KIND, BC_AVERAGE_V2_WITNESS_KIND};
            yyjson_doc *docs[] = {candidate->candidate.doc, candidate->model.doc, candidate->anchor.doc,
                                  candidate->witness.doc};
            for (size_t j = 0; j < 4; ++j) {
                yyjson_val *value = yyjson_doc_get_root(docs[j]);
                (void)view_add(c, kinds[j], value, as(af(value, "content_hash")));
            }
        }
    }
    if (status == BC_OK && c->p.remember_heads) {
        qsort(c->p.head_pins, c->p.head_count, sizeof(*c->p.head_pins), head_compare);
        size_t used = 0;
        for (size_t i = 0; i < c->p.head_count; ++i)
            if (!used || head_compare(&c->p.head_pins[used - 1], &c->p.head_pins[i]))
                c->p.head_pins[used++] = c->p.head_pins[i];
        c->p.head_count = used;
        c->p.remember_heads = false;
        c->current_ready = true;
    }
    if (status == BC_OK)
        *out = c;
    else
        bc_average_v2_store_bindings_close(c);
    return status;
}
BcStatus bc_average_v2_store_bindings_open(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                           const char *project, yyjson_val *pins, bool current,
                                           const BcAverageV2StoreLimits *limits, BcAverageV2ReadContext **out,
                                           BcError *error) {
    if (out)
        *out = NULL;
    V2Pg prepared;
    BcStatus status = v2pg_start(&prepared, store, schemas, files, project, limits, BC_ROLE_READ, error);
    return status == BC_OK ? bindings_open(&prepared, pins, current, out) : status;
}
BcStatus bc_average_v2_store_bindings_captured_open(PGconn *connection, BcAllocator *allocator,
                                                    BcSchemaRegistry *schemas, BcArtifactStore *files,
                                                    const char *workspace, const char *project,
                                                    yyjson_val *pins, const BcAverageV2StoreLimits *limits,
                                                    BcAverageV2ReadContext **out, BcError *error) {
    if (out)
        *out = NULL;
    if (!connection || PQstatus(connection) != CONNECTION_OK || !allocator || !schemas || !files ||
        !workspace || strlen(workspace) != 36 || !project || strlen(project) != 36 || !out ||
        PQtransactionStatus(connection) == PQTRANS_ACTIVE ||
        PQtransactionStatus(connection) == PQTRANS_INERROR)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_CAPTURED_READ_ARGUMENT", "",
                        "An existing owner read connection and exact captured scope are required");
    /* An owner replay connection is not an application identity. No BcStore,
     * role, authorized flag, membership, grant or current head is synthesized. */
    V2Pg prepared = {.connection = connection,
                     .allocator = allocator,
                     .workspace = workspace,
                     .project = project,
                     .schemas = schemas,
                     .files = files,
                     .captured = true,
                     .limits = limits ? *limits : bc_average_v2_store_limits(),
                     .error = error};
    BcStatus status = v2pg_step(&prepared);
    return status == BC_OK ? bindings_open(&prepared, pins, false, out) : status;
}
size_t bc_average_v2_store_bindings_count(const BcAverageV2ReadContext *context) {
    return context ? context->binding_count : 0;
}
BcStatus bc_average_v2_store_binding_at(BcAverageV2ReadContext *c, size_t ordinal,
                                        BcAverageV2BindingView *out, BcError *error) {
    if (!c || !out || ordinal >= c->binding_count)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_READ_ORDINAL", "",
                        "Exact binding ordinal is required");
    ReadBinding *binding = &c->bindings[ordinal];
    *out =
        (BcAverageV2BindingView){.binding = yyjson_doc_get_root(binding->binding.doc),
                                 .source_anchor = binding->anchor,
                                 .rsl_witness = binding->witness,
                                 .candidate = yyjson_doc_get_root(binding->candidate->candidate.doc),
                                 .source_plan_index = yyjson_doc_get_root(binding->candidate->plan.index.doc),
                                 .source_facts = yyjson_doc_get_root(binding->candidate->plan.facts.doc)};
    BcStatus status = bc_average_v2_resolve(binding->candidate->plan.pure, "QuantityObservation",
                                            af(binding->anchor, "quantity_revision"), &out->quantity, error);
    if (status == BC_OK)
        status = bc_average_v2_resolve(binding->candidate->plan.pure, "ProductRevision",
                                       af(binding->anchor, "product_revision"), &out->source_product, error);
    return status;
}
size_t bc_average_v2_store_bindings_record_count(const BcAverageV2ReadContext *c) {
    return c ? c->view_count : 0;
}
yyjson_val *bc_average_v2_store_bindings_artifacts(const BcAverageV2ReadContext *c) {
    return c ? yyjson_doc_get_root(c->exact_artifacts.doc) : NULL;
}
BcStatus bc_average_v2_store_bindings_record_at(BcAverageV2ReadContext *c, size_t ordinal, BcRecordRef *ref,
                                                yyjson_val **value, BcError *error) {
    if (!c || !ref || !value || ordinal >= c->view_count)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_READ_ORDINAL", "",
                        "Exact source record ordinal is required");
    *ref = c->views[ordinal].ref;
    *value = c->views[ordinal].value;
    return BC_OK;
}
BcStatus bc_average_v2_store_binding_read(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                          const char *project, const BcRecordRef *ref, bool current,
                                          const BcAverageV2StoreLimits *limits, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!ref || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_READ_ARGUMENT", "",
                        "Exact binding ref is required");
    Av2 w = {
        .a = store->allocator, .schemas = schemas, .limits = limits ? limits->pure : bc_average_v2_limits()};
    av2_begin(&w, error);
    yyjson_mut_val *pins = aa(&w), *pin = ao(&w);
    at(&w, pin, "id", ref->id);
    at(&w, pin, "content_hash", ref->hash);
    av2_append(&w, pins, pin);
    BcJson refs = {0};
    BcStatus status = av2_finish(&w, pins, NULL, &refs);
    BcAverageV2ReadContext *c = NULL;
    if (status == BC_OK)
        status = bc_average_v2_store_bindings_open(store, schemas, files, project,
                                                   yyjson_doc_get_root(refs.doc), current, limits, &c, error);
    if (status == BC_OK) {
        *out = c->bindings[0].binding;
        c->bindings[0].binding = (BcJson){0};
    }
    bc_average_v2_store_bindings_close(c);
    bc_json_free(&refs);
    return status;
}
BcStatus bc_average_v2_store_batch_receipt_validate(BcStore *store, BcSchemaRegistry *schemas,
                                                    BcArtifactStore *files, const char *project,
                                                    yyjson_val *receipt, const BcAverageV2StoreLimits *limits,
                                                    BcError *error) {
    BcAverageV2StoreLimits policy = limits ? *limits : bc_average_v2_store_limits();
    Av2 w = {.a = store->allocator, .schemas = schemas, .limits = policy.pure};
    av2_begin(&w, error);
    av2_schema(&w, "average_v2_rt", "BindBatchReceipt", receipt);
    av2_check_seal(&w, receipt);
    size_t count = yyjson_arr_size(af(receipt, "bindings"));
    if (w.status == BC_OK &&
        (!count || count > policy.max_batch_items || av2_size(&w, af(receipt, "selected_count")) != count ||
         !ai(af(receipt, "workspace_id"), store->workspace) || !ai(af(receipt, "project_id"), project)))
        (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_RECEIPT", "Saved receipt scope or count differs");
    yyjson_mut_val *refs = aa(&w);
    yyjson_arr_iter it = yyjson_arr_iter_with(af(receipt, "bindings"));
    yyjson_val *item;
    while ((item = yyjson_arr_iter_next(&it)) && av2_step(&w))
        av2_append(&w, refs, ac(&w, af(item, "binding_revision")));
    BcJson pins = {0};
    BcStatus status = av2_finish(&w, refs, NULL, &pins);
    BcAverageV2ReadContext *c = NULL;
    if (status == BC_OK)
        status = bc_average_v2_store_bindings_open(store, schemas, files, project,
                                                   yyjson_doc_get_root(pins.doc), false, limits, &c, error);
    it = yyjson_arr_iter_with(af(receipt, "bindings"));
    size_t ordinal = 0;
    while (status == BC_OK && (item = yyjson_arr_iter_next(&it))) {
        BcAverageV2BindingView view;
        status = bc_average_v2_store_binding_at(c, ordinal++, &view, error);
        yyjson_val *binding = status == BC_OK ? view.binding : NULL;
        if (status == BC_OK &&
            (!ae(af(binding, "source_plan_revision"), af(receipt, "source_plan_revision")) ||
             !ae(af(binding, "candidate_revision"), af(receipt, "candidate_revision")) ||
             !ae(af(af(binding, "selection"), "material_use_revision"), af(item, "material_use_revision")) ||
             !ae(af(af(binding, "selection"), "lifecycle_resource_revision"),
                 af(receipt, "lifecycle_resource_revision"))))
            status = bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_RECEIPT", "",
                              "Saved receipt exact binding pins differ");
    }
    bc_average_v2_store_bindings_close(c);
    bc_json_free(&pins);
    return status;
}
