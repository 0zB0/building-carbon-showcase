#include "internal.h"

static const char *const pools[][2] = {{"element_revisions", "ElementRevision"},
                                       {"quantity_observations", "QuantityObservation"},
                                       {"factor_observations", "ImpactObservation"},
                                       {"conversions", "ConversionObservation"},
                                       {"mapping_decisions", "MappingDecision"},
                                       {"evidence", "Evidence"},
                                       {"product_revisions", "ProductRevision"},
                                       {"material_uses", "MaterialUseRevision"},
                                       {"application_requirements", "ApplicationRequirementSet"},
                                       {"lifecycle_events", "LifecycleEvent"},
                                       {"review_decisions", "ReviewDecision"},
                                       {"process_overrides", "ProcessOverride"},
                                       {"declaration_revisions", "DeclarationRevision"},
                                       {"transport_plans", "TransportPlan"},
                                       {"energy_inputs", "EnergyInput"},
                                       {"water_inputs", "WaterInput"},
                                       {"mapping_rules", "MappingRule"},
                                       {"quantity_selections", "QuantitySelection"},
                                       {"biogenic_stock_records", "BiogenicStockRecord"},
                                       {"dataset_manifests", "DatasetManifest"},
                                       {"resource_revisions", "RevisionedResource"}};
