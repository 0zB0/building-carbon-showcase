#include "pg_internal.h"

static BcStatus dependencies(void *context, const char *kind, yyjson_val *subject, BcJson *out,
                             BcError *error) {
    return bc_scenario_review_context_dependencies(context, kind, subject, out, error);
}
static bool adoption_kind(const char *kind) {
    const char *const allowed[] = {"ProductRevision",   "DeclarationRevision", "Evidence",
                                   "ImpactObservation", "MappingDecision",     "ReviewDecision",
                                   "RevisionedResource"};
    for (size_t i = 0; i < sizeof(allowed) / sizeof(*allowed); ++i)
        if (!strcmp(kind, allowed[i]))
            return true;
    return false;
}
static int hash_compare(const void *a, const void *b) {
    return strcmp(((const Av2Entry *)a)->hash, ((const Av2Entry *)b)->hash);
}
/* DB raw records and immutable SourceFacts can encode designated BASE sets in
 * different valid orders. Normalize each exact source once at this owned V2
 * boundary, so embedded registries and their standalone dependency share one
 * representation. This does not change ordered arrays, source-byte SHA pins,
 * record identities or the strict shared scenario dependency guard. */
static BcStatus normalize_sources(V2Pg *p,const BcScenarioRecord *records,size_t count) {
    size_t bytes=0;
    if(!bc_size_multiply(count,sizeof(*p->normalized_records),&bytes))
        return v2pg_fail(p,BC_RESOURCE_LIMIT,"AVERAGE_V2_RECORD_LIMIT");
    p->normalized_records=bc_alloc(p->allocator,bytes?bytes:1);
    if(p->normalized_records)memset(p->normalized_records,0,bytes);
    if(!bc_size_multiply(count,sizeof(*p->normalized_sources),&bytes))
        return v2pg_fail(p,BC_RESOURCE_LIMIT,"AVERAGE_V2_RECORD_LIMIT");
    p->normalized_sources=bc_alloc(p->allocator,bytes?bytes:1);
    if(!p->normalized_records||!p->normalized_sources)
        return v2pg_fail(p,BC_OUT_OF_MEMORY,"AVERAGE_V2_MEMORY");
    uint64_t total=0;BcStatus status=BC_OK;
    for(size_t i=0;i<count&&status==BC_OK;i++) {
        status=v2pg_step(p);
        if(status==BC_OK&&(!records[i].definition||!records[i].value))
            status=v2pg_fail(p,BC_INVALID_INPUT,"AVERAGE_V2_SOURCE_ARGUMENT");
        if(status==BC_OK)status=bc_schema_validate_ex(p->schemas,"base",records[i].definition,
            records[i].value,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,p->error);
        char hash[65];
        if(status==BC_OK)status=bc_canonical_digest_ex(p->allocator,BC_CANONICAL_BASE,records[i].value,
            "record",BC_CALCULATION_PRIVATE_CANONICAL_BYTES,hash,p->error);
        if(status==BC_OK&&af(records[i].value,"content_hash")&&!ai(af(records[i].value,"content_hash"),hash))
            status=v2pg_fail(p,BC_STORAGE_FAILURE,"AVERAGE_V2_RECORD_INTEGRITY");
        BcString canonical={0};
        if(status==BC_OK)status=bc_canonical_encode_ex(p->allocator,BC_CANONICAL_BASE,records[i].value,
            "",BC_CALCULATION_PRIVATE_CANONICAL_BYTES,&canonical,p->error);
        if(status==BC_OK&&(total>p->limits.max_source_bytes||canonical.len>p->limits.max_source_bytes-total))
            status=v2pg_fail(p,BC_RESOURCE_LIMIT,"AVERAGE_V2_RECORD_BYTE_LIMIT");
        if(status==BC_OK) {
            total+=canonical.len;
            ++p->normalized_count;
            status=bc_calculation_private_parse(p->allocator,canonical.data,canonical.len,
                &p->normalized_records[i],p->error);
        }
        if(status==BC_OK)p->normalized_sources[i]=(BcScenarioRecord){records[i].definition,
            yyjson_doc_get_root(p->normalized_records[i].doc)};
        bc_string_free(&canonical);
    }
    return status;
}
BcStatus v2pg_adoption(V2Pg *p, const BcScenarioRecord *records, size_t count, yyjson_val *artifacts) {
    if (p->adoption)
        return BC_OK;
    size_t bytes = 0;
    if (count > p->limits.source.max_records ||
        !bc_size_multiply(count, sizeof(*p->adoption_records), &bytes))
        return v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
    BcStatus status=normalize_sources(p,records,count);
    if(status!=BC_OK)return status;
    records=p->normalized_sources;
    p->adoption_records = bc_alloc(p->allocator, bytes ? bytes : 1);
    if (!bc_size_multiply(count, sizeof(*p->current_records), &bytes))
        return v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
    p->current_records = bc_alloc(p->allocator, bytes ? bytes : 1);
    if (!p->adoption_records || !p->current_records)
        return v2pg_fail(p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    size_t used = 0;
    status = BC_OK;
    for (size_t i = 0; i < count && status == BC_OK; ++i) {
        status = v2pg_step(p);
        if (status != BC_OK)
            break;
        if (!records[i].definition || !records[i].value)
            return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_ARGUMENT");
        if (!yyjson_is_str(af(records[i].value, "id")))
            continue;
        Av2Entry *entry = &p->current_records[p->current_record_count++];
        *entry = (Av2Entry){.definition = records[i].definition,
                            .id = as(af(records[i].value, "id")),
                            .value = records[i].value};
        status = bc_canonical_digest_ex(p->allocator, BC_CANONICAL_BASE, entry->value, "record",
                                        BC_CALCULATION_PRIVATE_CANONICAL_BYTES, entry->hash, p->error);
        if (adoption_kind(records[i].definition))
            p->adoption_records[used++] = (BcAverageV2Record){records[i].definition, records[i].value};
    }
    if (status == BC_OK)
        qsort(p->current_records, p->current_record_count, sizeof(*p->current_records), hash_compare);
    if (status == BC_OK)
        status = bc_scenario_review_context_create(p->allocator, p->schemas, records, count, artifacts,
                                                   &p->limits.source, &p->review_context, p->error);
    BcAverageV2ReviewClosure closure = {dependencies, p->review_context};
    if (status == BC_OK)
        status = bc_average_v2_adoption_index(p->allocator, p->schemas, p->adoption_records, used, &closure,
                                              &p->limits.pure, &p->adoption, p->error);
    return status;
}
BcStatus v2pg_head(V2Pg *p, const char *slot, const char *slot_id, const char *kind, yyjson_val *pin) {
    PGresult *rows = NULL;
    BcStatus status = v2pg_query(
        p,
        "SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='base' "
        "AND slot_kind=$3 AND slot_id=$4::uuid AND record_kind=$5 AND record_id=$6::uuid AND content_hash=$7 "
        "FOR SHARE",
        7,
        (const char *[]){p->workspace, p->project, slot, slot_id, kind, as(af(pin, "id")),
                         as(af(pin, "content_hash"))},
        &rows);
    if (status == BC_OK && PQntuples(rows) != 1)
        status = v2pg_fail(p, BC_CONFLICT, "AVERAGE_V2_CURRENT_SOURCE_CHANGED");
    PQclear(rows);
    if (status == BC_OK && p->remember_heads) {
        size_t head_limit = p->limits.source.max_records < 160000 ? p->limits.source.max_records : 160000;
        if (p->head_count >= head_limit || strlen(slot) >= sizeof(p->head_pins[0].slot) ||
            strlen(slot_id) != 36 || strlen(kind) >= sizeof(p->head_pins[0].kind) ||
            strlen(as(af(pin, "id"))) != 36 || strlen(as(af(pin, "content_hash"))) != 64)
            return v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_HEAD_LIMIT");
        if (p->head_count == p->head_capacity) {
            size_t next = p->head_capacity ? p->head_capacity * 2 : 64;
            if (next > head_limit)
                next = head_limit;
            V2HeadPin *grown = bc_resize(p->allocator, p->head_pins,
                                          p->head_capacity * sizeof(*p->head_pins),
                                          next * sizeof(*p->head_pins));
            if (!grown)
                return v2pg_fail(p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
            p->head_pins = grown;
            p->head_capacity = next;
        }
        V2HeadPin *saved = &p->head_pins[p->head_count++];
        (void)snprintf(saved->slot, sizeof(saved->slot), "%s", slot);
        (void)snprintf(saved->slot_id, sizeof(saved->slot_id), "%s", slot_id);
        (void)snprintf(saved->kind, sizeof(saved->kind), "%s", kind);
        (void)snprintf(saved->id, sizeof(saved->id), "%s", as(af(pin, "id")));
        (void)snprintf(saved->hash, sizeof(saved->hash), "%s", as(af(pin, "content_hash")));
    }
    return status;
}
BcStatus v2pg_approval(V2Pg *p, const char *definition, yyjson_val *subject, const char *scope,
                       const char *type, bool current, yyjson_val **out) {
    *out = NULL;
    if (!p->adoption)
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_ADOPTION_CONTEXT");
    yyjson_val *review = av2_current_review(p->adoption, subject, scope);
    char subject_hash[65], review_hash[65];
    BcStatus status =
        bc_canonical_digest(p->allocator, BC_CANONICAL_BASE, subject, "record", subject_hash, p->error);
    if (status == BC_OK &&
        (!review || !ai(af(review, "decision"), "accepted") || !ai(af(review, "subject_type"), type) ||
         !ai(af(review, "subject_content_hash"), subject_hash) ||
         !ai(af(review, "interpreted_value_hash"), subject_hash) ||
         !ai(af(af(review, "subject_revision"), "content_hash"), subject_hash) ||
         !ae(af(af(review, "subject_revision"), "id"), af(subject, "id")) ||
         !ai(af(review, "workspace_id"), p->workspace)))
        status = v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_EXACT_REVIEW");
    BcJson expected = {0};
    if (status == BC_OK)
        status = bc_scenario_review_context_dependencies(p->review_context, definition, subject, &expected,
                                                         p->error);
    if (status == BC_OK && !ae(af(review, "dependency_hashes"), yyjson_doc_get_root(expected.doc)))
        status = v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_REVIEW_DEPENDENCIES");
    bc_json_free(&expected);
    if (status == BC_OK && current) {
        status =
            bc_canonical_digest(p->allocator, BC_CANONICAL_BASE, review, "record", review_hash, p->error);
        char slot[100];
        (void)snprintf(slot, sizeof(slot), "review.%s", definition);
        Av2 w = v2pg_work(p);
        av2_begin(&w, p->error);
        yyjson_mut_val *pin = ao(&w);
        av2_copy(&w, pin, "id", af(review, "id"));
        at(&w, pin, "content_hash", review_hash);
        BcJson document = {0};
        if (status == BC_OK)
            status = av2_finish(&w, pin, NULL, &document);
        else
            yyjson_mut_doc_free(w.doc);
        if (status == BC_OK)
            status = v2pg_head(p, slot, as(af(subject, "id")), "ReviewDecision",
                               yyjson_doc_get_root(document.doc));
        bc_json_free(&document);
    }
    if (status == BC_OK)
        *out = review;
    return status;
}
BcStatus v2pg_native_anchor(V2Pg *p, V2Plan *plan, yyjson_val *anchor) {
    BcScenarioMetadata metadata = {as(af(anchor, "id")), as(af(anchor, "created_at")),
                                   as(af(anchor, "created_by")), BC_AVERAGE_V2_SOURCE_ENGINE};
    BcJson actual = {0};
    BcStatus status = bc_scenario_source_plan_v2_anchor(
        plan->native, yyjson_doc_get_root(plan->index.doc), af(anchor, "material_use_revision"),
        af(anchor, "original_factor_revision"), &metadata, &actual, p->error);
    if (status == BC_OK &&
        !ae(af(anchor, "content_hash"), af(yyjson_doc_get_root(actual.doc), "content_hash")))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_NATIVE_ANCHOR");
    bc_json_free(&actual);
    return status;
}
BcStatus v2pg_witness_current(V2Pg *p, yyjson_val *witness) {
    yyjson_arr_iter it = yyjson_arr_iter_with(af(witness, "evidence_revision_refs"));
    yyjson_val *pin;
    BcStatus status = BC_OK;
    while (status == BC_OK && (pin = yyjson_arr_iter_next(&it))) {
        Av2 w = v2pg_work(p);
        Av2Entry *entry = av2_lookup(&w, p->adoption->entries, p->adoption->count, "Evidence", pin);
        status = w.status;
        yyjson_val *review = NULL;
        if (status == BC_OK)
            status = v2pg_approval(p, "Evidence", entry->value, "evidence_anchor", "evidence_anchor", true,
                                   &review);
    }
    return status;
}
