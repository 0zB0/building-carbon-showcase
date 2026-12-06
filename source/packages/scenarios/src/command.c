#include "bc/scenario_commands.h"
#include "internal.h"

typedef struct {
    Sc c;
    const BcScenarioCommandContext *context;
    const BcScenarioCommandMetadata *metadata;
    BcScenarioRecord *records;
    size_t count;
    yyjson_mut_val *reviews, *conditions;
    bool committable;
} Command;
static yyjson_mut_val *pin(Command *c, yyjson_val *v) {
    yyjson_mut_val *p = sobj(&c->c);
    (void)sput(&c->c, p, "id", scopy(&c->c, sf(v, "id")));
    (void)sput(&c->c, p, "content_hash", scopy(&c->c, sf(v, "content_hash")));
    return p;
}
static bool same_state(yyjson_val *state, yyjson_val *scenario) {
    return seq(sf(state, "base_project_revision"), sf(scenario, "base_project_revision")) &&
           seq(sf(state, "resource_revision_refs"), sf(scenario, "resource_revision_refs")) &&
           seq(sf(state, "dataset_revision_refs"), sf(scenario, "dataset_revision_refs"));
}
static void publication(Command *c, yyjson_mut_val *v, const char *id) {
    const BcScenarioSources *s = c->context->proposed_sources;
    (void)sput(&c->c, v, "id", sstr(&c->c, id));
    (void)sput(&c->c, v, "workspace_id", scopy(&c->c, sf(s->project_revision, "workspace_id")));
    (void)sput(&c->c, v, "created_at", sstr(&c->c, c->metadata->created_at));
    (void)sput(&c->c, v, "created_by", sstr(&c->c, c->metadata->created_by));
    (void)sput(&c->c, v, "project_id", scopy(&c->c, sf(s->project_revision, "project_id")));
}
static int current_review_order(const void *left, const void *right) {
    yyjson_val *a = *(yyjson_val *const *)left, *b = *(yyjson_val *const *)right;
    const char *keys[] = {"subject_type", "subject_id", "approval_scope"};
    for (size_t i = 0; i < 3; ++i) {
        int order = strcmp(ss(sf(a, keys[i])), ss(sf(b, keys[i])));
        if (order)
            return order;
    }
    return 0;
}
static void current_reviews(Command *c, const BcScenarioSources *sources) {
    if (!sources || c->c.status != BC_OK)
        return;
    size_t count = 0, bytes = 0;
    for (size_t i = 0; i < sources->record_count; ++i)
        if (!strcmp(sources->records[i].definition, "ReviewDecision"))
            ++count;
    if (!bc_size_multiply(count, sizeof(yyjson_val *), &bytes)) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Review index size overflow");
        return;
    }
    yyjson_val **reviews = bc_alloc(c->c.a, bytes ? bytes : 1);
    if (!reviews) {
        soom(&c->c);
        return;
    }
    size_t n = 0;
    for (size_t i = 0; i < sources->record_count && step(&c->c); ++i)
        if (!strcmp(sources->records[i].definition, "ReviewDecision"))
            reviews[n++] = sources->records[i].value;
    qsort(reviews, n, sizeof(*reviews), current_review_order);
    for (size_t i = 1; i < n && step(&c->c); ++i)
        if (!current_review_order(&reviews[i - 1], &reviews[i]) && !seq(reviews[i - 1], reviews[i]))
            (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_REVIEW_HEAD_AMBIGUOUS", "ReviewDecision",
                       "Source context must contain only one exact current review per subject and scope");
    bc_free(c->c.a, reviews);
}
static BcStatus begin(Command *c, BcAllocator *a, BcSchemaRegistry *schemas,
                      const BcScenarioCommandContext *context, const BcScenarioCommandMetadata *metadata,
                      const BcScenarioLimits *limits, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !context || !context->proposed_sources || !context->checked_at || !metadata ||
        !metadata->scenario_revision_id || !metadata->scenario_id || !metadata->preview_id ||
        !metadata->created_at || !metadata->created_by || !metadata->engine_version || !out)
        return bc_error(error, BC_INVALID_INPUT, "SCENARIO_COMMAND_ARGUMENT_INVALID", "",
                        "Exact source contexts and caller command metadata are required");
    *c = (Command){
        .c = {.a = a, .schemas = schemas, .error = error, .limits = limits ? *limits : bc_scenario_limits()},
        .context = context,
        .metadata = metadata,
        .committable = true};
    if (!sdoc(&c->c))
        return c->c.status;
    const BcScenarioSources *proposed = context->proposed_sources, *base = context->base_sources;
    if ((!proposed->records && proposed->record_count) || (base && !base->records && base->record_count))
        return serr(&c->c, BC_INVALID_INPUT, "SCENARIO_COMMAND_ARGUMENT_INVALID", "records",
                    "Typed source collections are required");
    size_t n = proposed->record_count + (base ? base->record_count + 1 : 0), bytes = 0;
    if (n < proposed->record_count || n > c->c.limits.max_records ||
        !bc_size_multiply(n, sizeof(*c->records), &bytes))
        return serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT", "records",
                    "Combined source closure exceeds its work budget");
    c->records = bc_alloc(a, bytes ? bytes : 1);
    if (!c->records) {
        soom(&c->c);
        return c->c.status;
    }
    for (size_t i = 0; i < proposed->record_count; ++i)
        c->records[c->count++] = proposed->records[i];
    if (base) {
        for (size_t i = 0; i < base->record_count; ++i)
            c->records[c->count++] = base->records[i];
        c->records[c->count++] = (BcScenarioRecord){"ScenarioRevision", base->scenario_revision};
    }
    for (size_t i = 0; i < c->count; ++i)
        if (!c->records[i].definition || !c->records[i].value)
            return serr(&c->c, BC_INVALID_INPUT, "SCENARIO_COMMAND_ARGUMENT_INVALID", "records",
                        "Every source needs its exact schema definition and immutable value");
    current_reviews(c, proposed);
    current_reviews(c, base);
    c->c.index = sc_index_create(&c->c, c->records, c->count);
    (void)schema(&c->c, "base", "Project", proposed->project_revision);
    (void)schema(&c->c, "base", "MethodologyProfileRevision", proposed->methodology_profile);
    (void)seal_check(&c->c, BC_CANONICAL_BASE, proposed->project_revision, "record", "content_hash");
    (void)seal_check(&c->c, BC_CANONICAL_BASE, proposed->methodology_profile, "record", "content_hash");
    c->reviews = sarr(&c->c);
    c->conditions = sarr(&c->c);
    return c->c.status;
}
static BcStatus end(Command *c, yyjson_mut_val *v, BcJson *out) {
    sc_index_free(c->c.a, c->c.index);
    bc_free(c->c.a, c->records);
    return sfinish(&c->c, v, out);
}
static void consider(Command *c, yyjson_val **found, yyjson_val *v, const char *definition, yyjson_val *id) {
    if (!v || !seq(sf(v, "id"), id))
        return;
    if (*found && !seq(*found, v))
        (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_SOURCE_IDENTITY_CONFLICT", definition,
                   "An immutable source identity resolves to different contents");
    *found = v;
}
static yyjson_val *resolve(Command *c, const char *definition, yyjson_val *ref, bool missing_ok) {
    yyjson_val *id = yyjson_is_obj(ref) ? sf(ref, "id") : ref, *found = NULL;
    ScIndexEntry *entry = sc_index_entry(&c->c, c->c.index, definition, id);
    if (entry)
        found = entry->value;
    size_t resource_start = c->c.index ? sc_index_lower(c->c.index->entries, c->c.index->count,
                                                        "RevisionedResource", (BcStringView){"", 0})
                                       : 0;
    for (size_t i = resource_start;
         !found && c->c.index && i < c->c.index->count &&
         !strcmp(c->c.index->entries[i].definition, "RevisionedResource") && step(&c->c);
         ++i) {
        BcScenarioRecord resource = {"RevisionedResource", c->c.index->entries[i].value};
        const BcScenarioRecord *r = &resource;
        if (strcmp(r->definition, definition) == 0)
            consider(c, &found, r->value, definition, id);
        if (strcmp(r->definition, "RevisionedResource") == 0) {
            yyjson_val *kind = sf(r->value, "resource_type"), *p = sf(r->value, "payload"), *rows = NULL;
            if ((!strcmp(definition, "LifecyclePlan") && sis(kind, "lifecycle_plan")) ||
                (!strcmp(definition, "AssessmentScope") && sis(kind, "assessment_scope")))
                consider(c, &found, p, definition, id);
            if (!strcmp(definition, "ApplicationRequirementSet") && sis(kind, "application_requirements"))
                rows = p;
            if (!strcmp(definition, "TransportPlan") && sis(kind, "transport_plan"))
                rows = p;
            if (!strcmp(definition, "EnergyInput") && sis(kind, "energy_inputs"))
                rows = p;
            if (!strcmp(definition, "WaterInput") && sis(kind, "water_inputs"))
                rows = p;
            if (!strcmp(definition, "BiogenicStockRecord") && sis(kind, "biogenic_stocks"))
                rows = p;
            if (!strcmp(definition, "QuantityObservation") && sis(kind, "quantity_selections"))
                rows = sf(p, "observations");
            if (!strcmp(definition, "QuantitySelection") && sis(kind, "quantity_selections"))
                rows = sf(p, "selections");
            if (sis(kind, "manual_catalog")) {
                if (!strcmp(definition, "ProductRevision"))
                    rows = sf(p, "products");
                if (!strcmp(definition, "DeclarationRevision"))
                    rows = sf(p, "declarations");
                if (!strcmp(definition, "ImpactObservation"))
                    rows = sf(p, "impacts");
                if (!strcmp(definition, "Evidence"))
                    rows = sf(p, "evidence");
            }
            for (size_t j = 0; j < yyjson_arr_size(rows) && step(&c->c); ++j)
                consider(c, &found, sc_at(&c->c, rows, j), definition, id);
        }
    }
    if (!found) {
        if (!missing_ok)
            (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_COMMAND_SOURCE_MISSING", definition,
                       "Exact typed command source is absent");
        return NULL;
    }
    if (yyjson_is_obj(ref) && !spin(ref, found)) {
        (void)serr(&c->c, BC_CONFLICT, "SCENARIO_COMMAND_PIN_MISMATCH", definition,
                   "Prepared command source no longer matches its exact pin");
        return NULL;
    }
    if (schema(&c->c, "base", definition, found) != BC_OK)
        return NULL;
    if (sf(found, "content_hash"))
        (void)seal_check(&c->c, BC_CANONICAL_BASE, found, "record", "content_hash");
    return c->c.status == BC_OK ? found : NULL;
}
static void issue(Command *c, yyjson_val *subject, const char *reason, bool review) {
    if (c->c.status != BC_OK)
        return;
    c->committable = false;
    if (review) {
        yyjson_mut_val *r = sobj(&c->c);
        (void)sput(&c->c, r, "subject_id", scopy(&c->c, subject));
        (void)sput(&c->c, r, "reason", sstr(&c->c, reason));
        (void)sapp(&c->c, c->reviews, r);
    } else {
        yyjson_mut_val *r = sobj(&c->c);
        (void)sput(&c->c, r, "requirement_id", sstr(&c->c, "scenario.command_closure"));
        (void)sput(&c->c, r, "status", sstr(&c->c, "unknown"));
        (void)sput(&c->c, r, "reason", sstr(&c->c, reason));
        (void)sput(&c->c, r, "evidence_ids", sarr(&c->c));
        (void)sapp(&c->c, c->conditions, r);
    }
}
static bool time_parts(const char *s, int parts[6], const char **fraction, size_t *fraction_len) {
    if (!s || strlen(s) < 20)
        return false;
    const size_t start[] = {0, 5, 8, 11, 14, 17}, length[] = {4, 2, 2, 2, 2, 2};
    if (s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':')
        return false;
    for (size_t i = 0; i < 6; ++i) {
        parts[i] = 0;
        for (size_t j = 0; j < length[i]; ++j) {
            unsigned char ch = (unsigned char)s[start[i] + j];
            if (ch < '0' || ch > '9')
                return false;
            parts[i] = parts[i] * 10 + (int)(ch - '0');
        }
    }
    bool leap = (parts[0] % 4 == 0 && parts[0] % 100 != 0) || parts[0] % 400 == 0;
    const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (parts[1] < 1 || parts[1] > 12 || parts[2] < 1 ||
        parts[2] > days[parts[1] - 1] + (parts[1] == 2 && leap ? 1 : 0) || parts[3] > 23 || parts[4] > 59 ||
        parts[5] > 59)
        return false;
    const char *p = s + 19;
    *fraction = p;
    *fraction_len = 0;
    if (*p == '.') {
        *fraction = ++p;
        while (*p >= '0' && *p <= '9') {
            ++p;
            ++*fraction_len;
        }
        if (!*fraction_len)
            return false;
    }
    return p[0] == 'Z' && p[1] == '\0';
}
static int time_compare(Command *c, const char *a, const char *b) {
    int ap[6], bp[6];
    const char *af = NULL, *bf = NULL;
    size_t an = 0, bn = 0;
    if (!time_parts(a, ap, &af, &an) || !time_parts(b, bp, &bf, &bn)) {
        (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_COMMAND_TIME_INVALID", "checked_at",
                   "Command times must be actual UTC Z instants");
        return 0;
    }
    for (size_t i = 0; i < 6; ++i)
        if (ap[i] != bp[i])
            return ap[i] > bp[i] ? 1 : -1;
    size_t n = an > bn ? an : bn;
    for (size_t i = 0; i < n; ++i) {
        char ac = i < an ? af[i] : '0', bc = i < bn ? bf[i] : '0';
        if (ac != bc)
            return ac > bc ? 1 : -1;
    }
    return 0;
}
static yyjson_mut_val *candidate(Command *c, yyjson_val *state, yyjson_val *changes, yyjson_val *baseline,
                                 yyjson_val *parent, const char *accepted_preview) {
    yyjson_mut_val *v = sobj(&c->c);
    publication(c, v, c->metadata->scenario_revision_id);
    (void)sput(&c->c, v, "scenario_id", sstr(&c->c, c->metadata->scenario_id));
    BcString version = {0};
    uint32_t flags = 0;
    if (parent && c->c.status == BC_OK)
        c->c.status = bc_decimal_calculate(c->c.a, BC_DECIMAL_ADD, BC_DECIMAL_BASE_V1,
                                           bc_json_number(sf(parent, "version")), (BcStringView){"1", 1},
                                           &version, &flags, c->c.error);
    if (flags && c->c.status == BC_OK)
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_VERSION_LIMIT", "version",
                   "Scenario version cannot be incremented exactly in its bounded numeric context");
    if (c->c.status == BC_OK)
        (void)sput(&c->c, v, "version", yyjson_mut_rawcpy(c->c.doc, parent ? version.data : "1"));
    bc_string_free(&version);
    (void)sput(&c->c, v, "parent_revision", parent ? pin(c, parent) : scopy(&c->c, NULL));
    (void)sput(&c->c, v, "baseline_revision", baseline ? pin(c, baseline) : scopy(&c->c, NULL));
    (void)sput(&c->c, v, "changes", scopy(&c->c, changes));
    (void)sput(&c->c, v, "dependency_nodes", sarr(&c->c));
    (void)sput(&c->c, v, "dependency_edges", sarr(&c->c));
    (void)sput(&c->c, v, "state", sstr(&c->c, "current"));
    (void)sput(&c->c, v, "immutable", yyjson_mut_true(c->c.doc));
    static const char *const names[] = {"base_project_revision", "resource_revision_refs",
                                        "dataset_revision_refs"};
    for (size_t i = 0; i < 3; ++i)
        (void)sput(&c->c, v, names[i], scopy(&c->c, sf(state, names[i])));
    if (parent)
        (void)sput(&c->c, v, "committed_preview_hash",
                   sstr(&c->c, accepted_preview
                                   ? accepted_preview
                                   : "0000000000000000000000000000000000000000000000000000000000000000"));
    (void)sseal(&c->c, v, BC_CANONICAL_BASE, "record", "content_hash");
    return v;
}
static void validate_state(Command *c, yyjson_val *state) {
    const BcScenarioSources *proposed = c->context->proposed_sources;
    if (!spin(sf(state, "base_project_revision"), proposed->project_revision))
        (void)serr(&c->c, BC_CONFLICT, "SCENARIO_PROJECT_PIN_MISMATCH", "base_project_revision",
                   "Command must pin the exact supplied current project revision");
    yyjson_val *rr = sf(state, "resource_revision_refs");
    for (size_t i = 0; i < yyjson_arr_size(rr) && step(&c->c); ++i) {
        yyjson_val *r = sc_at(&c->c, rr, i), *v = resolve(c, "RevisionedResource", sf(r, "revision"), true);
        for (size_t j = 0; j < i; ++j)
            if (seq(sf(r, "resource_type"), sf(sc_at(&c->c, rr, j), "resource_type")))
                (void)serr(&c->c, BC_INVALID_INPUT, "DUPLICATE_RESOURCE_TYPE", "resource_revision_refs",
                           "One resource slot must have exactly one pinned revision");
        if (!v)
            issue(c, sf(r, "revision"),
                  "Proposed resource revision is not available in the exact source closure", false);
        else if (!seq(sf(r, "resource_type"), sf(v, "resource_type")) ||
                 !seq(sf(v, "project_id"), sf(proposed->project_revision, "project_id")) ||
                 !seq(sf(v, "workspace_id"), sf(proposed->project_revision, "workspace_id")))
            (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_RESOURCE_SCOPE_MISMATCH", "resource_revision_refs",
                       "Proposed resource differs from its typed project/workspace slot");
    }
    yyjson_val *dr = sf(state, "dataset_revision_refs");
    for (size_t i = 0; i < yyjson_arr_size(dr) && step(&c->c); ++i) {
        yyjson_val *d = resolve(c, "DatasetManifest", sc_at(&c->c, dr, i), true);
        if (!d)
            issue(c, NULL, "Proposed dataset revision is absent from the exact source closure", false);
        else if (!sis(sf(d, "state"), "accepted"))
            issue(c, sf(d, "id"), "Proposed dataset revision is not accepted", false);
    }
}
static yyjson_val *in_array(Command *c, yyjson_val *array, const char *field, yyjson_val *id) {
    yyjson_val *found = NULL;
    for (size_t i = 0; i < yyjson_arr_size(array) && step(&c->c); ++i) {
        yyjson_val *v = sc_at(&c->c, array, i);
        if (seq(sf(v, field), id)) {
            if (found)
                (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_BINDING_AMBIGUOUS", field,
                           "Command binding requires one exact active selection");
            found = v;
        }
    }
    return found;
}
static yyjson_val *payload(Command *c, yyjson_val *state, const char *type) {
    yyjson_val *refs = sf(state, "resource_revision_refs");
    for (size_t i = 0; i < yyjson_arr_size(refs) && step(&c->c); ++i) {
        yyjson_val *r = sc_at(&c->c, refs, i);
        if (sis(sf(r, "resource_type"), type)) {
            yyjson_val *v = resolve(c, "RevisionedResource", sf(r, "revision"), true);
            return v ? sf(v, "payload") : NULL;
        }
    }
    return NULL;
}
static yyjson_mut_val *pins(Command *c, yyjson_val *array) {
    yyjson_mut_val *result = sarr(&c->c);
    for (size_t i = 0; i < yyjson_arr_size(array) && step(&c->c); ++i)
        (void)sapp(&c->c, result, pin(c, sc_at(&c->c, array, i)));
    return result;
}
static yyjson_mut_val *resource_binding(Command *c, yyjson_val *state, yyjson_val *type) {
    yyjson_mut_val *result = sobj(&c->c);
    if (sis(type, "transport_change")) {
        yyjson_val *p = payload(c, state, "transport_plan");
        if (!yyjson_arr_size(p))
            return scopy(&c->c, NULL);
        (void)sput(&c->c, result, "transport_plan_revisions", pins(c, p));
    } else if (sis(type, "energy_change")) {
        yyjson_val *p = payload(c, state, "energy_inputs");
        if (!yyjson_arr_size(p))
            return scopy(&c->c, NULL);
        (void)sput(&c->c, result, "energy_input_revisions", pins(c, p));
    } else if (sis(type, "lifecycle_change")) {
        yyjson_val *p = payload(c, state, "lifecycle_plan");
        if (!p)
            return scopy(&c->c, NULL);
        (void)sput(&c->c, result, "lifecycle_plan_revision", pin(c, p));
        (void)sput(&c->c, result, "water_input_revisions", pins(c, payload(c, state, "water_inputs")));
    } else if (sis(type, "scope_change")) {
        yyjson_val *p = payload(c, state, "assessment_scope");
        if (!p)
            return scopy(&c->c, NULL);
        (void)sput(&c->c, result, "assessment_scope_revision", pin(c, p));
        (void)sput(&c->c, result, "application_requirement_set_revisions",
                   pins(c, payload(c, state, "application_requirements")));
    } else
        return scopy(&c->c, NULL);
    return result;
}
static yyjson_mut_val *material_binding(Command *c, yyjson_val *bundle, yyjson_val *type,
                                        yyjson_val *subject) {
    if (!bundle)
        return scopy(&c->c, NULL);
    yyjson_val *use = in_array(c, sf(bundle, "material_uses"), "id", subject);
    if (!use)
        return scopy(&c->c, NULL);
    yyjson_mut_val *result = sobj(&c->c);
    if (sis(type, "product_substitution")) {
        yyjson_val *mapping = NULL, *rows = sf(bundle, "mapping_decisions");
        for (size_t i = 0; i < yyjson_arr_size(rows) && step(&c->c); ++i) {
            yyjson_val *v = sc_at(&c->c, rows, i);
            if (sis(sf(v, "decision"), "accepted") && seq(sf(v, "material_use_id"), subject)) {
                if (mapping)
                    (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_BINDING_AMBIGUOUS", "mapping_decisions",
                               "Material has multiple accepted product mappings");
                mapping = v;
            }
        }
        if (!mapping)
            return scopy(&c->c, NULL);
        yyjson_val *requirements = in_array(c, sf(bundle, "application_requirements"), "id",
                                            sf(use, "application_requirements_revision_id"));
        (void)sput(&c->c, result, "product_revision", scopy(&c->c, sf(mapping, "product_revision")));
        (void)sput(&c->c, result, "mapping_decision_revision", pin(c, mapping));
        (void)sput(&c->c, result, "application_requirements_revision", pin(c, requirements));
    } else {
        yyjson_val *selection = in_array(c, sf(bundle, "quantity_selections"), "material_use_id", subject);
        if (!selection)
            return scopy(&c->c, NULL);
        yyjson_val *quantity =
            in_array(c, sf(bundle, "quantity_observations"), "id", sf(selection, "quantity_observation_id"));
        (void)sput(&c->c, result, "quantity_observation_revision", pin(c, quantity));
        (void)sput(&c->c, result, "quantity_selection_revision", pin(c, selection));
    }
    return result;
}
static yyjson_val *active_material(Command *c, yyjson_val *state, yyjson_val *id) {
    yyjson_val *refs = sf(state, "dataset_revision_refs");
    for (size_t i = 0; i < yyjson_arr_size(refs) && step(&c->c); ++i) {
        yyjson_val *d = resolve(c, "DatasetManifest", sc_at(&c->c, refs, i), true),
                   *sections = sf(d, "sections");
        for (size_t j = 0; j < yyjson_arr_size(sections) && step(&c->c); ++j) {
            yyjson_val *section = sc_at(&c->c, sections, j);
            if (!sis(sf(section, "kind"), "material_use"))
                continue;
            yyjson_val *records = sf(section, "record_refs");
            for (size_t k = 0; k < yyjson_arr_size(records) && step(&c->c); ++k) {
                yyjson_val *ref = sc_at(&c->c, records, k);
                if (seq(sf(ref, "id"), id))
                    return resolve(c, "MaterialUseRevision", ref, true);
            }
        }
    }
    return NULL;
}
static yyjson_mut_val *material_source_binding(Command *c, const BcScenarioSources *sources,
                                               yyjson_val *state, yyjson_val *type, yyjson_val *subject) {
    yyjson_val *use = active_material(c, state, subject);
    if (!use)
        return scopy(&c->c, NULL);
    yyjson_val *selection = NULL, *ancestor = sources->scenario_revision;
    size_t depth = 0;
    while (ancestor && !selection && depth < 64 && step(&c->c)) {
        yyjson_val *oldchanges = sf(ancestor, "changes");
        for (size_t i = 0; i < yyjson_arr_size(oldchanges) && step(&c->c); ++i) {
            yyjson_val *change = sc_at(&c->c, oldchanges, i);
            if (!seq(sf(change, "type"), type))
                continue;
            const char *field = sis(type, "product_substitution") ? "mapping_decision_revision"
                                                                  : "quantity_selection_revision";
            const char *def = sis(type, "product_substitution") ? "MappingDecision" : "QuantitySelection";
            yyjson_val *v = resolve(c, def, sf(sf(change, "new_value"), field), true);
            if (v && seq(sf(v, "material_use_id"), sf(use, "id"))) {
                if (selection && !seq(selection, v))
                    (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_BINDING_AMBIGUOUS", "changes",
                               "One ancestor has conflicting explicit selections of a material");
                selection = v;
            }
        }
        ++depth;
        if (!selection) {
            yyjson_val *parent_pin = sf(ancestor, "parent_revision");
            ancestor = yyjson_is_null(parent_pin) ? NULL : resolve(c, "ScenarioRevision", parent_pin, true);
        }
    }
    if (ancestor && !selection && depth == 64)
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_ANCESTRY_LIMIT", "parent_revision",
                   "Material binding lookup exceeds the scenario ancestry budget");
    if (!selection && sis(type, "quantity_override")) {
        yyjson_val *rows = sf(payload(c, state, "quantity_selections"), "selections");
        selection = in_array(c, rows, "material_use_id", sf(use, "id"));
    }
    if (!selection && sis(type, "product_substitution"))
        for (size_t i = 0; i < sources->record_count && step(&c->c); ++i) {
            const BcScenarioRecord *r = &sources->records[i];
            if (strcmp(r->definition, "MappingDecision") == 0 &&
                seq(sf(r->value, "material_use_id"), sf(use, "id")) &&
                sis(sf(r->value, "decision"), "accepted")) {
                if (selection && !seq(selection, r->value))
                    (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_BINDING_AMBIGUOUS", "mapping_decisions",
                               "Parent material has multiple active product mappings");
                selection = r->value;
            }
        }
    if (!selection)
        return scopy(&c->c, NULL);
    yyjson_mut_val *result = sobj(&c->c);
    if (sis(type, "product_substitution")) {
        yyjson_val *requirements =
            resolve(c, "ApplicationRequirementSet", sf(use, "application_requirements_revision_id"), true);
        (void)sput(&c->c, result, "product_revision", scopy(&c->c, sf(selection, "product_revision")));
        (void)sput(&c->c, result, "mapping_decision_revision", pin(c, selection));
        (void)sput(&c->c, result, "application_requirements_revision", pin(c, requirements));
    } else {
        yyjson_val *q = resolve(c, "QuantityObservation", sf(selection, "quantity_observation_id"), true);
        (void)sput(&c->c, result, "quantity_observation_revision", pin(c, q));
        (void)sput(&c->c, result, "quantity_selection_revision", pin(c, selection));
    }
    return result;
}
static bool mut_equal(Command *c, yyjson_mut_val *a, yyjson_val *b) {
    yyjson_doc *d = simut(&c->c, a);
    if (!d)
        return false;
    bool equal = seq(yyjson_doc_get_root(d), b);
    yyjson_doc_free(d);
    return equal;
}
static void validate_change_refs(Command *c, yyjson_val *v, size_t depth) {
    if (c->c.status != BC_OK)
        return;
    if (depth > 64) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_DEPTH_LIMIT", "changes",
                   "Typed change nesting exceeds its depth budget");
        return;
    }
    if (yyjson_is_obj(v)) {
        static const struct {
            const char *field, *definition;
        } definitions[] = {{"product_revision", "ProductRevision"},
                           {"mapping_decision_revision", "MappingDecision"},
                           {"application_requirements_revision", "ApplicationRequirementSet"},
                           {"quantity_observation_revision", "QuantityObservation"},
                           {"quantity_selection_revision", "QuantitySelection"},
                           {"lifecycle_plan_revision", "LifecyclePlan"},
                           {"assessment_scope_revision", "AssessmentScope"}};
        for (size_t i = 0; i < sizeof(definitions) / sizeof(*definitions); ++i) {
            yyjson_val *ref = sf(v, definitions[i].field);
            if (ref && !resolve(c, definitions[i].definition, ref, true))
                issue(c, sf(ref, "id"), "Typed change references an unavailable exact revision", false);
        }
        static const struct {
            const char *field, *definition;
        } arrays[] = {{"transport_plan_revisions", "TransportPlan"},
                      {"energy_input_revisions", "EnergyInput"},
                      {"water_input_revisions", "WaterInput"},
                      {"application_requirement_set_revisions", "ApplicationRequirementSet"}};
        for (size_t i = 0; i < sizeof(arrays) / sizeof(*arrays); ++i) {
            yyjson_val *refs = sf(v, arrays[i].field);
            for (size_t j = 0; j < yyjson_arr_size(refs) && step(&c->c); ++j) {
                yyjson_val *ref = sc_at(&c->c, refs, j);
                if (!resolve(c, arrays[i].definition, ref, true))
                    issue(c, sf(ref, "id"), "Typed change references an unavailable exact resource binding",
                          false);
            }
        }
    }
}
static bool affected_scope(Command *c, yyjson_val *change, yyjson_val *use) {
    yyjson_val *scopes = sf(change, "affected_scope_ids");
    for (size_t i = 0; i < yyjson_arr_size(scopes) && step(&c->c); ++i)
        if (seq(sc_at(&c->c, scopes, i), sf(use, "physical_scope_id")))
            return true;
    return false;
}
static void check_changes(Command *c, yyjson_val *list, yyjson_val *base_bundle, yyjson_val *proposed_bundle,
                          yyjson_val *new_state) {
    const BcScenarioSources *base = c->context->base_sources;
    for (size_t i = 0; i < yyjson_arr_size(list) && step(&c->c); ++i) {
        yyjson_val *change = sc_at(&c->c, list, i), *type = sf(change, "type"),
                   *subject = sf(change, "subject_id"), *before = sf(change, "previous_value"),
                   *after = sf(change, "new_value");
        for (size_t j = 0; j < i; ++j) {
            yyjson_val *old = sc_at(&c->c, list, j);
            if (seq(subject, sf(old, "subject_id")) && seq(sf(change, "field_path"), sf(old, "field_path")))
                issue(c, subject, "Repeated changes of one binding need separate checked parent previews",
                      false);
        }
        validate_change_refs(c, before, 0);
        validate_change_refs(c, after, 0);
        bool material = sis(type, "product_substitution") || sis(type, "quantity_override");
        yyjson_mut_val *actual =
            material
                ? (base_bundle ? material_binding(c, base_bundle, type, subject)
                               : material_source_binding(c, base, base->scenario_revision, type, subject))
                : resource_binding(c, base->scenario_revision, type);
        if (!mut_equal(c, actual, before)) {
            (void)serr(&c->c, BC_CONFLICT, "SCENARIO_PREVIOUS_BINDING_MISMATCH", "previous_value",
                       "Typed previous_value does not equal the actual exact parent binding");
            return;
        }
        if (material) {
            yyjson_val *old_use = base_bundle ? in_array(c, sf(base_bundle, "material_uses"), "id", subject)
                                              : active_material(c, base->scenario_revision, subject);
            const char *field = sis(type, "product_substitution") ? "mapping_decision_revision"
                                                                  : "quantity_selection_revision";
            const char *definition =
                sis(type, "product_substitution") ? "MappingDecision" : "QuantitySelection";
            yyjson_val *selection = resolve(c, definition, sf(after, field), true);
            yyjson_val *target_use =
                selection ? active_material(c, new_state, sf(selection, "material_use_id")) : NULL;
            if (!old_use || !target_use ||
                !seq(sf(old_use, "physical_scope_id"), sf(target_use, "physical_scope_id")) ||
                !affected_scope(c, change, old_use))
                issue(c, subject, "Changed material revisions do not preserve their declared physical scope",
                      false);
            yyjson_val *target_subject = selection ? sf(selection, "material_use_id") : subject;
            if (proposed_bundle) {
                actual = material_binding(c, proposed_bundle, type, target_subject);
                if (!mut_equal(c, actual, after))
                    issue(c, target_subject, "Typed new_value differs from the resolved proposed binding",
                          false);
            }
        } else {
            actual = resource_binding(c, new_state, type);
            if (!mut_equal(c, actual, after))
                issue(c, subject,
                      "Typed new resource binding differs from the exact proposed resource payload", false);
        }
    }
}