BcAverageV2Limits bc_average_v2_limits(void) {
    return (BcAverageV2Limits){160000u, 10000u, 8000000u, 100000u, NULL, NULL};
}
static int entry_cmp(const void *left, const void *right) {
    const Av2Entry *a = left, *b = right;
    int order = strcmp(a->definition, b->definition);
    return order ? order : strcmp(a->id, b->id);
}
Av2Entry *av2_id(Av2 *w, Av2Entry *rows, size_t n, const char *definition, yyjson_val *id) {
    if (!av2_step(w))
        return NULL;
    Av2Entry key = {.definition = definition, .id = as(id)};
    Av2Entry *r = bsearch(&key, rows, n, sizeof(*rows), entry_cmp);
    if (!r) {
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_EXACT_RECORD",
                       "Exact typed source revision is missing or differs");
        return NULL;
    }
    return r;
}
Av2Entry *av2_lookup(Av2 *w, Av2Entry *rows, size_t n, const char *definition, yyjson_val *revision) {
    Av2Entry *r = av2_id(w, rows, n, definition, af(revision, "id"));
    if (r && !ai(af(revision, "content_hash"), r->hash)) {
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_EXACT_RECORD",
                       "Exact typed source revision is missing or differs");
        return NULL;
    }
    return r;
}
static int life_cmp(const void *left, const void *right) {
    return strcmp(((const Av2Life *)left)->id, ((const Av2Life *)right)->id);
}
Av2Life *av2_life(BcAverageV2Context *c, yyjson_val *material) {
    if (!av2_step(&c->w))
        return NULL;
    Av2Life key = {.id = as(material)};
    Av2Life *life = bsearch(&key, c->lives, c->life_count, sizeof(*c->lives), life_cmp);
    if (!life)
        (void)av2_fail(&c->w, BC_INVALID_INPUT, "AVERAGE_V2_RSL_REQUIRED",
                       "Selected material has no exact service-life source");
    return life;
}
static int review_cmp(const void *left, const void *right) {
    const Av2Review *a = left, *b = right;
    int order = strcmp(a->subject, b->subject);
    return order ? order : strcmp(a->scope, b->scope);
}
static int artifact_cmp(const void *left, const void *right) {
    return strcmp(as(af(*(yyjson_val *const *)left, "artifact_id")),
                  as(af(*(yyjson_val *const *)right, "artifact_id")));
}
static void *bounded(Av2 *w, size_t n, size_t width) {
    size_t bytes = 0;
    if (!bc_size_multiply(n, width, &bytes)) {
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_SIZE", "Source index size overflow");
        return NULL;
    }
    void *p = w->status == BC_OK ? bc_alloc(w->a, bytes ? bytes : 1) : NULL;
    if (!p && w->status == BC_OK)
        av2_memory(w);
    return p;
}
static void add_entry(BcAverageV2Context *c, const char *definition, yyjson_val *value) {
    Av2 *w = &c->w;
    if (!av2_step(w))
        return;
    if (af(value, "workspace_id") && !ae(af(value, "workspace_id"), af(c->facts, "workspace_id")))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_WORKSPACE",
                       "Shared source belongs to another workspace");
    if (af(value, "project_id") && !ae(af(value, "project_id"), af(c->facts, "project_id")))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PROJECT", "Shared source belongs to another project");
    /* Non-identified ProcessOverride rows remain inside their sealed plan and
     * are never made into invented individually addressable records. */
    if (!yyjson_is_str(af(value, "id")))
        return;
    Av2Entry *r = &c->entries[c->entry_count++];
    *r = (Av2Entry){.definition = definition, .id = as(af(value, "id")), .value = value};
    av2_digest(w, value, r->hash);
    if (w->status == BC_OK && af(value, "content_hash") && !ai(af(value, "content_hash"), r->hash))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_CONTENT_HASH", "Typed source seal differs");
}
static void selected_pin_set(BcAverageV2Context *c, const char *key, const char *definition, bool resource) {
    Av2 *w = &c->w;
    yyjson_val *refs = af(af(c->facts, "source_selection"), key),
               *rows = af(c->facts, resource ? "resource_revisions" : "dataset_manifests");
    if (yyjson_arr_size(refs) != yyjson_arr_size(rows))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_SELECTION_CLOSURE",
                       "Selected root collection is incomplete or contains extra roots");
    yyjson_arr_iter it = yyjson_arr_iter_with(refs);
    yyjson_val *ref;
    while ((ref = yyjson_arr_iter_next(&it)) && av2_step(w)) {
        yyjson_val *pin = resource ? af(ref, "revision") : ref;
        Av2Entry *record = av2_lookup(w, c->entries, c->entry_count, definition, pin);
        if (record && resource && !ae(af(ref, "resource_type"), af(record->value, "resource_type")))
            (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_SELECTION_CLOSURE",
                           "Resource type differs from its exact pin");
    }
}
static BcAverageV2Context *context(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *facts,
                                   const BcAverageV2Limits *limits, BcError *error) {
    BcAverageV2Context *c = bc_alloc(a, sizeof(*c));
    if (!c) {
        (void)bc_error(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY", "", "Source context allocation failed");
        return NULL;
    }
    memset(c, 0, sizeof(*c));
    c->w = (Av2){
        .a = a, .schemas = schemas, .limits = limits ? *limits : bc_average_v2_limits(), .error = error};
    c->facts = facts;
    Av2 *w = &c->w;
    av2_schema(w, "average_v2_rt", "SourceFactsDocument", facts);
    av2_check_seal(w, facts);
    c->record_count = 4 + (yyjson_is_obj(af(facts, "active_model_revision")) ? 1u : 0u);
    for (size_t i = 0; i < sizeof(pools) / sizeof(*pools) && av2_step(w); ++i) {
        size_t n = yyjson_arr_size(af(facts, pools[i][0]));
        if (n > w->limits.max_records || c->record_count > w->limits.max_records - n)
            (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT",
                           "Shared source exceeds its total record bound");
        else
            c->record_count += n;
    }
    c->life_count = yyjson_arr_size(af(af(facts, "lifecycle_plan"), "service_lives"));
    if (yyjson_arr_size(af(facts, "material_uses")) > w->limits.max_materials ||
        c->life_count > w->limits.max_materials)
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_MATERIAL_LIMIT",
                       "Shared source exceeds its material bound");
    c->entries = bounded(w, c->record_count, sizeof(*c->entries));
    c->lives = bounded(w, c->life_count, sizeof(*c->lives));
    c->review_count = yyjson_arr_size(af(facts, "review_decisions"));
    c->reviews = bounded(w, c->review_count, sizeof(*c->reviews));
    c->artifact_count = yyjson_arr_size(af(facts, "source_artifacts"));
    c->artifacts = bounded(w, c->artifact_count, sizeof(*c->artifacts));
    c->event_count = yyjson_arr_size(af(af(facts, "lifecycle_plan"), "events"));
    c->events = bounded(w, c->event_count, sizeof(*c->events));
    c->route_count = yyjson_arr_size(af(af(facts, "lifecycle_plan"), "end_of_life_routes"));
    c->routes = bounded(w, c->route_count, sizeof(*c->routes));
    if (w->status == BC_OK) {
        add_entry(c, "Project", af(facts, "project_revision"));
        add_entry(c, "MethodologyProfileRevision", af(facts, "methodology_profile"));
        add_entry(c, "AssessmentScope", af(facts, "assessment_scope"));
        add_entry(c, "LifecyclePlan", af(facts, "lifecycle_plan"));
        if (yyjson_is_obj(af(facts, "active_model_revision")))
            add_entry(c, "ModelRevision", af(facts, "active_model_revision"));
    }
    for (size_t i = 0; i < sizeof(pools) / sizeof(*pools) && av2_step(w); ++i) {
        yyjson_arr_iter it = yyjson_arr_iter_with(af(facts, pools[i][0]));
        yyjson_val *v;
        while ((v = yyjson_arr_iter_next(&it)) && av2_step(w))
            add_entry(c, pools[i][1], v);
    }
    if (w->status == BC_OK) {
        qsort(c->entries, c->entry_count, sizeof(*c->entries), entry_cmp);
        for (size_t i = 1; i < c->entry_count && av2_step(w); ++i)
            if (!entry_cmp(&c->entries[i - 1], &c->entries[i]))
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_DUPLICATE_SOURCE",
                               "Shared typed record identity is repeated");
    }
    yyjson_val *selection = af(facts, "source_selection"), *project = af(facts, "project_revision"),
               *profile = af(facts, "methodology_profile");
    if (w->status == BC_OK &&
        (!ap(af(selection, "project_revision"), project) ||
         !ap(af(selection, "methodology_profile_revision"), profile) ||
         !ae(af(project, "methodology_profile_revision_id"), af(profile, "id")) ||
         !ae(af(selection, "dataset_revision_refs"), af(project, "active_dataset_revision_refs"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_SELECTION_PIN",
                       "Source facts do not match their exact root selection");
    av2_check_seal(w, selection);
    selected_pin_set(c, "dataset_revision_refs", "DatasetManifest", false);
    selected_pin_set(c, "resource_revision_refs", "RevisionedResource", true);
    yyjson_arr_iter resource_it = yyjson_arr_iter_with(af(facts, "resource_revisions"));
    yyjson_val *resource;
    size_t plans = 0, scopes = 0;
    while ((resource = yyjson_arr_iter_next(&resource_it)) && av2_step(w)) {
        if (ai(af(resource, "resource_type"), "lifecycle_plan")) {
            ++plans;
            if (!ae(af(resource, "payload"), af(facts, "lifecycle_plan")))
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PLAN_PIN",
                               "Full lifecycle plan differs from its exact selected resource payload");
        }
        if (ai(af(resource, "resource_type"), "assessment_scope")) {
            ++scopes;
            if (!ae(af(resource, "payload"), af(facts, "assessment_scope")))
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_SCOPE_PIN",
                               "Full assessment scope differs from its exact selected resource payload");
        }
    }
    if (w->status == BC_OK &&
        (plans != 1 || scopes != 1 ||
         ((yyjson_is_null(af(selection, "active_model_revision")))
              ? !yyjson_is_null(af(facts, "active_model_revision"))
              : !ap(af(selection, "active_model_revision"), af(facts, "active_model_revision")))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_SELECTION_CLOSURE",
                       "Selected plan, scope and active model must be uniquely exact");
    yyjson_arr_iter lives = yyjson_arr_iter_with(af(af(facts, "lifecycle_plan"), "service_lives"));
    yyjson_val *v;
    size_t i = 0;
    while ((v = yyjson_arr_iter_next(&lives)) && av2_step(w)) {
        c->lives[i] = (Av2Life){.id = as(af(v, "material_use_id")), .value = v, .ordinal = i};
        av2_digest(w, v, c->lives[i].hash);
        ++i;
    }
    if (w->status == BC_OK) {
        qsort(c->lives, c->life_count, sizeof(*c->lives), life_cmp);
        for (i = 1; i < c->life_count && av2_step(w); ++i)
            if (!strcmp(c->lives[i - 1].id, c->lives[i].id))
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_RSL_AMBIGUOUS",
                               "Material has multiple service-life entries in the complete plan");
    }
    yyjson_arr_iter reviews = yyjson_arr_iter_with(af(facts, "review_decisions"));
    i = 0;
    while ((v = yyjson_arr_iter_next(&reviews)) && av2_step(w))
        c->reviews[i++] = (Av2Review){as(af(v, "subject_id")), as(af(v, "approval_scope")), v};
    if (w->status == BC_OK) {
        qsort(c->reviews, c->review_count, sizeof(*c->reviews), review_cmp);
        for (i = 1; i < c->review_count && av2_step(w); ++i)
            if (!review_cmp(&c->reviews[i - 1], &c->reviews[i]))
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_REVIEW_AMBIGUOUS",
                               "Source facts contain contradictory or repeated review heads");
    }
    yyjson_arr_iter artifacts = yyjson_arr_iter_with(af(facts, "source_artifacts"));
    i = 0;
    while ((v = yyjson_arr_iter_next(&artifacts)) && av2_step(w))
        c->artifacts[i++] = v;
    if (w->status == BC_OK) {
        qsort(c->artifacts, c->artifact_count, sizeof(*c->artifacts), artifact_cmp);
        for (i = 1; i < c->artifact_count && av2_step(w); ++i)
            if (!artifact_cmp(&c->artifacts[i - 1], &c->artifacts[i]))
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_ARTIFACT_AMBIGUOUS",
                               "Source artifact identity is repeated");
    }
    const char *relation_names[] = {"events", "end_of_life_routes"};
    const char *relation_keys[] = {"physical_scope_id", "material_use_id"};
    Av2Life *relations[] = {c->events, c->routes};
    size_t relation_counts[] = {c->event_count, c->route_count};
    for (size_t k = 0; k < 2 && av2_step(w); ++k) {
        yyjson_arr_iter it = yyjson_arr_iter_with(af(af(facts, "lifecycle_plan"), relation_names[k]));
        i = 0;
        while ((v = yyjson_arr_iter_next(&it)) && av2_step(w)) {
            relations[k][i] = (Av2Life){.id = as(af(v, relation_keys[k])), .value = v, .ordinal = i};
            ++i;
        }
        if (w->status == BC_OK)
            qsort(relations[k], relation_counts[k], sizeof(*relations[k]), life_cmp);
    }
    return c;
}
void bc_average_v2_close(BcAverageV2Context *c) {
    if (!c)
        return;
    BcAllocator *a = c->w.a;
    yyjson_mut_doc_free(c->w.doc);
    bc_free(a, c->entries);
    bc_free(a, c->lives);
    bc_free(a, c->reviews);
    bc_free(a, c->artifacts);
    bc_free(a, c->events);
    bc_free(a, c->routes);
    bc_free(a, c->validated);
    bc_free(a, c);
}
size_t bc_average_v2_reference_checks(const BcAverageV2Context *c) {
    return c ? c->w.checks : 0;
}
static void artifact_check(BcAverageV2Context *c, yyjson_val *artifact) {
    Av2 *w = &c->w;
    av2_schema(w, "average_v2_rt", "SourceArtifact", artifact);
    BcString bytes = {0};
    char sha[65];
    if (av2_step(w))
        w->status = bc_canonical_encode_ex(w->a, BC_CANONICAL_BASE, c->facts, "",
                                           BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &bytes, w->error);
    if (w->status == BC_OK)
        w->status = bc_sha256(bytes.data, bytes.len, sha, w->error);
    if (w->status == BC_OK &&
        (!ai(af(artifact, "sha256"), sha) || av2_size(w, af(artifact, "byte_length")) != bytes.len ||
         !ai(af(artifact, "media_type"), "application/vnd.building-carbon.average-source-plan+json")))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_FACTS_ARTIFACT",
                       "Source plan artifact must pin the exact canonical facts bytes");
    bc_string_free(&bytes);
}
BcStatus bc_average_v2_source_index(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *facts,
                                    yyjson_val *artifact, const BcAverageV2Metadata *m,
                                    const BcAverageV2Limits *limits, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !facts || !artifact || !m || !m->id || !m->created_at || !m->created_by || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT", "",
                        "Exact source-index inputs are required");
    BcAverageV2Context *c = context(a, schemas, facts, limits, error);
    if (!c)
        return BC_OUT_OF_MEMORY;
    Av2 *w = &c->w;
    artifact_check(c, artifact);
    BcStatus status = w->status;
    if (status == BC_OK)
        av2_begin(w, error);
    yyjson_mut_val *v = ao(w);
    av2_meta(w, v, facts, m);
    at(w, v, "contract_version", "0.2.0");
    at(w, v, "engine_revision", BC_AVERAGE_V2_SOURCE_ENGINE);
    av2_copy(w, v, "facts_document", artifact);
    av2_copy(w, v, "facts_content_hash", af(facts, "content_hash"));
    av2_copy(w, v, "source_selection", af(facts, "source_selection"));
    an(w, v, "record_count", c->record_count);
    an(w, v, "material_count", yyjson_arr_size(af(facts, "material_uses")));
    an(w, v, "service_life_count", c->life_count);
    ab(w, v, "no_carbon_snapshot", true);
    ab(w, v, "normative", false);
    av2_seal(w, v);
    status = av2_finish(w, v, "SourcePlanIndex", out);
    bc_average_v2_close(c);
    return status;
}
BcStatus bc_average_v2_open(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *facts, yyjson_val *index,
                            const BcAverageV2Limits *limits, BcAverageV2Context **out, BcError *error) {
    if (out)
        *out = NULL;
    if (!a || !schemas || !facts || !index || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT", "",
                        "Exact borrowed source facts and index are required");
    BcAverageV2Context *c = context(a, schemas, facts, limits, error);
    if (!c)
        return BC_OUT_OF_MEMORY;
    c->index = index;
    Av2 *w = &c->w;
    av2_schema(w, "average_v2_rt", "SourcePlanIndex", index);
    av2_check_seal(w, index);
    artifact_check(c, af(index, "facts_document"));
    if (w->status == BC_OK &&
        (!ae(af(index, "facts_content_hash"), af(facts, "content_hash")) ||
         !ae(af(index, "source_selection"), af(facts, "source_selection")) ||
         !ae(af(index, "workspace_id"), af(facts, "workspace_id")) ||
         !ae(af(index, "project_id"), af(facts, "project_id")) ||
         av2_size(w, af(index, "record_count")) != c->record_count ||
         av2_size(w, af(index, "material_count")) != yyjson_arr_size(af(facts, "material_uses")) ||
         av2_size(w, af(index, "service_life_count")) != c->life_count))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_INDEX_PIN",
                       "Source index counts or exact source pins differ");
    BcStatus status = w->status;
    if (status == BC_OK)
        *out = c;
    else
        bc_average_v2_close(c);
    return status;
}
BcStatus bc_average_v2_resolve(BcAverageV2Context *c, const char *definition, yyjson_val *ref,
                               yyjson_val **out, BcError *error) {
    if (out)
        *out = NULL;
    if (!c || !definition || !ref || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT", "", "Exact typed lookup is required");
    c->w.status = BC_OK;
    c->w.error = error;
    Av2Entry *e = av2_lookup(&c->w, c->entries, c->entry_count, definition, ref);
    if (e)
        *out = e->value;
    return c->w.status;
}
bool av2_evidence_reviewed(BcAverageV2Context *c, yyjson_val *evidence) {
    Av2 *w = &c->w;
    Av2Review key = {.subject = as(af(evidence, "id")), .scope = "evidence_anchor"};
    Av2Review *r = bsearch(&key, c->reviews, c->review_count, sizeof(*c->reviews), review_cmp);
    yyjson_val *review = r ? r->value : NULL, *deps = af(review, "dependency_hashes");
    char hash[65];
    av2_digest(w, evidence, hash);
    size_t lo = 0, hi = c->artifact_count;
    const char *id = as(af(evidence, "source_document_id"));
    while (lo < hi && av2_step(w)) {
        size_t mid = lo + (hi - lo) / 2;
        if (strcmp(as(af(c->artifacts[mid], "artifact_id")), id) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    yyjson_val *artifact = lo < c->artifact_count ? c->artifacts[lo] : NULL;
    if (w->status == BC_OK &&
        (!review || !ai(af(review, "decision"), "accepted") ||
         !ai(af(review, "subject_type"), "evidence_anchor") ||
         !ai(af(review, "subject_content_hash"), hash) || !ai(af(review, "interpreted_value_hash"), hash) ||
         !ai(af(af(review, "subject_revision"), "content_hash"), hash) ||
         !ae(af(af(review, "subject_revision"), "id"), af(evidence, "id")) || yyjson_arr_size(deps) != 1 ||
         !ae(yyjson_arr_get(deps, 0), af(evidence, "source_content_hash")) ||
         !ae(af(artifact, "artifact_id"), af(evidence, "source_document_id")) ||
         !ae(af(artifact, "content_hash"), af(evidence, "source_content_hash"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_EXACT_EVIDENCE_REVIEW",
                       "RSL evidence requires the exact accepted source-artifact review receipt");
    return w->status == BC_OK;
}

static Av2Life *witness_life(BcAverageV2Context *c, yyjson_val *material_ref) {
    Av2 *w = &c->w;
    Av2Entry *material = av2_lookup(w, c->entries, c->entry_count, "MaterialUseRevision", material_ref);
    Av2Life *life = material ? av2_life(c, af(material->value, "id")) : NULL;
    yyjson_val *period = af(af(c->facts, "project_revision"), "reference_period"),
               *measurement = life ? af(life->value, "value") : NULL;
    int positive = 0;
    if (w->status == BC_OK)
        w->status = bc_decimal_compare_numbers(bc_json_string(af(measurement, "value")),
                                               (BcStringView){"0", 1}, &positive, w->error);
    if (w->status == BC_OK && (positive <= 0 || yyjson_arr_size(af(life->value, "conditions")) ||
                               !ae(af(measurement, "unit"), af(period, "unit")) ||
                               !ai(af(af(measurement, "unit"), "unit_id"), "year") ||
                               !ai(af(af(measurement, "unit"), "dimension"), "time")))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_RSL_REQUIRED",
                       "Average source requires one unconditional positive service life in exact BASE years");
    return w->status == BC_OK ? life : NULL;
}
static yyjson_mut_val *witness_refs(BcAverageV2Context *c, Av2Life *life) {
    Av2 *w = &c->w;
    yyjson_mut_val *refs = aa(w);
    yyjson_arr_iter it = yyjson_arr_iter_with(life ? af(life->value, "evidence_ids") : NULL);
    yyjson_val *id;
    while ((id = yyjson_arr_iter_next(&it)) && av2_step(w)) {
        Av2Entry *e = av2_id(w, c->entries, c->entry_count, "Evidence", id);
        if (e && av2_evidence_reviewed(c, e->value))
            av2_append(w, refs, av2_pin(w, e->value));
    }
    return refs;
}
void av2_witness_validate(BcAverageV2Context *c, yyjson_val *witness) {
    Av2 *w = &c->w;
    av2_schema(w, "average_v2_rt", "RslWitness", witness);
    av2_check_seal(w, witness);
    if (w->status == BC_OK && (!ap(af(witness, "source_plan_revision"), c->index) ||
                               !ap(af(witness, "lifecycle_plan_revision"), af(c->facts, "lifecycle_plan")) ||
                               !ae(af(witness, "workspace_id"), af(c->facts, "workspace_id")) ||
                               !ae(af(witness, "project_id"), af(c->facts, "project_id"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_WITNESS_PIN",
                       "RSL witness must bind the exact full source plan and project");
    Av2Life *life = witness_life(c, af(witness, "material_use_revision"));
    if (life && (av2_size(w, af(witness, "entry_ordinal")) != life->ordinal ||
                 !ai(af(witness, "entry_hash"), life->hash) ||
                 !ae(af(witness, "service_life"), af(life->value, "value"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_WITNESS_ENTRY",
                       "RSL ordinal, hash or value differs from the complete actual plan entry");
    yyjson_mut_val *refs = witness_refs(c, life);
    yyjson_doc *ref_doc = av2_imut(w, refs);
    if (w->status == BC_OK && !ae(af(witness, "evidence_revision_refs"), yyjson_doc_get_root(ref_doc)))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_WITNESS_EVIDENCE",
                       "Witness evidence must exactly match the selected plan entry");
    yyjson_doc_free(ref_doc);
}
BcStatus bc_average_v2_rsl_witness(BcAverageV2Context *c, yyjson_val *material_ref,
                                   const BcAverageV2Metadata *m, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!c || !material_ref || !m || !m->id || !m->created_at || !m->created_by || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT", "",
                        "Exact witness inputs and owned output are required");
    Av2 *w = &c->w;
    av2_begin(w, error);
    Av2Life *life = witness_life(c, material_ref);
    yyjson_mut_val *v = ao(w);
    av2_meta(w, v, c->facts, m);
    at(w, v, "contract_version", "0.2.0");
    av2_put(w, v, "source_plan_revision", av2_pin(w, c->index));
    av2_copy(w, v, "material_use_revision", material_ref);
    av2_put(w, v, "lifecycle_plan_revision", av2_pin(w, af(c->facts, "lifecycle_plan")));
    if (life) {
        an(w, v, "entry_ordinal", life->ordinal);
        at(w, v, "entry_hash", life->hash);
        av2_copy(w, v, "service_life", af(life->value, "value"));
    }
    av2_put(w, v, "evidence_revision_refs", witness_refs(c, life));
    ab(w, v, "unconditional", true);
    av2_seal(w, v);
    return av2_finish(w, v, "RslWitness", out);
}
BcStatus bc_average_v2_validate_rsl_witness(BcAverageV2Context *c, yyjson_val *witness, BcError *error) {
    if (!c || !witness)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT", "", "Exact RSL witness is required");
    Av2 *w = &c->w;
    av2_begin(w, error);
    av2_witness_validate(c, witness);
    yyjson_mut_doc_free(w->doc);
    w->doc = NULL;
    return w->status;
}

BcStatus bc_average_v2_adoption_index(BcAllocator *a, BcSchemaRegistry *schemas,
                                      const BcAverageV2Record *records, size_t count,
                                      const BcAverageV2ReviewClosure *review_closure,
                                      const BcAverageV2Limits *limits, BcAverageV2AdoptionIndex **out,
                                      BcError *error) {
    if (out)
        *out = NULL;
    if (!a || !schemas || (!records && count) || !review_closure || !review_closure->dependencies || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT", "",
                        "Exact typed adopted records are required");
    BcAverageV2AdoptionIndex *index = bc_alloc(a, sizeof(*index));
    if (!index)
        return bc_error(error, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY", "", "Adoption index allocation failed");
    *index = (BcAverageV2AdoptionIndex){.w = {.a = a,
                                              .schemas = schemas,
                                              .limits = limits ? *limits : bc_average_v2_limits(),
                                              .error = error},
                                        .count = count,
                                        .review_closure = *review_closure};
    Av2 *w = &index->w;
    if (count > w->limits.max_records)
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT",
                       "Adopted collection exceeds its finite bound");
    index->entries = bounded(w, count, sizeof(*index->entries));
    index->reviews = bounded(w, count, sizeof(*index->reviews));
    for (size_t i = 0; i < count && av2_step(w); ++i) {
        const BcAverageV2Record *record = &records[i];
        bool allowed = record->definition && (!strcmp(record->definition, "ProductRevision") ||
                                              !strcmp(record->definition, "DeclarationRevision") ||
                                              !strcmp(record->definition, "Evidence") ||
                                              !strcmp(record->definition, "ImpactObservation") ||
                                              !strcmp(record->definition, "MappingDecision") ||
                                              !strcmp(record->definition, "ReviewDecision") ||
                                              !strcmp(record->definition, "RevisionedResource"));
        if (!allowed || !record->value) {
            (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_ADOPTION_KIND",
                           "Adoption index accepts only the exact ordinary record kinds");
            break;
        }
        av2_schema(w, "base", record->definition, record->value);
        Av2Entry *entry = &index->entries[i];
        *entry = (Av2Entry){
            .definition = record->definition, .id = as(af(record->value, "id")), .value = record->value};
        av2_digest(w, entry->value, entry->hash);
        if (w->status == BC_OK && af(entry->value, "content_hash") &&
            !ai(af(entry->value, "content_hash"), entry->hash))
            (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_CONTENT_HASH",
                           "Adopted record content hash differs");
        if (w->status == BC_OK && !strcmp(record->definition, "ReviewDecision"))
            index->reviews[index->review_count++] = (Av2Review){
                as(af(record->value, "subject_id")), as(af(record->value, "approval_scope")), record->value};
    }
    if (w->status == BC_OK) {
        qsort(index->entries, count, sizeof(*index->entries), entry_cmp);
        for (size_t i = 1; i < count && av2_step(w); ++i)
            if (!entry_cmp(&index->entries[i - 1], &index->entries[i]))
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_DUPLICATE_ADOPTION",
                               "Adopted typed identity is repeated");
        qsort(index->reviews, index->review_count, sizeof(*index->reviews), review_cmp);
        for (size_t i = 1; i < index->review_count && av2_step(w); ++i)
            if (!review_cmp(&index->reviews[i - 1], &index->reviews[i]))
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_REVIEW_AMBIGUOUS",
                               "Adopted sources require one current review head per exact subject scope");
    }
    BcStatus status = w->status;
    if (status == BC_OK)
        *out = index;
    else
        bc_average_v2_adoption_index_free(index);
    return status;
}
void bc_average_v2_adoption_index_free(BcAverageV2AdoptionIndex *index) {
    if (index) {
        BcAllocator *a = index->w.a;
        bc_free(a, index->entries);
        bc_free(a, index->reviews);
        bc_free(a, index);
    }
}
yyjson_val *av2_current_review(BcAverageV2AdoptionIndex *index, yyjson_val *subject, const char *scope) {
    Av2Review key = {.subject = as(af(subject, "id")), .scope = scope};
    Av2Review *r = bsearch(&key, index->reviews, index->review_count, sizeof(*index->reviews), review_cmp);
    return r ? r->value : NULL;
}
