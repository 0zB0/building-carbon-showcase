#include "pg_internal.h"

typedef struct {
    const char *key;
    yyjson_val *value;
} MaterialField;
static int field_compare(const void *left, const void *right) {
    return strcmp(((const MaterialField *)left)->key, ((const MaterialField *)right)->key);
}
static MaterialField *fields(V2Pg *p, yyjson_val *array, const char *field, size_t *count) {
    *count = yyjson_arr_size(array);
    size_t bytes = 0;
    if (*count > p->limits.source.max_records || !bc_size_multiply(*count, sizeof(MaterialField), &bytes))
        return NULL;
    MaterialField *rows = bc_alloc(p->allocator, bytes ? bytes : 1);
    if (!rows)
        return NULL;
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *value;
    size_t i = 0;
    while ((value = yyjson_arr_iter_next(&it)))
        rows[i++] = (MaterialField){as(af(value, field)), value};
    qsort(rows, *count, sizeof(*rows), field_compare);
    return rows;
}
static size_t field_first(MaterialField *rows, size_t count, const char *key) {
    size_t low = 0, high = count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (strcmp(rows[mid].key, key) < 0)
            low = mid + 1;
        else
            high = mid;
    }
    return low;
}
static yyjson_val *field_one(Av2 *w, MaterialField *rows, size_t count, const char *key) {
    size_t first = field_first(rows, count, key);
    if (first == count || strcmp(rows[first].key, key))
        return NULL;
    if (first + 1 < count && !strcmp(rows[first + 1].key, key)) {
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_AMBIGUOUS",
                       "Factual selection identity is ambiguous");
        return NULL;
    }
    return rows[first].value;
}
static yyjson_val *source_id(Av2 *w, BcAverageV2Context *c, const char *kind, yyjson_val *id) {
    if (!id)
        return NULL;
    Av2Entry *entry = av2_id(w, c->entries, c->entry_count, kind, id);
    return entry ? entry->value : NULL;
}
static BcStatus page_offset(V2Pg *p, const char *cursor, const char *hash, size_t total, size_t *offset) {
    *offset = 0;
    if (!cursor || !*cursor)
        return BC_OK;
    if (strlen(cursor) < 68 || strncmp(cursor, "v2.", 3) || strncmp(cursor + 3, hash, 64) ||
        cursor[67] != '.')
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_CURSOR");
    const char *number = cursor + 68;
    if (!*number || (number[0] == '0' && number[1]))
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_CURSOR");
    for (; *number; ++number) {
        unsigned char digit = (unsigned char)*number;
        if (digit < '0' || digit > '9' || *offset > (SIZE_MAX - (size_t)(digit - '0')) / 10)
            return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_CURSOR");
        *offset = *offset * 10 + (size_t)(digit - '0');
    }
    return *offset <= total ? BC_OK : v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_CURSOR");
}
BcStatus bc_average_v2_store_material_page(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                           const char *project, const BcRecordRef *ref, const char *cursor,
                                           size_t limit, const BcAverageV2StoreLimits *limits, BcJson *out,
                                           BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!ref || !out || !limit || limit > 200)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_PAGE_ARGUMENT", "",
                        "A bounded exact source page is required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_READ, error);
    if (status != BC_OK)
        return status;
    V2Plan plan = {0};
    status = v2pg_plan_open(&p, ref, &plan);
    yyjson_val *facts = yyjson_doc_get_root(plan.facts.doc);
    size_t total = yyjson_arr_size(af(facts, "material_uses")), offset = 0;
    if (status == BC_OK)
        status = page_offset(&p, cursor, ref->hash, total, &offset);
    size_t mappings_count = 0, selections_count = 0, factors_count = 0, materials_count = 0;
    MaterialField *mappings = NULL, *selections = NULL, *factors = NULL, *materials = NULL;
    if (status == BC_OK) {
        mappings = fields(&p, af(facts, "mapping_decisions"), "material_use_id", &mappings_count);
        selections = fields(&p, af(facts, "quantity_selections"), "material_use_id", &selections_count);
        factors = fields(&p, af(facts, "factor_observations"), "product_variant_id", &factors_count);
        materials = fields(&p, af(facts, "material_uses"), "id", &materials_count);
        if (!mappings || !selections || !factors || !materials)
            status = v2pg_fail(&p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    }
    Av2 w = v2pg_work(&p);
    av2_begin(&w, error);
    w.status = status == BC_OK ? w.status : status;
    yyjson_mut_val *root = ao(&w), *items = aa(&w);
    at(&w, root, "workspace_id", store->workspace);
    at(&w, root, "project_id", project);
    av2_put(&w, root, "source_plan_revision", av2_pin(&w, yyjson_doc_get_root(plan.index.doc)));
    an(&w, root, "total_count", total);
    an(&w, root, "offset", offset);
    size_t end = offset + (total - offset < limit ? total - offset : limit);
    for (size_t i = offset; i < end && av2_step(&w); ++i) {
        yyjson_val *mu = materials[i].value,
                   *mapping = field_one(&w, mappings, mappings_count, as(af(mu, "id"))),
                   *selection = field_one(&w, selections, selections_count, as(af(mu, "id"))),
                   *quantity = source_id(&w, plan.pure, "QuantityObservation",
                                         af(selection ? selection : mu, "quantity_observation_id")),
                   *product = mapping ? source_id(&w, plan.pure, "ProductRevision",
                                                  af(af(mapping, "product_revision"), "id"))
                                      : NULL;
        yyjson_mut_val *item = ao(&w), *choices = aa(&w), *evidence = aa(&w);
        av2_put(&w, item, "material_use_revision", av2_pin(&w, mu));
        const char *label = quantity ? as(af(quantity, "source_path")) : "";
        if (!*label && product)
            label = as(af(product, "name"));
        if (!*label || strlen(label) > 2000)
            (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_MATERIAL_LABEL",
                           "Captured source has no bounded material label");
        at(&w, item, "label", label);
        av2_put(&w, item, "quantity",
                quantity ? ac(&w, quantity) : (w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL));
        av2_put(&w, item, "product_revision",
                product ? av2_pin(&w, product) : (w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL));
        at(&w, item, "product_name", product ? as(af(product, "name")) : "");
        const char *variant = product ? as(af(product, "product_variant_id")) : "";
        size_t count = 0;
        for (size_t j = field_first(factors, factors_count, variant);
             j < factors_count && !strcmp(factors[j].key, variant) && av2_step(&w); ++j) {
            yyjson_val *factor = factors[j].value, *modules = af(factor, "covered_module_ids");
            if (yyjson_arr_size(modules) != 1 || !ai(yyjson_arr_get(modules, 0), "A1-A3") ||
                !af(factor, "value"))
                continue;
            if (++count > 64) {
                (void)av2_fail(&w, BC_RESOURCE_LIMIT, "AVERAGE_V2_FACTOR_CHOICES",
                               "Captured material has too many source choices");
                break;
            }
            yyjson_mut_val *choice = ao(&w);
            av2_put(&w, choice, "revision", av2_pin(&w, factor));
            at(&w, choice, "label", as(af(factor, "raw_value")));
            av2_copy(&w, choice, "value", af(factor, "value"));
            av2_copy(&w, choice, "numerator_unit", af(factor, "numerator_unit"));
            av2_copy(&w, choice, "reference_basis", af(factor, "reference_basis"));
            av2_copy(&w, choice, "method", af(factor, "method"));
            av2_append(&w, choices, choice);
        }
        av2_put(&w, item, "original_factors", choices);
        Av2Life key = {.id = as(af(mu, "id"))}, *life = NULL;
        size_t low = 0, high = plan.pure->life_count;
        while (low < high && av2_step(&w)) {
            size_t mid = low + (high - low) / 2;
            if (strcmp(plan.pure->lives[mid].id, key.id) < 0)
                low = mid + 1;
            else
                high = mid;
        }
        if (low < plan.pure->life_count && !strcmp(plan.pure->lives[low].id, key.id))
            life = &plan.pure->lives[low];
        av2_put(&w, item, "service_life",
                life ? ac(&w, af(life->value, "value"))
                     : (w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL));
        ab(&w, item, "rsl_unconditional", life && !yyjson_arr_size(af(life->value, "conditions")));
        yyjson_arr_iter it = yyjson_arr_iter_with(life ? af(life->value, "evidence_ids") : NULL);
        yyjson_val *id;
        while ((id = yyjson_arr_iter_next(&it)) && av2_step(&w)) {
            yyjson_val *record = source_id(&w, plan.pure, "Evidence", id);
            av2_append(&w, evidence, av2_pin(&w, record));
        }
        av2_put(&w, item, "rsl_evidence_refs", evidence);
        ab(&w, item, "not_numeric_approval", true);
        av2_append(&w, items, item);
    }
    av2_put(&w, root, "items", items);
    if (end < total && w.status == BC_OK) {
        char next[128];
        (void)snprintf(next, sizeof(next), "v2.%s.%zu", ref->hash, end);
        at(&w, root, "next_cursor", next);
    } else
        av2_put(&w, root, "next_cursor", w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL);
    status = av2_finish(&w, root, "SourceMaterialPage", out);
    bc_free(store->allocator, mappings);
    bc_free(store->allocator, selections);
    bc_free(store->allocator, factors);
    bc_free(store->allocator, materials);
    v2pg_done(&p);
    v2pg_plan_free(&plan);
    return status;
}