typedef struct {
    yyjson_val *record;
    const char *definition, *kind;
    char id[37], hash[65];
    bool reached;
} CommandNode;
typedef struct {
    size_t from, to;
    const char *rule;
} CommandEdge;
typedef struct {
    Command *command;
    CommandNode *nodes;
    CommandEdge *edges;
    size_t count, capacity, edge_count, edge_capacity;
    size_t *node_slots, node_slot_capacity, *edge_slots, edge_slot_capacity;
    size_t *offsets, *destinations, indexed_nodes, indexed_edges;
} CommandGraph;
static const struct {
    const char *array, *definition, *kind;
} graph_bindings[] = {{"quantity_observations", "QuantityObservation", "quantity"},
                      {"factor_observations", "ImpactObservation", "impact"},
                      {"conversions", "ConversionObservation", "mass"},
                      {"mapping_decisions", "MappingDecision", "product"},
                      {"evidence", "Evidence", "property"},
                      {"product_revisions", "ProductRevision", "product"},
                      {"material_uses", "MaterialUseRevision", "quantity"},
                      {"application_requirements", "ApplicationRequirementSet", "property"},
                      {"declaration_revisions", "DeclarationRevision", "property"},
                      {"transport_plans", "TransportPlan", "transport"},
                      {"energy_inputs", "EnergyInput", "energy"},
                      {"water_inputs", "WaterInput", "quantity"},
                      {"mapping_rules", "MappingRule", "property"},
                      {"quantity_selections", "QuantitySelection", "quantity"},
                      {"biogenic_stock_records", "BiogenicStockRecord", "mass"},
                      {"dataset_manifests", "DatasetManifest", "quantity"},
                      {"resource_revisions", "RevisionedResource", "report"}};
