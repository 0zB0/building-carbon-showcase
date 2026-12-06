#include "internal.h"

typedef struct {
    Sc c;
    const BcScenarioRecord *records;
    size_t count;
    yyjson_val *artifacts;
    yyjson_val **hashes;
    size_t n, capacity;
} Review;
struct BcScenarioReviewContext {
    Sc c;
    const BcScenarioRecord *records;
    size_t count;
    yyjson_val *artifacts;
};
BcScenarioLimits bc_scenario_limits(void) {
    return (BcScenarioLimits){100000, 10000, 2000000, NULL, NULL};
}
static yyjson_val *lookup(Review *r, const char *def, yyjson_val *id) {
    ScIndexEntry *entry = sc_index_entry(&r->c, r->c.index, def, id);
    yyjson_val *found = entry ? entry->value : NULL;
    if (!found && r->c.status == BC_OK)
        (void)serr(&r->c, BC_INVALID_INPUT, "REVIEW_DEPENDENCY_MISSING", def,
                   "Exact subject dependency is absent from the source closure");
    if (found && !entry->checked && schema(&r->c, "base", def, found) == BC_OK) {
        (void)seal_check(&r->c, BC_CANONICAL_BASE, found, "record", "content_hash");
        entry->checked = r->c.status == BC_OK;
    }
    return r->c.status == BC_OK ? found : NULL;
}
static void hash_add(Review *r, yyjson_val *hash) {
    if (r->c.status != BC_OK)
        return;
    if (!yyjson_is_str(hash) || yyjson_get_len(hash) != 64) {
        (void)serr(&r->c, BC_INVALID_INPUT, "REVIEW_DEPENDENCY_HASH_INVALID", "",
                   "Dependency must contain its exact SHA-256 digest");
        return;
    }
    for (size_t i = 0; i < r->n; ++i)
        if (seq(r->hashes[i], hash))
            return;
    if (r->n == r->capacity) {
        size_t n = r->capacity ? r->capacity * 2 : 16, bytes = 0;
        if (!bc_size_multiply(n, sizeof(*r->hashes), &bytes)) {
            (void)serr(&r->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Dependency set overflow");
            return;
        }
        void *p = bc_resize(r->c.a, r->hashes, r->capacity * sizeof(*r->hashes), bytes);
        if (!p) {
            soom(&r->c);
            return;
        }
        r->hashes = p;
        r->capacity = n;
    }
    r->hashes[r->n++] = hash;
}
static yyjson_val *dep(Review *r, const char *def, yyjson_val *ref) {
    yyjson_val *v = lookup(r, def, yyjson_is_obj(ref) ? sf(ref, "id") : ref);
    if (v && yyjson_is_obj(ref) && !spin(ref, v)) {
        (void)serr(&r->c, BC_INVALID_INPUT, "REVIEW_DEPENDENCY_PIN_MISMATCH", def,
                   "Dependency reference does not match exact source contents");
        return NULL;
    }
    if (v)
        hash_add(r, sf(v, "content_hash"));
    return v;
}
static void evidence_and_units(Review *r, yyjson_val *v, size_t depth) {
    if (!yyjson_is_obj(v) && !yyjson_is_arr(v))
        return;
    if (!step(&r->c))
        return;
    if (depth > 64) {
        (void)serr(&r->c, BC_RESOURCE_LIMIT, "SCENARIO_DEPTH_LIMIT", "",
                   "Review source nesting exceeds the limit");
        return;
    }
    if (yyjson_is_obj(v)) {
        yyjson_val *ev = sf(v, "evidence_ids");
        for (size_t i = 0; i < yyjson_arr_size(ev); ++i)
            (void)dep(r, "Evidence", sc_at(&r->c, ev, i));
        yyjson_val *reg = sf(v, "registry_revision_id");
        if (reg)
            (void)dep(r, "ModuleRegistryRevision", reg);
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&it)))
            evidence_and_units(r, yyjson_obj_iter_get_val(key), depth + 1);
    } else if (yyjson_is_arr(v))
        for (size_t i = 0; i < yyjson_arr_size(v); ++i)
            evidence_and_units(r, sc_at(&r->c, v, i), depth + 1);
}
static int hash_cmp(const void *a, const void *b) {
    return memcmp(yyjson_get_str(*(yyjson_val *const *)a), yyjson_get_str(*(yyjson_val *const *)b), 64);
}
BcStatus sc_review_dependencies(BcAllocator *a, BcSchemaRegistry *schemas, const BcScenarioRecord *records,
                                size_t count, yyjson_val *artifacts, const char *definition,
                                yyjson_val *subject, const BcScenarioLimits *limits, size_t *checks,
                                ScRecordIndex *prepared_index, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || (!records && count) || !definition || !subject || !out)
        return bc_error(error, BC_INVALID_INPUT, "SCENARIO_ARGUMENT_INVALID", "",
                        "Review dependency arguments are required");
    Review r = {
        .c = {.a = a, .schemas = schemas, .error = error, .limits = limits ? *limits : bc_scenario_limits()},
        .records = records,
        .count = count,
        .artifacts = artifacts};
    if (count > r.c.limits.max_records)
        return bc_error(error, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT", "",
                        "Source collection exceeds the record limit");
    for (size_t i = 0; !prepared_index && i < count; ++i)
        if (!records[i].definition || !records[i].value)
            return bc_error(error, BC_INVALID_INPUT, "SCENARIO_ARGUMENT_INVALID", "records",
                            "Each source record requires an exact schema kind and immutable value");
    if (strcmp(definition, "Evidence") && strcmp(definition, "QuantityObservation") &&
        strcmp(definition, "ImpactObservation") && strcmp(definition, "MappingDecision") &&
        strcmp(definition, "MethodologyProfileRevision"))
        return bc_error(error, BC_CAPABILITY_UNAVAILABLE, "REVIEW_SUBJECT_UNSUPPORTED", "",
                        "Review dependency recipe does not support this schema kind");
    r.c.index = prepared_index ? prepared_index : sc_index_create(&r.c, records, count);
    if (schema(&r.c, "base", definition, subject) == BC_OK)
        (void)seal_check(&r.c, BC_CANONICAL_BASE, subject, "record", "content_hash");
    if (strcmp(definition, "Evidence") == 0) {
        bool found = false;
        for (size_t i = 0; i < yyjson_arr_size(artifacts) && step(&r.c); ++i) {
            yyjson_val *v = sc_at(&r.c, artifacts, i);
            if (seq(sf(v, "artifact_id"), sf(subject, "source_document_id"))) {
                if (!seq(sf(v, "content_hash"), sf(subject, "source_content_hash")))
                    (void)serr(&r.c, BC_INVALID_INPUT, "REVIEW_ARTIFACT_HASH_MISMATCH", "source_content_hash",
                               "Evidence must pin the stored artifact bytes");
                hash_add(&r, sf(v, "content_hash"));
                found = true;
            }
        }
        if (!found)
            (void)serr(&r.c, BC_INVALID_INPUT, "REVIEW_ARTIFACT_MISSING", "source_document_id",
                       "Evidence source artifact is absent");
    } else {
        evidence_and_units(&r, subject, 0);
        if (strcmp(definition, "ImpactObservation") == 0) {
            (void)dep(&r, "DeclarationRevision", sf(subject, "declaration_revision_id"));
            (void)dep(&r, "ModuleRegistryRevision", sf(subject, "module_registry_revision_id"));
        }
        if (strcmp(definition, "MethodologyProfileRevision") == 0)
            hash_add(&r, sf(sf(subject, "module_registry"), "content_hash"));
        if (strcmp(definition, "MappingDecision") == 0) {
            yyjson_val *product = dep(&r, "ProductRevision", sf(subject, "product_revision"));
            yyjson_val *rule = dep(&r, "MappingRule", sf(subject, "mapping_rule_revision"));
            yyjson_val *use = dep(&r, "MaterialUseRevision", sf(subject, "material_use_id"));
            if (rule)
                (void)dep(&r, "ApplicationRequirementSet", sf(rule, "application_requirements_revision"));
            if (use) {
                (void)dep(&r, "ApplicationRequirementSet", sf(use, "application_requirements_revision_id"));
                (void)dep(&r, "QuantityObservation", sf(use, "quantity_observation_id"));
                ScFieldIndex *selections =
                    sc_field_index(&r.c, r.c.index, "QuantitySelection", "material_use_id");
                for (size_t i = sc_field_first(selections, sf(use, "id"));
                     sc_field_matches(selections, i, sf(use, "id")) && step(&r.c); ++i) {
                    yyjson_val *selection = selections->entries[i].value;
                    (void)dep(&r, "QuantitySelection", sf(selection, "id"));
                    (void)dep(&r, "QuantityObservation", sf(selection, "quantity_observation_id"));
                }
            }
            ScFieldIndex *factors =
                sc_field_index(&r.c, r.c.index, "ImpactObservation", "product_variant_id");
            yyjson_val *variant = sf(product, "product_variant_id");
            for (size_t i = sc_field_first(factors, variant);
                 product && sc_field_matches(factors, i, variant) && step(&r.c); ++i) {
                hash_add(&r, sf(factors->entries[i].value, "content_hash"));
                evidence_and_units(&r, factors->entries[i].value, 0);
            }
            if (product)
                evidence_and_units(&r, product, 0);
        }
    }
    if (r.c.status == BC_OK && r.n == 0)
        (void)serr(&r.c, BC_INVALID_INPUT, "REVIEW_DEPENDENCY_EMPTY", "",
                   "Subject has no pinned immutable review dependency");
    yyjson_mut_val *array = NULL;
    if (r.c.status == BC_OK && sdoc(&r.c)) {
        array = sarr(&r.c);
        qsort(r.hashes, r.n, sizeof(*r.hashes), hash_cmp);
        for (size_t i = 0; i < r.n; ++i)
            (void)sapp(&r.c, array, scopy(&r.c, r.hashes[i]));
    }
    bc_free(a, r.hashes);
    if (checks)
        *checks = r.c.checks;
    if (!prepared_index)
        sc_index_free(a, r.c.index);
    return sfinish(&r.c, array, out);
}
BcStatus bc_scenario_review_dependencies(BcAllocator *a, BcSchemaRegistry *schemas,
                                         const BcScenarioRecord *records, size_t count, yyjson_val *artifacts,
                                         const char *definition, yyjson_val *subject, BcJson *out,
                                         BcError *error) {
    return sc_review_dependencies(a, schemas, records, count, artifacts, definition, subject, NULL, NULL,
                                  NULL, out, error);
}
BcStatus bc_scenario_review_context_create(BcAllocator *a, BcSchemaRegistry *schemas,
                                           const BcScenarioRecord *records, size_t count,
                                           yyjson_val *artifacts, const BcScenarioLimits *limits,
                                           BcScenarioReviewContext **out, BcError *error) {
    if (out)
        *out = NULL;
    if (!a || !schemas || (!records && count) || !out)
        return bc_error(error, BC_INVALID_INPUT, "SCENARIO_ARGUMENT_INVALID", "",
                        "Prepared review context arguments are required");
    BcScenarioLimits selected = limits ? *limits : bc_scenario_limits();
    if (count > selected.max_records)
        return bc_error(error, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT", "",
                        "Source collection exceeds the record limit");
    for (size_t i = 0; i < count; ++i)
        if (!records[i].definition || !records[i].value)
            return bc_error(error, BC_INVALID_INPUT, "SCENARIO_ARGUMENT_INVALID", "records",
                            "Exact source kinds and immutable records required");
    BcScenarioReviewContext *context = bc_alloc(a, sizeof(*context));
    if (!context)
        return bc_error(error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Review context allocation failed");
    *context =
        (BcScenarioReviewContext){.c = {.a = a, .schemas = schemas, .error = error, .limits = selected},
                                  .records = records,
                                  .count = count,
                                  .artifacts = artifacts};
    if (step(&context->c))
        context->c.index = sc_index_create(&context->c, records, count);
    if (context->c.status != BC_OK) {
        BcStatus status = context->c.status;
        bc_scenario_review_context_free(context);
        return status;
    }
    *out = context;
    return BC_OK;
}
BcStatus bc_scenario_review_context_dependencies(BcScenarioReviewContext *context, const char *definition,
                                                 yyjson_val *subject, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!context)
        return bc_error(error, BC_INVALID_INPUT, "SCENARIO_ARGUMENT_INVALID", "",
                        "Prepared review context required");
    context->c.error = error;
    context->c.status = BC_OK;
    if (!step(&context->c))
        return context->c.status;
    BcScenarioLimits limits = context->c.limits;
    limits.max_reference_checks =
        context->c.checks < limits.max_reference_checks ? limits.max_reference_checks - context->c.checks : 0;
    size_t checks = 0;
    BcStatus status = sc_review_dependencies(context->c.a, context->c.schemas, context->records,
                                             context->count, context->artifacts, definition, subject, &limits,
                                             &checks, context->c.index, out, error);
    context->c.checks += checks;
    return status;
}
void bc_scenario_review_context_free(BcScenarioReviewContext *context) {
    if (!context)
        return;
    sc_index_free(context->c.a, context->c.index);
    sc_arrays_free(&context->c);
    bc_free(context->c.a, context);
}
BcStatus sc_uuid(Sc *c, yyjson_mut_val *key, char out[37]) {
    yyjson_doc *d = simut(c, key);
    if (!d)
        return c->status;
    char h[65];
    BcString encoded = {0};
    c->status = bc_canonical_encode(c->a, BC_CANONICAL_JSON, yyjson_doc_get_root(d), "", &encoded, c->error);
    if (c->status == BC_OK)
        c->status = bc_sha256(encoded.data, encoded.len, h, c->error);
    bc_string_free(&encoded);
    yyjson_doc_free(d);
    if (c->status != BC_OK)
        return c->status;
    /* UUIDv8 names the first 128 SHA-256 bits of the versioned semantic key.
     * No publication timestamp, array position or random state enters it. */
    h[12] = '8';
    const char hex[] = "89ab";
    unsigned v = (unsigned)(h[16] <= '9' ? h[16] - '0' : h[16] - 'a' + 10);
    h[16] = hex[v & 3u];
    (void)snprintf(out, 37, "%.8s-%.4s-%.4s-%.4s-%.12s", h, h + 8, h + 12, h + 16, h + 20);
    return c->status;
}
