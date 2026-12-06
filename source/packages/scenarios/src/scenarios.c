#include "internal.h"
#include "bc/epd_source_sets.h"
#include "bc/quantity_basis.h"
#include "bc/categorical_order.h"
#include "base_physical.h"
#include "bc/scenario_initial_anchor.h"
#include "bc/average_v2_application.h"
#include "bc/scenario_source_plan_v2.h"
#include "bc/average_replacements.h"

typedef struct {
    const char *name, *definition;
    yyjson_val **items;
    size_t count, capacity;
    yyjson_val **slots;
    size_t slot_capacity;
} Pool;
enum {
    QUANTITIES,
    FACTORS,
    CONVERSIONS,
    MAPPINGS,
    EVIDENCE,
    PRODUCTS,
    MATERIALS,
    REQUIREMENTS,
    EVENTS,
    REVIEWS,
    OVERRIDES,
    DECLARATIONS,
    TRANSPORT,
    ENERGY,
    WATER,
    RULES,
    SELECTIONS,
    STOCKS,
    DATASETS,
    RESOURCES,
    POOL_COUNT
};
typedef struct {
    Sc c;
    const BcScenarioSources *s;
    const BcScenarioMetadata *metadata;
    Pool pools[POOL_COUNT];
    yyjson_val *scope, *lifecycle;
    yyjson_mut_val *root, *flows, *selections, *events;
    BcScenarioRecord *closure;
    size_t closure_count;
    ScRecordIndex *source_index;
    yyjson_val **scope_ids;
    size_t scope_count;
    yyjson_val *lineage[64];
    size_t lineage_count;
    yyjson_val **dataset_owners;
    yyjson_val *epd_source_sets;
    /* Nonnumeric Project-only source preparation has its own closed pins;
     * a Scenario is never fabricated to enter the initial source stages. */
    yyjson_val *source_selection;
    BcJson *derived_conversions;
    size_t derived_count, derived_capacity;
} Build;
static yyjson_val *source_roots(Build *b) {
    return b->source_selection ? b->source_selection : b->s->scenario_revision;
}
static void pool_init(Build *b) {
    static const char *const names[] = {"quantity_observations",
                                        "factor_observations",
                                        "conversions",
                                        "mapping_decisions",
                                        "evidence",
                                        "product_revisions",
                                        "material_uses",
                                        "application_requirements",
                                        "lifecycle_events",
                                        "review_decisions",
                                        "process_overrides",
                                        "declaration_revisions",
                                        "transport_plans",
                                        "energy_inputs",
                                        "water_inputs",
                                        "mapping_rules",
                                        "quantity_selections",
                                        "biogenic_stock_records",
                                        "dataset_manifests",
                                        "resource_revisions"};
    static const char *const defs[] = {"QuantityObservation",
                                       "ImpactObservation",
                                       "ConversionObservation",
                                       "MappingDecision",
                                       "Evidence",
                                       "ProductRevision",
                                       "MaterialUseRevision",
                                       "ApplicationRequirementSet",
                                       "LifecycleEvent",
                                       "ReviewDecision",
                                       "ProcessOverride",
                                       "DeclarationRevision",
                                       "TransportPlan",
                                       "EnergyInput",
                                       "WaterInput",
                                       "MappingRule",
                                       "QuantitySelection",
                                       "BiogenicStockRecord",
                                       "DatasetManifest",
                                       "RevisionedResource"};
    for (size_t i = 0; i < POOL_COUNT; ++i)
        b->pools[i] = (Pool){.name = names[i], .definition = defs[i]};
}
static yyjson_val *source(Build *b, const char *def, yyjson_val *ref) {
    yyjson_val *id = yyjson_is_obj(ref) ? sf(ref, "id") : ref;
    ScIndexEntry *entry = sc_index_entry(&b->c, b->source_index, def, id);
    yyjson_val *found = entry ? entry->value : NULL;
    if (!found) {
        (void)serr(&b->c, BC_INVALID_INPUT, "SCENARIO_SOURCE_MISSING", def,
                   "Pinned scenario source is absent");
        return NULL;
    }
    if (yyjson_is_obj(ref) && !spin(ref, found)) {
        (void)serr(&b->c, BC_INVALID_INPUT, "SCENARIO_SOURCE_PIN_MISMATCH", def,
                   "Source does not match its exact immutable revision pin");
        return NULL;
    }
    if (schema(&b->c, "base", def, found) != BC_OK)
        return NULL;
    if (sf(found, "content_hash") &&
        seal_check(&b->c, BC_CANONICAL_BASE, found, "record", "content_hash") != BC_OK)
        return NULL;
    return found;
}
static uint64_t pool_hash(yyjson_val *id) {
    BcStringView key = bc_json_string(id);
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < key.len; ++i) {
        hash ^= (unsigned char)key.data[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}
static yyjson_val *pfind(Build *b, size_t index, yyjson_val *id) {
    Pool *p = &b->pools[index];
    if (!p->slot_capacity || !step(&b->c))
        return NULL;
    size_t slot = (size_t)pool_hash(id) & (p->slot_capacity - 1);
    while (p->slots[slot] && step(&b->c)) {
        if (seq(sf(p->slots[slot], "id"), id))
            return p->slots[slot];
        slot = (slot + 1) & (p->slot_capacity - 1);
    }
    return NULL;
}
static bool pool_reindex(Build *b, Pool *p) {
    size_t capacity = p->slot_capacity ? p->slot_capacity : 16, bytes = 0;
    while (p->count + 1 >= capacity / 2) {
        if (capacity > SIZE_MAX / 2) {
            (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Pool index size overflow");
            return false;
        }
        capacity *= 2;
    }
    if (!bc_size_multiply(capacity, sizeof(*p->slots), &bytes)) {
        (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Pool index size overflow");
        return false;
    }
    yyjson_val **slots = bc_alloc(b->c.a, bytes);
    if (!slots) {
        soom(&b->c);
        return false;
    }
    memset(slots, 0, bytes);
    for (size_t i = 0; i < p->count; ++i) {
        size_t slot = (size_t)pool_hash(sf(p->items[i], "id")) & (capacity - 1);
        while (slots[slot])
            slot = (slot + 1) & (capacity - 1);
        slots[slot] = p->items[i];
    }
    bc_free(b->c.a, p->slots);
    p->slots = slots;
    p->slot_capacity = capacity;
    return true;
}
static bool padd(Build *b, size_t index, yyjson_val *v) {
    if (!v || b->c.status != BC_OK)
        return false;
    Pool *p = &b->pools[index];
    yyjson_val *old = pfind(b, index, sf(v, "id"));
    if (old) {
        if (!seq(old, v))
            (void)serr(&b->c, BC_INVALID_INPUT, "DUPLICATE_SOURCE_ID", p->name,
                       "Pinned records have conflicting immutable contents");
        return b->c.status == BC_OK;
    }
    if (schema(&b->c, "base", p->definition, v) != BC_OK)
        return false;
    if (index != REVIEWS && seal_check(&b->c, BC_CANONICAL_BASE, v, "record", "content_hash") != BC_OK)
        return false;
    if (sf(v, "workspace_id") && !seq(sf(v, "workspace_id"), sf(b->s->project_revision, "workspace_id"))) {
        (void)serr(&b->c, BC_INVALID_INPUT, "WORKSPACE_MISMATCH", p->name,
                   "Pinned source belongs to another workspace");
        return false;
    }
    if (p->count == p->capacity) {
        size_t n = p->capacity ? p->capacity * 2 : 8, bytes = 0;
        if (n > b->c.limits.max_records || !bc_size_multiply(n, sizeof(*p->items), &bytes)) {
            (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT", p->name,
                       "Source collection exceeds its record limit");
            return false;
        }
        void *q = bc_resize(b->c.a, p->items, p->capacity * sizeof(*p->items), bytes);
        if (!q) {
            soom(&b->c);
            return false;
        }
        p->items = q;
        p->capacity = n;
    }
    if ((p->count + 1 >= p->slot_capacity / 2) && !pool_reindex(b, p))
        return false;
    p->items[p->count++] = v;
    size_t slot = (size_t)pool_hash(sf(v, "id")) & (p->slot_capacity - 1);
    while (p->slots[slot])
        slot = (slot + 1) & (p->slot_capacity - 1);
    p->slots[slot] = v;
    return true;
}
static void parray(Build *b, size_t index, yyjson_val *v) {
    for (size_t i = 0; i < yyjson_arr_size(v) && step(&b->c); ++i)
        (void)padd(b, index, sc_at(&b->c, v, i));
}
static bool required_root(Build *b, yyjson_val **slot, yyjson_val *v, const char *path) {
    if (*slot && !seq(*slot, v)) {
        (void)serr(&b->c, BC_INVALID_INPUT, "SCENARIO_RESOURCE_AMBIGUOUS", path,
                   "Scenario selects multiple resource payloads of one type");
        return false;
    }
    *slot = v;
    return true;
}
static void resources(Build *b) {
    yyjson_val *refs = sf(source_roots(b), "resource_revision_refs");
    for (size_t i = 0; i < yyjson_arr_size(refs) && step(&b->c); ++i) {
        yyjson_val *ref = sc_at(&b->c, refs, i), *r = source(b, "RevisionedResource", sf(ref, "revision"));
        if (!r || !padd(b, RESOURCES, r))
            continue;
        if (!seq(sf(ref, "resource_type"), sf(r, "resource_type")) ||
            !seq(sf(r, "project_id"), sf(b->s->project_revision, "project_id"))) {
            (void)serr(&b->c, BC_INVALID_INPUT, "SCENARIO_RESOURCE_PIN_MISMATCH", "resource_revision_refs",
                       "Resource type or project differs from its scenario pin");
            break;
        }
        yyjson_val *p = sf(r, "payload");
        if (sis(sf(r, "resource_type"), "assessment_scope"))
            (void)required_root(b, &b->scope, p, "assessment_scope");
        else if (sis(sf(r, "resource_type"), "application_requirements"))
            parray(b, REQUIREMENTS, p);
        else if (sis(sf(r, "resource_type"), "quantity_selections")) {
            parray(b, QUANTITIES, sf(p, "observations"));
            parray(b, SELECTIONS, sf(p, "selections"));
        } else if (sis(sf(r, "resource_type"), "manual_catalog")) {
            parray(b, PRODUCTS, sf(p, "products"));
            parray(b, DECLARATIONS, sf(p, "declarations"));
            parray(b, FACTORS, sf(p, "impacts"));
            parray(b, EVIDENCE, sf(p, "evidence"));
        } else if (sis(sf(r, "resource_type"), "lifecycle_plan")) {
            (void)required_root(b, &b->lifecycle, p, "lifecycle_plan");
            parray(b, EVENTS, sf(p, "events"));
            /* Commands remain inside this exact hashed plan. The factory
             * resolves them; they are not independently identified records. */
        } else if (sis(sf(r, "resource_type"), "transport_plan"))
            parray(b, TRANSPORT, p);
        else if (sis(sf(r, "resource_type"), "energy_inputs"))
            parray(b, ENERGY, p);
        else if (sis(sf(r, "resource_type"), "water_inputs"))
            parray(b, WATER, p);
        else if (sis(sf(r, "resource_type"), "biogenic_stocks"))
            parray(b, STOCKS, p);
    }
    if (!b->scope || !b->lifecycle)
        (void)serr(&b->c, BC_INVALID_INPUT, "SCENARIO_REQUIRED_RESOURCE_MISSING", "resource_revision_refs",
                   "Assessment scope and lifecycle plan must be explicitly pinned");
}
static int id_cmp(const void *a, const void *b) {
    return strcmp(ss(sf(*(yyjson_val *const *)a, "id")), ss(sf(*(yyjson_val *const *)b, "id")));
}
static bool section_owns(Build *b, yyjson_val *dataset, const char *kind, yyjson_val *record) {
    size_t found = 0;
    yyjson_val *sections = sf(dataset, "sections");
    for (size_t i = 0; i < yyjson_arr_size(sections) && step(&b->c); ++i) {
        yyjson_val *section = sc_at(&b->c, sections, i);
        if (!sis(sf(section, "kind"), kind))
            continue;
        yyjson_val *refs = sf(section, "record_refs");
        for (size_t j = 0; j < yyjson_arr_size(refs) && step(&b->c); ++j)
            if (spin(sc_at(&b->c, refs, j), record))
                ++found;
    }
    return found == 1;
}
static void model_source(Build *b, yyjson_val *dataset, yyjson_val *model) {
    yyjson_val *active = b->s->active_model_revision;
    if (!active || !spin(active, model) ||
        !seq(sf(model, "workspace_id"), sf(b->s->project_revision, "workspace_id"))) {
        (void)serr(&b->c, BC_INVALID_INPUT, "IFC_ACTIVE_MODEL_PIN_MISMATCH", "model_revision",
                   "IFC dataset must pin the exact active Project model");
        return;
    }
    yyjson_val *arrays[] = {sf(dataset, "artifacts"), b->s->source_artifacts};
    for (size_t i = 0; i < 2 && b->c.status == BC_OK; ++i) {
        size_t found = 0;
        yyjson_val *array = arrays[i];
        for (size_t j = 0; j < yyjson_arr_size(array) && step(&b->c); ++j) {
            yyjson_val *artifact = sc_at(&b->c, array, j);
            if (seq(sf(artifact, "artifact_id"), sf(model, "source_artifact_id")) &&
                seq(sf(artifact, "content_hash"), sf(model, "source_hash")))
                ++found;
        }
        if (found != 1)
            (void)serr(&b->c, BC_INVALID_INPUT, "IFC_MODEL_SOURCE_ARTIFACT_MISMATCH", "source_artifacts",
                       "Active IFC model must pin one exact authorized dataset source artifact");
    }
}
static void element_source(Build *b, yyjson_val *dataset, yyjson_val *element) {
    yyjson_val *model = source(b, "ModelRevision", sf(element, "model_revision"));
    if (!model)
        return;
    if (!section_owns(b, dataset, "model_revision", model) ||
        !seq(sf(element, "workspace_id"), sf(b->s->project_revision, "workspace_id"))) {
        (void)serr(&b->c, BC_INVALID_INPUT, "IFC_ELEMENT_MODEL_NOT_OWNED", "element_revision",
                   "IFC element must belong to its dataset's exact active model");
        return;
    }
    model_source(b, dataset, model);
}
static void datasets(Build *b) {
    size_t bytes = 0;
    if (!bc_size_multiply(b->s->record_count, sizeof(*b->dataset_owners), &bytes)) {
        (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "sections", "Dataset ownership index overflow");
        return;
    }
    b->dataset_owners = bc_alloc(b->c.a, bytes ? bytes : 1);
    if (!b->dataset_owners) {
        soom(&b->c);
        return;
    }
    memset(b->dataset_owners, 0, bytes);
    yyjson_val *refs = sf(source_roots(b), "dataset_revision_refs");
    for (size_t i = 0; i < yyjson_arr_size(refs) && step(&b->c); ++i) {
        yyjson_val *d = source(b, "DatasetManifest", sc_at(&b->c, refs, i));
        if (!d || !padd(b, DATASETS, d))
            continue;
        if (!sis(sf(d, "state"), "accepted")) {
            (void)serr(&b->c, BC_INVALID_INPUT, "DATASET_NOT_ACCEPTED", "dataset_manifests",
                       "Scenario source dataset must be accepted");
            break;
        }
        yyjson_val *sections = sf(d, "sections");
        for (size_t j = 0; j < yyjson_arr_size(sections) && step(&b->c); ++j) {
            yyjson_val *s = sc_at(&b->c, sections, j), *rr = sf(s, "record_refs");
            size_t n = yyjson_arr_size(rr);
            BcStringView count = bc_json_number(sf(s, "record_count"));
            char digits[32];
            (void)snprintf(digits, sizeof(digits), "%zu", n);
            if (count.len != strlen(digits) || memcmp(count.data, digits, count.len)) {
                (void)serr(&b->c, BC_INVALID_INPUT, "DATASET_SECTION_COUNT_MISMATCH", "sections",
                           "Dataset section count differs from exact record pins");
                break;
            }
            size_t pool = POOL_COUNT;
            static const char *const kinds[] = {"quantity", "impact",       "evidence",
                                                "product",  "material_use", "declaration"};
            static const size_t indices[] = {QUANTITIES, FACTORS,   EVIDENCE,
                                             PRODUCTS,   MATERIALS, DECLARATIONS};
            for (size_t k = 0; k < 6; ++k)
                if (sis(sf(s, "kind"), kinds[k]))
                    pool = indices[k];
            const char *structural = sis(sf(s, "kind"), "model_revision") ? "ModelRevision"
                                     : sis(sf(s, "kind"), "element_revision") ? "ElementRevision" : NULL;
            if (pool == POOL_COUNT && !structural) {
                (void)serr(&b->c, BC_CAPABILITY_UNAVAILABLE, "DATASET_SECTION_UNSUPPORTED", "sections",
                           "Dataset section kind is unsupported");
                continue;
            }
            yyjson_val **ordered = bc_alloc(b->c.a, n ? n * sizeof(*ordered) : 1);
            if (!ordered) {
                soom(&b->c);
                break;
            }
            for (size_t k = 0; k < n; ++k)
                ordered[k] = sc_at(&b->c, rr, k);
            qsort(ordered, n, sizeof(*ordered), id_cmp);
            yyjson_mut_val *pre = sobj(&b->c), *ar = sarr(&b->c);
            for (size_t k = 0; k < n; ++k)
                (void)sapp(&b->c, ar, scopy(&b->c, ordered[k]));
            (void)sput(&b->c, pre, "records", ar);
            yyjson_doc *temp = simut(&b->c, pre);
            if (temp) {
                char hash[65];
                b->c.status = bc_canonical_digest(b->c.a, BC_CANONICAL_BASE, yyjson_doc_get_root(temp),
                                                  "record", hash, b->c.error);
                if (b->c.status == BC_OK && !sis(sf(s, "section_hash"), hash))
                    (void)serr(&b->c, BC_INVALID_INPUT, "DATASET_SECTION_HASH_MISMATCH", "sections",
                               "Dataset section digest differs from its exact pins");
                yyjson_doc_free(temp);
            }
            bc_free(b->c.a, ordered);
            for (size_t k = 0; k < n && step(&b->c); ++k) {
                yyjson_val *v = source(b, structural ? structural : b->pools[pool].definition,
                                       sc_at(&b->c, rr, k));
                if (v && (structural || (pool == MATERIALS && sf(v, "element_revision_id")))) {
                    ScIndexEntry *entry = sc_index_entry(&b->c, b->source_index,
                        structural ? structural : "MaterialUseRevision", sf(v, "id"));
                    if (entry && entry->position < b->s->record_count) {
                        yyjson_val *owner = b->dataset_owners[entry->position];
                        if (owner && owner != d)
                            (void)serr(&b->c, BC_INVALID_INPUT, "IFC_SOURCE_DATASET_AMBIGUOUS", "sections",
                                       "IFC structural and material records must have one selected dataset owner");
                        b->dataset_owners[entry->position] = d;
                    }
                }
                if (v && !structural)
                    (void)padd(b, pool, v);
                else if (v && !strcmp(structural, "ModelRevision"))
                    model_source(b, d, v);
                else if (v)
                    element_source(b, d, v);
            }
        }
    }
    /* Structural records stay in the typed source DAG. The frozen BASE bundle
     * already carries active_model_revision and MaterialUse.element_revision_id;
     * no second element payload or guessed geometry quantity is introduced. */
    for (size_t i = 0; i < b->pools[MATERIALS].count && step(&b->c); ++i) {
        yyjson_val *material = b->pools[MATERIALS].items[i], *id = sf(material, "element_revision_id");
        if (!id)
            continue;
        yyjson_val *element = source(b, "ElementRevision", id);
        ScIndexEntry *use_entry = sc_index_entry(&b->c, b->source_index, "MaterialUseRevision", sf(material, "id")),
                     *element_entry = sc_index_entry(&b->c, b->source_index, "ElementRevision", id);
        yyjson_val *owner = use_entry && use_entry->position < b->s->record_count
                               ? b->dataset_owners[use_entry->position] : NULL,
                   *element_owner = element_entry && element_entry->position < b->s->record_count
                                       ? b->dataset_owners[element_entry->position] : NULL;
        if (element && (!owner || owner != element_owner))
            (void)serr(&b->c, BC_INVALID_INPUT, "IFC_MATERIAL_ELEMENT_NOT_OWNED", "material_uses",
                       "IFC material and element must belong to one exact accepted dataset");
        else if (element)
            element_source(b, owner, element);
    }
}
static void auxiliaries(Build *b) {
    for (size_t i = 0; i < b->s->record_count && step(&b->c); ++i) {
        const BcScenarioRecord *r = &b->s->records[i];
        size_t pool = POOL_COUNT;
        if (!strcmp(r->definition, "MappingRule"))
            pool = RULES;
        else if (!strcmp(r->definition, "ReviewDecision"))
            pool = REVIEWS;
        else if (!strcmp(r->definition, "ConversionObservation"))
            pool = CONVERSIONS;
        else if (!strcmp(r->definition, "MappingDecision"))
            pool = MAPPINGS;
        if (pool == MAPPINGS && !pfind(b, MATERIALS, sf(r->value, "material_use_id")))
            continue;
        if (pool != POOL_COUNT)
            (void)padd(b, pool, r->value);
    }
}
static void selected_reviews(Build *b) {
    Pool *reviews = &b->pools[REVIEWS];
    size_t kept = 0;
    for (size_t i = 0; i < reviews->count && step(&b->c); ++i) {
        yyjson_val *review = reviews->items[i], *id = sf(review, "subject_id");
        size_t pool = sis(sf(review, "subject_type"), "evidence_anchor")        ? EVIDENCE
                      : sis(sf(review, "subject_type"), "quantity_observation") ? QUANTITIES
                      : sis(sf(review, "subject_type"), "impact_observation")   ? FACTORS
                      : sis(sf(review, "subject_type"), "mapping_decision")     ? MAPPINGS
                                                                                : POOL_COUNT;
        bool selected =
            pool < POOL_COUNT ? pfind(b, pool, id) != NULL : seq(id, sf(b->s->methodology_profile, "id"));
        if (selected)
            reviews->items[kept++] = review;
    }
    if (b->c.status == BC_OK && kept != reviews->count) {
        reviews->count = kept;
        (void)pool_reindex(b, reviews);
    }
}
static int scope_compare(const void *left, const void *right) {
    return strcmp(ss(*(yyjson_val *const *)left), ss(*(yyjson_val *const *)right));
}
static bool scope_included(Build *b, yyjson_val *scope) {
    if (!step(&b->c))
        return false;
    size_t lo = 0, hi = b->scope_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (strcmp(ss(b->scope_ids[mid]), ss(scope)) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < b->scope_count && seq(b->scope_ids[lo], scope);
}
static void closure(Build *b) {
    size_t count = 2;
    for (size_t i = 0; i < POOL_COUNT; ++i)
        count += b->pools[i].count;
    size_t bytes = 0;
    if (!bc_size_multiply(count, sizeof(*b->closure), &bytes)) {
        (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Review closure count overflow");
        return;
    }
    b->closure = bc_alloc(b->c.a, bytes);
    if (!b->closure) {
        soom(&b->c);
        return;
    }
    b->closure[b->closure_count++] =
        (BcScenarioRecord){"MethodologyProfileRevision", b->s->methodology_profile};
    b->closure[b->closure_count++] = (BcScenarioRecord){"Project", b->s->project_revision};
    for (size_t i = 0; i < POOL_COUNT; ++i)
        for (size_t j = 0; j < b->pools[i].count; ++j)
            b->closure[b->closure_count++] = (BcScenarioRecord){b->pools[i].definition, b->pools[i].items[j]};
    b->c.index = sc_index_create(&b->c, b->closure, b->closure_count);
    yyjson_val *scopes = sf(b->scope, "included_scope_ids");
    b->scope_count = yyjson_arr_size(scopes);
    if (!bc_size_multiply(b->scope_count, sizeof(yyjson_val *), &bytes)) {
        (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Scope set size overflow");
        return;
    }
    b->scope_ids = bc_alloc(b->c.a, bytes ? bytes : 1);
    if (!b->scope_ids) {
        soom(&b->c);
        return;
    }
    yyjson_arr_iter scope_it = yyjson_arr_iter_with(scopes);
    for (size_t i = 0; i < b->scope_count; ++i)
        b->scope_ids[i] = yyjson_arr_iter_next(&scope_it);
    qsort(b->scope_ids, b->scope_count, sizeof(*b->scope_ids), scope_compare);
}
static bool reviewed(Build *b, const char *definition, yyjson_val *subject, const char *scope) {
    if (b->c.status != BC_OK)
        return false;
    ScIndexEntry *subject_entry = sc_index_entry(&b->c, b->c.index, definition, sf(subject, "id"));
    if (subject_entry && subject_entry->reviewed)
        return true;
    BcJson deps = {0};
    BcScenarioLimits limits = b->c.limits;
    size_t checks = 0;
    limits.max_reference_checks =
        b->c.checks < limits.max_reference_checks ? limits.max_reference_checks - b->c.checks : 0;
    b->c.status =
        sc_review_dependencies(b->c.a, b->c.schemas, b->closure, b->closure_count, b->s->source_artifacts,
                               definition, subject, &limits, &checks, b->c.index, &deps, b->c.error);
    b->c.checks += checks;
    if (b->c.status != BC_OK)
        return false;
    bool accepted = false;
    const char *subject_type = strcmp(definition, "Evidence") == 0              ? "evidence_anchor"
                               : strcmp(definition, "QuantityObservation") == 0 ? "quantity_observation"
                               : strcmp(definition, "ImpactObservation") == 0   ? "impact_observation"
                               : strcmp(definition, "MappingDecision") == 0     ? "mapping_decision"
                                                                            : "methodology_profile_revision";
    ScFieldIndex *reviews = sc_field_index(&b->c, b->c.index, "ReviewDecision", "subject_id");
    yyjson_val *current_review = NULL;
    for (size_t i = sc_field_first(reviews, sf(subject, "id"));
         sc_field_matches(reviews, i, sf(subject, "id")) && step(&b->c); ++i) {
        yyjson_val *r = reviews->entries[i].value;
        if (sis(sf(r, "approval_scope"), scope) && sis(sf(r, "subject_type"), subject_type)) {
            if (current_review && !seq(current_review, r))
                (void)serr(&b->c, BC_INVALID_INPUT, "EXACT_REVIEW_HEAD_AMBIGUOUS", definition,
                           "Selected source requires one current review decision per subject and scope");
            current_review = r;
        }
        if (seq(sf(r, "subject_id"), sf(subject, "id")) && sis(sf(r, "decision"), "accepted") &&
            sis(sf(r, "approval_scope"), scope) && sis(sf(r, "subject_type"), subject_type) &&
            spin(sf(r, "subject_revision"), subject) &&
            seq(sf(r, "subject_content_hash"), sf(subject, "content_hash")) &&
            seq(sf(r, "interpreted_value_hash"), sf(subject, "content_hash")) &&
            seq(sf(r, "dependency_hashes"), yyjson_doc_get_root(deps.doc)))
            accepted = true;
    }
    if (accepted && strcmp(definition, "Evidence") != 0) {
        ScFieldIndex *evidence = sc_field_index(&b->c, b->c.index, "Evidence", "content_hash");
        yyjson_val *hashes = yyjson_doc_get_root(deps.doc);
        for (size_t j = 0; j < yyjson_arr_size(hashes) && step(&b->c); ++j) {
            yyjson_val *hash = sc_at(&b->c, hashes, j);
            for (size_t i = sc_field_first(evidence, hash);
                 sc_field_matches(evidence, i, hash) && step(&b->c); ++i)
                (void)reviewed(b, "Evidence", evidence->entries[i].value, "evidence_anchor");
        }
    }
    bc_json_free(&deps);
    if (!accepted)
        (void)serr(&b->c, BC_INVALID_INPUT, "EXACT_REVIEW_REQUIRED", definition,
                   "Selected source requires an accepted full-record review with the exact dependency set");
    if (subject_entry && accepted && b->c.status == BC_OK)
        subject_entry->reviewed = true;
    return accepted;
}
static bool physical_reviewed(void *owner,const char *definition,yyjson_val *subject,const char *scope) {
    return reviewed(owner,definition,subject,scope);
}
static bool contains(Sc *c, yyjson_val *a, yyjson_val *v) {
    for (size_t i = 0; i < yyjson_arr_size(a) && step(c); ++i)
        if (seq(sc_at(c, a, i), v))
            return true;
    return false;
}
static yyjson_val *for_use(Build *b, size_t pool, const char *key, yyjson_val *use, bool accepted) {
    yyjson_val *chosen = NULL;
    ScFieldIndex *records = sc_field_index(&b->c, b->c.index, b->pools[pool].definition, key);
    for (size_t i = sc_field_first(records, sf(use, "id"));
         sc_field_matches(records, i, sf(use, "id")) && step(&b->c); ++i) {
        yyjson_val *v = records->entries[i].value;
        if (seq(sf(v, key), sf(use, "id")) && (!accepted || sis(sf(v, "decision"), "accepted"))) {
            if (chosen) {
                (void)serr(&b->c, BC_INVALID_INPUT, "SCENARIO_SELECTION_AMBIGUOUS", b->pools[pool].name,
                           "Material requires one explicit active selection");
                return NULL;
            }
            chosen = v;
        }
    }
    return chosen;
}
static yyjson_mut_val *semantic_key(Build *b, const char *kind, yyjson_val *use, yyjson_val *event,
                                    yyjson_val *quantity) {
    yyjson_mut_val *k = sarr(&b->c);
    (void)sapp(&b->c, k, sstr(&b->c, "building-carbon:scenario-derived:v2"));
    (void)sapp(&b->c, k, sstr(&b->c, kind));
    (void)sapp(&b->c, k, scopy(&b->c, sf(b->s->project_revision, "project_id")));
    (void)sapp(&b->c, k, scopy(&b->c, sf(use, "id")));
    (void)sapp(&b->c, k, scopy(&b->c, event ? sf(event, "id") : NULL));
    (void)sapp(&b->c, k, scopy(&b->c, quantity ? sf(quantity, "id") : NULL));
    return k;
}
static void meta(Build *b, yyjson_mut_val *v, const char *id, bool publication) {
    (void)sput(&b->c, v, "id", sstr(&b->c, id));
    (void)sput(&b->c, v, "workspace_id", scopy(&b->c, sf(b->s->project_revision, "workspace_id")));
    (void)sput(&b->c, v, "created_at",
               publication ? sstr(&b->c, b->metadata->created_at)
                           : scopy(&b->c, sf(b->s->scenario_revision ? b->s->scenario_revision : b->s->project_revision, "created_at")));
    (void)sput(&b->c, v, "created_by",
               publication ? sstr(&b->c, b->metadata->created_by)
                           : scopy(&b->c, sf(b->s->scenario_revision ? b->s->scenario_revision : b->s->project_revision, "created_by")));
}
static yyjson_mut_val *initial_event(Build *b, yyjson_val *use, char id[37]) {
    yyjson_val *chosen = NULL;
    ScFieldIndex *events = sc_field_index(&b->c, b->c.index, "LifecycleEvent", "physical_scope_id");
    yyjson_val *scope = sf(use, "physical_scope_id");
    for (size_t i = sc_field_first(events, scope); sc_field_matches(events, i, scope) && step(&b->c); ++i) {
        yyjson_val *e = events->entries[i].value;
        if (seq(sf(e, "physical_scope_id"), sf(use, "physical_scope_id")) &&
            sis(sf(e, "event_type"), "install")) {
            if (chosen) {
                (void)serr(&b->c, BC_INVALID_INPUT, "INITIAL_EVENT_AMBIGUOUS", "lifecycle_events",
                           "Physical scope has multiple initial installation events");
                return NULL;
            }
            chosen = e;
        }
    }
    if (chosen) {
        if (!sis(sf(chosen, "affected_fraction"), "1")) {
            (void)serr(&b->c, BC_CAPABILITY_UNAVAILABLE, "FRACTIONAL_EVENT_UNSUPPORTED", "affected_fraction",
                       "Partial installation requires an explicit allocation closure");
            return NULL;
        }
        int endpoint=0;
        b->c.status=bc_decimal_compare_numbers(bc_json_string(sf(chosen,"time_years")),bc_json_string(sf(sf(b->s->project_revision,"reference_period"),"value")),&endpoint,b->c.error);
        if(b->c.status!=BC_OK||endpoint>=0){(void)serr(&b->c,BC_INVALID_INPUT,"BASE_INITIAL_INSTALL_OUTSIDE_PERIOD","time_years","Initial installation must occur before the actual reference-period endpoint");return NULL;}
        (void)snprintf(id, 37, "%s", ss(sf(chosen, "id")));
        return scopy(&b->c, chosen);
    }
    if (sc_uuid(&b->c, semantic_key(b, "initial-install", use, NULL, NULL), id) != BC_OK)
        return NULL;
    char instance[37];
    if (sc_uuid(&b->c, semantic_key(b, "initial-instance", use, NULL, NULL), instance) != BC_OK)
        return NULL;
    yyjson_mut_val *e = sobj(&b->c);
    meta(b, e, id, false);
    yyjson_mut_obj_remove_key(e,"created_at");yyjson_mut_obj_remove_key(e,"created_by");
    (void)sput(&b->c,e,"created_at",scopy(&b->c,sf(use,"created_at")));
    (void)sput(&b->c,e,"created_by",scopy(&b->c,sf(use,"created_by")));
    (void)sput(&b->c, e, "event_type", sstr(&b->c, "install"));
    (void)sput(&b->c, e, "time_years", sstr(&b->c, "0"));
    (void)sput(&b->c, e, "physical_scope_id", scopy(&b->c, sf(use, "physical_scope_id")));
    (void)sput(&b->c, e, "affected_fraction", sstr(&b->c, "1"));
    (void)sput(&b->c, e, "new_instance_id", sstr(&b->c, instance));
    (void)sput(&b->c, e, "rule_id", sstr(&b->c, "scenario_initial_install_v1"));
    (void)sseal(&b->c, e, BC_CANONICAL_BASE, "record", "content_hash");
    return e;
}
static bool production_factor(yyjson_val *f) {
    yyjson_val *mods = sf(f, "covered_module_ids");
    if (!yyjson_arr_size(mods))
        return false;
    for (size_t i = 0; i < yyjson_arr_size(mods); ++i) {
        yyjson_val *m = yyjson_arr_get(mods, i);
        if (!sis(m, "A1") && !sis(m, "A2") && !sis(m, "A3") && !sis(m, "A1-A3") && !sis(m, "A4") && !sis(m, "A5"))
            return false;
    }
    return true;
}
static bool report_contains(Build *b, yyjson_val *report, yyjson_val *factor) {
    yyjson_val *mods = sf(factor, "covered_module_ids"),
               *reg = sf(b->s->methodology_profile, "module_registry"), *all = sf(reg, "modules"),
               *refs = sf(report, "module_refs");
    for (size_t i = 0; i < yyjson_arr_size(mods); ++i) {
        yyjson_val *fm = NULL;
        for (size_t j = 0; j < yyjson_arr_size(all); ++j)
            if (seq(sf(sc_at(&b->c, all, j), "module_id"), sc_at(&b->c, mods, i)))
                fm = sc_at(&b->c, all, j);
        if (!fm)
            return false;
        yyjson_val *atoms = sf(fm, "atomic_module_ids");
        for (size_t j = 0; j < yyjson_arr_size(atoms); ++j) {
            bool found = false;
            for (size_t k = 0; k < yyjson_arr_size(refs); ++k)
                for (size_t n = 0; n < yyjson_arr_size(all); ++n) {
                    yyjson_val *rm = sc_at(&b->c, all, n);
                    if (seq(sf(rm, "module_id"), sf(sc_at(&b->c, refs, k), "module_id")) &&
                        contains(&b->c, sf(rm, "atomic_module_ids"), sc_at(&b->c, atoms, j)))
                        found = true;
                }
            if (!found)
                return false;
        }
    }
    return true;
}
static bool report_contains_cached(Build *b, yyjson_val *report, ScIndexEntry *factor, size_t report_index) {
    uint64_t mask = report_index < 64 ? UINT64_C(1) << report_index : 0;
    if (mask && (factor->report_known & mask))
        return (factor->report_allowed & mask) != 0;
    bool allowed = report_contains(b, report, factor->value);
    if (b->c.status == BC_OK && mask) {
        factor->report_known |= mask;
        if (allowed)
            factor->report_allowed |= mask;
    }
    return allowed;
}
static void assembly_ownership(Build *b) {
    size_t bytes = 0, count = 0;
    if (!bc_size_multiply(b->pools[MATERIALS].count, sizeof(yyjson_val *), &bytes)) {
        (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "assembly_path",
                   "Assembly ownership index exceeds the record limit");
        return;
    }
    yyjson_val **scopes = bc_alloc(b->c.a, bytes ? bytes : 1);
    if (!scopes) {
        soom(&b->c);
        return;
    }
    for (size_t i = 0; i < b->pools[MATERIALS].count && step(&b->c); ++i) {
        yyjson_val *use = b->pools[MATERIALS].items[i];
        if (sis(sf(use, "inclusion"), "included") && scope_included(b, sf(use, "physical_scope_id")))
            scopes[count++] = sf(use, "physical_scope_id");
    }
    qsort(scopes, count, sizeof(*scopes), scope_compare);
    for (size_t i = 0; i < b->pools[MATERIALS].count && step(&b->c); ++i) {
        yyjson_val *use = b->pools[MATERIALS].items[i];
        if (!sis(sf(use, "inclusion"), "included") || !scope_included(b, sf(use, "physical_scope_id")))
            continue;
        yyjson_val *path = sf(use, "assembly_path");
        for (size_t j = 0; j < yyjson_arr_size(path) && step(&b->c); ++j) {
            yyjson_val *ancestor = sc_at(&b->c, path, j);
            if (bsearch(&ancestor, scopes, count, sizeof(*scopes), scope_compare)) {
                (void)serr(&b->c, BC_INVALID_INPUT, "ASSEMBLY_COMPONENT_SCOPE_OVERLAP", "assembly_path",
                           "A whole assembly and its component cannot both own the same physical scope");
                break;
            }
        }
    }
    bc_free(b->c.a, scopes);
}
static BcStatus categorical_source_step(void *context) {
    Sc *c = context;
    (void)step(c);
    return c->status;
}
static BcStatus conversion_source_evidence(void *context, yyjson_val *ids, bool *accepted, BcError *error) {
    Build *b=context; (void)error; *accepted=true;
    yyjson_arr_iter it=yyjson_arr_iter_with(ids); yyjson_val *id;
    while((id=yyjson_arr_iter_next(&it))&&step(&b->c)) {
        yyjson_val *source=pfind(b,EVIDENCE,id);
        if(!source||!reviewed(b,"Evidence",source,"evidence_anchor"))*accepted=false;
    }
    return b->c.status;
}
static BcStatus conversion_source_step(void *context, BcError *error) {
    Build *b=context; (void)error; (void)step(&b->c); return b->c.status;
}
static bool quantity_basis_path(Build *b, yyjson_val *quantity, yyjson_val *use,
                                  yyjson_val *product, yyjson_val *basis, yyjson_val *mapping, const char *direct_error) {
    BcQuantityBasisContext context={.allocator=b->c.a,.schemas=b->c.schemas,
        .quantity=quantity,.material_use=use,.product=product,
        .registry=sf(b->s->methodology_profile,"module_registry"),.reference_basis=basis,
        .evidence=conversion_source_evidence,.step=conversion_source_step,.context=b,
        .profile=b->s->methodology_profile};
    BcQuantityBasisResult result={0};
    if(b->c.status==BC_OK)b->c.status=bc_quantity_basis_resolve(&context,&result,b->c.error);
    if(b->c.status==BC_OK&&result.compatible&&result.profile_marker[0])
        b->c.status=bc_quantity_basis_mapping(&context,&result,mapping,b->c.error);
    bool compatible=result.compatible;
    if(b->c.status==BC_OK&&!compatible)
        (void)serr(&b->c,BC_INVALID_INPUT,
                   seq(sf(quantity,"unit"),sf(basis,"unit"))?direct_error:result.code?result.code:"QUANTITY_CONVERSION_PATH_MISSING",
                   "reference_basis","Selected quantity requires an exact reviewed product-owned conversion with compatible output meaning");
    if(b->c.status==BC_OK&&result.converted) {
        if(b->derived_count==b->derived_capacity) {
            size_t n=b->derived_capacity?b->derived_capacity*2:8,bytes=0;
            if(n>b->c.limits.max_records||!bc_size_multiply(n,sizeof(*b->derived_conversions),&bytes))
                (void)serr(&b->c,BC_RESOURCE_LIMIT,"SCENARIO_RECORD_LIMIT","conversions","Derived conversion ownership exceeds the record bound");
            else {
                void *next=bc_resize(b->c.a,b->derived_conversions,b->derived_capacity*sizeof(*b->derived_conversions),bytes);
                if(!next)soom(&b->c);else {b->derived_conversions=next;b->derived_capacity=n;}
            }
        }
        if(b->c.status==BC_OK) {
            b->derived_conversions[b->derived_count++]=result.conversions;
            result.conversions=(BcJson){0};
            yyjson_arr_iter it=yyjson_arr_iter_with(yyjson_doc_get_root(b->derived_conversions[b->derived_count-1].doc));
            yyjson_val *record;while((record=yyjson_arr_iter_next(&it))&&step(&b->c))(void)padd(b,CONVERSIONS,record);
        }
    }
    bc_quantity_basis_result_free(&result);
    return compatible&&b->c.status==BC_OK;
}
static void derive_material(Build *b, yyjson_val *use, yyjson_val *reports,
                            const BcCategoricalOrderRegistry *categorical, bool ordinal_sensitive) {
    do {
        if (sis(sf(use, "inclusion"), "excluded"))
            continue;
        if (!sis(sf(use, "inclusion"), "included")) {
            (void)serr(&b->c, BC_INVALID_INPUT, "MATERIAL_SCOPE_UNRESOLVED", "material_uses",
                       "Unresolved material inclusion prevents scenario calculation");
            break;
        }
        if (!scope_included(b, sf(use, "physical_scope_id")))
            continue;
        if (sf(use, "fraction") && !sis(sf(use, "fraction"), "1")) {
            (void)serr(&b->c, BC_CAPABILITY_UNAVAILABLE, "MATERIAL_FRACTION_UNSUPPORTED", "material_uses",
                       "Fractional assembly quantities require an explicit disjoint allocation closure");
            break;
        }
        yyjson_val *qs = for_use(b, SELECTIONS, "material_use_id", use, false),
                   *mapping = for_use(b, MAPPINGS, "material_use_id", use, true);
        if (!mapping) {
            (void)serr(&b->c, BC_INVALID_INPUT, "MAPPING_SELECTION_MISSING", "mapping_decisions",
                       "Each included material requires an explicit accepted product mapping");
            break;
        }
        yyjson_val *q = pfind(b, QUANTITIES,
                              qs ? sf(qs, "quantity_observation_id") : sf(use, "quantity_observation_id")),
                   *product = pfind(b, PRODUCTS, sf(sf(mapping, "product_revision"), "id"));
        if (!q || !product) {
            (void)serr(&b->c, BC_INVALID_INPUT, "SCENARIO_SOURCE_MISSING", "material_uses",
                       "Material quantity or selected product is absent from pinned sources");
            break;
        }
        if (!reviewed(b, "QuantityObservation", q, "quantity_value") ||
            !reviewed(b, "MappingDecision", mapping, "mapping"))
            break;
        if (ordinal_sensitive || bc_categorical_order_marked(mapping)) {
            yyjson_val *ordinal_rule = pfind(b, RULES, sf(sf(mapping, "mapping_rule_revision"), "id"));
            yyjson_val *rule_application = pfind(b, REQUIREMENTS, sf(sf(ordinal_rule, "application_requirements_revision"), "id"));
            if (!ordinal_rule || !spin(sf(ordinal_rule, "application_requirements_revision"), rule_application)) {
                (void)serr(&b->c, BC_INVALID_INPUT, "CATEGORICAL_REQUIREMENT_PIN", "application_requirements_revision",
                           "Ordinal mapping must resolve the rule's exact immutable application requirements");
                break;
            }
            b->c.status = bc_categorical_order_mapping(categorical,
                pfind(b, REQUIREMENTS, sf(use, "application_requirements_revision_id")),
                rule_application,
                product, mapping, b->c.error);
            if (b->c.status != BC_OK)
                break;
        }
        if (!sis(sf(q, "value_state"), "known")) {
            (void)serr(&b->c, BC_INVALID_INPUT, "QUANTITY_NOT_KNOWN", "quantity_observations",
                       "Selected material quantity must be known");
            break;
        }
        if (!quantity_basis_path(b,q,use,product,sf(product,"reference_basis"),mapping,"QUANTITY_PRODUCT_MEASUREMENT_SEMANTICS_MISMATCH"))
            break;
        char event_id[37], flow_id[37];
        yyjson_mut_val *event = initial_event(b, use, event_id);
        if (!event)
            break;
        (void)sapp(&b->c, b->events, event);
        yyjson_mut_val *key = semantic_key(b, "installed-product", use, NULL, q);
        (void)sapp(&b->c, key, sstr(&b->c, event_id));
        yyjson_mut_val *product_pin=sobj(&b->c),*mapping_pin=sobj(&b->c),*quantity_pin=sobj(&b->c);
        yyjson_val *pin_sources[]={product,mapping,q};yyjson_mut_val *pins[]={product_pin,mapping_pin,quantity_pin};
        for(size_t j=0;j<3;j++){(void)sput(&b->c,pins[j],"id",scopy(&b->c,sf(pin_sources[j],"id")));(void)sput(&b->c,pins[j],"content_hash",scopy(&b->c,sf(pin_sources[j],"content_hash")));(void)sapp(&b->c,key,pins[j]);}

        if (sc_uuid(&b->c, key, flow_id) != BC_OK)
            break;
        yyjson_mut_val *flow = sobj(&b->c);
        meta(b, flow, flow_id, false);
        yyjson_mut_obj_remove_key(flow,"created_at");yyjson_mut_obj_remove_key(flow,"created_by");
        (void)sput(&b->c,flow,"created_at",scopy(&b->c,sf(q,"created_at")));
        (void)sput(&b->c,flow,"created_by",scopy(&b->c,sf(q,"created_by")));
        (void)sput(&b->c, flow, "event_id", sstr(&b->c, event_id));
        (void)sput(&b->c, flow, "scope_id", scopy(&b->c, sf(use, "physical_scope_id")));
        (void)sput(&b->c, flow, "purpose", sstr(&b->c, "installed_product"));
        yyjson_mut_val *activity = sobj(&b->c);
        (void)sput(&b->c, activity, "value", scopy(&b->c, sf(q, "value")));
        (void)sput(&b->c, activity, "unit", scopy(&b->c, sf(q, "unit")));
        (void)sput(&b->c, flow, "activity", activity);
        (void)sput(&b->c, flow, "quantity_observation_id", scopy(&b->c, sf(q, "id")));
        (void)sseal(&b->c, flow, BC_CANONICAL_BASE, "record", "content_hash");
        (void)sapp(&b->c, b->flows, flow);
        bool any = false;
        for (size_t r = 0; r < yyjson_arr_size(reports) && step(&b->c); ++r) {
            yyjson_val *report = sc_at(&b->c, reports, r);
            yyjson_mut_val *selection = sobj(&b->c), *ids = sarr(&b->c);
            size_t selected = 0;
            ScFieldIndex *factors =
                sc_field_index(&b->c, b->c.index, "ImpactObservation", "product_variant_id");
            yyjson_val *variant = sf(product, "product_variant_id");
            for (size_t f = sc_field_first(factors, variant);
                 sc_field_matches(factors, f, variant) && step(&b->c); ++f) {
                yyjson_val *factor = factors->entries[f].value;
                if (!seq(sf(factor, "product_variant_id"), sf(product, "product_variant_id")) ||
                    !contains(&b->c, sf(product, "declaration_revision_ids"),
                              sf(factor, "declaration_revision_id")) ||
                    !production_factor(factor) || !report_contains_cached(b, report, &factors->entries[f], r))
                    continue;
                bool associated=false,selected_factor=true;
                yyjson_val *declaration=pfind(b,DECLARATIONS,sf(factor,"declaration_revision_id"));
                if(b->c.status==BC_OK)b->c.status=bc_epd_source_set_eligibility(b->c.a,b->c.schemas,b->epd_source_sets,declaration,product,factor,&associated,&selected_factor,b->c.error);
                if(b->c.status!=BC_OK)break;
                if(!selected_factor)continue;
                if (!quantity_basis_path(b,q,use,product,sf(factor,"reference_basis"),mapping,"QUANTITY_FACTOR_MEASUREMENT_SEMANTICS_MISMATCH"))
                    break;
                if (!reviewed(b, "ImpactObservation", factor, "impact_value"))
                    break;
                (void)sapp(&b->c, ids, scopy(&b->c, sf(factor, "id")));
                ++selected;
            }
            if (selected) {
                (void)sput(&b->c, selection, "physical_flow_id", sstr(&b->c, flow_id));
                (void)sput(&b->c, selection, "event_id", sstr(&b->c, event_id));
                (void)sput(&b->c, selection, "scope_id", scopy(&b->c, sf(use, "physical_scope_id")));
                (void)sput(&b->c, selection, "report_set_id", scopy(&b->c, sf(report, "report_set_id")));
                (void)sput(&b->c, selection, "factor_observation_ids", ids);
                (void)sapp(&b->c, b->selections, selection);
                any = true;
            }
        }
        if (!any)
            (void)serr(&b->c, BC_INVALID_INPUT, "FACTOR_SELECTION_MISSING", "factor_observations",
                       "Selected product has no pinned production impact for any report set");
    } while (false);
}
static void derive(Build *b) {
    yyjson_val *reports = sf(b->s->methodology_profile, "report_sets");
    BcCategoricalOrderRegistry categorical;
    if (b->c.status == BC_OK)
        b->c.status = bc_categorical_order_registry(b->s->methodology_profile, &categorical,
                                                   categorical_source_step, &b->c, b->c.error);
    bool ordinal_sensitive = b->c.status == BC_OK && categorical.count > 0;
    for (size_t i = 0; b->c.status == BC_OK && !ordinal_sensitive && i < b->pools[REQUIREMENTS].count; ++i)
        b->c.status = bc_categorical_order_requirements(&categorical,
            b->pools[REQUIREMENTS].items[i], &ordinal_sensitive, b->c.error);
    for (size_t i = 0; i < b->pools[MATERIALS].count && step(&b->c); ++i)
        derive_material(b, b->pools[MATERIALS].items[i], reports, &categorical, ordinal_sensitive);
}

static void unsupported(Build *b) {
    if (b->pools[OVERRIDES].count)
        (void)serr(&b->c, BC_CAPABILITY_UNAVAILABLE, "BASE_PHYSICAL_CLOSURE_UNSUPPORTED", "lifecycle_plan",
                   "This source closure requires an explicit supported whole-life route");
}
static void keep_binding(Build *b, size_t pool, yyjson_val *subject, yyjson_val *chosen) {
    Pool *p = &b->pools[pool];
    size_t write = 0;
    for (size_t i = 0; i < p->count; ++i)
        if (!seq(sf(p->items[i], "material_use_id"), subject) || seq(sf(p->items[i], "id"), sf(chosen, "id")))
            p->items[write++] = p->items[i];
    p->count = write;
    (void)pool_reindex(b, p);
}
static bool pinned_pool(Build *b, size_t pool, yyjson_val *ref) {
    yyjson_val *v = pfind(b, pool, sf(ref, "id"));
    if (!v || !spin(ref, v)) {
        (void)serr(&b->c, BC_INVALID_INPUT, "SCENARIO_CHANGE_PIN_MISMATCH", "new_value",
                   "Typed change must resolve to its exact pinned effective source record");
        return false;
    }
    return true;
}
static bool exact_ref_in(yyjson_val *refs,yyjson_val *wanted) {
    for(size_t i=0;i<yyjson_arr_size(refs);i++)if(seq(yyjson_arr_get(refs,i),wanted))return true;
    return false;
}
static void physical_change_scope(Build *b,yyjson_val *change,yyjson_val *scope) {
    if(!scope||!contains(&b->c,sf(change,"affected_scope_ids"),scope))
        (void)serr(&b->c,BC_INVALID_INPUT,"PHYSICAL_CHANGE_SCOPE_MISMATCH","affected_scope_ids","Typed physical change must include every actual source scope; caller scope labels do not replace source-derived ownership");
}
static yyjson_val *old_lifecycle(Build *b,yyjson_val *ref) {
    ScIndexEntry *entry=sc_index_entry(&b->c,b->source_index,"LifecyclePlan",sf(ref,"id"));
    if(entry&&spin(ref,entry->value))return entry->value;
    for(size_t i=0;i<b->s->record_count&&step(&b->c);i++){
        const BcScenarioRecord *r=&b->s->records[i];
        if(!strcmp(r->definition,"RevisionedResource")&&sis(sf(r->value,"resource_type"),"lifecycle_plan")&&spin(ref,sf(r->value,"payload")))return sf(r->value,"payload");
    }
    (void)serr(&b->c,BC_INVALID_INPUT,"LIFECYCLE_PREVIOUS_SOURCE_MISSING","previous_value","Previous lifecycle plan must resolve to exact immutable parent content");return NULL;
}
static bool value_in(Sc *c,yyjson_val *rows,yyjson_val *wanted) {
    for(size_t i=0;i<yyjson_arr_size(rows)&&step(c);i++)if(seq(sc_at(c,rows,i),wanted))return true;
    return false;
}
static void lifecycle_changed_scopes(Build *b,yyjson_val *change,yyjson_val *before,yyjson_val *after) {
    const char *arrays[]={"events","service_lives","end_of_life_routes","process_overrides"};
    for(size_t a=0;a<4;a++)for(size_t pass=0;pass<2;pass++){
        yyjson_val *rows=sf(pass?before:after,arrays[a]),*other=sf(pass?after:before,arrays[a]);
        for(size_t i=0;i<yyjson_arr_size(rows)&&step(&b->c);i++){
            yyjson_val *row=sc_at(&b->c,rows,i);if(value_in(&b->c,other,row))continue;
            yyjson_val *scope=sf(row,"physical_scope_id");
            if(a==3){
                ScIndexEntry *entry=sc_index_entry(&b->c,b->source_index,"CalculationLine",sf(row,"source_contribution_id"));
                scope=entry?sf(entry->value,"scope_id"):NULL;
            }else if(a){
                yyjson_val *material=pfind(b,MATERIALS,sf(row,"material_use_id"));
                if(!material){ScIndexEntry *entry=sc_index_entry(&b->c,b->source_index,"MaterialUseRevision",sf(row,"material_use_id"));material=entry?entry->value:NULL;}
                scope=sf(material,"physical_scope_id");
            }
            physical_change_scope(b,change,scope);
        }
    }
}
static void changes_list(Build *b, yyjson_val *list) {
    for (size_t i = 0; i < yyjson_arr_size(list) && step(&b->c); ++i) {
        yyjson_val *change = sc_at(&b->c, list, i), *subject = sf(change, "subject_id"),
                   *after = sf(change, "new_value"), *before = sf(change, "previous_value");
        for (size_t j = 0; j < i; ++j) {
            yyjson_val *old = sc_at(&b->c, list, j);
            if (seq(subject, sf(old, "subject_id")) && seq(sf(change, "field_path"), sf(old, "field_path")))
                (void)serr(&b->c, BC_CAPABILITY_UNAVAILABLE, "MULTISTEP_CHANGE_UNSUPPORTED", "changes",
                           "Repeated updates to one binding require their explicit parent materialization");
        }
        if (sis(sf(change, "type"), "product_substitution")) {
            yyjson_val *mapping = source(b, "MappingDecision", sf(after, "mapping_decision_revision"));
            yyjson_val *use = mapping ? pfind(b, MATERIALS, sf(mapping, "material_use_id")) : NULL;
            yyjson_val *original =
                use && seq(sf(use, "id"), subject) ? use : source(b, "MaterialUseRevision", subject);
            if (!use || !original || !mapping ||
                !seq(sf(original, "physical_scope_id"), sf(use, "physical_scope_id")) ||
                !seq(sf(mapping, "product_revision"), sf(after, "product_revision")) ||
                !contains(&b->c, sf(change, "affected_scope_ids"), sf(use, "physical_scope_id"))) {
                (void)serr(
                    &b->c, BC_INVALID_INPUT, "SUBSTITUTION_SUBJECT_MISMATCH", "changes",
                    "Product substitution must bind its exact material scope and reviewed product mapping");
                continue;
            }
            if (!pinned_pool(b, PRODUCTS, sf(after, "product_revision")) ||
                !pinned_pool(b, REQUIREMENTS, sf(after, "application_requirements_revision")) ||
                !seq(sf(sf(after, "application_requirements_revision"), "id"),
                     sf(use, "application_requirements_revision_id")))
                continue;
            if (!yyjson_is_null(before)) {
                yyjson_val *previous = source(b, "MappingDecision", sf(before, "mapping_decision_revision"));
                (void)source(b, "ProductRevision", sf(before, "product_revision"));
                (void)source(b, "ApplicationRequirementSet", sf(before, "application_requirements_revision"));
                if (!previous || !seq(sf(previous, "material_use_id"), subject) ||
                    !seq(sf(previous, "product_revision"), sf(before, "product_revision")))
                    (void)serr(&b->c, BC_INVALID_INPUT, "SUBSTITUTION_PREVIOUS_STATE_MISMATCH",
                               "previous_value",
                               "Previous product state must resolve to its exact immutable mapping");
            }
            (void)padd(b, MAPPINGS, mapping);
            keep_binding(b, MAPPINGS, sf(use, "id"), mapping);
        } else if (sis(sf(change, "type"), "quantity_override")) {
            yyjson_val *selection = source(b, "QuantitySelection", sf(after, "quantity_selection_revision"));
            yyjson_val *use = selection ? pfind(b, MATERIALS, sf(selection, "material_use_id")) : NULL;
            yyjson_val *original =
                use && seq(sf(use, "id"), subject) ? use : source(b, "MaterialUseRevision", subject);
            yyjson_val *quantity =
                source(b, "QuantityObservation", sf(after, "quantity_observation_revision"));
            if (!use || !original || !selection || !quantity ||
                !seq(sf(original, "physical_scope_id"), sf(use, "physical_scope_id")) ||
                !seq(sf(selection, "quantity_observation_id"), sf(quantity, "id")) ||
                !contains(&b->c, sf(change, "affected_scope_ids"), sf(use, "physical_scope_id"))) {
                (void)serr(&b->c, BC_INVALID_INPUT, "QUANTITY_CHANGE_SUBJECT_MISMATCH", "changes",
                           "Quantity override must bind its exact selected material quantity");
                continue;
            }
            if (!yyjson_is_null(before)) {
                yyjson_val *old = source(b, "QuantitySelection", sf(before, "quantity_selection_revision"));
                yyjson_val *old_quantity =
                    source(b, "QuantityObservation", sf(before, "quantity_observation_revision"));
                if (!old || !old_quantity || !seq(sf(old, "material_use_id"), subject) ||
                    !seq(sf(old, "quantity_observation_id"), sf(old_quantity, "id")))
                    (void)serr(&b->c, BC_INVALID_INPUT, "QUANTITY_PREVIOUS_STATE_MISMATCH", "previous_value",
                               "Previous quantity state must resolve to its exact immutable selection");
            }
            (void)padd(b, QUANTITIES, quantity);
            (void)padd(b, SELECTIONS, selection);
            keep_binding(b, SELECTIONS, sf(use, "id"), selection);
        } else if (sis(sf(change,"type"),"transport_change") || sis(sf(change,"type"),"energy_change")) {
            bool transport=sis(sf(change,"type"),"transport_change");size_t pool=transport?TRANSPORT:ENERGY;
            yyjson_val *refs=sf(after,transport?"transport_plan_revisions":"energy_input_revisions");
            if(yyjson_arr_size(refs)!=b->pools[pool].count)
                (void)serr(&b->c,BC_INVALID_INPUT,"PHYSICAL_CHANGE_BINDING_MISMATCH","new_value","Typed physical change must select the complete exact proposed resource payload");
            for(size_t j=0;j<yyjson_arr_size(refs)&&step(&b->c);j++)(void)pinned_pool(b,pool,sc_at(&b->c,refs,j));
            if(transport)for(size_t j=0;j<yyjson_arr_size(refs)&&step(&b->c);j++){
                yyjson_val *reference=sc_at(&b->c,refs,j);if(exact_ref_in(sf(before,"transport_plan_revisions"),reference))continue;
                yyjson_val *plan=pfind(b,TRANSPORT,sf(reference,"id"));ScIndexEntry *entry=sc_index_entry(&b->c,b->source_index,"PhysicalFlow",sf(plan,"physical_flow_id"));
                physical_change_scope(b,change,entry?sf(entry->value,"scope_id"):NULL);
            }
            if(!transport&&!contains(&b->c,sf(change,"affected_scope_ids"),sf(b->s->project_revision,"project_id")))
                (void)serr(&b->c,BC_INVALID_INPUT,"ENERGY_CHANGE_SCOPE_MISMATCH","affected_scope_ids","Project annual energy change must explicitly include its actual logical project scope");
        } else if (sis(sf(change,"type"),"lifecycle_change")) {
            if(!spin(sf(after,"lifecycle_plan_revision"),b->lifecycle))
                (void)serr(&b->c,BC_INVALID_INPUT,"LIFECYCLE_CHANGE_BINDING_MISMATCH","new_value","Lifecycle change must pin the complete selected plan");
            yyjson_val *refs=sf(after,"water_input_revisions");
            if(yyjson_arr_size(refs)!=b->pools[WATER].count)
                (void)serr(&b->c,BC_INVALID_INPUT,"WATER_CHANGE_BINDING_MISMATCH","new_value","Lifecycle change must pin every selected water input");
            for(size_t j=0;j<yyjson_arr_size(refs)&&step(&b->c);j++)(void)pinned_pool(b,WATER,sc_at(&b->c,refs,j));
            lifecycle_changed_scopes(b,change,old_lifecycle(b,sf(before,"lifecycle_plan_revision")),b->lifecycle);
            if(!seq(sf(before,"water_input_revisions"),refs))physical_change_scope(b,change,sf(b->s->project_revision,"project_id"));
        } else if (sis(sf(change, "type"), "scope_change")) {
            if (!spin(sf(after, "assessment_scope_revision"), b->scope))
                (void)serr(&b->c, BC_INVALID_INPUT, "SCOPE_CHANGE_PIN_MISMATCH", "new_value",
                           "Scope change must match the scenario's exact resource payload");
            yyjson_val *refs = sf(after, "application_requirement_set_revisions");
            for (size_t j = 0; j < yyjson_arr_size(refs); ++j)
                (void)pinned_pool(b, REQUIREMENTS, sc_at(&b->c, refs, j));
        } else {
            (void)serr(&b->c, BC_CAPABILITY_UNAVAILABLE, "SCENARIO_CHANGE_CLOSURE_UNSUPPORTED", "changes",
                       "This typed change requires an unsupported physical process closure");
        }
    }
}
typedef struct {
    yyjson_val *change, *material;
    size_t depth, position;
    unsigned kind;
} InheritedBinding;
static int binding_order(const void *left, const void *right) {
    const InheritedBinding *a = left, *b = right;
    int order = (a->kind > b->kind) - (a->kind < b->kind);
    if (!order)
        order = sc_view_compare(bc_json_string(a->material), bc_json_string(b->material));
    if (!order)
        order = (a->depth > b->depth) - (a->depth < b->depth);
    return order ? order : (a->position > b->position) - (a->position < b->position);
}
static bool same_binding(const InheritedBinding *a, const InheritedBinding *b) {
    return a->kind == b->kind && seq(a->material, b->material);
}
static void changes(Build *b) {
    yyjson_val *current = sf(b->s->scenario_revision, "changes");
    if (b->lineage_count < 2 || b->c.status != BC_OK) {
        changes_list(b, current);
        return;
    }
    size_t capacity = 0, bytes = 0;
    for (size_t depth = 0; depth < b->lineage_count && step(&b->c); ++depth) {
        size_t n = yyjson_arr_size(sf(b->lineage[depth], "changes"));
        if (n > b->c.limits.max_records - capacity) {
            (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT", "changes",
                       "Scenario lineage change selection exceeds its record budget");
            return;
        }
        capacity += n;
    }
    if (!capacity) {
        changes_list(b, current);
        return;
    }
    if (!bc_size_multiply(capacity, sizeof(InheritedBinding), &bytes)) {
        (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "changes",
                   "Scenario lineage binding size overflow");
        return;
    }
    InheritedBinding *bindings = bc_alloc(b->c.a, bytes);
    if (!bindings) {
        soom(&b->c);
        return;
    }
    size_t count = 0;
    for (size_t depth = 0; depth < b->lineage_count && step(&b->c); ++depth) {
        yyjson_val *list = sf(b->lineage[depth], "changes");
        for (size_t i = 0; i < yyjson_arr_size(list) && step(&b->c); ++i) {
            yyjson_val *change = sc_at(&b->c, list, i), *type = sf(change, "type");
            bool mapping = sis(type, "product_substitution"), quantity = sis(type, "quantity_override");
            if (!mapping && !quantity)
                continue; /* Resource/scope state is pinned in the current revision. */
            const char *definition = mapping ? "MappingDecision" : "QuantitySelection";
            yyjson_val *ref = sf(sf(change, "new_value"),
                                 mapping ? "mapping_decision_revision" : "quantity_selection_revision");
            ScIndexEntry *entry = sc_index_entry(&b->c, b->source_index, definition, sf(ref, "id"));
            yyjson_val *material = entry ? sf(entry->value, "material_use_id") : sf(change, "subject_id");
            bindings[count++] = (InheritedBinding){change, material, depth, i, mapping ? 0u : 1u};
        }
    }
    qsort(bindings, count, sizeof(*bindings), binding_order);
    yyjson_mut_val *inherited = sarr(&b->c);
    for (size_t i = 0; i < count && step(&b->c);) {
        size_t next = i + 1;
        while (next < count && same_binding(&bindings[i], &bindings[next]) && step(&b->c))
            ++next;
        if (bindings[i].depth && pfind(b, MATERIALS, bindings[i].material)) {
            if (i + 1 < next && bindings[i + 1].depth == bindings[i].depth) {
                (void)serr(&b->c, BC_CAPABILITY_UNAVAILABLE, "MULTISTEP_CHANGE_UNSUPPORTED", "changes",
                           "An ancestor repeats updates to the same active binding");
                break;
            }
            /* Only the nearest effective binding is materialized. Its exact
               source pin, active scope, resource membership and current review
               are checked by the same path as a current typed change. */
            (void)sapp(&b->c, inherited, scopy(&b->c, bindings[i].change));
        }
        i = next;
    }
    yyjson_doc *selected = simut(&b->c, inherited);
    if (selected && b->c.status == BC_OK)
        changes_list(b, yyjson_doc_get_root(selected));
    yyjson_doc_free(selected);
    bc_free(b->c.a, bindings);
    changes_list(b, current);
}
static void ancestry(Build *b) {
    yyjson_val *current = b->s->scenario_revision, *seen[64] = {0};
    size_t count = 0;
    while (current && step(&b->c)) {
        for (size_t i = 0; i < count; ++i)
            if (seq(sf(seen[i], "id"), sf(current, "id"))) {
                (void)serr(&b->c, BC_INVALID_INPUT, "SCENARIO_CYCLE", "parent_revision",
                           "Immutable scenario ancestry contains a cycle");
                return;
            }
        if (count == 64) {
            (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_ANCESTRY_LIMIT", "parent_revision",
                       "Scenario ancestry exceeds its depth budget");
            return;
        }
        seen[count++] = current;
        b->lineage[b->lineage_count++] = current;
        if (!seq(sf(current, "project_id"), sf(b->s->project_revision, "project_id")) ||
            !seq(sf(current, "workspace_id"), sf(b->s->project_revision, "workspace_id"))) {
            (void)serr(&b->c, BC_INVALID_INPUT, "SCENARIO_ANCESTOR_SCOPE_MISMATCH", "parent_revision",
                       "Scenario ancestor belongs to another project or workspace");
            return;
        }
        yyjson_val *parent = sf(current, "parent_revision");
        if (yyjson_is_null(parent))
            break;
        current = source(b, "ScenarioRevision", parent);
    }
    yyjson_val *baseline = sf(b->s->scenario_revision, "baseline_revision");
    if (!yyjson_is_null(baseline))
        (void)source(b, "ScenarioRevision", baseline);
}
static void graph(Build *b) {
    ScGraph g = {0};
    (void)sc_graph_prepare(&b->c, sf(b->s->scenario_revision, "dependency_nodes"),
                           sf(b->s->scenario_revision, "dependency_edges"), b->c.index, &g);
    sc_graph_free(b->c.a, &g);
}
static BcStatus build_base_internal(BcAllocator *a, BcSchemaRegistry *schemas,
                                    const BcScenarioSources *sources, const BcScenarioMetadata *metadata,
                                    const BcScenarioLimits *limits, BcJson *out, BcError *error,
                                    bool describe_only, BcScenarioDiagnostics *diagnostics, yyjson_val *epd_source_sets, bool inspection_only) {
    if (diagnostics)
        *diagnostics = (BcScenarioDiagnostics){.stage = "arguments"};
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !sources || !metadata || !out || (!sources->records && sources->record_count) ||
        !metadata->bundle_id || !metadata->created_at || !metadata->created_by || !metadata->engine_version)
        return bc_error(error, BC_INVALID_INPUT, "SCENARIO_ARGUMENT_INVALID", "",
                        "Scenario sources and publication metadata are required");
    Build b = {
        .c = {.a = a, .schemas = schemas, .error = error, .limits = limits ? *limits : bc_scenario_limits()},
        .s = sources,
        .metadata = metadata,.epd_source_sets=epd_source_sets};
    pool_init(&b);
    if (sources->record_count > b.c.limits.max_records)
        return bc_error(error, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT", "",
                        "Source collection exceeds its record limit");
    for (size_t i = 0; i < sources->record_count; ++i)
        if (!sources->records[i].definition || !sources->records[i].value)
            return bc_error(error, BC_INVALID_INPUT, "SCENARIO_ARGUMENT_INVALID", "records",
                            "Each source record requires an exact schema kind and immutable value");
    if (!sdoc(&b.c))
        return b.c.status;
    b.source_index = sc_index_create(&b.c, sources->records, sources->record_count);
    (void)schema(&b.c, "base", "Project", sources->project_revision);
    (void)schema(&b.c, "base", "MethodologyProfileRevision", sources->methodology_profile);
    (void)schema(&b.c, "base", "ScenarioRevision", sources->scenario_revision);
    (void)seal_check(&b.c, BC_CANONICAL_BASE, sources->project_revision, "record", "content_hash");
    (void)seal_check(&b.c, BC_CANONICAL_BASE, sources->methodology_profile, "record", "content_hash");
    (void)seal_check(&b.c, BC_CANONICAL_BASE, sources->scenario_revision, "record", "content_hash");
    if (!sis(sf(sources->scenario_revision, "state"), "current"))
        (void)serr(&b.c, BC_INVALID_INPUT, "SCENARIO_NOT_CURRENT", "scenario_revision",
                   "Scenario dependencies must be current");
    yyjson_val *nodes = sf(sources->scenario_revision, "dependency_nodes");
    for (size_t i = 0; i < yyjson_arr_size(nodes); ++i)
        if (!sis(sf(sc_at(&b.c, nodes, i), "state"), "current"))
            (void)serr(&b.c, BC_INVALID_INPUT, "SCENARIO_DEPENDENCY_NOT_CURRENT", "dependency_nodes",
                       "Scenario contains stale, missing or conditional dependencies");
    const char *stage = "roots";
    if (b.c.status == BC_OK) {
        stage = "ancestry";
        ancestry(&b);
        if (b.c.status == BC_OK)
            stage = "resources";
        resources(&b);
        if (b.c.status == BC_OK)
            stage = "datasets";
        datasets(&b);
        if (b.c.status == BC_OK)
            stage = "auxiliaries";
        auxiliaries(&b);
        if (b.c.status == BC_OK)
            stage = "changes";
        changes(&b);
        if (b.c.status == BC_OK)
            stage = "selected_reviews";
        selected_reviews(&b);
        if (b.c.status == BC_OK)
            stage = "unsupported";
        unsupported(&b);
        if (b.c.status == BC_OK)
            stage = "closure";
        closure(&b);
        if (b.c.status == BC_OK)
            stage = "graph";
        graph(&b);
    }
    b.root = sobj(&b.c);
    b.flows = sarr(&b.c);
    b.selections = sarr(&b.c);
    b.events = sarr(&b.c);
    if (b.c.status == BC_OK && !describe_only) {
        stage = "assembly-ownership";
        assembly_ownership(&b);
    }
    if (b.c.status == BC_OK && !describe_only) {
        stage = "derive";
        derive(&b);
    }
    if (b.c.status == BC_OK && !describe_only) {
        stage="physical-sources";
        ScBasePhysical physical={.c=&b.c,.sources=sources,.source_index=b.source_index,.scope=b.scope,
            .lifecycle=b.lifecycle,.epd_source_sets=b.epd_source_sets,.flows=b.flows,.events=b.events,
            .selections=b.selections,.owner=&b,.reviewed=physical_reviewed,.inspection_only=inspection_only,
            .scope_ids=b.scope_ids,.scope_count=b.scope_count};
        (void)sc_base_physical_expand(&physical);
    }
    if (b.c.status == BC_OK && describe_only) {
        (void)sput(&b.c, b.root, "descriptor_kind", sstr(&b.c, "selected_source_closure_v1"));
        (void)sput(&b.c, b.root, "project_revision", scopy(&b.c, sources->project_revision));
        (void)sput(&b.c, b.root, "methodology_profile", scopy(&b.c, sources->methodology_profile));
        (void)sput(&b.c, b.root, "scenario_revision", scopy(&b.c, sources->scenario_revision));
        if(yyjson_arr_size(sources->maintenance_bindings)){
            (void)sput(&b.c,b.root,"lifecycle_plan",scopy(&b.c,b.lifecycle));
            (void)sput(&b.c,b.root,"assessment_scope",scopy(&b.c,b.scope));
        }
        for (size_t i = 0; i < POOL_COUNT; ++i) {
            yyjson_mut_val *array = sarr(&b.c);
            for (size_t j = 0; j < b.pools[i].count; ++j)
                (void)sapp(&b.c, array, scopy(&b.c, b.pools[i].items[j]));
            (void)sput(&b.c, b.root, b.pools[i].name, array);
        }
    }
    if (b.c.status == BC_OK && !describe_only) {
        meta(&b, b.root, metadata->bundle_id, true);
        (void)sput(&b.c, b.root, "project_id", scopy(&b.c, sf(sources->project_revision, "project_id")));
        (void)sput(&b.c, b.root, "scenario_revision", scopy(&b.c, sources->scenario_revision));
        (void)sput(&b.c, b.root, "project_revision", scopy(&b.c, sources->project_revision));
        (void)sput(&b.c, b.root, "methodology_profile", scopy(&b.c, sources->methodology_profile));
        (void)sput(&b.c, b.root, "source_artifacts", scopy(&b.c, sources->source_artifacts));
        (void)sput(&b.c, b.root, "other_revision_refs", sarr(&b.c));
        (void)sput(&b.c, b.root, "engine_version", sstr(&b.c, metadata->engine_version));
        (void)sput(&b.c, b.root, "canonicalization_version", sstr(&b.c, "bim-lca-canonical-v1"));
        (void)sput(&b.c, b.root, "immutable", yyjson_mut_true(b.c.doc));
        (void)sput(&b.c, b.root, "model_mode", sstr(&b.c, "local_v1_single_active_model"));
        bool has_model = yyjson_is_obj(sources->active_model_revision);
        yyjson_mut_val *model_pin = has_model ? sobj(&b.c) : yyjson_mut_null(b.c.doc);
        if (has_model) {
            (void)sput(&b.c, model_pin, "id", scopy(&b.c, sf(sources->active_model_revision, "id")));
            (void)sput(&b.c, model_pin, "content_hash", scopy(&b.c, sf(sources->active_model_revision, "content_hash")));
        }
        (void)sput(&b.c, b.root, "active_model_revision", model_pin);
        (void)sput(&b.c, b.root, "assessment_scope", scopy(&b.c, b.scope));
        (void)sput(&b.c, b.root, "lifecycle_plan", scopy(&b.c, b.lifecycle));
        (void)sput(&b.c, b.root, "physical_flows", b.flows);
        (void)sput(&b.c, b.root, "factor_selections", b.selections);
        for (size_t i = 0; i < POOL_COUNT; ++i) {
            if (i == EVENTS) {
                (void)sput(&b.c, b.root, "lifecycle_events", b.events);
                continue;
            }
            yyjson_mut_val *arr = sarr(&b.c);
            for (size_t j = 0; j < b.pools[i].count; ++j)
                (void)sapp(&b.c, arr, scopy(&b.c, b.pools[i].items[j]));
            (void)sput(&b.c, b.root, b.pools[i].name, arr);
        }
        if(yyjson_arr_size(sources->maintenance_bindings)){
            stage="declared-maintenance";
            ScBasePhysical physical={.c=&b.c,.sources=sources,.source_index=b.source_index,.scope=b.scope,
                .lifecycle=b.lifecycle,.epd_source_sets=b.epd_source_sets,.flows=b.flows,.events=b.events,
                .selections=b.selections,.owner=&b,.reviewed=physical_reviewed,
                .scope_ids=b.scope_ids,.scope_count=b.scope_count};
            (void)sc_base_physical_maintenance(&physical,b.root);
        }
        if (yyjson_arr_size(sources->average_bindings)) {
            stage = "average-replacement-production";
            ScBasePhysical physical = {.c=&b.c,.sources=sources,.source_index=b.source_index,
                .scope=b.scope,.lifecycle=b.lifecycle,.epd_source_sets=b.epd_source_sets,
                .flows=b.flows,.events=b.events,.selections=b.selections,.owner=&b,
                .reviewed=physical_reviewed,.scope_ids=b.scope_ids,.scope_count=b.scope_count};
            (void)sc_base_physical_average(&physical,b.root);
        }
        if (sources->average_v2_application && b.c.status == BC_OK) {
            stage = "average-replacement-production-v2";
            BcAverageV2Limits application_limits = bc_average_v2_limits();
            application_limits.max_reference_checks = b.c.checks < b.c.limits.max_reference_checks ?
                b.c.limits.max_reference_checks - b.c.checks : 0;
            application_limits.cancelled = b.c.limits.cancelled;
            application_limits.cancellation_context = b.c.limits.cancellation_context;
            size_t application_checks = 0;
            b.c.status = bc_average_v2_application_apply(sources->average_v2_application, a, schemas,
                b.c.doc, b.root, &application_limits, &application_checks, error);
            if (application_checks > b.c.limits.max_reference_checks - b.c.checks)
                (void)serr(&b.c, BC_RESOURCE_LIMIT, "SCENARIO_REFERENCE_LIMIT", "",
                    "Average source application exceeds the cumulative source budget");
            else
                b.c.checks += application_checks;
        }
        (void)sseal(&b.c, b.root, BC_CANONICAL_BASE, "input", "input_hash");
    }
    if (diagnostics)
        *diagnostics = (BcScenarioDiagnostics){sources->record_count, b.closure_count, b.c.checks,
                                               yyjson_mut_arr_size(b.flows), stage};
    for (size_t i = 0; i < POOL_COUNT; ++i) {
        bc_free(a, b.pools[i].items);
        bc_free(a, b.pools[i].slots);
    }
    sc_index_free(a, b.source_index);
    sc_index_free(a, b.c.index);
    bc_free(a, b.scope_ids);
    bc_free(a, b.dataset_owners);
    bc_free(a, b.closure);
    for(size_t i=0;i<b.derived_count;i++)bc_json_free(&b.derived_conversions[i]);
    bc_free(a,b.derived_conversions);
    BcStatus status = sfinish(&b.c, b.root, out);
    if (status == BC_OK && !describe_only) {
        status=bc_epd_source_set_gate_bundle(a,schemas,epd_source_sets,yyjson_doc_get_root(out->doc),error);
        if(status!=BC_OK){bc_json_free(out);return status;}
        BcAverageReplacementLimits average_limits=bc_average_replacement_limits();
        average_limits.max_reference_checks=b.c.checks<b.c.limits.max_reference_checks?b.c.limits.max_reference_checks-b.c.checks:0;
        average_limits.cancelled=b.c.limits.cancelled;
        average_limits.cancellation_context=b.c.limits.cancellation_context;
        size_t average_checks=0;
        bool v2_application_validated = false;
        if (bc_average_v2_profile(sources->methodology_profile)) {
            BcAverageV2Limits v2_limits = bc_average_v2_limits();
            v2_limits.max_reference_checks = average_limits.max_reference_checks;
            v2_limits.cancelled = average_limits.cancelled;
            v2_limits.cancellation_context = average_limits.cancellation_context;
            status = bc_average_v2_application_gate(sources->average_v2_application, a, schemas,
                yyjson_doc_get_root(out->doc), &v2_limits, &average_checks, error);
            v2_application_validated = status == BC_OK;
        } else
            status=bc_average_replacement_gate_bundle(a,schemas,sources->average_bindings,
                yyjson_doc_get_root(out->doc),&average_limits,&average_checks,error);
        if(average_checks>b.c.limits.max_reference_checks-b.c.checks)
            status=bc_error(error,BC_RESOURCE_LIMIT,"SCENARIO_REFERENCE_LIMIT","","Average source validation exceeds its shared reference budget");
        else b.c.checks+=average_checks;
        if(diagnostics)diagnostics->reference_checks=b.c.checks;
        if(status!=BC_OK){bc_json_free(out);return status;}
        if (!inspection_only) {
            if (v2_application_validated) {
                BcCalculationLimits calculation_limits = bc_calculation_limits();
                /* One genuine initial-production line and one reviewed period
                 * B4 line per MU, only after the complete native V2 gate. */
                calculation_limits.max_lines = 20000;
                calculation_limits.max_reference_checks = 8000000u;
                status = bc_calculation_validate_base_ex(a, schemas, yyjson_doc_get_root(out->doc),
                                                          &calculation_limits, error);
            } else
                status = bc_calculation_validate_base(a, schemas, yyjson_doc_get_root(out->doc), error);
        }
        if (status != BC_OK)
            bc_json_free(out);
    }
    return status;
}

BcStatus bc_scenario_build_base(BcAllocator *a, BcSchemaRegistry *schemas, const BcScenarioSources *sources,
                                const BcScenarioMetadata *metadata, const BcScenarioLimits *limits,
                                BcJson *out, BcError *error) {
    return build_base_internal(a, schemas, sources, metadata, limits, out, error, false, NULL, NULL, false);
}
BcStatus sc_scenario_describe_base(BcAllocator *a, BcSchemaRegistry *schemas,
                                   const BcScenarioSources *sources, const BcScenarioMetadata *metadata,
                                   const BcScenarioLimits *limits, BcJson *out, BcError *error) {
    return build_base_internal(a, schemas, sources, metadata, limits, out, error, true, NULL, NULL, false);
}
BcStatus bc_scenario_describe_base(BcAllocator *a, BcSchemaRegistry *schemas,
                                   const BcScenarioSources *sources, const BcScenarioMetadata *metadata,
                                   const BcScenarioLimits *limits, BcJson *out, BcError *error) {
    return sc_scenario_describe_base(a, schemas, sources, metadata, limits, out, error);
}

static yyjson_mut_val *initial_anchor_pin(Sc *c, yyjson_val *v) {
    yyjson_mut_val *ref = sobj(c);
    (void)sput(c, ref, "id", scopy(c, sf(v, "id")));
    (void)sput(c, ref, "content_hash", scopy(c, sf(v, "content_hash")));
    return ref;
}
BcStatus bc_scenario_prepare_initial_anchor(BcAllocator *a, BcSchemaRegistry *schemas,
                                            const BcScenarioSources *sources, yyjson_val *selection,
                                            yyjson_val *material_ref, yyjson_val *factor_ref,
                                            const BcScenarioMetadata *metadata,
                                            const BcScenarioLimits *limits, BcJson *anchor, BcJson *selected,
                                            BcError *error) {
    if (anchor)
        *anchor = (BcJson){0};
    if (selected)
        *selected = (BcJson){0};
    if (!a || !schemas || !sources || sources->scenario_revision || !selection || !material_ref ||
        !factor_ref || !metadata || !metadata->bundle_id || !metadata->created_at || !metadata->created_by ||
        !anchor || !selected || (!sources->records && sources->record_count))
        return bc_error(error, BC_INVALID_INPUT, "INITIAL_ANCHOR_ARGUMENT", "",
                        "Exact Project-only sources and owned outputs are required");
    Build b = {
        .c = {.a = a, .schemas = schemas, .error = error, .limits = limits ? *limits : bc_scenario_limits()},
        .s = sources,
        .metadata = metadata,
        .source_selection = selection};
    pool_init(&b);
    if (sources->record_count > b.c.limits.max_records)
        return bc_error(error, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT", "",
                        "Initial source collection exceeds its finite bound");
    for (size_t i = 0; i < sources->record_count; i++)
        if (!sources->records[i].definition || !sources->records[i].value)
            return bc_error(error, BC_INVALID_INPUT, "INITIAL_ANCHOR_ARGUMENT", "records",
                            "Every source requires its exact schema kind");
    if (!sdoc(&b.c))
        return b.c.status;
    (void)schema(&b.c, "average_rt", "SourceSelectionDescriptor", selection);
    (void)seal_check(&b.c, BC_CANONICAL_BASE, selection, "record", "content_hash");
    (void)schema(&b.c, "base", "Project", sources->project_revision);
    (void)schema(&b.c, "base", "MethodologyProfileRevision", sources->methodology_profile);
    (void)seal_check(&b.c, BC_CANONICAL_BASE, sources->project_revision, "record", "content_hash");
    (void)seal_check(&b.c, BC_CANONICAL_BASE, sources->methodology_profile, "record", "content_hash");
    if (b.c.status == BC_OK &&
        (!spin(sf(selection, "project_revision"), sources->project_revision) ||
         !spin(sf(selection, "methodology_profile_revision"), sources->methodology_profile) ||
         !seq(sf(sources->project_revision, "methodology_profile_revision_id"),
              sf(sources->methodology_profile, "id")) ||
         !seq(sf(sources->project_revision, "workspace_id"),
              sf(sources->methodology_profile, "workspace_id")) ||
         !seq(sf(selection, "dataset_revision_refs"),
              sf(sources->project_revision, "active_dataset_revision_refs"))))
        (void)serr(&b.c, BC_INVALID_INPUT, "INITIAL_ANCHOR_SOURCE_PIN", "source_selection",
                   "Source descriptor must match the exact selected Project and profile");
    yyjson_val *model = sf(selection, "active_model_revision");
    if (b.c.status == BC_OK && ((yyjson_is_null(model) && yyjson_is_obj(sources->active_model_revision)) ||
                                (!yyjson_is_null(model) && !spin(model, sources->active_model_revision))))
        (void)serr(&b.c, BC_INVALID_INPUT, "INITIAL_ANCHOR_SOURCE_PIN", "active_model_revision",
                   "Initial source preparation cannot substitute an IFC model");
    if (b.c.status == BC_OK)
        b.c.status = bc_calculation_validate_profile(a, schemas, sources->methodology_profile, error);
    b.source_index = sc_index_create(&b.c, sources->records, sources->record_count);
    resources(&b);
    datasets(&b);
    yyjson_val *material = pfind(&b, MATERIALS, sf(material_ref, "id"));
    if (b.c.status == BC_OK && (!material || !spin(material_ref, material)))
        (void)serr(&b.c, BC_INVALID_INPUT, "INITIAL_ANCHOR_SOURCE_PIN", "material_use_revision",
                   "Requested material must be owned by the exact selected source graph");
    /* A preparation selects one source. Unrelated unresolved materials do not
     * become accepted or numerical because they happen to share a dataset. */
    if (b.c.status == BC_OK) {
        b.pools[MATERIALS].items[0] = material;
        b.pools[MATERIALS].count = 1;
        (void)pool_reindex(&b, &b.pools[MATERIALS]);
    }
    auxiliaries(&b);
    selected_reviews(&b);
    closure(&b);
    b.root = sobj(&b.c);
    b.flows = sarr(&b.c);
    b.events = sarr(&b.c);
    b.selections = sarr(&b.c);
    assembly_ownership(&b);
    derive(&b);
    yyjson_val *factor_value = pfind(&b, FACTORS, sf(factor_ref, "id"));
    if (b.c.status == BC_OK && (!factor_value || !spin(factor_ref, factor_value)))
        (void)serr(&b.c, BC_INVALID_INPUT, "INITIAL_ANCHOR_SOURCE_PIN", "original_factor_revision",
                   "Original production must be an exact selected source");
    yyjson_doc *flow_doc = simut(&b.c, b.flows), *event_doc = simut(&b.c, b.events),
               *selections_doc = simut(&b.c, b.selections);
    yyjson_val *flows = yyjson_doc_get_root(flow_doc), *events = yyjson_doc_get_root(event_doc),
               *selections = yyjson_doc_get_root(selections_doc), *flow = yyjson_arr_get(flows, 0),
               *event = yyjson_arr_get(events, 0);
    if (b.c.status == BC_OK &&
        (yyjson_arr_size(flows) != 1 || yyjson_arr_size(events) != 1 ||
         !sis(sf(flow, "purpose"), "installed_product") || !sis(sf(event, "event_type"), "install") ||
         !sis(sf(event, "time_years"), "0") || !seq(sf(flow, "scope_id"), sf(material, "physical_scope_id"))))
        (void)serr(&b.c, BC_CAPABILITY_UNAVAILABLE, "INITIAL_ANCHOR_INSTALL_REQUIRED", "source_event",
                   "V1 prepares one genuine new installation at period start");
    bool original_selected = false;
    for (size_t i = 0; i < yyjson_arr_size(selections) && step(&b.c); i++) {
        yyjson_val *row = sc_at(&b.c, selections, i), *ids = sf(row, "factor_observation_ids");
        for (size_t j = 0; j < yyjson_arr_size(ids) && step(&b.c); j++)
            if (seq(sc_at(&b.c, ids, j), sf(factor_ref, "id")))
                original_selected = true;
    }
    if (b.c.status == BC_OK && !original_selected)
        (void)serr(
            &b.c, BC_INVALID_INPUT, "INITIAL_ANCHOR_FACTOR_NOT_SELECTED", "original_factor_revision",
            "Prepared source must use the original production factor under the actual selection rules");
    yyjson_val *quantity = pfind(&b, QUANTITIES, sf(flow, "quantity_observation_id")),
               *mapping = for_use(&b, MAPPINGS, "material_use_id", material, true),
               *product = mapping ? pfind(&b, PRODUCTS, sf(sf(mapping, "product_revision"), "id")) : NULL;
    yyjson_mut_val *prepared = sobj(&b.c);
    meta(&b, prepared, metadata->bundle_id, true);
    (void)sput(&b.c, prepared, "project_id", scopy(&b.c, sf(sources->project_revision, "project_id")));
    (void)sput(&b.c, prepared, "source_selection", scopy(&b.c, selection));
    (void)sput(&b.c, prepared, "engine_revision", sstr(&b.c, "building-carbon-initial-source-anchor/1.0.0"));
    const char *names[] = {"material_use_revision", "quantity_revision",        "product_revision",
                           "mapping_revision",      "original_factor_revision", "lifecycle_plan_revision"};
    yyjson_val *values[] = {material, quantity, product, mapping, factor_value, b.lifecycle};
    for (size_t i = 0; i < 6; i++)
        (void)sput(&b.c, prepared, names[i], initial_anchor_pin(&b.c, values[i]));
    (void)sput(&b.c, prepared, "source_event", scopy(&b.c, event));
    (void)sput(&b.c, prepared, "source_flow", scopy(&b.c, flow));
    bool explicit_event = false;
    for (size_t i = 0; i < yyjson_arr_size(sf(b.lifecycle, "events")) && step(&b.c); i++)
        if (seq(sc_at(&b.c, sf(b.lifecycle, "events"), i), event))
            explicit_event = true;
    (void)sput(&b.c, prepared, "installation_origin",
               sstr(&b.c, explicit_event ? "explicit_plan_event" : "native_initial_source_rule"));
    (void)sput(&b.c, prepared, "no_carbon_snapshot", yyjson_mut_true(b.c.doc));
    (void)sseal(&b.c, prepared, BC_CANONICAL_BASE, "record", "content_hash");
    (void)sput(&b.c, b.root, "descriptor_kind", sstr(&b.c, "initial_source_preparation_closure_v1"));
    (void)sput(&b.c, b.root, "project_revision", scopy(&b.c, sources->project_revision));
    (void)sput(&b.c, b.root, "methodology_profile", scopy(&b.c, sources->methodology_profile));
    (void)sput(&b.c, b.root, "lifecycle_plan", scopy(&b.c, b.lifecycle));
    (void)sput(&b.c, b.root, "assessment_scope", scopy(&b.c, b.scope));
    (void)sput(&b.c, b.root, "source_artifacts", scopy(&b.c, sources->source_artifacts));
    (void)sput(&b.c, b.root, "physical_flows", scopy(&b.c, flows));
    (void)sput(&b.c, b.root, "factor_selections", scopy(&b.c, selections));
    for (size_t i = 0; i < POOL_COUNT; i++) {
        yyjson_mut_val *rows = sarr(&b.c);
        if (i == EVENTS)
            rows = scopy(&b.c, events);
        else
            for (size_t j = 0; j < b.pools[i].count; j++)
                (void)sapp(&b.c, rows, scopy(&b.c, b.pools[i].items[j]));
        (void)sput(&b.c, b.root, b.pools[i].name, rows);
    }
    selected->doc = simut(&b.c, b.root);
    if (selected->doc)
        selected->allocator = a;
    yyjson_doc_free(flow_doc);
    yyjson_doc_free(event_doc);
    yyjson_doc_free(selections_doc);
    for (size_t i = 0; i < POOL_COUNT; i++) {
        bc_free(a, b.pools[i].items);
        bc_free(a, b.pools[i].slots);
    }
    sc_index_free(a, b.source_index);
    sc_index_free(a, b.c.index);
    bc_free(a, b.scope_ids);
    bc_free(a, b.dataset_owners);
    bc_free(a, b.closure);
    for (size_t i = 0; i < b.derived_count; i++)
        bc_json_free(&b.derived_conversions[i]);
    bc_free(a, b.derived_conversions);
    BcStatus status = sfinish(&b.c, prepared, anchor);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "average_rt", "SourceAnchorPreparation",
                                    yyjson_doc_get_root(anchor->doc), error);
    if (status != BC_OK) {
        bc_json_free(anchor);
        bc_json_free(selected);
    }
    return status;
}

/* A prepared source context owns indexes, not source authority. All input
 * documents remain borrowed and immutable. The mutable output arena is reset
 * between anchors; typed source/review indexes and cumulative work survive. */
struct BcScenarioSourcePlanV2 {
    Build build;
    BcScenarioSources owned_sources;
    BcScenarioRecord *owned_records;
    BcCategoricalOrderRegistry categorical;
    bool ordinal_sensitive;
    char facts_hash[65];
    size_t anchors;
};
static void source_plan_v2_arena_clear(Build *b) {
    sc_arrays_free(&b->c);
    yyjson_mut_doc_free(b->c.doc);
    b->c.doc = NULL;
    b->root = b->flows = b->events = b->selections = NULL;
}
void bc_scenario_source_plan_v2_free(BcScenarioSourcePlanV2 *plan) {
    if (!plan)
        return;
    Build *b = &plan->build;
    BcAllocator *a = b->c.a;
    source_plan_v2_arena_clear(b);
    for (size_t i = 0; i < POOL_COUNT; ++i) {
        bc_free(a, b->pools[i].items);
        bc_free(a, b->pools[i].slots);
    }
    sc_index_free(a, b->source_index);
    sc_index_free(a, b->c.index);
    bc_free(a, b->scope_ids);
    bc_free(a, b->dataset_owners);
    bc_free(a, b->closure);
    for (size_t i = 0; i < b->derived_count; ++i)
        bc_json_free(&b->derived_conversions[i]);
    bc_free(a, b->derived_conversions);
    bc_free(a, plan->owned_records);
    bc_free(a, plan);
}
size_t bc_scenario_source_plan_v2_reference_checks(const BcScenarioSourcePlanV2 *plan) {
    return plan ? plan->build.c.checks : 0;
}
static BcStatus source_plan_v2_prepare(BcAllocator *a, BcSchemaRegistry *schemas,
                                          const BcScenarioSources *sources, yyjson_val *selection,
                                          const BcScenarioMetadata *metadata,
                                          const BcScenarioLimits *limits,
                                          BcScenarioSourcePlanV2 **out, BcJson *facts, BcError *error,
                                          bool export_facts) {
    if (out)
        *out = NULL;
    if (facts)
        *facts = (BcJson){0};
    if (!a || !schemas || !sources || sources->scenario_revision || !selection || !out ||
        (export_facts && (!metadata || !metadata->bundle_id || !metadata->created_at || !metadata->created_by || !facts)) ||
        (!sources->records && sources->record_count))
        return bc_error(error, BC_INVALID_INPUT, "SOURCE_PLAN_V2_ARGUMENT", "",
                        "Project-only exact sources and owned preparation outputs are required");
    BcScenarioSourcePlanV2 *plan = bc_alloc(a, sizeof(*plan));
    if (!plan)
        return bc_error(error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Source plan allocation failed");
    memset(plan, 0, sizeof(*plan));
    Build *b = &plan->build;
    *b = (Build){.c = {.a = a, .schemas = schemas, .error = error,
                       .limits = limits ? *limits : bc_scenario_limits()},
                 .s = sources, .metadata = metadata, .source_selection = selection};
    pool_init(b);
    if (sources->record_count > b->c.limits.max_records)
        (void)serr(&b->c, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT", "",
                   "Source plan exceeds its finite typed-record bound");
    for (size_t i = 0; i < sources->record_count && step(&b->c); ++i)
        if (!sources->records[i].definition || !sources->records[i].value)
            (void)serr(&b->c, BC_INVALID_INPUT, "SOURCE_PLAN_V2_ARGUMENT", "records",
                       "Every source record requires its exact schema kind");
    if (b->c.status == BC_OK)
        (void)sdoc(&b->c);
    (void)schema(&b->c, "average_v2_rt", "SourceSelection", selection);
    (void)seal_check(&b->c, BC_CANONICAL_BASE, selection, "record", "content_hash");
    (void)schema(&b->c, "base", "Project", sources->project_revision);
    (void)schema(&b->c, "base", "MethodologyProfileRevision", sources->methodology_profile);
    (void)seal_check(&b->c, BC_CANONICAL_BASE, sources->project_revision, "record", "content_hash");
    (void)seal_check(&b->c, BC_CANONICAL_BASE, sources->methodology_profile, "record", "content_hash");
    if (b->c.status == BC_OK &&
        (!spin(sf(selection, "project_revision"), sources->project_revision) ||
         !spin(sf(selection, "methodology_profile_revision"), sources->methodology_profile) ||
         !seq(sf(sources->project_revision, "methodology_profile_revision_id"),
              sf(sources->methodology_profile, "id")) ||
         !seq(sf(sources->project_revision, "workspace_id"), sf(sources->methodology_profile, "workspace_id")) ||
         !seq(sf(selection, "dataset_revision_refs"), sf(sources->project_revision, "active_dataset_revision_refs"))))
        (void)serr(&b->c, BC_INVALID_INPUT, "SOURCE_PLAN_V2_PIN", "source_selection",
                   "Source selection must pin the exact Project and profile");
    yyjson_val *model = sf(selection, "active_model_revision");
    if (b->c.status == BC_OK &&
        ((yyjson_is_null(model) && yyjson_is_obj(sources->active_model_revision)) ||
         (!yyjson_is_null(model) && !spin(model, sources->active_model_revision))))
        (void)serr(&b->c, BC_INVALID_INPUT, "SOURCE_PLAN_V2_PIN", "active_model_revision",
                   "Source preparation cannot substitute the selected model");
    if (b->c.status == BC_OK)
        b->c.status = bc_calculation_validate_profile(a, schemas, sources->methodology_profile, error);
    b->source_index = sc_index_create(&b->c, sources->records, sources->record_count);
    resources(b);
    datasets(b);
    auxiliaries(b);
    selected_reviews(b);
    closure(b);
    assembly_ownership(b);
    if (b->c.status == BC_OK)
        b->c.status = bc_categorical_order_registry(sources->methodology_profile, &plan->categorical,
                                                    categorical_source_step, &b->c, error);
    plan->ordinal_sensitive = b->c.status == BC_OK && plan->categorical.count > 0;
    for (size_t i = 0; b->c.status == BC_OK && !plan->ordinal_sensitive && i < b->pools[REQUIREMENTS].count; ++i)
        b->c.status = bc_categorical_order_requirements(&plan->categorical, b->pools[REQUIREMENTS].items[i],
                                                       &plan->ordinal_sensitive, error);
    if (!export_facts) {
        BcStatus status = b->c.status;
        source_plan_v2_arena_clear(b);
        if (status == BC_OK)
            *out = plan;
        else
            bc_scenario_source_plan_v2_free(plan);
        return status;
    }
    b->root = sobj(&b->c);
    meta(b, b->root, metadata->bundle_id, true);
    (void)sput(&b->c, b->root, "project_id", scopy(&b->c, sf(sources->project_revision, "project_id")));
    (void)sput(&b->c, b->root, "contract_version", sstr(&b->c, "0.2.0"));
    (void)sput(&b->c, b->root, "engine_revision", sstr(&b->c, "building-carbon-source-plan/2.0.0"));
    (void)sput(&b->c, b->root, "source_selection", scopy(&b->c, selection));
    (void)sput(&b->c, b->root, "project_revision", scopy(&b->c, sources->project_revision));
    (void)sput(&b->c, b->root, "methodology_profile", scopy(&b->c, sources->methodology_profile));
    (void)sput(&b->c, b->root, "assessment_scope", scopy(&b->c, b->scope));
    (void)sput(&b->c, b->root, "lifecycle_plan", scopy(&b->c, b->lifecycle));
    (void)sput(&b->c, b->root, "active_model_revision", scopy(&b->c, sources->active_model_revision));
    (void)sput(&b->c, b->root, "source_artifacts", scopy(&b->c, sources->source_artifacts));
    yyjson_mut_val *elements = sarr(&b->c);
    for (size_t i = 0; i < sources->record_count && step(&b->c); ++i)
        if (!strcmp(sources->records[i].definition, "ElementRevision") && b->dataset_owners[i])
            (void)sapp(&b->c, elements, scopy(&b->c, sources->records[i].value));
    (void)sput(&b->c, b->root, "element_revisions", elements);
    for (size_t i = 0; i < POOL_COUNT; ++i) {
        yyjson_mut_val *rows = sarr(&b->c);
        for (size_t j = 0; j < b->pools[i].count && step(&b->c); ++j)
            (void)sapp(&b->c, rows, scopy(&b->c, b->pools[i].items[j]));
        (void)sput(&b->c, b->root, b->pools[i].name, rows);
    }
    (void)sput(&b->c, b->root, "no_carbon_snapshot", (b->c.status == BC_OK ? yyjson_mut_true(b->c.doc) : NULL));
    (void)sput(&b->c, b->root, "normative", (b->c.status == BC_OK ? yyjson_mut_false(b->c.doc) : NULL));
    (void)sseal(&b->c, b->root, BC_CANONICAL_BASE, "record", "content_hash");
    facts->doc = simut(&b->c, b->root);
    if (facts->doc)
        facts->allocator = a;
    if (b->c.status == BC_OK)
        (void)schema(&b->c, "average_v2_rt", "SourceFactsDocument", yyjson_doc_get_root(facts->doc));
    if (b->c.status == BC_OK)
        (void)snprintf(plan->facts_hash, sizeof(plan->facts_hash), "%s",
                       ss(sf(yyjson_doc_get_root(facts->doc), "content_hash")));
    BcStatus status = b->c.status;
    source_plan_v2_arena_clear(b);
    if (status != BC_OK) {
        bc_json_free(facts);
        bc_scenario_source_plan_v2_free(plan);
    } else
        *out = plan;
    return status;
}
BcStatus bc_scenario_source_plan_v2_create(BcAllocator *a, BcSchemaRegistry *schemas,
                                          const BcScenarioSources *sources, yyjson_val *selection,
                                          const BcScenarioMetadata *metadata,
                                          const BcScenarioLimits *limits,
                                          BcScenarioSourcePlanV2 **out, BcJson *facts, BcError *error) {
    return source_plan_v2_prepare(a, schemas, sources, selection, metadata, limits, out, facts, error, true);
}
BcStatus bc_scenario_source_context_v2_create(BcAllocator *a, BcSchemaRegistry *schemas,
                                             const BcScenarioSources *sources, yyjson_val *selection,
                                             const BcScenarioLimits *limits,
                                             BcScenarioSourcePlanV2 **out, BcError *error) {
    return source_plan_v2_prepare(a, schemas, sources, selection, NULL, limits, out, NULL, error, false);
}
BcStatus bc_scenario_source_plan_v2_reopen(BcAllocator *a, BcSchemaRegistry *schemas,
                                          yyjson_val *facts, const BcScenarioLimits *limits,
                                          BcScenarioSourcePlanV2 **out, BcError *error) {
    if (out)
        *out = NULL;
    if (!a || !schemas || !facts || !out)
        return bc_error(error, BC_INVALID_INPUT, "SOURCE_PLAN_V2_ARGUMENT", "",
                        "Exact full source facts and an owned native context are required");
    Sc c = {.a = a, .schemas = schemas, .error = error,
            .limits = limits ? *limits : bc_scenario_limits()};
    (void)schema(&c, "average_v2_rt", "SourceFactsDocument", facts);
    (void)seal_check(&c, BC_CANONICAL_BASE, facts, "record", "content_hash");
    Build layout = {0};
    pool_init(&layout);
    size_t count = 2 + yyjson_arr_size(sf(facts, "element_revisions")) +
                   (yyjson_is_obj(sf(facts, "active_model_revision")) ? 1u : 0u), bytes = 0;
    for (size_t i = 0; i < POOL_COUNT && step(&c); ++i) {
        size_t n = yyjson_arr_size(sf(facts, layout.pools[i].name));
        if (n > c.limits.max_records || count > c.limits.max_records - n)
            (void)serr(&c, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT", "",
                       "Stored source facts exceed their total record bound");
        else
            count += n;
    }
    if (!bc_size_multiply(count, sizeof(BcScenarioRecord), &bytes))
        (void)serr(&c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Source reopen index overflows");
    BcScenarioRecord *records = c.status == BC_OK ? bc_alloc(a, bytes ? bytes : 1) : NULL;
    if (!records && c.status == BC_OK)
        soom(&c);
    size_t used = 0;
    if (c.status == BC_OK) {
        records[used++] = (BcScenarioRecord){"Project", sf(facts, "project_revision")};
        records[used++] = (BcScenarioRecord){"MethodologyProfileRevision", sf(facts, "methodology_profile")};
        if (yyjson_is_obj(sf(facts, "active_model_revision")))
            records[used++] = (BcScenarioRecord){"ModelRevision", sf(facts, "active_model_revision")};
    }
    for (size_t i = 0; i <= POOL_COUNT && step(&c); ++i) {
        const char *name = i == POOL_COUNT ? "element_revisions" : layout.pools[i].name,
                   *definition = i == POOL_COUNT ? "ElementRevision" : layout.pools[i].definition;
        yyjson_arr_iter it = yyjson_arr_iter_with(sf(facts, name));
        yyjson_val *record;
        while ((record = yyjson_arr_iter_next(&it)) && step(&c))
            records[used++] = (BcScenarioRecord){definition, record};
    }
    BcScenarioSources source = {.project_revision = sf(facts, "project_revision"),
        .methodology_profile = sf(facts, "methodology_profile"), .records = records, .record_count = used,
        .source_artifacts = sf(facts, "source_artifacts"), .active_model_revision = sf(facts, "active_model_revision")};
    BcScenarioMetadata metadata = {ss(sf(facts, "id")), ss(sf(facts, "created_at")),
                                   ss(sf(facts, "created_by")), "source-plan-native-reopen-v2"};
    BcScenarioLimits remaining = c.limits;
    remaining.max_reference_checks = c.checks < remaining.max_reference_checks ?
        remaining.max_reference_checks - c.checks : 0;
    BcJson regenerated = {0};
    if (c.status == BC_OK)
        c.status = bc_scenario_source_plan_v2_create(a, schemas, &source, sf(facts, "source_selection"),
                                                      &metadata, &remaining, out, &regenerated, error);
    if (c.status == BC_OK && !seq(sf(facts, "content_hash"), sf(yyjson_doc_get_root(regenerated.doc), "content_hash")))
        (void)serr(&c, BC_INVALID_INPUT, "SOURCE_PLAN_V2_NATIVE_CLOSURE", "",
                   "Stored facts differ from the actual native selected source closure");
    if (c.status == BC_OK) {
        (*out)->owned_sources = source;
        (*out)->owned_records = records;
        (*out)->build.s = &(*out)->owned_sources;
        (*out)->build.c.checks += c.checks;
        (*out)->build.c.limits = c.limits;
    } else {
        bc_scenario_source_plan_v2_free(*out);
        *out = NULL;
        bc_free(a, records);
    }
    bc_json_free(&regenerated);
    return c.status;
}
static BcStatus source_plan_v2_install(BcScenarioSourcePlanV2 *plan, yyjson_val *index,
                                          yyjson_val *material_ref, yyjson_val *factor_ref,
                                          const BcScenarioMetadata *metadata, BcJson *anchor,
                                          BcError *error, bool anchored) {
    if (anchor)
        *anchor = (BcJson){0};
    if (!plan || !material_ref || !factor_ref || !anchor ||
        (anchored && (!index || !metadata || !metadata->bundle_id || !metadata->created_at || !metadata->created_by)))
        return bc_error(error, BC_INVALID_INPUT, "SOURCE_PLAN_V2_ARGUMENT", "",
                        "Prepared source context and exact anchor pins are required");
    Build *b = &plan->build;
    b->c.error = error;
    b->metadata = metadata;
    if (b->c.status != BC_OK)
        return b->c.status;
    /* A representative group and its own MU binding may verify the same
     * genuine installation more than once. Invocation work is cumulative;
     * it is not an additional physical lifecycle event. */
    if (plan->anchors++ >= b->c.limits.max_reference_checks)
        return serr(&b->c, BC_RESOURCE_LIMIT, "SOURCE_PLAN_V2_ANCHOR_LIMIT", "",
                    "Source preparation exceeds its cumulative anchor bound");
    (void)sdoc(&b->c);
    if (anchored) {
        (void)schema(&b->c, "average_v2_rt", "SourcePlanIndex", index);
        (void)seal_check(&b->c, BC_CANONICAL_BASE, index, "record", "content_hash");
    }
    if (anchored && b->c.status == BC_OK &&
        (!sis(sf(index, "facts_content_hash"), plan->facts_hash) ||
         !seq(sf(index, "source_selection"), b->source_selection) ||
         !seq(sf(index, "workspace_id"), sf(b->s->project_revision, "workspace_id")) ||
         !seq(sf(index, "project_id"), sf(b->s->project_revision, "project_id"))))
        (void)serr(&b->c, BC_INVALID_INPUT, "SOURCE_PLAN_V2_INDEX_PIN", "source_plan_revision",
                   "Anchor must reference the exact shared source-plan index");
    yyjson_val *material = pfind(b, MATERIALS, sf(material_ref, "id")),
               *factor = pfind(b, FACTORS, sf(factor_ref, "id"));
    if (b->c.status == BC_OK && (!spin(material_ref, material) || !spin(factor_ref, factor)))
        (void)serr(&b->c, BC_INVALID_INPUT, "SOURCE_PLAN_V2_PIN", "material_use_revision",
                   "Anchor material and original factor must be exact selected sources");
    b->flows = sarr(&b->c);
    b->events = sarr(&b->c);
    b->selections = sarr(&b->c);
    if (step(&b->c))
        derive_material(b, material, sf(b->s->methodology_profile, "report_sets"),
                        &plan->categorical, plan->ordinal_sensitive);
    yyjson_doc *flow_doc = simut(&b->c, b->flows), *event_doc = simut(&b->c, b->events),
               *selection_doc = simut(&b->c, b->selections);
    yyjson_val *flows = yyjson_doc_get_root(flow_doc), *events = yyjson_doc_get_root(event_doc),
               *flow = yyjson_arr_get(flows, 0), *event = yyjson_arr_get(events, 0);
    if (b->c.status == BC_OK &&
        (yyjson_arr_size(flows) != 1 || yyjson_arr_size(events) != 1 ||
         !sis(sf(flow, "purpose"), "installed_product") || !sis(sf(event, "event_type"), "install") ||
         !sis(sf(event, "time_years"), "0") || !seq(sf(flow, "scope_id"), sf(material, "physical_scope_id"))))
        (void)serr(&b->c, BC_CAPABILITY_UNAVAILABLE, "SOURCE_PLAN_V2_INITIAL_INSTALL", "source_event",
                   "Average preparation supports one genuine new installation at period start");
    bool selected = false;
    yyjson_arr_iter selections = yyjson_arr_iter_with(yyjson_doc_get_root(selection_doc));
    yyjson_val *selection;
    while ((selection = yyjson_arr_iter_next(&selections)) && step(&b->c)) {
        yyjson_arr_iter ids = yyjson_arr_iter_with(sf(selection, "factor_observation_ids"));
        yyjson_val *id;
        while ((id = yyjson_arr_iter_next(&ids)) && step(&b->c))
            selected |= seq(id, sf(factor, "id"));
    }
    if (b->c.status == BC_OK && !selected)
        (void)serr(&b->c, BC_INVALID_INPUT, "SOURCE_PLAN_V2_FACTOR_NOT_SELECTED", "original_factor_revision",
                   "Original production must be selected by the actual native source rules");
    yyjson_val *quantity = pfind(b, QUANTITIES, sf(flow, "quantity_observation_id")),
               *mapping = for_use(b, MAPPINGS, "material_use_id", material, true),
               *product = mapping ? pfind(b, PRODUCTS, sf(sf(mapping, "product_revision"), "id")) : NULL;
    yyjson_mut_val *result = sobj(&b->c);
    if (anchored) {
        meta(b, result, metadata->bundle_id, true);
        (void)sput(&b->c, result, "project_id", scopy(&b->c, sf(b->s->project_revision, "project_id")));
    } else
        (void)sput(&b->c, result, "descriptor_kind", sstr(&b->c, "native_current_installation_check_v2"));
    (void)sput(&b->c, result, "contract_version", sstr(&b->c, "0.2.0"));
    (void)sput(&b->c, result, "engine_revision", sstr(&b->c, "building-carbon-initial-source-anchor/2.0.0"));
    if (anchored)
        (void)sput(&b->c, result, "source_plan_revision", initial_anchor_pin(&b->c, index));
    const char *names[] = {"material_use_revision", "quantity_revision", "product_revision",
                          "mapping_revision", "original_factor_revision", "lifecycle_plan_revision"};
    yyjson_val *values[] = {material, quantity, product, mapping, factor, b->lifecycle};
    for (size_t i = 0; i < 6; ++i)
        (void)sput(&b->c, result, names[i], initial_anchor_pin(&b->c, values[i]));
    (void)sput(&b->c, result, "source_event", scopy(&b->c, event));
    (void)sput(&b->c, result, "source_flow", scopy(&b->c, flow));
    bool explicit_event = false;
    ScFieldIndex *source_events = sc_field_index(&b->c, b->c.index, "LifecycleEvent", "physical_scope_id");
    for (size_t i = sc_field_first(source_events, sf(material, "physical_scope_id"));
         sc_field_matches(source_events, i, sf(material, "physical_scope_id")) && step(&b->c); ++i)
        explicit_event |= seq(source_events->entries[i].value, event);
    (void)sput(&b->c, result, "installation_origin",
               sstr(&b->c, explicit_event ? "explicit_plan_event" : "native_initial_source_rule"));
    (void)sput(&b->c, result, "no_carbon_snapshot", (b->c.status == BC_OK ? yyjson_mut_true(b->c.doc) : NULL));
    (void)sseal(&b->c, result, BC_CANONICAL_BASE, "record", "content_hash");
    anchor->doc = simut(&b->c, result);
    if (anchor->doc)
        anchor->allocator = b->c.a;
    if (anchored && b->c.status == BC_OK)
        (void)schema(&b->c, "average_v2_rt", "SourceAnchor", yyjson_doc_get_root(anchor->doc));
    yyjson_doc_free(flow_doc);
    yyjson_doc_free(event_doc);
    yyjson_doc_free(selection_doc);
    source_plan_v2_arena_clear(b);
    if (b->c.status != BC_OK)
        bc_json_free(anchor);
    return b->c.status;
}
BcStatus bc_scenario_source_plan_v2_anchor(BcScenarioSourcePlanV2 *plan, yyjson_val *index,
                                          yyjson_val *material_ref, yyjson_val *factor_ref,
                                          const BcScenarioMetadata *metadata, BcJson *anchor,
                                          BcError *error) {
    return source_plan_v2_install(plan, index, material_ref, factor_ref, metadata, anchor, error, true);
}
BcStatus bc_scenario_source_context_v2_install(BcScenarioSourcePlanV2 *plan, yyjson_val *material_ref,
                                              yyjson_val *factor_ref, BcJson *out, BcError *error) {
    return source_plan_v2_install(plan, NULL, material_ref, factor_ref, NULL, out, error, false);
}

BcStatus bc_scenario_build_base_ex(BcAllocator *a, BcSchemaRegistry *schemas,
                                   const BcScenarioSources *sources, const BcScenarioMetadata *metadata,
                                   const BcScenarioLimits *limits, BcScenarioDiagnostics *diagnostics,
                                   BcJson *out, BcError *error) {
    return build_base_internal(a, schemas, sources, metadata, limits, out, error, false, diagnostics, NULL, false);
}
BcStatus bc_scenario_build_base_with_epd_sources(BcAllocator *a,BcSchemaRegistry *schemas,const BcScenarioSources *sources,
                                                const BcScenarioMetadata *metadata,const BcScenarioLimits *limits,
                                                yyjson_val *facts,BcScenarioDiagnostics *diagnostics,BcJson *out,BcError *error){
    return build_base_internal(a,schemas,sources,metadata,limits,out,error,false,diagnostics,facts,false);
}

/* This returns inspection choices, never a calculation input or a numeric
 * approval. Source/review/unit/G09 checks stay in force; unresolved override
 * obligations and final numeric ownership acceptance remain in ordinary gates. */
BcStatus sc_scenario_inspect_physical(BcAllocator *a,BcSchemaRegistry *schemas,const BcScenarioSources *sources,
                                     const BcScenarioMetadata *metadata,const BcScenarioLimits *limits,
                                     yyjson_val *facts,BcJson *out,BcError *error){
    BcJson bundle={0};BcStatus st=build_base_internal(a,schemas,sources,metadata,limits,&bundle,error,false,NULL,facts,true);
    Sc c={.a=a,.schemas=schemas,.error=error,.status=st,.limits=limits?*limits:bc_scenario_limits()};
    if(!sdoc(&c)){bc_json_free(&bundle);return c.status;}
    yyjson_mut_val *root=sobj(&c);const char *keys[]={"physical_flows","lifecycle_events","factor_selections","factor_observations"};
    (void)sput(&c,root,"descriptor_kind",sstr(&c,"source_physical_inspection_v1"));
    for(size_t i=0;i<4;i++)(void)sput(&c,root,keys[i],scopy(&c,sf(yyjson_doc_get_root(bundle.doc),keys[i])));
    if(yyjson_arr_size(sources->maintenance_bindings)){
        (void)sput(&c,root,"lifecycle_plan",scopy(&c,sf(yyjson_doc_get_root(bundle.doc),"lifecycle_plan")));
        (void)sput(&c,root,"resource_revisions",scopy(&c,sf(yyjson_doc_get_root(bundle.doc),"resource_revisions")));
    }
    bc_json_free(&bundle);return sfinish(&c,root,out);
}