#include "command_index.h"
static size_t graph_find(CommandGraph *g, yyjson_val *id) {
    if (!step(&g->command->c) || !g->node_slot_capacity)
        return g->count;
    size_t slot = (size_t)command_hash(ss(id)) & (g->node_slot_capacity - 1);
    while (g->node_slots[slot] && step(&g->command->c)) {
        size_t position = g->node_slots[slot] - 1;
        if (seq(sf(g->nodes[position].record, "id"), id))
            return position;
        slot = (slot + 1) & (g->node_slot_capacity - 1);
    }
    return g->count;
}
static void graph_node(CommandGraph *g, const char *definition, const char *kind, yyjson_val *record) {
    Command *c = g->command;
    if (!record || c->c.status != BC_OK)
        return;
    size_t existing = graph_find(g, sf(record, "id"));
    if (existing < g->count) {
        if (strcmp(g->nodes[existing].definition, definition) || !seq(g->nodes[existing].record, record))
            (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_GRAPH_IDENTITY_CONFLICT", "dependency_nodes",
                       "A dependency identity has conflicting typed immutable contents");
        return;
    }
    if (g->count >= c->c.limits.max_records) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_RECORD_LIMIT", "dependency_nodes",
                   "Derived graph exceeds its node budget");
        return;
    }
    if (schema(&c->c, "base", definition, record) != BC_OK)
        return;
    if (seal_check(&c->c, BC_CANONICAL_BASE, record, "record", "content_hash") != BC_OK)
        return;
    if (g->count == g->capacity) {
        size_t n = g->capacity ? g->capacity * 2 : 16, bytes = 0;
        if (!bc_size_multiply(n, sizeof(*g->nodes), &bytes)) {
            (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "dependency_nodes",
                       "Derived graph size overflow");
            return;
        }
        void *p = bc_resize(c->c.a, g->nodes, g->capacity * sizeof(*g->nodes), bytes);
        if (!p) {
            soom(&c->c);
            return;
        }
        g->nodes = p;
        g->capacity = n;
    }
    CommandNode node = {.record = record, .definition = definition, .kind = kind};
    yyjson_mut_val *key = sarr(&c->c);
    (void)sapp(&c->c, key, sstr(&c->c, "building-carbon:scenario-dependency:v1"));
    (void)sapp(&c->c, key, sstr(&c->c, definition));
    (void)sapp(&c->c, key, scopy(&c->c, sf(record, "id")));
    (void)sc_uuid(&c->c, key, node.id);
    (void)snprintf(node.hash, sizeof(node.hash), "%s", ss(sf(record, "content_hash")));
    if (c->c.status == BC_OK && graph_slots(g, false)) {
        size_t slot = (size_t)command_hash(ss(sf(record, "id"))) & (g->node_slot_capacity - 1);
        while (g->node_slots[slot])
            slot = (slot + 1) & (g->node_slot_capacity - 1);
        g->nodes[g->count] = node;
        g->node_slots[slot] = ++g->count;
    }
}
static void graph_edge_rule(CommandGraph *g, size_t from, size_t to, const char *rule) {
    Command *c = g->command;
    if (c->c.status != BC_OK || from >= g->count || to >= g->count)
        return;
    if (from == to) {
        (void)serr(&c->c, BC_INVALID_INPUT, "DEPENDENCY_CYCLE", "dependency_edges",
                   "Derived source contains a self dependency");
        return;
    }
    if (!graph_slots(g, true))
        return;
    size_t slot = (size_t)edge_hash(from, to, rule) & (g->edge_slot_capacity - 1);
    while (g->edge_slots[slot] && step(&c->c)) {
        CommandEdge *old = &g->edges[g->edge_slots[slot] - 1];
        if (old->from == from && old->to == to && !strcmp(old->rule, rule))
            return;
        slot = (slot + 1) & (g->edge_slot_capacity - 1);
    }
    if (c->c.status != BC_OK)
        return;
    if (g->edge_count == g->edge_capacity) {
        size_t n = g->edge_capacity ? g->edge_capacity * 2 : 32, bytes = 0;
        if (!bc_size_multiply(n, sizeof(*g->edges), &bytes)) {
            (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "dependency_edges",
                       "Derived edge size overflow");
            return;
        }
        void *p = bc_resize(c->c.a, g->edges, g->edge_capacity * sizeof(*g->edges), bytes);
        if (!p) {
            soom(&c->c);
            return;
        }
        g->edges = p;
        g->edge_capacity = n;
    }
    g->edges[g->edge_count] = (CommandEdge){from, to, rule};
    g->edge_slots[slot] = ++g->edge_count;
}
static void graph_edge(CommandGraph *g, size_t from, size_t to) {
    graph_edge_rule(g, from, to, "scenario.typed_dependency_v1");
}
static bool dependency_field(const char *key, const char *definition) {
    static const char *const fields[] = {
        "quantity_observation_id",         "application_requirements_revision_id",
        "declaration_revision_id",         "factor_observation_id",
        "methodology_profile_revision_id", "evidence_ids",
        "declaration_revision_ids",        "factor_observation_ids",
        "dependency_revision_ids",         "material_use_id"};
    if (!strcmp(key, "material_use_id") && !strcmp(definition, "QuantitySelection"))
        return false;
    for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); ++i)
        if (!strcmp(key, fields[i]))
            return true;
    return false;
}
static void graph_references(CommandGraph *g, size_t target, yyjson_val *v, const char *field, size_t depth) {
    Command *c = g->command;
    if (!step(&c->c))
        return;
    if (depth > 64) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_DEPTH_LIMIT", "dependency_nodes",
                   "Derived dependency nesting exceeds its depth budget");
        return;
    }
    if (yyjson_is_obj(v)) {
        if (depth && sf(v, "id") && sf(v, "content_hash")) {
            size_t from = graph_find(g, sf(v, "id"));
            if (from < g->count) {
                if (!seq(sf(v, "content_hash"), sf(g->nodes[from].record, "content_hash"))) {
                    char path[256];
                    (void)snprintf(path, sizeof(path), "dependency_nodes/%s/%s", g->nodes[target].definition,
                                   ss(sf(v, "id")));
                    (void)serr(&c->c, BC_CONFLICT, "SCENARIO_GRAPH_PIN_MISMATCH", path,
                               "Derived dependency does not pin its exact selected source");
                }
                graph_edge(g, from, target);
            }
        }
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&it)))
            graph_references(g, target, yyjson_obj_iter_get_val(key), ss(key), depth + 1);
    } else if (yyjson_is_arr(v)) {
        for (size_t i = 0; i < yyjson_arr_size(v) && step(&c->c); ++i)
            graph_references(g, target, sc_at(&c->c, v, i), field, depth + 1);
    } else if (yyjson_is_str(v) && dependency_field(field, g->nodes[target].definition)) {
        size_t from = graph_find(g, v);
        if (from < g->count)
            graph_edge(g, from, target);
    }
}
static void graph_check(CommandGraph *g) {
    Command *c = g->command;
    if (c->c.status != BC_OK || !g->count)
        return;
    if (!graph_adjacency(g))
        return;
    size_t bytes = 0;
    if (!bc_size_multiply(g->count, sizeof(size_t), &bytes)) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Graph check size overflow");
        return;
    }
    size_t *in = bc_alloc(c->c.a, bytes), *queue = bc_alloc(c->c.a, bytes);
    if (!in || !queue) {
        bc_free(c->c.a, in);
        bc_free(c->c.a, queue);
        soom(&c->c);
        return;
    }
    memset(in, 0, bytes);
    for (size_t i = 0; i < g->edge_count; ++i)
        ++in[g->edges[i].to];
    size_t head = 0, tail = 0;
    for (size_t i = 0; i < g->count; ++i)
        if (!in[i])
            queue[tail++] = i;
    while (head < tail && step(&c->c)) {
        size_t from = queue[head++];
        for (size_t i = g->offsets[from]; i < g->offsets[from + 1] && step(&c->c); ++i) {
            size_t to = g->destinations[i];
            if (in[to] && !--in[to])
                queue[tail++] = to;
        }
    }
    if (head != g->count)
        (void)serr(&c->c, BC_INVALID_INPUT, "DEPENDENCY_CYCLE", "dependency_edges",
                   "Derived typed source graph contains a cycle");
    bc_free(c->c.a, in);
    bc_free(c->c.a, queue);
}

