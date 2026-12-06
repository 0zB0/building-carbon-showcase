#include "bc/quantity_rebase.h"
#include <stdlib.h>
#include <string.h>

#define REBASE_DATASETS 10000u
#define REBASE_CAUSAL_RECORDS 150000u
typedef struct {
    BcAllocator *a;
    BcSchemaRegistry *schemas;
    BcError *error;
    BcStatus status;
    yyjson_mut_doc *doc;
} Rebase;
typedef struct {
    const char *id;
    yyjson_val *value;
} Indexed;
static yyjson_val *get(yyjson_val *v, const char *k) {
    return yyjson_obj_get(v, k);
}
static const char *text(yyjson_val *v, const char *k) {
    const char *s = yyjson_get_str(get(v, k));
    return s ? s : "";
}
static bool same(yyjson_val *a, yyjson_val *b, const char *k) {
    return bc_json_equal(get(a, k), get(b, k));
}
static bool pinned(yyjson_val *p, yyjson_val *v) {
    return same(p, v, "id") && same(p, v, "content_hash");
}
static void reject(Rebase *r, const char *code) {
    if (r->status == BC_OK)
        r->status = bc_error(r->error, BC_CONFLICT, code, "", "Provenance-only rebase gate failed");
}
static void memory(Rebase *r) {
    if (r->status == BC_OK)
        r->status = bc_error(r->error, BC_OUT_OF_MEMORY, "REBASE_MEMORY", "", "Rebase allocation failed");
}
static void schema(Rebase *r, const char *ns, const char *kind, yyjson_val *v) {
    if (r->status == BC_OK)
        r->status = bc_schema_validate(r->schemas, ns, kind, v, r->error);
}
static void hash_check(Rebase *r, yyjson_val *v, bool base, const char *member) {
    char h[65];
    if (r->status != BC_OK)
        return;
    r->status = base ? bc_canonical_digest(r->a, BC_CANONICAL_BASE, v, "record", h, r->error)
                     : bc_quantity_hash(r->a, v, member, h, r->error);
    if (r->status == BC_OK && strcmp(h, text(v, member)))
        reject(r, "REBASE_CONTENT_HASH");
}
static void *allocate(void *c, size_t n) {
    return bc_alloc(c, n);
}
static void *resize(void *c, void *p, size_t old, size_t n) {
    return bc_resize(c, p, old, n);
}
static void deallocate(void *c, void *p) {
    bc_free(c, p);
}
static yyjson_mut_val *object(Rebase *r) {
    yyjson_mut_val *v = r->status == BC_OK ? yyjson_mut_obj(r->doc) : NULL;
    if (!v)
        memory(r);
    return v;
}
static yyjson_mut_val *array(Rebase *r) {
    yyjson_mut_val *v = r->status == BC_OK ? yyjson_mut_arr(r->doc) : NULL;
    if (!v)
        memory(r);
    return v;
}
static void put(Rebase *r, yyjson_mut_val *v, const char *k, yyjson_mut_val *x) {
    if (r->status == BC_OK && (!x || !yyjson_mut_obj_add(v, yyjson_mut_strcpy(r->doc, k), x)))
        memory(r);
}
static void copy(Rebase *r, yyjson_mut_val *v, const char *k, yyjson_val *x) {
    if (r->status == BC_OK)
        put(r, v, k, x ? yyjson_val_mut_copy(r->doc, x) : NULL);
}
static void string(Rebase *r, yyjson_mut_val *v, const char *k, const char *s) {
    if (r->status == BC_OK)
        put(r, v, k, s ? yyjson_mut_strcpy(r->doc, s) : NULL);
}
static void append(Rebase *r, yyjson_mut_val *v, yyjson_mut_val *x) {
    if (r->status == BC_OK && (!x || !yyjson_mut_arr_append(v, x)))
        memory(r);
}
static yyjson_mut_val *pin(Rebase *r, yyjson_val *v) {
    yyjson_mut_val *p = object(r);
    copy(r, p, "id", get(v, "id"));
    copy(r, p, "content_hash", get(v, "content_hash"));
    return p;
}
static BcStatus freeze(Rebase *r, yyjson_mut_val *v, BcJson *out) {
    if (r->status != BC_OK)
        return r->status;
    yyjson_alc a = {allocate, resize, deallocate, r->a};
    yyjson_doc *d = yyjson_mut_val_imut_copy(v, &a);
    if (!d)
        memory(r);
    else
        *out = (BcJson){.doc = d, .allocator = r->a};
    return r->status;
}
static void seal(Rebase *r, yyjson_mut_val *v, const char *member) {
    BcJson j = {0};
    char h[65];
    if (freeze(r, v, &j) == BC_OK)
        r->status = bc_quantity_hash(r->a, yyjson_doc_get_root(j.doc), member, h, r->error);
    if (r->status == BC_OK)
        string(r, v, member, h);
    bc_json_free(&j);
}
static int order(const void *a, const void *b) {
    return strcmp(((const Indexed *)a)->id, ((const Indexed *)b)->id);
}
static Indexed *index_array(Rebase *r, yyjson_val *values, const char *key, size_t limit, size_t *n) {
    *n = yyjson_arr_size(values);
    if (r->status != BC_OK)
        return NULL;
    if (!yyjson_is_arr(values) || *n > limit) {
        reject(r, "REBASE_COLLECTION_LIMIT");
        return NULL;
    }
    size_t bytes = 0;
    if (!bc_size_multiply(*n ? *n : 1, sizeof(Indexed), &bytes)) {
        reject(r, "REBASE_COLLECTION_LIMIT");
        return NULL;
    }
    Indexed *p = bc_alloc(r->a, bytes);
    if (!p) {
        memory(r);
        return NULL;
    }
    yyjson_arr_iter it = yyjson_arr_iter_with(values);
    yyjson_val *v;
    size_t i = 0;
    while ((v = yyjson_arr_iter_next(&it))) {
        const char *id = text(v, key);
        if (!*id)
            reject(r, "REBASE_COLLECTION_ID");
        p[i++] = (Indexed){id, v};
    }
    qsort(p, *n, sizeof(*p), order);
    for (i = 1; i < *n; i++)
        if (!strcmp(p[i - 1].id, p[i].id))
            reject(r, "REBASE_DUPLICATE_ID");
    return p;
}
static yyjson_val *lookup(Indexed *p, size_t n, const char *id) {
    Indexed key = {id, NULL};
    Indexed *v = p ? bsearch(&key, p, n, sizeof(*p), order) : NULL;
    return v ? v->value : NULL;
}
static void scope(Rebase *r, yyjson_val *parent, yyjson_val *v) {
    if (!same(parent, v, "workspace_id") || !same(parent, v, "project_id"))
        reject(r, "REBASE_SCOPE");
}
static void source_subset(Rebase *r, yyjson_val *old, yyjson_val *next) {
    size_t n = 0;
    Indexed *p = index_array(r, next, "id", REBASE_DATASETS, &n);
    yyjson_arr_iter it = yyjson_arr_iter_with(old);
    yyjson_val *v;
    while (r->status == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        yyjson_val *found = lookup(p, n, text(v, "id"));
        if (!found || !bc_json_equal(v, found))
            reject(r, "REBASE_OLD_SOURCE_LOST");
    }
    bc_free(r->a, p);
}
static void bridge_check(Rebase *r, yyjson_val *parent, yyjson_val *support, yyjson_val *bridge) {
    schema(r, "quantity", "ProvenanceBridge", bridge);
    yyjson_val *old = get(bridge, "previous_inventory"), *next = get(bridge, "inventory_revision"),
               *before = get(bridge, "previous_publication"), *after = get(bridge, "publication"),
               *old_support = get(bridge, "previous_support_context"),
               *new_support = get(bridge, "publication_support_context"),
               *slot = get(bridge, "current_inventory_slot");
    if (r->status == BC_OK)
        r->status = bc_quantity_support_validate(r->a, r->schemas, old_support, r->error);
    if (!pinned(get(old, "support_context_ref"), old_support) ||
        !pinned(get(before, "support_context_ref"), old_support))
        reject(r, "REBASE_BRIDGE_PIN");
    /* The new publication revalidates every retained source row, evidence,
     * quantity and material use against the old immutable publication. Equality
     * below also makes that a full source check of an old merge publication. */
    if (r->status == BC_OK)
        r->status = bc_quantity_publication_validate(r->a, r->schemas, after, next, new_support, before, old,
                                                     r->error);
    scope(r, parent, old);
    scope(r, parent, next);
    scope(r, parent, slot);
    if (!same(old, next, "source_inventory_id") || !same(old, next, "dataset_id") ||
        !pinned(get(next, "previous_inventory_revision_ref"), old) ||
        !bc_json_equal(get(next, "previous_dataset_revision_ref"), get(old, "dataset_revision_ref")))
        reject(r, "REBASE_BRIDGE_PIN");
    if (!pinned(get(slot, "current_inventory_revision_ref"), next) ||
        !bc_json_equal(get(slot, "current_dataset_revision_ref"), get(next, "dataset_revision_ref")) ||
        !same(slot, next, "source_inventory_id") || !same(slot, next, "dataset_id"))
        reject(r, "REBASE_INVENTORY_HEAD");
    hash_check(r, slot, false, "slot_etag");
    if (bc_json_equal(get(old, "dataset_revision_ref"), get(next, "dataset_revision_ref")))
        reject(r, "REBASE_NOOP");
    if (!pinned(get(old_support, "methodology_profile"), get(support, "methodology_profile")) ||
        !pinned(get(new_support, "methodology_profile"), get(support, "methodology_profile")))
        reject(r, "DOMAIN_CHANGE_REQUIRES_TYPED_PREVIEW");
    const char *inv_fields[] = {"entries", "identity_registry"};
    const char *pub_fields[] = {"material_uses", "quantities", "evidence", "row_bindings", "model_revisions"};
    for (size_t i = 0; i < 2; i++)
        if (!same(old, next, inv_fields[i]))
            reject(r, "DOMAIN_CHANGE_REQUIRES_TYPED_PREVIEW");
    for (size_t i = 0; i < 5; i++)
        if (!same(before, after, pub_fields[i]))
            reject(r, "DOMAIN_CHANGE_REQUIRES_TYPED_PREVIEW");
    source_subset(r, get(before, "source_artifacts"), get(after, "source_artifacts"));
}
BcStatus bc_quantity_rebase_preview(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *request,
                                    const BcQuantityRebaseContext *context,
                                    const BcQuantityRebaseMetadata *metadata, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !context || !metadata || !metadata->id || !metadata->created_at ||
        !metadata->created_by || !metadata->expires_at || !out)
        return bc_error(error, BC_INVALID_INPUT, "REBASE_ARGUMENT", "", "Exact rebase inputs are required");
    Rebase r = {.a = a, .schemas = schemas, .error = error};
    yyjson_alc alc = {allocate, resize, deallocate, a};
    r.doc = yyjson_mut_doc_new(&alc);
    if (!r.doc)
        memory(&r);
    yyjson_val *parent = context->parent_scenario, *prior = context->parent_support_context,
               *support = context->support_context, *target = get(request, "target_state"),
               *project = get(support, "project_revision");
    schema(&r, "quantity", "RebasePreviewRequest", request);
    schema(&r, "base", "ScenarioRevision", parent);
    if (r.status == BC_OK)
        r.status = bc_quantity_support_validate(a, schemas, prior, error);
    if (r.status == BC_OK)
        r.status = bc_quantity_support_validate(a, schemas, support, error);
    hash_check(&r, parent, true, "content_hash");
    scope(&r, parent, prior);
    scope(&r, parent, support);
    if (!pinned(get(parent, "base_project_revision"), get(prior, "project_revision")))
        reject(&r, "REBASE_PARENT_HEAD");
    if (!pinned(get(request, "expected_scenario_revision_ref"), parent) ||
        !pinned(get(request, "expected_project_revision_ref"), project) ||
        !bc_json_equal(get(target, "base_project_revision"), get(request, "expected_project_revision_ref")))
        reject(&r, "REBASE_REQUEST_PIN");
    if (strcmp(text(project, "status"), "active"))
        reject(&r, "PROJECT_NOT_ACTIVE");
    if (!pinned(get(prior, "methodology_profile"), get(support, "methodology_profile")))
        reject(&r, "DOMAIN_CHANGE_REQUIRES_TYPED_PREVIEW");
    const char *causal_project[] = {"reference_period",
                                    "methodology_profile_revision_id",
                                    "functional_equivalent",
                                    "assessment_start_year",
                                    "assessment_stage",
                                    "assessment_purpose",
                                    "location"};
    for (size_t i = 0; i < sizeof(causal_project) / sizeof(causal_project[0]); i++)
        if (!same(get(prior, "project_revision"), project, causal_project[i]))
            reject(&r, "DOMAIN_CHANGE_REQUIRES_TYPED_PREVIEW");
    if (!same(target, parent, "resource_revision_refs"))
        reject(&r, "DOMAIN_CHANGE_REQUIRES_TYPED_PREVIEW");
    size_t resource_count = 0, old_count = 0, active_count = 0, bridge_count = 0;
    Indexed *resources = index_array(&r, context->pinned_resources, "id", 32, &resource_count),
            *old = index_array(&r, get(parent, "dataset_revision_refs"), "id", REBASE_DATASETS, &old_count),
            *active = index_array(&r, get(project, "active_dataset_revision_refs"), "id", REBASE_DATASETS,
                                  &active_count),
            *bridges = NULL;
    bridge_count = yyjson_arr_size(context->bridges);
    if (!yyjson_is_arr(context->bridges) || bridge_count > REBASE_DATASETS)
        reject(&r, "REBASE_COLLECTION_LIMIT");
    if (r.status == BC_OK) {
        bridges = bc_alloc(a, (bridge_count ? bridge_count : 1) * sizeof(*bridges));
        if (!bridges)
            memory(&r);
    }
    for (size_t i = 0; r.status == BC_OK && i < bridge_count; i++) {
        yyjson_val *b = yyjson_arr_get(context->bridges, i);
        bridges[i] = (Indexed){text(get(b, "previous_inventory"), "dataset_id"), b};
        bridge_check(&r, parent, support, b);
    }
    if (r.status == BC_OK)
        qsort(bridges, bridge_count, sizeof(*bridges), order);
    for (size_t i = 1; r.status == BC_OK && i < bridge_count; i++)
        if (!strcmp(bridges[i - 1].id, bridges[i].id))
            reject(&r, "REBASE_DUPLICATE_ID");
    if (!bridge_count)
        reject(&r, "REBASE_NOOP");
    yyjson_arr_iter ri = yyjson_arr_iter_with(get(parent, "resource_revision_refs"));
    yyjson_val *v;
    if (resource_count != yyjson_arr_size(get(parent, "resource_revision_refs")))
        reject(&r, "REBASE_RESOURCE_PIN");
    while (r.status == BC_OK && (v = yyjson_arr_iter_next(&ri))) {
        yyjson_val *resource = lookup(resources, resource_count, text(get(v, "revision"), "id"));
        schema(&r, "base", "RevisionedResource", resource);
        hash_check(&r, resource, true, "content_hash");
        scope(&r, parent, resource);
        if (!pinned(get(v, "revision"), resource) || !same(v, resource, "resource_type"))
            reject(&r, "REBASE_RESOURCE_PIN");
    }
    Indexed *expected = NULL;
    if (r.status == BC_OK) {
        expected = bc_alloc(a, (old_count ? old_count : 1) * sizeof(*expected));
        if (!expected)
            memory(&r);
        else
            memcpy(expected, old, old_count * sizeof(*expected));
    }
    yyjson_mut_val *changes = array(&r);
    for (size_t i = 0; r.status == BC_OK && i < bridge_count; i++) {
        yyjson_val *b = bridges[i].value, *before = get(get(b, "previous_publication"), "dataset_manifest"),
                   *after = get(get(b, "publication"), "dataset_manifest"),
                   *previous = lookup(old, old_count, text(before, "id")),
                   *next = lookup(active, active_count, text(after, "id"));
        if (!previous || !pinned(previous, before))
            reject(&r, "REBASE_OTHER_DATASET_LOST");
        if (!next || !pinned(next, after))
            reject(&r, "REBASE_TARGET_NOT_ACTIVE");
        if (r.status != BC_OK)
            break;
        Indexed search = {text(before, "id"), NULL};
        Indexed *position = bsearch(&search, old, old_count, sizeof(*old), order);
        expected[(size_t)(position - old)] =
            (Indexed){text(after, "id"), get(get(b, "inventory_revision"), "dataset_revision_ref")};
        yyjson_mut_val *change = object(&r);
        copy(&r, change, "source_inventory_id", get(get(b, "previous_inventory"), "source_inventory_id"));
        string(&r, change, "dataset_id", bridges[i].id);
        put(&r, change, "previous_dataset_revision_ref", pin(&r, before));
        put(&r, change, "target_dataset_revision_ref", pin(&r, after));
        append(&r, changes, change);
    }
    if (r.status == BC_OK)
        qsort(expected, old_count, sizeof(*expected), order);
    if (old_count != yyjson_arr_size(get(target, "dataset_revision_refs")))
        reject(&r, "REBASE_OTHER_DATASET_LOST");
    for (size_t i = 0; r.status == BC_OK && i < old_count; i++)
        if (!bc_json_equal(expected[i].value, yyjson_arr_get(get(target, "dataset_revision_refs"), i)) ||
            (i && !strcmp(expected[i - 1].id, expected[i].id)))
            reject(&r, "REBASE_OTHER_DATASET_LOST");
    yyjson_mut_val *causal = object(&r);
    copy(&r, causal, "resource_revision_refs", get(parent, "resource_revision_refs"));
    const char *groups[] = {"material_uses", "quantities", "evidence"};
    size_t cumulative = 0;
    for (size_t g = 0; r.status == BC_OK && g < 3; g++) {
        size_t n = 0;
        for (size_t i = 0; i < bridge_count; i++) {
            size_t count = yyjson_arr_size(get(get(bridges[i].value, "previous_publication"), groups[g]));
            if (count > REBASE_CAUSAL_RECORDS - n) {
                reject(&r, "REBASE_COLLECTION_LIMIT");
                break;
            }
            n += count;
        }
        if (n > REBASE_CAUSAL_RECORDS - cumulative) {
            reject(&r, "REBASE_COLLECTION_LIMIT");
            break;
        }
        cumulative += n;
        Indexed *values = r.status == BC_OK ? bc_alloc(a, (n ? n : 1) * sizeof(*values)) : NULL;
        if (r.status == BC_OK && !values)
            memory(&r);
        size_t used = 0;
        for (size_t i = 0; r.status == BC_OK && i < bridge_count; i++) {
            yyjson_arr_iter it =
                yyjson_arr_iter_with(get(get(bridges[i].value, "previous_publication"), groups[g]));
            while ((v = yyjson_arr_iter_next(&it)))
                values[used++] = (Indexed){text(v, "id"), v};
        }
        if (r.status == BC_OK)
            qsort(values, n, sizeof(*values), order);
        yyjson_mut_val *pins = array(&r);
        for (size_t i = 0; r.status == BC_OK && i < n; i++)
            append(&r, pins, pin(&r, values[i].value));
        put(&r, causal, groups[g], pins);
        bc_free(a, values);
    }
    BcJson immutable_causal = {0};
    char causal_hash[65], target_hash[65];
    if (freeze(&r, causal, &immutable_causal) == BC_OK)
        r.status = bc_quantity_hash(a, yyjson_doc_get_root(immutable_causal.doc), NULL, causal_hash, error);
    if (r.status == BC_OK)
        r.status = bc_quantity_hash(a, target, NULL, target_hash, error);
    yyjson_mut_val *preview = object(&r);
    string(&r, preview, "id", metadata->id);
    copy(&r, preview, "workspace_id", get(parent, "workspace_id"));
    copy(&r, preview, "project_id", get(parent, "project_id"));
    put(&r, preview, "immutable", r.doc ? yyjson_mut_true(r.doc) : NULL);
    copy(&r, preview, "scenario_id", get(parent, "scenario_id"));
    put(&r, preview, "parent_revision_ref", pin(&r, parent));
    copy(&r, preview, "expected_project_revision_ref", get(request, "expected_project_revision_ref"));
    copy(&r, preview, "target_state", target);
    string(&r, preview, "target_state_hash", target_hash);
    put(&r, preview, "dataset_changes", changes);
    string(&r, preview, "unchanged_causal_hash", causal_hash);
    put(&r, preview, "issues", array(&r));
    put(&r, preview, "committable", r.doc ? yyjson_mut_true(r.doc) : NULL);
    copy(&r, preview, "reason", get(request, "reason"));
    string(&r, preview, "created_at", metadata->created_at);
    string(&r, preview, "created_by", metadata->created_by);
    string(&r, preview, "expires_at", metadata->expires_at);
    seal(&r, preview, "preview_hash");
    if (freeze(&r, preview, out) == BC_OK)
        schema(&r, "quantity", "RebasePreview", yyjson_doc_get_root(out->doc));
    bc_json_free(&immutable_causal);
    bc_free(a, resources);
    bc_free(a, old);
    bc_free(a, active);
    bc_free(a, bridges);
    bc_free(a, expected);
    yyjson_mut_doc_free(r.doc);
    if (r.status != BC_OK)
        bc_json_free(out);
    return r.status;
}
