#include "bc/average_v2_application.h"
#include "internal.h"

#define PERIOD_MARKER "urn:building-carbon:replacement-period-accounting"
typedef struct {
    const char *material, *scope;
    BcAverageV2ApplicationSource source;
} Applied;
struct BcAverageV2Application {
    BcAllocator *allocator;
    yyjson_val *profile, *resource;
    Applied *materials;
    Applied **scopes;
    size_t count;
};
typedef struct {
    const char *kind, *id;
    yyjson_val *value;
} Actual;
static int material_compare(const void *left, const void *right) {
    return strcmp(((const Applied *)left)->material, ((const Applied *)right)->material);
}
static int scope_compare(const void *left, const void *right) {
    return strcmp((*(Applied *const *)left)->scope, (*(Applied *const *)right)->scope);
}
static int actual_compare(const void *left, const void *right) {
    const Actual *a = left, *b = right;
    int order = strcmp(a->kind, b->kind);
    return order ? order : strcmp(a->id, b->id);
}
bool bc_average_v2_profile(yyjson_val *profile) {
    yyjson_arr_iter it = yyjson_arr_iter_with(af(profile, "rules"));
    yyjson_val *rule;
    while ((rule = yyjson_arr_iter_next(&it)))
        if ((ai(af(rule, "strategy_id"), BC_AVERAGE_V2_COUNT) ||
             ai(af(rule, "strategy_id"), BC_AVERAGE_V2_SCHEDULE)) &&
            ai(af(rule, "strategy_revision"), "2"))
            return true;
    return false;
}
void bc_average_v2_application_free(BcAverageV2Application *context) {
    if (!context)
        return;
    BcAllocator *allocator = context->allocator;
    bc_free(allocator, context->materials);
    bc_free(allocator, context->scopes);
    bc_free(allocator, context);
}
size_t bc_average_v2_application_count(const BcAverageV2Application *context) {
    return context ? context->count : 0;
}
BcStatus bc_average_v2_application_create(BcAllocator *allocator, BcSchemaRegistry *schemas,
                                          yyjson_val *profile, yyjson_val *resource,
                                          const BcAverageV2ApplicationSource *sources, size_t count,
                                          const BcAverageV2Limits *limits, BcAverageV2Application **out,
                                          BcError *error) {
    if (out)
        *out = NULL;
    if (!allocator || !schemas || !profile || !resource || !sources || !count || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_APPLICATION_ARGUMENT", "",
                        "Validated exact source projections are required");
    Av2 w = {.a = allocator,
             .schemas = schemas,
             .limits = limits ? *limits : bc_average_v2_limits(),
             .error = error};
    if (count > w.limits.max_materials)
        return av2_fail(&w, BC_RESOURCE_LIMIT, "AVERAGE_V2_MATERIAL_LIMIT",
                        "Application exceeds the material bound");
    if (!bc_average_v2_profile(profile) || !ai(af(resource, "resource_type"), "lifecycle_plan"))
        return av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_PROFILE_REQUIRED",
                        "Exact revision-two profile and lifecycle Resource are required");
    BcAverageV2Application *context = bc_alloc(allocator, sizeof(*context));
    if (!context)
        return av2_fail(&w, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY", "Application allocation failed");
    *context = (BcAverageV2Application){
        .allocator = allocator, .profile = profile, .resource = resource, .count = count};
    context->materials = bc_alloc(allocator, count * sizeof(*context->materials));
    context->scopes = bc_alloc(allocator, count * sizeof(*context->scopes));
    if (!context->materials || !context->scopes)
        (void)av2_fail(&w, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY", "Application index allocation failed");
    for (size_t i = 0; i < count && av2_step(&w); ++i) {
        const BcAverageV2ApplicationSource *source = &sources[i];
        const char *definitions[] = {"Binding", "SourceAnchor", "RslWitness", "Candidate"};
        yyjson_val *values[] = {source->binding, source->source_anchor, source->rsl_witness,
                                source->candidate};
        for (size_t j = 0; j < 4 && av2_step(&w); ++j) {
            av2_schema(&w, "average_v2_rt", definitions[j], values[j]);
            av2_check_seal(&w, values[j]);
        }
        yyjson_val *selection = af(source->binding, "selection");
        av2_schema(&w, "base", "Project", source->source_project);
        av2_check_seal(&w, source->source_project);
        if (w.status == BC_OK &&
            (!ap(af(source->binding, "source_anchor_revision"), source->source_anchor) ||
             !ap(af(source->binding, "rsl_witness_revision"), source->rsl_witness) ||
             !ap(af(source->binding, "candidate_revision"), source->candidate) ||
             !ap(af(selection, "methodology_profile_revision"), profile) ||
             !ap(af(selection, "lifecycle_resource_revision"), resource) ||
             !ap(af(selection, "lifecycle_plan_revision"), af(resource, "payload")) ||
             !ae(af(selection, "material_use_revision"),
                 af(source->source_anchor, "material_use_revision")) ||
             !ae(af(selection, "quantity_revision"), af(source->source_anchor, "quantity_revision")) ||
             !ae(af(source->binding, "workspace_id"), af(source->source_project, "workspace_id")) ||
             !ae(af(source->binding, "project_id"), af(source->source_project, "project_id"))))
            (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_APPLICATION_PIN",
                           "Application must preserve its validated selected source pins");
        context->materials[i] =
            (Applied){as(af(af(selection, "material_use_revision"), "id")),
                      as(af(af(source->source_anchor, "source_flow"), "scope_id")), *source};
    }
    if (w.status == BC_OK) {
        qsort(context->materials, count, sizeof(*context->materials), material_compare);
        for (size_t i = 0; i < count; ++i) {
            context->scopes[i] = &context->materials[i];
            if (i && !material_compare(&context->materials[i - 1], &context->materials[i]))
                (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_DUPLICATE_MATERIAL",
                               "A selected Resource/MU has multiple bindings");
        }
        qsort(context->scopes, count, sizeof(*context->scopes), scope_compare);
        for (size_t i = 1; i < count; ++i)
            if (!scope_compare(&context->scopes[i - 1], &context->scopes[i]))
                (void)av2_fail(&w, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_SCOPE_AMBIGUOUS",
                               "A period source needs one actual installed MU per physical scope");
    }
    if (w.status == BC_OK)
        *out = context;
    else
        bc_average_v2_application_free(context);
    return w.status;
}
BcStatus bc_average_v2_application_binding(const BcAverageV2Application *context, yyjson_val *material,
                                           yyjson_val *profile, yyjson_val *resource, yyjson_val **out,
                                           BcError *error) {
    if (out)
        *out = NULL;
    if (!context || !material || !profile || !resource || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_APPLICATION_ARGUMENT", "",
                        "Exact current material/profile/Resource are required");
    Applied key = {.material = as(af(material, "id"))};
    Applied *entry =
        bsearch(&key, context->materials, context->count, sizeof(*context->materials), material_compare);
    if (!entry)
        return BC_OK;
    yyjson_val *selection = af(entry->source.binding, "selection");
    if (!ap(af(selection, "material_use_revision"), material) ||
        !ap(af(selection, "methodology_profile_revision"), profile) ||
        !ap(af(selection, "lifecycle_resource_revision"), resource) ||
        !ap(af(selection, "lifecycle_plan_revision"), af(resource, "payload")))
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_SELECTED_SOURCE_CHANGED", "",
                        "Actual selected material/profile/Resource differs from its exact binding");
    *out = entry->source.binding;
    return BC_OK;
}
static bool period_marked(yyjson_val *factor) {
    yyjson_arr_iter it = yyjson_arr_iter_with(af(af(factor, "reference_basis"), "conditions"));
    yyjson_val *value;
    while ((value = yyjson_arr_iter_next(&it)))
        if (ai(af(value, "property_namespace"), PERIOD_MARKER))
            return true;
    return false;
}
static yyjson_val *actual_find(Av2 *w, Actual *actual, size_t count, const char *kind, yyjson_val *id) {
    if (!av2_step(w))
        return NULL;
    Actual key = {kind, as(id), NULL}, *value = bsearch(&key, actual, count, sizeof(*actual), actual_compare);
    if (!value)
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_ACTUAL_SOURCE_MISSING",
                       "Exact actual frozen source is unavailable");
    return value ? value->value : NULL;
}
static Actual *actual_index(Av2 *w, yyjson_val *bundle, size_t *count) {
    const char *names[] = {"physical_flows",    "lifecycle_events",    "quantity_observations",
                           "mapping_decisions", "factor_observations", "product_revisions"};
    const char *kinds[] = {"PhysicalFlow",    "LifecycleEvent",    "QuantityObservation",
                           "MappingDecision", "ImpactObservation", "ProductRevision"};
    *count = 0;
    for (size_t i = 0; i < 6; ++i) {
        size_t n = yyjson_arr_size(af(bundle, names[i]));
        if (n > w->limits.max_records || *count > w->limits.max_records - n) {
            (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT",
                           "Actual selected input exceeds the finite index bound");
            return NULL;
        }
        *count += n;
    }
    size_t bytes = 0;
    if (!bc_size_multiply(*count, sizeof(Actual), &bytes)) {
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT",
                       "Actual selected index size overflow");
        return NULL;
    }
    Actual *actual = bc_alloc(w->a, bytes ? bytes : 1);
    if (!actual) {
        av2_memory(w);
        return NULL;
    }
    size_t used = 0;
    for (size_t i = 0; i < 6; ++i) {
        yyjson_arr_iter it = yyjson_arr_iter_with(af(bundle, names[i]));
        yyjson_val *record;
        while ((record = yyjson_arr_iter_next(&it)) && av2_step(w))
            actual[used++] = (Actual){kinds[i], as(af(record, "id")), record};
    }
    if (w->status == BC_OK) {
        qsort(actual, *count, sizeof(*actual), actual_compare);
        for (size_t i = 1; i < *count && av2_step(w); ++i)
            if (!actual_compare(&actual[i - 1], &actual[i]))
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_ACTUAL_AMBIGUOUS",
                               "Actual source identity is duplicated");
    }
    return actual;
}
static Applied *scope_find(const BcAverageV2Application *context, yyjson_val *scope) {
    if (!context)
        return NULL;
    Applied key = {.scope = as(scope)}, *pointer = &key;
    Applied **found =
        bsearch(&pointer, context->scopes, context->count, sizeof(*context->scopes), scope_compare);
    return found ? *found : NULL;
}
static void exact_source(Av2 *w, yyjson_val *source, yyjson_val *pin) {
    char hash[65];
    av2_digest(w, source, hash);
    if (w->status == BC_OK && (!ai(af(pin, "content_hash"), hash) || !ae(af(pin, "id"), af(source, "id"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_SELECTED_SOURCE_CHANGED",
                       "Actual selected source pin differs");
}
static BcStatus apply_or_gate(const BcAverageV2Application *context, BcAllocator *allocator,
                              BcSchemaRegistry *schemas, yyjson_val *bundle, yyjson_mut_doc *mutable_doc,
                              yyjson_mut_val *mutable_bundle, const BcAverageV2Limits *limits, size_t *checks,
                              BcError *error) {
    if (checks)
        *checks = 0;
    if (!allocator || !schemas || !bundle)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_APPLICATION_ARGUMENT", "",
                        "Actual source bundle is required");
    Av2 w = {.a = allocator,
             .schemas = schemas,
             .limits = limits ? *limits : bc_average_v2_limits(),
             .error = error};
    size_t actual_count = 0;
    Actual *actual = actual_index(&w, bundle, &actual_count);
    size_t count = context ? context->count : 0;
    size_t *flows = bc_alloc(allocator, (count ? count : 1) * sizeof(*flows)),
           *owners = bc_alloc(allocator, (count ? count : 1) * sizeof(*owners));
    const char **flow_events = bc_alloc(allocator, (count ? count : 1) * sizeof(*flow_events));
    if (!flows || !owners || !flow_events)
        av2_memory(&w);
    if (w.status == BC_OK) {
        memset(flows, 0, count * sizeof(*flows));
        memset(owners, 0, count * sizeof(*owners));
        memset(flow_events, 0, count * sizeof(*flow_events));
    }
    if (context && w.status == BC_OK &&
        (!ap(af(af(context->materials[0].source.binding, "selection"), "methodology_profile_revision"),
             af(bundle, "methodology_profile")) ||
         !ap(af(af(context->materials[0].source.binding, "selection"), "lifecycle_plan_revision"),
             af(bundle, "lifecycle_plan")) ||
         !bc_average_v2_profile(af(bundle, "methodology_profile"))))
        (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_PROFILE_REQUIRED",
                       "Bound period source cannot be used under another profile/plan");
    for (size_t i = 0; i < count && av2_step(&w); ++i) {
        yyjson_val *project = af(bundle, "project_revision"),
                   *source = context->materials[i].source.source_project;
        if (!ae(af(project, "project_id"), af(source, "project_id")) ||
            !ae(af(project, "workspace_id"), af(source, "workspace_id")) ||
            !ae(af(project, "reference_period"), af(source, "reference_period")) ||
            !ae(af(project, "assessment_start_year"), af(source, "assessment_start_year")))
            (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_CURRENT_SOURCE_CHANGED",
                           "Actual project period/calendar context differs from the exact source model");
    }
    yyjson_arr_iter flow_it = yyjson_arr_iter_with(af(bundle, "physical_flows"));
    yyjson_val *flow;
    while ((flow = yyjson_arr_iter_next(&flow_it)) && av2_step(&w)) {
        Applied *entry = scope_find(context, af(flow, "scope_id"));
        if (!entry)
            continue;
        size_t ordinal = (size_t)(entry - context->materials);
        yyjson_val *source = entry->source.source_anchor, *selection = af(entry->source.binding, "selection"),
                   *event = actual_find(&w, actual, actual_count, "LifecycleEvent", af(flow, "event_id")),
                   *quantity = actual_find(&w, actual, actual_count, "QuantityObservation",
                                           af(flow, "quantity_observation_id")),
                   *mapping = actual_find(&w, actual, actual_count, "MappingDecision",
                                          af(af(selection, "mapping_revision"), "id")),
                   *product = actual_find(&w, actual, actual_count, "ProductRevision",
                                          af(af(selection, "product_revision"), "id")),
                   *impact = actual_find(&w, actual, actual_count, "ImpactObservation",
                                         af(af(selection, "impact_revision"), "id"));
        exact_source(&w, quantity, af(selection, "quantity_revision"));
        exact_source(&w, mapping, af(selection, "mapping_revision"));
        exact_source(&w, product, af(selection, "product_revision"));
        exact_source(&w, impact, af(selection, "impact_revision"));
        if (w.status == BC_OK &&
            (++flows[ordinal] != 1 || !ai(af(flow, "purpose"), "installed_product") ||
             !ai(af(event, "event_type"), "install") || !ai(af(event, "time_years"), "0") ||
             !ai(af(event, "affected_fraction"), "1") || af(event, "previous_instance_id") ||
             !yyjson_is_str(af(event, "new_instance_id")) ||
             !ae(af(flow, "scope_id"), af(event, "physical_scope_id")) ||
             !ae(af(mapping, "material_use_id"), af(af(selection, "material_use_revision"), "id")) ||
             !ap(af(mapping, "product_revision"), product) || !ai(af(mapping, "decision"), "accepted") ||
             !ae(af(flow, "activity"), af(af(source, "source_flow"), "activity")) ||
             !ae(af(flow, "quantity_observation_id"), af(af(source, "quantity_revision"), "id"))))
            (void)av2_fail(
                &w, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_PHYSICAL_HISTORY",
                "Period production needs exactly one genuine initial flow with its unscaled original Q");
        if (w.status == BC_OK)
            flow_events[ordinal] = as(af(event, "id"));
    }
    yyjson_arr_iter events = yyjson_arr_iter_with(af(bundle, "lifecycle_events"));
    yyjson_val *event;
    while ((event = yyjson_arr_iter_next(&events)) && av2_step(&w)) {
        Applied *entry = scope_find(context, af(event, "physical_scope_id"));
        if (entry && (!ai(af(event, "event_type"), "install") || !ai(af(event, "time_years"), "0") ||
                      !flow_events[(size_t)(entry - context->materials)] ||
                      !ai(af(event, "id"), flow_events[(size_t)(entry - context->materials)])))
            (void)av2_fail(&w, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_PHYSICAL_HISTORY",
                           "Period accounting cannot invent or discard a future physical cohort event");
    }
    yyjson_arr_iter selections = yyjson_arr_iter_with(af(bundle, "factor_selections"));
    yyjson_mut_arr_iter mutable_selections = yyjson_mut_arr_iter_with(
        mutable_bundle ? yyjson_mut_obj_get(mutable_bundle, "factor_selections") : NULL);
    yyjson_val *selection;
    while ((selection = yyjson_arr_iter_next(&selections)) && av2_step(&w)) {
        yyjson_mut_val *mutable_selection =
            mutable_bundle ? yyjson_mut_arr_iter_next(&mutable_selections) : NULL;
        yyjson_val *selected_flow =
            actual_find(&w, actual, actual_count, "PhysicalFlow", af(selection, "physical_flow_id"));
        Applied *entry = scope_find(context, af(selected_flow, "scope_id"));
        yyjson_val *bound_selection = entry ? af(entry->source.binding, "selection") : NULL;
        bool owner = entry && ae(af(selection, "report_set_id"), af(bound_selection, "report_set_id"));
        bool original = false, derived = false;
        yyjson_arr_iter factors = yyjson_arr_iter_with(af(selection, "factor_observation_ids"));
        yyjson_val *id;
        while ((id = yyjson_arr_iter_next(&factors)) && av2_step(&w)) {
            yyjson_val *factor = actual_find(&w, actual, actual_count, "ImpactObservation", id);
            if (entry) {
                if (ae(id, af(af(entry->source.source_anchor, "original_factor_revision"), "id"))) {
                    if (original)
                        (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_FACTOR_REPEATED",
                                       "Original production is selected more than once");
                    original = true;
                }
                if (ae(id, af(af(bound_selection, "impact_revision"), "id"))) {
                    if (derived)
                        (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_FACTOR_REPEATED",
                                       "Whole-period factor is selected more than once");
                    derived = true;
                }
            }
            if (period_marked(factor) &&
                (!owner || !entry || !ae(id, af(af(bound_selection, "impact_revision"), "id"))))
                (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_BINDING_REQUIRED",
                               "Every selected native period factor needs its exact once-only bound owner");
        }
        if (!owner)
            continue;
        size_t ordinal = (size_t)(entry - context->materials);
        if (!original)
            continue;
        if (++owners[ordinal] != 1 || !ae(af(selection, "event_id"), af(selected_flow, "event_id")) ||
            !ae(af(selection, "scope_id"), af(selected_flow, "scope_id")))
            (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_SELECTION",
                           "Period contribution extends exactly one genuine original-production selection");
        if (!derived && mutable_doc && mutable_selection && w.status == BC_OK) {
            yyjson_mut_val *ids = yyjson_mut_obj_get(mutable_selection, "factor_observation_ids"),
                           *added = yyjson_val_mut_copy(mutable_doc,
                                                        af(af(bound_selection, "impact_revision"), "id"));
            if (!added || !yyjson_mut_arr_append(ids, added))
                av2_memory(&w);
        } else if (!derived && w.status == BC_OK)
            (void)av2_fail(&w, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_SELECTION",
                           "Selected period contribution is missing");
    }
    for (size_t i = 0; i < count && av2_step(&w); ++i)
        if (flows[i] != 1 || owners[i] != 1)
            (void)av2_fail(
                &w, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_SELECTION",
                "Each binding needs one actual installed flow and one original-plus-period source owner");
    if (checks)
        *checks = w.checks;
    bc_free(allocator, actual);
    bc_free(allocator, flows);
    bc_free(allocator, owners);
    bc_free(allocator, flow_events);
    return w.status;
}
BcStatus bc_average_v2_application_apply(const BcAverageV2Application *context, BcAllocator *allocator,
                                         BcSchemaRegistry *schemas, yyjson_mut_doc *doc,
                                         yyjson_mut_val *bundle, const BcAverageV2Limits *limits,
                                         size_t *checks, BcError *error) {
    if (!doc || !bundle)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_APPLICATION_ARGUMENT", "",
                        "One mutable actual bundle is required");
    yyjson_alc alc = {av2_alloc, av2_resize, av2_free, allocator};
    yyjson_doc *copy = yyjson_mut_val_imut_copy(bundle, &alc);
    if (!copy)
        return bc_error(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY", "",
                        "Whole-bundle index snapshot allocation failed");
    BcStatus status = apply_or_gate(context, allocator, schemas, yyjson_doc_get_root(copy), doc, bundle,
                                    limits, checks, error);
    yyjson_doc_free(copy);
    return status;
}
BcStatus bc_average_v2_application_gate(const BcAverageV2Application *context, BcAllocator *allocator,
                                        BcSchemaRegistry *schemas, yyjson_val *bundle,
                                        const BcAverageV2Limits *limits, size_t *checks, BcError *error) {
    return apply_or_gate(context, allocator, schemas, bundle, NULL, NULL, limits, checks, error);
}