static void graph_collect(CommandGraph *g, yyjson_val *bundle) {
    Command *c = g->command;
    if (bundle) {
        graph_node(g, "Project", "report", sf(bundle, "project_revision"));
        graph_node(g, "MethodologyProfileRevision", "report", sf(bundle, "methodology_profile"));
        for (size_t k = 0; k < sizeof(graph_bindings) / sizeof(*graph_bindings); ++k) {
            yyjson_val *rows = sf(bundle, graph_bindings[k].array);
            for (size_t i = 0; i < yyjson_arr_size(rows) && step(&c->c); ++i) {
                yyjson_val *record=sc_at(&c->c,rows,i);
                /* Deterministic Product/Q/MU conversions are computed frozen
                 * outputs. Their original source pins remain graph nodes; an
                 * output must not become a nonexistent persisted source pin.
                 * Actual supplied ConversionObservation records retain their
                 * ordinary immutable source dependencies. */
                if(!strcmp(graph_bindings[k].definition,"ConversionObservation")&&
                    !sc_index_entry(&c->c,c->c.index,"ConversionObservation",sf(record,"id")))continue;
                graph_node(g, graph_bindings[k].definition, graph_bindings[k].kind, record);
            }
        }
    } else {
        const BcScenarioSources *s = c->context->proposed_sources;
        graph_node(g, "Project", "report", s->project_revision);
        graph_node(g, "MethodologyProfileRevision", "report", s->methodology_profile);
        for (size_t i = 0; i < s->record_count && step(&c->c); ++i)
            for (size_t k = 0; k < sizeof(graph_bindings) / sizeof(*graph_bindings); ++k)
                if (!strcmp(s->records[i].definition, graph_bindings[k].definition))
                    graph_node(g, graph_bindings[k].definition, graph_bindings[k].kind, s->records[i].value);
    }
    for (size_t i = 0; i < g->count && step(&c->c); ++i)
        graph_references(g, i, g->nodes[i].record, "", 0);
    for (size_t i = 0; i < g->count && step(&c->c); ++i) {
        CommandNode *node = &g->nodes[i];
        if (!strcmp(node->definition, "QuantitySelection")) {
            size_t use = graph_find(g, sf(node->record, "material_use_id"));
            if (use < g->count)
                graph_edge(g, i, use);
        }
        if (!strcmp(node->definition, "ImpactObservation")) {
            ScFieldIndex *products =
                sc_field_index(&c->c, c->c.index, "ProductRevision", "product_variant_id");
            yyjson_val *variant = sf(node->record, "product_variant_id");
            for (size_t j = sc_field_first(products, variant);
                 sc_field_matches(products, j, variant) && step(&c->c); ++j) {
                size_t product = graph_find(g, sf(products->entries[j].value, "id"));
                if (product < g->count)
                    graph_edge(g, product, i);
            }
        }
        if (!strcmp(node->definition, "MappingDecision")) {
            size_t product = graph_find(g, sf(sf(node->record, "product_revision"), "id"));
            ScFieldIndex *factors =
                sc_field_index(&c->c, c->c.index, "ImpactObservation", "product_variant_id");
            yyjson_val *variant =
                product < g->count ? sf(g->nodes[product].record, "product_variant_id") : NULL;
            for (size_t j = sc_field_first(factors, variant);
                 variant && sc_field_matches(factors, j, variant) && step(&c->c); ++j) {
                size_t factor = graph_find(g, sf(factors->entries[j].value, "id"));
                if (factor < g->count)
                    graph_edge(g, factor, i);
            }
        }
    }
    graph_check(g);
}
static void graph_parent(CommandGraph *g) {
    Command *c = g->command;
    const BcScenarioSources *base = c->context->base_sources;
    if (!base || c->c.status != BC_OK)
        return;
    ScGraph parent = {0};
    if (!sc_graph_prepare(&c->c, sf(base->scenario_revision, "dependency_nodes"),
                          sf(base->scenario_revision, "dependency_edges"), NULL, &parent)) {
        sc_graph_free(c->c.a, &parent);
        return;
    }
    size_t bytes = 0;
    if (!bc_size_multiply(parent.node_count, sizeof(size_t), &bytes)) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Parent mapping overflow");
        sc_graph_free(c->c.a, &parent);
        return;
    }
    size_t *map = bc_alloc(c->c.a, bytes ? bytes : 1);
    if (!map) {
        soom(&c->c);
        sc_graph_free(c->c.a, &parent);
        return;
    }
    for (size_t i = 0; i < parent.node_count && step(&c->c); ++i) {
        ScIndexEntry *node = &parent.nodes[i];
        yyjson_val *ref = sf(node->value, "revision");
        size_t position = graph_find(g, sf(ref, "id"));
        map[node->position] = position;
        if (position < g->count && !spin(ref, g->nodes[position].record))
            (void)serr(&c->c, BC_CONFLICT, "SCENARIO_PARENT_DEPENDENCY_CHANGED", "dependency_nodes",
                       "One immutable parent dependency identity changed contents");
    }
    for (size_t i = 0; i < parent.edge_count && step(&c->c); ++i) {
        ScGraphEdge *edge = &parent.edges[i];
        const char *rule = ss(sf(edge->value, "rule_id"));
        if (map[edge->from] < g->count && map[edge->to] < g->count)
            graph_edge_rule(g, map[edge->from], map[edge->to], rule);
        else if (strcmp(rule, "scenario.typed_dependency_v1"))
            issue(c, sf(edge->value, "to_node_id"),
                  "Changed explicit dependency rule requires a resolved new causal binding", false);
    }
    bc_free(c->c.a, map);
    sc_graph_free(c->c.a, &parent);
    graph_check(g);
}
static void graph_seed_values(CommandGraph *g, yyjson_val *v, size_t depth) {
    if (!step(&g->command->c) || depth > 64)
        return;
    if (yyjson_is_obj(v)) {
        if (sf(v, "id") && sf(v, "content_hash")) {
            size_t n = graph_find(g, sf(v, "id"));
            if (n < g->count)
                g->nodes[n].reached = true;
        }
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&it)))
            graph_seed_values(g, yyjson_obj_iter_get_val(key), depth + 1);
    } else if (yyjson_is_arr(v))
        for (size_t i = 0; i < yyjson_arr_size(v); ++i)
            graph_seed_values(g, sc_at(&g->command->c, v, i), depth + 1);
}
static void graph_seed_difference(CommandGraph *g, yyjson_val *after, yyjson_val *before, size_t depth) {
    if (!step(&g->command->c) || depth > 64 || seq(after, before))
        return;
    if (yyjson_is_obj(after)) {
        if (sf(after, "id") && sf(after, "content_hash")) {
            graph_seed_values(g, after, depth);
            graph_seed_values(g, before, depth);
            return;
        }
        yyjson_obj_iter it = yyjson_obj_iter_with(after);
        yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&it)))
            graph_seed_difference(g, yyjson_obj_iter_get_val(key), sf(before, ss(key)), depth + 1);
    } else if (yyjson_is_arr(after)) {
        for (size_t i = 0; i < yyjson_arr_size(after); ++i)
            graph_seed_difference(g, sc_at(&g->command->c, after, i), sc_at(&g->command->c, before, i),
                                  depth + 1);
    } else if (!after)
        graph_seed_values(g, before, depth);
}
static void graph_affected(CommandGraph *g, yyjson_val *changes) {
    Command *c = g->command;
    for (size_t i = 0; i < yyjson_arr_size(changes) && step(&c->c); ++i) {
        yyjson_val *change = sc_at(&c->c, changes, i);
        size_t direct = graph_find(g, sf(change, "subject_id"));
        if (direct < g->count)
            g->nodes[direct].reached = true;
        graph_seed_difference(g, sf(change, "new_value"), sf(change, "previous_value"), 0);
        yyjson_val *scopes = sf(change, "affected_scope_ids");
        for (size_t j = 0; j < g->count && step(&c->c); ++j)
            for (size_t k = 0; k < yyjson_arr_size(scopes); ++k)
                if (seq(sf(g->nodes[j].record, "physical_scope_id"), sc_at(&c->c, scopes, k)))
                    g->nodes[j].reached = true;
    }
    if (!graph_adjacency(g))
        return;
    size_t bytes = 0;
    if (!bc_size_multiply(g->count, sizeof(size_t), &bytes)) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Effect queue size overflow");
        return;
    }
    size_t *queue = bc_alloc(c->c.a, bytes ? bytes : 1);
    if (!queue) {
        soom(&c->c);
        return;
    }
    size_t head = 0, tail = 0;
    for (size_t i = 0; i < g->count; ++i)
        if (g->nodes[i].reached)
            queue[tail++] = i;
    while (head < tail && step(&c->c)) {
        size_t from = queue[head++];
        for (size_t i = g->offsets[from]; i < g->offsets[from + 1] && step(&c->c); ++i) {
            size_t to = g->destinations[i];
            if (!g->nodes[to].reached) {
                g->nodes[to].reached = true;
                queue[tail++] = to;
            }
        }
    }
    bc_free(c->c.a, queue);
}

static int node_order(const void *a, const void *b) {
    const CommandNode *const *x = a, *const *y = b;
    return strcmp((*x)->id, (*y)->id);
}
static int text_order(const void *a, const void *b) {
    return strcmp(ss(*(yyjson_val *const *)a), ss(*(yyjson_val *const *)b));
}
static yyjson_mut_val *direct_ids(Command *c, yyjson_val *changes) {
    size_t n = yyjson_arr_size(changes), bytes = 0;
    if (!bc_size_multiply(n, sizeof(yyjson_val *), &bytes)) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "changes",
                   "Direct effect count overflow");
        return NULL;
    }
    yyjson_val **ids = bc_alloc(c->c.a, bytes ? bytes : 1);
    if (!ids) {
        soom(&c->c);
        return NULL;
    }
    for (size_t i = 0; i < n; ++i)
        ids[i] = sf(sc_at(&c->c, changes, i), "subject_id");
    qsort(ids, n, sizeof(*ids), text_order);
    yyjson_mut_val *result = sarr(&c->c);
    for (size_t i = 0; i < n; ++i)
        if (!i || !seq(ids[i], ids[i - 1]))
            (void)sapp(&c->c, result, scopy(&c->c, ids[i]));
    bc_free(c->c.a, ids);
    return result;
}
static bool direct_contains(Command *c, yyjson_val *changes, yyjson_val *id) {
    for (size_t i = 0; i < yyjson_arr_size(changes) && step(&c->c); ++i)
        if (seq(sf(sc_at(&c->c, changes, i), "subject_id"), id))
            return true;
    return false;
}
typedef struct {
    CommandNode *from, *to;
    const char *rule;
} OrderedCommandEdge;
static int edge_order(const void *a, const void *b) {
    const OrderedCommandEdge *x = a, *y = b;
    int n = strcmp(x->from->id, y->from->id);
    if (!n)
        n = strcmp(x->to->id, y->to->id);
    return n ? n : strcmp(x->rule, y->rule);
}
static void graph_output(CommandGraph *g, yyjson_val *changes, yyjson_mut_val **nodes, yyjson_mut_val **edges,
                         yyjson_mut_val **indirect) {
    Command *c = g->command;
    *nodes = sarr(&c->c);
    *edges = sarr(&c->c);
    *indirect = sarr(&c->c);
    size_t bytes = 0;
    if (!bc_size_multiply(g->count, sizeof(CommandNode *), &bytes)) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "dependency_nodes",
                   "Graph ordering overflow");
        return;
    }
    CommandNode **ordered = bc_alloc(c->c.a, bytes ? bytes : 1);
    if (!ordered) {
        soom(&c->c);
        return;
    }
    for (size_t i = 0; i < g->count; ++i)
        ordered[i] = &g->nodes[i];
    qsort(ordered, g->count, sizeof(*ordered), node_order);
    for (size_t i = 0; i < g->count && step(&c->c); ++i) {
        CommandNode *node = ordered[i];
        yyjson_mut_val *v = sobj(&c->c);
        (void)sput(&c->c, v, "node_id", sstr(&c->c, node->id));
        (void)sput(&c->c, v, "kind", sstr(&c->c, node->kind));
        (void)sput(&c->c, v, "revision", pin(c, node->record));
        (void)sput(&c->c, v, "state", sstr(&c->c, !c->committable && node->reached ? "stale" : "current"));
        if (!c->committable && node->reached)
            (void)sput(&c->c, v, "reason",
                       sstr(&c->c, "Changed input closure requires exact source or review resolution"));
        (void)sapp(&c->c, *nodes, v);
    }
    size_t edge_bytes = 0;
    if (!bc_size_multiply(g->edge_count, sizeof(OrderedCommandEdge), &edge_bytes))
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "dependency_edges",
                   "Graph edge ordering overflow");
    OrderedCommandEdge *ordered_edges =
        c->c.status == BC_OK ? bc_alloc(c->c.a, edge_bytes ? edge_bytes : 1) : NULL;
    if (!ordered_edges && c->c.status == BC_OK)
        soom(&c->c);
    if (ordered_edges) {
        for (size_t i = 0; i < g->edge_count; ++i)
            ordered_edges[i] = (OrderedCommandEdge){&g->nodes[g->edges[i].from], &g->nodes[g->edges[i].to],
                                                    g->edges[i].rule};
        qsort(ordered_edges, g->edge_count, sizeof(*ordered_edges), edge_order);
        for (size_t i = 0; i < g->edge_count && step(&c->c); ++i) {
            yyjson_mut_val *v = sobj(&c->c);
            (void)sput(&c->c, v, "from_node_id", sstr(&c->c, ordered_edges[i].from->id));
            (void)sput(&c->c, v, "to_node_id", sstr(&c->c, ordered_edges[i].to->id));
            (void)sput(&c->c, v, "rule_id", sstr(&c->c, ordered_edges[i].rule));
            (void)sapp(&c->c, *edges, v);
        }
        bc_free(c->c.a, ordered_edges);
    }
    /* Effects are record IDs; sort separately from semantic graph-node IDs. */
    yyjson_val **affected = bc_alloc(c->c.a, g->count ? g->count * sizeof(*affected) : 1);
    if (!affected)
        soom(&c->c);
    else {
        size_t n = 0;
        for (size_t i = 0; i < g->count; ++i)
            if (g->nodes[i].reached && !direct_contains(c, changes, sf(g->nodes[i].record, "id")))
                affected[n++] = sf(g->nodes[i].record, "id");
        qsort(affected, n, sizeof(*affected), text_order);
        for (size_t i = 0; i < n; ++i)
            (void)sapp(&c->c, *indirect, scopy(&c->c, affected[i]));
        bc_free(c->c.a, affected);
    }
    bc_free(c->c.a, ordered);
}
static void graph_free(CommandGraph *g) {
    bc_free(g->command->c.a, g->nodes);
    bc_free(g->command->c.a, g->node_slots);
    bc_free(g->command->c.a, g->edge_slots);
    bc_free(g->command->c.a, g->offsets);
    bc_free(g->command->c.a, g->destinations);
    bc_free(g->command->c.a, g->edges);
}
static bool severe(BcStatus status) {
    return status == BC_OUT_OF_MEMORY || status == BC_RESOURCE_LIMIT || status == BC_CANCELLED ||
           status == BC_INTERNAL_ERROR;
}
static void copy_error(Command *c, BcStatus status, const BcError *error) {
    if (c->c.status == BC_OK) {
        c->c.status = status;
        if (c->c.error)
            *c->c.error = *error;
    }
}
static BcStatus probe(Command *c, const BcScenarioSources *sources, yyjson_val *scenario, BcJson *bundle,
                      BcError *probe_error) {
    BcScenarioSources selected = *sources;
    selected.scenario_revision = scenario;
    /* Historical parent records resolve previous typed pins, but its review
     * decisions cannot authorize the proposed context after a head changed. */
    size_t bytes = 0;
    if (!bc_size_multiply(c->count, sizeof(BcScenarioRecord), &bytes))
        return bc_error(probe_error, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "records",
                        "Source review filtering size overflow");
    BcScenarioRecord *records = bc_alloc(c->c.a, bytes ? bytes : 1);
    if (!records)
        return bc_error(probe_error, BC_OUT_OF_MEMORY, "OUT_OF_MEMORY", "records",
                        "Cannot allocate exact current review closure");
    selected.records = records;
    selected.record_count = 0;
    for (size_t i = 0; i < c->count; ++i)
        if (strcmp(c->records[i].definition, "ReviewDecision")&&strcmp(c->records[i].definition,"CalculationLine"))
            records[selected.record_count++] = c->records[i];
    for (size_t i = 0; i < sources->record_count; ++i)
        if (!strcmp(sources->records[i].definition, "ReviewDecision")||!strcmp(sources->records[i].definition,"CalculationLine"))
            records[selected.record_count++] = sources->records[i];
    BcScenarioMetadata metadata = {c->metadata->scenario_revision_id, c->metadata->created_at,
                                   c->metadata->created_by, c->metadata->engine_version};
    BcScenarioLimits limits = c->c.limits;
    limits.max_reference_checks =
        c->c.checks < limits.max_reference_checks ? limits.max_reference_checks - c->c.checks : 0;
    BcScenarioDiagnostics diagnostics = {0};
    BcStatus status = bc_scenario_build_base_with_epd_sources(c->c.a, c->c.schemas, &selected, &metadata, &limits,
                                                c->context->epd_source_sets,&diagnostics, bundle, probe_error);
    c->c.checks += diagnostics.reference_checks;
    if (status == BC_RESOURCE_LIMIT && !strcmp(probe_error->code, "SCENARIO_REFERENCE_LIMIT"))
        (void)snprintf(probe_error->path, sizeof(probe_error->path), "source/%s",
                       diagnostics.stage ? diagnostics.stage : "unknown");
    bc_free(c->c.a, records);
    return status;
}
static yyjson_val *baseline_ref(Command *c, yyjson_val *id) {
    if (yyjson_is_null(id))
        return NULL;
    yyjson_val *baseline = resolve(c, "ScenarioRevision", id, false);
    if (baseline &&
        (!seq(sf(baseline, "project_id"), sf(c->context->proposed_sources->project_revision, "project_id")) ||
         !seq(sf(baseline, "workspace_id"),
              sf(c->context->proposed_sources->project_revision, "workspace_id"))))
        (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_BASELINE_SCOPE_MISMATCH", "baseline_revision_id",
                   "Comparison baseline belongs to another project or workspace");
    return baseline;
}
static void review_requirements(Command *c, yyjson_val *changes, const BcError *error) {
    bool review = strstr(error->code, "REVIEW") != NULL;
    if (!review)
        return;
    for (size_t i = 0; i < yyjson_arr_size(changes) && step(&c->c); ++i) {
        yyjson_val *change = sc_at(&c->c, changes, i), *after = sf(change, "new_value");
        if (!strcmp(error->path, "QuantityObservation") && sf(after, "quantity_observation_revision"))
            issue(c, sf(sf(after, "quantity_observation_revision"), "id"),
                  "Selected quantity needs an exact accepted review", true);
        if (!strcmp(error->path, "MappingDecision") && sf(after, "mapping_decision_revision"))
            issue(c, sf(sf(after, "mapping_decision_revision"), "id"),
                  "Selected product mapping needs an exact accepted review", true);
        if (!strcmp(error->path, "ImpactObservation") && sf(after, "product_revision")) {
            yyjson_val *product = resolve(c, "ProductRevision", sf(after, "product_revision"), true);
            const BcScenarioSources *s = c->context->proposed_sources;
            for (size_t j = 0; j < s->record_count && step(&c->c); ++j)
                if (!strcmp(s->records[j].definition, "ImpactObservation") && product &&
                    seq(sf(s->records[j].value, "product_variant_id"), sf(product, "product_variant_id")))
                    issue(c, sf(s->records[j].value, "id"),
                          "Selected impact observation needs an exact accepted review", true);
        }
        if (!strcmp(error->path, "Evidence")) {
            const BcScenarioSources *s = c->context->proposed_sources;
            for (size_t j = 0; j < s->record_count && step(&c->c); ++j)
                if (!strcmp(s->records[j].definition, "Evidence"))
                    issue(c, sf(s->records[j].value, "id"),
                          "Selected evidence anchors need an exact accepted review and source artifact SHA",
                          true);
        }
    }
}
static bool parent_valid(Command *c, yyjson_val *reference) {
    const BcScenarioSources *base = c->context->base_sources;
    if (!base || !base->scenario_revision) {
        (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_PARENT_REQUIRED", "base_scenario_revision",
                   "A branch requires its exact supplied current parent");
        return false;
    }
    if (schema(&c->c, "base", "ScenarioRevision", base->scenario_revision) != BC_OK)
        return false;
    if (seal_check(&c->c, BC_CANONICAL_BASE, base->scenario_revision, "record", "content_hash") != BC_OK)
        return false;
    if (!spin(reference, base->scenario_revision) ||
        !seq(sf(base->scenario_revision, "project_id"),
             sf(c->context->proposed_sources->project_revision, "project_id")) ||
        !seq(sf(base->scenario_revision, "workspace_id"),
             sf(c->context->proposed_sources->project_revision, "workspace_id"))) {
        (void)serr(&c->c, BC_CONFLICT, "SCENARIO_PARENT_PIN_MISMATCH", "base_scenario_revision",
                   "Preview does not pin the exact supplied current parent in this scope");
        return false;
    }
    return true;
}
static yyjson_mut_val *preview_build(Command *c, yyjson_val *request) {
    if (schema(&c->c, "base", "ChangePreviewRequest", request) != BC_OK)
        return NULL;
    if (!parent_valid(c, sf(request, "base_scenario_revision")))
        return NULL;
    if (!c->metadata->expires_at || time_compare(c, c->metadata->expires_at, c->context->checked_at) <= 0 ||
        time_compare(c, c->metadata->created_at, c->context->checked_at) > 0) {
        (void)serr(&c->c, BC_INVALID_INPUT, "SCENARIO_PREVIEW_TIME_INVALID", "expires_at",
                   "Preview creation must be current and its expiry must be strictly later than checked_at");
        return NULL;
    }
    yyjson_val *state = sf(request, "proposed_input_state"), *changes = sf(request, "changes"),
               *parent = c->context->base_sources->scenario_revision;
    validate_state(c, state);
    yyjson_mut_val *revision = candidate(c, state, changes, NULL, parent, NULL);
    yyjson_doc *candidate_doc = simut(&c->c, revision);
    BcJson before = {0}, after = {0};
    BcError probe_error = {0};
    if (c->c.status == BC_OK) {
        BcStatus status = probe(c, c->context->base_sources, parent, &before, &probe_error);
        if (severe(status))
            copy_error(c, status, &probe_error);
        else if (status != BC_OK &&
                 (strstr(probe_error.code, "HASH_MISMATCH") || strstr(probe_error.code, "PIN_MISMATCH") ||
                  !strcmp(probe_error.code, "DEPENDENCY_CYCLE") ||
                  !strcmp(probe_error.code, "SCENARIO_CYCLE") ||
                  !strcmp(probe_error.code, "DEPENDENCY_NODE_MISSING")))
            copy_error(c, status, &probe_error);
    }
    if (c->c.status == BC_OK && c->committable && candidate_doc) {
        BcStatus status =
            probe(c, c->context->proposed_sources, yyjson_doc_get_root(candidate_doc), &after, &probe_error);
        if (severe(status))
            copy_error(c, status, &probe_error);
        else if (status != BC_OK) {
            char reason[192];
            (void)snprintf(reason, sizeof(reason), "Proposed input closure requires resolution: %.63s",
                           probe_error.code);
            issue(c, NULL, reason, false);
            review_requirements(c, changes, &probe_error);
        }
    }
    if (c->c.status == BC_OK)
        check_changes(c, changes, yyjson_doc_get_root(before.doc), yyjson_doc_get_root(after.doc), state);
    CommandGraph graph = {.command = c};
    if (c->c.status == BC_OK)
        graph_collect(&graph, yyjson_doc_get_root(after.doc));
    graph_parent(&graph);
    graph_affected(&graph, changes);
    yyjson_mut_val *nodes = NULL, *edges = NULL, *indirect = NULL;
    graph_output(&graph, changes, &nodes, &edges, &indirect);
    yyjson_mut_val *result = sobj(&c->c);
    publication(c, result, c->metadata->preview_id);
    (void)sput(&c->c, result, "base_scenario_revision", pin(c, parent));
    (void)sput(&c->c, result, "project_revision", scopy(&c->c, sf(state, "base_project_revision")));
    (void)sput(&c->c, result, "changes", scopy(&c->c, changes));
    (void)sput(&c->c, result, "directly_affected_ids", direct_ids(c, changes));
    (void)sput(&c->c, result, "indirectly_affected_ids", indirect);
    (void)sput(&c->c, result, "required_reviews", c->reviews);
    (void)sput(&c->c, result, "unresolved_conditions", c->conditions);
    (void)sput(&c->c, result, "dependency_nodes", nodes);
    (void)sput(&c->c, result, "dependency_edges", edges);
    (void)sput(&c->c, result, "expires_at", sstr(&c->c, c->metadata->expires_at));
    (void)sput(&c->c, result, "committable",
               c->committable ? yyjson_mut_true(c->c.doc) : yyjson_mut_false(c->c.doc));
    (void)sput(&c->c, result, "proposed_input_state", scopy(&c->c, state));
    (void)sseal(&c->c, result, BC_CANONICAL_BASE, "preview", "preview_hash");
    graph_free(&graph);
    bc_json_free(&before);
    bc_json_free(&after);
    yyjson_doc_free(candidate_doc);
    return result;
}
BcStatus bc_scenario_command_preview(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *request,
                                     const BcScenarioCommandContext *context,
                                     const BcScenarioCommandMetadata *metadata,
                                     const BcScenarioLimits *limits, BcJson *out, BcError *error) {
    Command c = {0};
    BcStatus status = begin(&c, a, schemas, context, metadata, limits, out, error);
    if (status != BC_OK)
        return c.c.doc ? end(&c, NULL, out) : status;
    yyjson_mut_val *result = preview_build(&c, request);
    status = end(&c, result, out);
    if (status == BC_OK) {
        status = bc_schema_validate_ex(schemas, "base", "ChangePreview", yyjson_doc_get_root(out->doc),
                                       BC_CALCULATION_PRIVATE_SCHEMA_STEPS, error);
        if (status != BC_OK)
            bc_json_free(out);
    }
    return status;
}
BcStatus bc_scenario_command_physical_preview(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *request,
                                              const BcScenarioCommandContext *context,const BcScenarioCommandMetadata *metadata,
                                              const BcScenarioLimits *limits,BcJson *out,BcError *error){
    Command c={0};BcStatus st=begin(&c,a,schemas,context,metadata,limits,out,error);
    if(st!=BC_OK)return c.c.doc?end(&c,NULL,out):st;
    (void)schema(&c.c,"base","ChangePreviewRequest",request);
    if(c.c.status==BC_OK)(void)parent_valid(&c,sf(request,"base_scenario_revision"));
    yyjson_val *state=sf(request,"proposed_input_state");if(c.c.status==BC_OK)validate_state(&c,state);
    yyjson_mut_val *revision=candidate(&c,state,sf(request,"changes"),NULL,context->base_sources->scenario_revision,NULL);
    yyjson_doc *doc=simut(&c.c,revision);BcJson inspected={0};
    if(c.c.status==BC_OK){
        BcScenarioSources selected=*context->proposed_sources;selected.scenario_revision=yyjson_doc_get_root(doc);
        BcScenarioRecord *records=bc_alloc(a,(c.count?c.count:1)*sizeof(*records));
        if(!records)soom(&c.c);
        selected.records=records;selected.record_count=0;
        for(size_t i=0;i<c.count&&step(&c.c);i++)if(strcmp(c.records[i].definition,"ReviewDecision")&&strcmp(c.records[i].definition,"CalculationLine"))records[selected.record_count++]=c.records[i];
        for(size_t i=0;i<context->proposed_sources->record_count&&step(&c.c);i++)if(!strcmp(context->proposed_sources->records[i].definition,"ReviewDecision")||!strcmp(context->proposed_sources->records[i].definition,"CalculationLine"))records[selected.record_count++]=context->proposed_sources->records[i];
        BcScenarioMetadata meta={metadata->scenario_revision_id,metadata->created_at,metadata->created_by,metadata->engine_version};
        if(c.c.status==BC_OK)c.c.status=sc_scenario_inspect_physical(a,schemas,&selected,&meta,limits,context->epd_source_sets,&inspected,error);
        bc_free(a,records);
    }
    yyjson_mut_val *root=scopy(&c.c,yyjson_doc_get_root(inspected.doc));bc_json_free(&inspected);yyjson_doc_free(doc);return end(&c,root,out);
}
BcStatus bc_scenario_command_create_baseline(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *request,
                                             const BcScenarioCommandContext *context,
                                             const BcScenarioCommandMetadata *metadata,
                                             const BcScenarioLimits *limits, BcJson *out, BcError *error) {
    BcScenarioCommandMetadata chosen = metadata ? *metadata : (BcScenarioCommandMetadata){0};
    if (sf(request, "scenario_id"))
        chosen.scenario_id = ss(sf(request, "scenario_id"));
    Command c = {0};
    BcStatus status = begin(&c, a, schemas, context, &chosen, limits, out, error);
    if (status != BC_OK)
        return c.c.doc ? end(&c, NULL, out) : status;
    (void)schema(&c.c, "base", "ScenarioCreateRequest", request);
    if (!yyjson_is_null(sf(request, "parent_revision_id")) || yyjson_arr_size(sf(request, "changes")))
        (void)serr(&c.c, BC_INVALID_INPUT, "SCENARIO_BASELINE_REQUEST_INVALID", "parent_revision_id",
                   "Baseline creation requires no parent and no changes");
    if (sf(request, "source_recommendation_revision"))
        (void)serr(&c.c, BC_INVALID_INPUT, "RECOMMENDATION_PREVIEW_REQUIRED",
                   "source_recommendation_revision",
                   "Recommendation acceptance requires an existing scenario and its exact fresh preview");
    validate_state(&c, request);
    if (!c.committable)
        (void)serr(&c.c, BC_INVALID_INPUT, "SCENARIO_BASELINE_INPUT_INCOMPLETE", "resource_revision_refs",
                   "Baseline input pins must resolve to exact accepted sources");
    yyjson_val *baseline = baseline_ref(&c, sf(request, "baseline_revision_id"));
    yyjson_mut_val *revision = candidate(&c, request, sf(request, "changes"), baseline, NULL, NULL);
    yyjson_doc *d = simut(&c.c, revision);
    BcJson bundle = {0};
    BcError probe_error = {0};
    bool blocked = false;
    if (d && c.c.status == BC_OK) {
        status = probe(&c, context->proposed_sources, yyjson_doc_get_root(d), &bundle, &probe_error);
        if (status == BC_INVALID_INPUT && (!strcmp(probe_error.code, "MAPPING_SELECTION_MISSING") ||
                                           !strcmp(probe_error.code, "EXACT_REVIEW_REQUIRED") ||
                                           !strcmp(probe_error.code, "AVERAGE_BINDING_REQUIRED") ||
                                           !strcmp(probe_error.code, "QUANTITY_NOT_KNOWN"))) {
            BcScenarioSources selected = *context->proposed_sources;
            selected.scenario_revision = yyjson_doc_get_root(d);
            BcScenarioMetadata publication_metadata = {chosen.scenario_revision_id, chosen.created_at,
                                                       chosen.created_by, chosen.engine_version};
            status = sc_scenario_describe_base(a, schemas, &selected, &publication_metadata, limits, &bundle,
                                               &probe_error);
            blocked = status == BC_OK;
        }
        if (status != BC_OK)
            copy_error(&c, status, &probe_error);
    }
    CommandGraph graph = {.command = &c};
    if (c.c.status == BC_OK)
        graph_collect(&graph, yyjson_doc_get_root(bundle.doc));
    yyjson_mut_val *nodes = NULL, *edges = NULL, *indirect = NULL;
    graph_output(&graph, sf(request, "changes"), &nodes, &edges, &indirect);
    if (c.c.status == BC_OK) {
        if (blocked) {
            yyjson_mut_obj_remove_str(revision, "state");
            (void)sput(&c.c, revision, "state", sstr(&c.c, "blocked"));
        }
        yyjson_mut_obj_remove_str(revision, "dependency_nodes");
        yyjson_mut_obj_remove_str(revision, "dependency_edges");
        (void)sput(&c.c, revision, "dependency_nodes", nodes);
        (void)sput(&c.c, revision, "dependency_edges", edges);
        (void)sseal(&c.c, revision, BC_CANONICAL_BASE, "record", "content_hash");
    }
    yyjson_mut_val *result = sobj(&c.c);
    (void)sput(&c.c, result, "scenario_revision", revision);
    (void)sput(&c.c, result, "change_preview", scopy(&c.c, NULL));
    graph_free(&graph);
    bc_json_free(&bundle);
    yyjson_doc_free(d);
    status = end(&c, result, out);
    if (status == BC_OK) {
        status =
            bc_schema_validate_ex(schemas, "base", "ScenarioCreationResult", yyjson_doc_get_root(out->doc),
                                  BC_CALCULATION_PRIVATE_SCHEMA_STEPS, error);
        if (status != BC_OK)
            bc_json_free(out);
    }
    return status;
}
BcStatus bc_scenario_command_commit(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *request,
                                    yyjson_val *prepared, const BcScenarioCommandContext *context,
                                    const BcScenarioCommandMetadata *metadata, const BcScenarioLimits *limits,
                                    BcJson *out, BcError *error) {
    BcScenarioCommandMetadata chosen = metadata ? *metadata : (BcScenarioCommandMetadata){0};
    if (sf(request, "scenario_id"))
        chosen.scenario_id = ss(sf(request, "scenario_id"));
    Command c = {0};
    BcStatus status = begin(&c, a, schemas, context, &chosen, limits, out, error);
    if (status != BC_OK)
        return c.c.doc ? end(&c, NULL, out) : status;
    (void)schema(&c.c, "base", "ScenarioCreateRequest", request);
    (void)schema(&c.c, "base", "ChangePreview", prepared);
    (void)seal_check(&c.c, BC_CANONICAL_BASE, prepared, "preview", "preview_hash");
    if (!context->base_sources ||
        !spin(sf(prepared, "base_scenario_revision"), context->base_sources->scenario_revision) ||
        !seq(sf(request, "parent_revision_id"), sf(sf(prepared, "base_scenario_revision"), "id")) ||
        !seq(sf(request, "expected_preview_hash"), sf(prepared, "preview_hash")) ||
        !seq(sf(request, "changes"), sf(prepared, "changes")) ||
        !same_state(request, sf(prepared, "proposed_input_state")))
        (void)serr(&c.c, BC_CONFLICT, "SCENARIO_PREVIEW_REQUEST_MISMATCH", "expected_preview_hash",
                   "Commit must accept exactly the prepared parent, changes, input state and preview digest");
    if (time_compare(&c, context->checked_at, ss(sf(prepared, "expires_at"))) >= 0)
        (void)serr(&c.c, BC_CONFLICT, "SCENARIO_PREVIEW_EXPIRED", "expires_at",
                   "Prepared preview expired before this command check");
    if (!yyjson_get_bool(sf(prepared, "committable")) || yyjson_arr_size(sf(prepared, "required_reviews")) ||
        yyjson_arr_size(sf(prepared, "unresolved_conditions")))
        (void)serr(&c.c, BC_CONFLICT, "SCENARIO_PREVIEW_NOT_COMMITTABLE", "committable",
                   "Prepared preview contains unresolved source or review requirements");
    yyjson_mut_val *preview_request = sobj(&c.c);
    (void)sput(&c.c, preview_request, "base_scenario_revision",
               scopy(&c.c, sf(prepared, "base_scenario_revision")));
    (void)sput(&c.c, preview_request, "changes", scopy(&c.c, sf(prepared, "changes")));
    (void)sput(&c.c, preview_request, "reason", scopy(&c.c, sf(request, "reason")));
    (void)sput(&c.c, preview_request, "proposed_input_state",
               scopy(&c.c, sf(prepared, "proposed_input_state")));
    yyjson_doc *request_doc = simut(&c.c, preview_request);
    BcJson fresh = {0};
    BcScenarioCommandMetadata refresh = chosen;
    refresh.preview_id = ss(sf(prepared, "id"));
    refresh.created_at = ss(sf(prepared, "created_at"));
    refresh.created_by = ss(sf(prepared, "created_by"));
    refresh.expires_at = ss(sf(prepared, "expires_at"));
    if (request_doc && c.c.status == BC_OK) {
        status = bc_scenario_command_preview(a, schemas, yyjson_doc_get_root(request_doc), context, &refresh,
                                             limits, &fresh, error);
        if (status != BC_OK)
            c.c.status = status;
        else if (!seq(sf(yyjson_doc_get_root(fresh.doc), "preview_hash"), sf(prepared, "preview_hash")))
            (void)serr(&c.c, BC_CONFLICT, "SCENARIO_PREVIEW_CHANGED", "preview_hash",
                       "Fresh exact sources, reviews or dependency closure differ from the prepared preview");
    }
    yyjson_val *baseline = baseline_ref(&c, sf(request, "baseline_revision_id"));
    yyjson_mut_val *revision =
        candidate(&c, request, sf(request, "changes"), baseline,
                  context->base_sources ? context->base_sources->scenario_revision : NULL,
                  ss(sf(prepared, "preview_hash")));
    if (c.c.status == BC_OK) {
        yyjson_mut_obj_remove_str(revision, "dependency_nodes");
        yyjson_mut_obj_remove_str(revision, "dependency_edges");
        (void)sput(&c.c, revision, "dependency_nodes", scopy(&c.c, sf(prepared, "dependency_nodes")));
        (void)sput(&c.c, revision, "dependency_edges", scopy(&c.c, sf(prepared, "dependency_edges")));
        (void)sseal(&c.c, revision, BC_CANONICAL_BASE, "record", "content_hash");
    }
    yyjson_mut_val *result = sobj(&c.c);
    (void)sput(&c.c, result, "scenario_revision", revision);
    (void)sput(&c.c, result, "change_preview", scopy(&c.c, prepared));
    BcJson accepted = {0}, evaluated = {0};
    yyjson_doc *scenario_doc = NULL;
    if (c.c.status == BC_OK && sf(request, "source_recommendation_revision")) {
        if (!context->recommendation)
            (void)serr(&c.c, BC_INVALID_INPUT, "RECOMMENDATION_CONTEXT_REQUIRED",
                       "source_recommendation_revision", "Exact persisted recommendation context is required");
        scenario_doc = simut(&c.c, revision);
        BcError recommendation_error = {0};
        if (c.c.status == BC_OK) {
            status = probe(&c, context->proposed_sources, yyjson_doc_get_root(scenario_doc), &evaluated,
                            &recommendation_error);
            if (status == BC_OK)
                status = bc_recommendation_accept(a, schemas, context->recommendation, request,
                                                  yyjson_doc_get_root(scenario_doc),
                                                  yyjson_doc_get_root(evaluated.doc), chosen.created_at,
                                                  chosen.created_by, limits, &accepted, &recommendation_error);
            if (status != BC_OK)
                copy_error(&c, status, &recommendation_error);
        }
        if (c.c.status == BC_OK)
            (void)sput(&c.c, result, "accepted_recommendation_revision",
                       scopy(&c.c, yyjson_doc_get_root(accepted.doc)));
    }
    yyjson_doc_free(scenario_doc);
    bc_json_free(&evaluated);
    bc_json_free(&accepted);
    bc_json_free(&fresh);
    yyjson_doc_free(request_doc);
    status = end(&c, result, out);
    if (status == BC_OK) {
        status =
            bc_schema_validate_ex(schemas, "base", "ScenarioCreationResult", yyjson_doc_get_root(out->doc),
                                  BC_CALCULATION_PRIVATE_SCHEMA_STEPS, error);
        if (status != BC_OK)
            bc_json_free(out);
    }
    return status;
}

BcStatus bc_scenario_command_rebase(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *target,
                                    const char *accepted, const BcScenarioCommandContext *context,
                                    const BcScenarioCommandMetadata *metadata, const BcScenarioLimits *limits,
                                    BcJson *out, BcError *error) {
    Command c = {0};
    BcStatus status = begin(&c, a, schemas, context, metadata, limits, out, error);
    if (status != BC_OK)
        return c.c.doc ? end(&c, NULL, out) : status;
    (void)schema(&c.c, "quantity", "InputState", target);
    yyjson_val *parent = context->base_sources ? context->base_sources->scenario_revision : NULL;
    yyjson_mut_val *parent_pin = parent ? pin(&c, parent) : NULL;
    yyjson_doc *pin_doc = parent_pin ? simut(&c.c, parent_pin) : NULL;
    if (c.c.status == BC_OK)
        (void)parent_valid(&c, pin_doc ? yyjson_doc_get_root(pin_doc) : NULL);
    if (!accepted || strlen(accepted) != 64 || !parent ||
        !sis(sf(parent, "scenario_id"), metadata->scenario_id) ||
        !seq(sf(target, "resource_revision_refs"), sf(parent, "resource_revision_refs")) ||
        seq(sf(target, "dataset_revision_refs"), sf(parent, "dataset_revision_refs")))
        (void)serr(&c.c, BC_CONFLICT, "REBASE_SCENARIO_INPUT", "target_state",
                   "A provenance rebase preserves scenario/resource identity and changes dataset pins");
    const char *fields[] = {"reference_period",
                            "methodology_profile_revision_id",
                            "functional_equivalent",
                            "assessment_start_year",
                            "assessment_stage",
                            "assessment_purpose",
                            "location"};
    if (context->base_sources)
        for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i)
            if (!seq(sf(context->base_sources->project_revision, fields[i]),
                     sf(context->proposed_sources->project_revision, fields[i])))
                (void)serr(&c.c, BC_CONFLICT, "DOMAIN_CHANGE_REQUIRES_TYPED_PREVIEW", fields[i],
                           "Project's causal fields cannot change in a provenance-only rebase");
    validate_state(&c, target);
    if (!c.committable)
        (void)serr(&c.c, BC_CONFLICT, "REBASE_SOURCES_INCOMPLETE", "target_state",
                   "Every selected immutable source must resolve exactly");
    yyjson_mut_val *empty = sarr(&c.c);
    yyjson_doc *empty_doc = simut(&c.c, empty);
    yyjson_mut_val *revision =
        candidate(&c, target, empty_doc ? yyjson_doc_get_root(empty_doc) : NULL, NULL, parent, accepted);
    if (c.c.status == BC_OK) {
        yyjson_mut_obj_remove_str(revision, "baseline_revision");
        (void)sput(&c.c, revision, "baseline_revision", scopy(&c.c, sf(parent, "baseline_revision")));
        (void)sseal(&c.c, revision, BC_CANONICAL_BASE, "record", "content_hash");
    }
    yyjson_doc *candidate_doc = simut(&c.c, revision);
    BcJson bundle = {0};
    BcError probe_error = {0};
    bool blocked = false;
    if (candidate_doc && c.c.status == BC_OK) {
        status =
            probe(&c, context->proposed_sources, yyjson_doc_get_root(candidate_doc), &bundle, &probe_error);
        if (status == BC_INVALID_INPUT && (!strcmp(probe_error.code, "MAPPING_SELECTION_MISSING") ||
                                           !strcmp(probe_error.code, "EXACT_REVIEW_REQUIRED") ||
                                           !strcmp(probe_error.code, "AVERAGE_BINDING_REQUIRED") ||
                                           !strcmp(probe_error.code, "QUANTITY_NOT_KNOWN"))) {
            BcScenarioSources selected = *context->proposed_sources;
            selected.scenario_revision = yyjson_doc_get_root(candidate_doc);
            BcScenarioMetadata publication_metadata = {metadata->scenario_revision_id, metadata->created_at,
                                                       metadata->created_by, metadata->engine_version};
            status = sc_scenario_describe_base(a, schemas, &selected, &publication_metadata, limits, &bundle,
                                               &probe_error);
            blocked = status == BC_OK;
        }
        if (status != BC_OK)
            copy_error(&c, status, &probe_error);
    }
    CommandGraph graph = {.command = &c};
    if (c.c.status == BC_OK)
        graph_collect(&graph, yyjson_doc_get_root(bundle.doc));
    graph_parent(&graph);
    yyjson_mut_val *nodes = NULL, *edges = NULL, *indirect = NULL;
    graph_output(&graph, empty_doc ? yyjson_doc_get_root(empty_doc) : NULL, &nodes, &edges, &indirect);
    if (c.c.status == BC_OK) {
        yyjson_mut_obj_remove_str(revision, "dependency_nodes");
        yyjson_mut_obj_remove_str(revision, "dependency_edges");
        (void)sput(&c.c, revision, "dependency_nodes", nodes);
        (void)sput(&c.c, revision, "dependency_edges", edges);
        if (blocked) {
            yyjson_mut_obj_remove_str(revision, "state");
            (void)sput(&c.c, revision, "state", sstr(&c.c, "blocked"));
        }
        (void)sseal(&c.c, revision, BC_CANONICAL_BASE, "record", "content_hash");
    }
    graph_free(&graph);
    bc_json_free(&bundle);
    yyjson_doc_free(candidate_doc);
    yyjson_doc_free(pin_doc);
    yyjson_doc_free(empty_doc);
    status = end(&c, revision, out);
    if (status == BC_OK) {
        status = bc_schema_validate_ex(schemas, "base", "ScenarioRevision", yyjson_doc_get_root(out->doc),
                                       BC_CALCULATION_PRIVATE_SCHEMA_STEPS, error);
        if (status != BC_OK)
            bc_json_free(out);
    }
    return status;
}
