#include "internal.h"
#include "bc/completeness.h"

typedef struct {
    const char *array, *definition;
} Binding;
static const Binding extension_bindings[] = {{"contexts", "ProjectContext"},
                                             {"areas", "AreaRevision"},
                                             {"factors", "FactorRevision"},
                                             {"conversions", "PhysicalConversion"},
                                             {"construction_activities", "ConstructionActivity"},
                                             {"models", "OperationalModelRevision"},
                                             {"buildings", "BuildingDescription"},
                                             {"zones", "Zone"},
                                             {"envelope", "EnvelopeElement"},
                                             {"use_schedules", "UseSchedule"},
                                             {"climate", "ClimateInput"},
                                             {"systems", "TechnicalSystem"},
                                             {"equipment", "EquipmentInstance"},
                                             {"refrigerant_inventories", "RefrigerantInventory"},
                                             {"refrigerant_movements", "RefrigerantMovement"},
                                             {"demands", "EnergyDemand"},
                                             {"delivered", "DeliveredEnergy"},
                                             {"intensities", "EnergyIntensity"},
                                             {"demand_conversions", "DemandConversion"},
                                             {"energy_balances", "EnergyBalance"},
                                             {"water_inputs", "WaterInputExtension"},
                                             {"events", "LifecycleEventExtension"},
                                             {"declared_aggregations", "DeclaredEventAggregation"},
                                             {"treatment_flows", "TreatmentFlow"},
                                             {"shipments", "Shipment"},
                                             {"legs", "TransportLegExtension"},
                                             {"reviews", "InputReviewDecision"},
                                             {"rules", "MappingRule"}};
static const Binding base_bindings[] = {{"evidence", "Evidence"},
                                        {"factor_observations", "ImpactObservation"},
                                        {"product_revisions", "ProductRevision"},
                                        {"declaration_revisions", "DeclarationRevision"},
                                        {"quantity_observations", "QuantityObservation"},
                                        {"material_uses", "MaterialUseRevision"},
                                        {"review_decisions", "ReviewDecision"},
                                        {"mapping_rules", "MappingRule"}};
typedef struct {
    Sc c;
    yyjson_val *base, *snapshot, *scenario, *policy, *resources, *plan, *support;
} Freeze;
static yyjson_val *array_find(Freeze *f, yyjson_val *rows, yyjson_val *id) {
    yyjson_val *found = NULL;
    for (size_t i = 0; i < yyjson_arr_size(rows) && step(&f->c); ++i) {
        yyjson_val *v = yyjson_arr_get(rows, i);
        if (seq(sf(v, "id"), id)) {
            if (found)
                (void)serr(&f->c, BC_INVALID_INPUT, "DUPLICATE_ENTITY_ID", "",
                           "Frozen entity identity appears more than once");
            found = v;
        }
    }
    return found;
}
static yyjson_val *extension(Freeze *f, const char *definition, yyjson_val *id) {
    yyjson_val *found = NULL;
    for (size_t k = 0; k < sizeof(extension_bindings) / sizeof(*extension_bindings); ++k)
        if (strcmp(definition, extension_bindings[k].definition) == 0)
            for (size_t i = 0; i < yyjson_arr_size(f->resources) && step(&f->c); ++i) {
                yyjson_val *v = array_find(
                    f, sf(sf(yyjson_arr_get(f->resources, i), "payload"), extension_bindings[k].array), id);
                if (v) {
                    if (found)
                        (void)serr(&f->c, BC_INVALID_INPUT, "DUPLICATE_ENTITY_ID", "",
                                   "Extension entity identity is not unique");
                    found = v;
                }
            }
    if (strcmp(definition, "EnergySourceAllocation") == 0)
        found = array_find(f, sf(f->plan, "energy_source_allocations"), id);
    if (strcmp(definition, "ModuleMapping") == 0)
        found = array_find(f, sf(f->policy, "module_mappings"), id);
    return found;
}
static yyjson_val *base_record(Freeze *f, yyjson_val *definition, yyjson_val *id) {
    yyjson_val *found = NULL;
    for (size_t i = 0; i < sizeof(base_bindings) / sizeof(*base_bindings); ++i)
        if (sis(definition, base_bindings[i].definition))
            found = array_find(f, sf(f->base, base_bindings[i].array), id);
    if (sis(definition, "Project") && seq(sf(sf(f->base, "project_revision"), "id"), id))
        found = sf(f->base, "project_revision");
    if (sis(definition, "ScenarioRevision") && seq(sf(sf(f->base, "scenario_revision"), "id"), id))
        found = sf(f->base, "scenario_revision");
    for (size_t i = 0; i < yyjson_arr_size(f->support) && step(&f->c); ++i) {
        yyjson_val *s = yyjson_arr_get(f->support, i);
        if (seq(sf(s, "definition"), definition) && seq(sf(sf(s, "record"), "id"), id)) {
            yyjson_val *v = sf(s, "record");
            if (found && !seq(found, v))
                (void)serr(&f->c, BC_INVALID_INPUT, "CONFLICTING_BASE_SUPPORT", "base_support_records",
                           "Support identity conflicts with pinned base contents");
            found = v;
        }
    }
    return found;
}
static bool ref_hash(Freeze *f, yyjson_val *ref, yyjson_val *v) {
    if (!v)
        return false;
    if (sf(v, "content_hash"))
        return spin(ref, v);
    char hash[65];
    f->c.status = bc_canonical_digest(f->c.a, BC_CANONICAL_BASE, v, "record", hash, f->c.error);
    return f->c.status == BC_OK && seq(sf(ref, "id"), sf(v, "id")) && sis(sf(ref, "content_hash"), hash);
}
static bool array_has(Freeze *f, yyjson_val *rows, yyjson_val *v) {
    for (size_t i = 0; i < yyjson_arr_size(rows) && step(&f->c); ++i)
        if (seq(yyjson_arr_get(rows, i), v))
            return true;
    return false;
}
static yyjson_val *entity_ref(Freeze *f, yyjson_val *ref) {
    yyjson_val *def = sf(ref, "definition"), *id = sf(ref, "id");
    if (!yyjson_is_str(def) || !id) {
        (void)serr(&f->c, BC_INVALID_INPUT, "SELECTED_REFERENCE_UNRESOLVED", "",
                   "Calculation input requires a resolved typed entity reference");
        return NULL;
    }
    yyjson_val *v = extension(f, ss(def), id);
    if (!v)
        (void)serr(&f->c, BC_INVALID_INPUT, "SELECTED_REFERENCE_UNRESOLVED", "",
                   "Selected entity is absent from exact frozen resources");
    return v;
}
static void selected_model(Freeze *f, yyjson_val *energy) {
    yyjson_val *model = entity_ref(f, sf(energy, "model_ref"));
    if (!model)
        return;
    yyjson_val *review = entity_ref(f, sf(model, "review_ref"));
    if (!sis(sf(model, "review_state"), "accepted") ||
        !seq(sf(model, "model_input_hash"), sf(energy, "model_input_hash")) || !review ||
        !sis(sf(review, "decision"), "accepted") ||
        !sis(sf(sf(review, "reviewed_subject"), "definition"), "OperationalModelRevision") ||
        !seq(sf(sf(review, "reviewed_subject"), "id"), sf(model, "id")) ||
        !array_has(f, sf(review, "dependency_hashes"), sf(model, "model_input_hash"))) {
        (void)serr(&f->c, BC_INVALID_INPUT, "SELECTED_MODEL_UNREVIEWED", "model_ref",
                   "Selected energy needs an exact accepted model and dependency-bound review");
        return;
    }
    yyjson_mut_val *projection = scopy(&f->c, model);
    if (projection)
        yyjson_mut_obj_remove_str(projection, "review_ref");
    yyjson_doc *d = simut(&f->c, projection);
    if (d) {
        char hash[65];
        f->c.status = bc_canonical_digest(f->c.a, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(d), "record",
                                          hash, f->c.error);
        if (f->c.status == BC_OK && !sis(sf(review, "interpreted_value_hash"), hash))
            (void)serr(&f->c, BC_INVALID_INPUT, "MODEL_REVIEW_BINDING_MISMATCH", "review_ref",
                       "Model review does not bind the exact selected interpreted contents");
        yyjson_doc_free(d);
    }
    yyjson_mut_val *inputs = sobj(&f->c);
    (void)sput(&f->c, inputs, "dependencies", scopy(&f->c, sf(model, "dependency_refs")));
    (void)sput(&f->c, inputs, "external_input_manifest", scopy(&f->c, sf(model, "external_input_manifest")));
    (void)sput(&f->c, inputs, "use_assumption_refs", scopy(&f->c, sf(model, "use_assumption_refs")));
    d = simut(&f->c, inputs);
    if (d) {
        char hash[65];
        f->c.status = bc_canonical_digest(f->c.a, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(d), "record",
                                          hash, f->c.error);
        if (f->c.status == BC_OK && !sis(sf(model, "model_input_hash"), hash))
            (void)serr(&f->c, BC_INVALID_INPUT, "MODEL_INPUT_HASH_MISMATCH", "model_input_hash",
                       "Model dependencies differ from their frozen input digest");
        yyjson_doc_free(d);
    }
}
static void selected_owners(Freeze *f) {
    yyjson_val *owners = sf(f->plan, "process_owners");
    for (size_t i = 0; i < yyjson_arr_size(owners) && step(&f->c); ++i) {
        yyjson_val *o = yyjson_arr_get(owners, i), *origin = sf(o, "owner"), *target = sf(origin, "target");
        for (size_t j = 0; j < i; ++j)
            if (seq(sf(o, "coverage_key"), sf(yyjson_arr_get(owners, j), "coverage_key")))
                (void)serr(&f->c, BC_INVALID_INPUT, "DUPLICATE_PROCESS_OWNER", "process_owners",
                           "Each physical coverage key requires one selected process owner");
        if (!sis(sf(origin, "namespace"), "extension"))
            continue;
        yyjson_val *v = entity_ref(f, target);
        if (!v)
            continue;
        if (!sis(sf(v, "review_state"), "accepted"))
            (void)serr(&f->c, BC_INVALID_INPUT, "SELECTED_SOURCE_UNREVIEWED", "process_owners",
                       "Selected physical process source must be accepted");
        if (sis(sf(target, "definition"), "DeliveredEnergy")) {
            selected_model(f, v);
            if (!yyjson_get_bool(sf(sf(v, "coverage"), "selected_for_calculation")) ||
                !sis(sf(sf(v, "quantity"), "state"), "known") || !yyjson_is_str(sf(v, "carrier_id")) ||
                !yyjson_is_str(sf(v, "energy_basis")))
                (void)serr(&f->c, BC_INVALID_INPUT, "SELECTED_ENERGY_UNRESOLVED", "process_owners",
                           "Selected energy must have a known quantity, resolved carrier/basis and selected "
                           "physical coverage");
        }
        yyjson_val *factor_ref = sf(v, "factor_ref");
        if (!factor_ref)
            factor_ref = sf(v, "treatment_factor_ref");
        if (factor_ref && !yyjson_is_null(factor_ref)) {
            yyjson_val *factor = entity_ref(f, factor_ref);
            if (factor && (!sis(sf(factor, "review_state"), "accepted") ||
                           !sis(sf(sf(factor, "value"), "state"), "known") ||
                           !sis(sf(sf(factor, "reference_quantity"), "state"), "known")))
                (void)serr(&f->c, BC_INVALID_INPUT, "SELECTED_FACTOR_UNREVIEWED", "factor_ref",
                           "Selected process factor needs accepted known value and reference quantity");
        }
    }
}
static void walk(Freeze *f, yyjson_val *v, size_t depth) {
    if (!step(&f->c))
        return;
    if (depth > 64) {
        (void)serr(&f->c, BC_RESOURCE_LIMIT, "SCENARIO_DEPTH_LIMIT", "",
                   "Extension dependency nesting exceeds its depth budget");
        return;
    }
    if (yyjson_is_obj(v)) {
        if (sis(sf(v, "state"), "known") && sf(v, "quantity_kind")) {
            yyjson_val *units = sf(f->policy, "units"), *unit = NULL;
            for (size_t i = 0; i < yyjson_arr_size(units) && step(&f->c); ++i)
                if (seq(sf(yyjson_arr_get(units, i), "unit_id"), sf(v, "unit_id")))
                    unit = yyjson_arr_get(units, i);
            if (!unit)
                (void)serr(&f->c, BC_INVALID_INPUT, "UNKNOWN_UNIT", "unit_id",
                           "Known physical quantity uses a unit absent from the frozen policy");
            else if (!sis(sf(v, "quantity_kind"), "factor_activity") &&
                     !sis(sf(v, "quantity_kind"), "equipment_size") &&
                     !sis(sf(v, "quantity_kind"), "fuel_activity") &&
                     !sis(sf(v, "quantity_kind"), "thermal_bridge") &&
                     !seq(sf(v, "quantity_kind"), sf(unit, "quantity_kind")))
                (void)serr(&f->c, BC_INVALID_INPUT, "UNIT_DIMENSION_MISMATCH", "unit_id",
                           "Known physical quantity differs from its pinned unit dimension");
        }
        yyjson_val *def = sf(v, "definition"), *id = sf(v, "id"), *revision = sf(v, "revision");
        if (yyjson_obj_size(v) == 2 && def && id && !extension(f, ss(def), id))
            (void)serr(&f->c, BC_INVALID_INPUT, "UNRESOLVED_REFERENCE", "definition",
                       "Typed extension reference is absent from the frozen resource closure");
        if (yyjson_obj_size(v) == 2 && def && revision) {
            bool resolved = false;
            if (sis(def, "SourceArtifact")) {
                yyjson_val *artifacts = sf(f->base, "source_artifacts");
                for (size_t i = 0; i < yyjson_arr_size(artifacts) && step(&f->c); ++i) {
                    yyjson_val *a = yyjson_arr_get(artifacts, i);
                    if (seq(sf(revision, "id"), sf(a, "artifact_id")) &&
                        seq(sf(revision, "content_hash"), sf(a, "content_hash")))
                        resolved = true;
                }
            } else
                resolved = ref_hash(f, revision, base_record(f, def, sf(revision, "id")));
            if (!resolved)
                (void)serr(&f->c, BC_INVALID_INPUT, "BASE_REFERENCE_MISMATCH", "revision",
                           "Typed base reference does not match exact embedded source contents");
        }
        yyjson_val *registry = sf(v, "registry_revision_id"), *module = sf(v, "module_id");
        if (registry && module) {
            yyjson_val *reg = sf(sf(f->base, "methodology_profile"), "module_registry");
            bool found = false;
            yyjson_val *modules = sf(reg, "modules");
            for (size_t i = 0; i < yyjson_arr_size(modules) && step(&f->c); ++i)
                if (seq(sf(yyjson_arr_get(modules, i), "module_id"), module))
                    found = true;
            if (!found || !seq(registry, sf(reg, "id")))
                (void)serr(&f->c, BC_INVALID_INPUT, "MODULE_REFERENCE_MISMATCH", "registry_revision_id",
                           "Reporting module must belong to the exact base registry");
        }
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&it)))
            walk(f, yyjson_obj_iter_get_val(key), depth + 1);
    } else if (yyjson_is_arr(v)) {
        yyjson_arr_iter it = yyjson_arr_iter_with(v);
        yyjson_val *item;
        while ((item = yyjson_arr_iter_next(&it)))
            walk(f, item, depth + 1);
    }
}
BcStatus bc_scenario_build_whole_life_purpose(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *snapshot,
                                              yyjson_val *scenario, yyjson_val *policy, yyjson_val *resources,
                                              yyjson_val *plan, yyjson_val *support, const char *purpose,
                                              const BcScenarioMetadata *metadata,
                                              const BcScenarioLimits *limits, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !snapshot || !scenario || !policy || !yyjson_is_arr(resources) || !plan ||
        !yyjson_is_arr(support) || !metadata || !metadata->bundle_id || !metadata->created_at || !out)
        return bc_error(error, BC_INVALID_INPUT, "SCENARIO_ARGUMENT_INVALID", "",
                        "Exact base snapshot, EXT scenario, policy, resources and plan are required");
    if (!purpose || (strcmp(purpose, "calculation_input") && strcmp(purpose, "draft_validation")))
        return bc_error(error, BC_INVALID_INPUT, "FREEZE_PURPOSE_INVALID", "purpose",
                        "Freeze purpose must be exactly draft_validation or calculation_input");
    Freeze f = {
        .c = {.a = a, .schemas = schemas, .error = error, .limits = limits ? *limits : bc_scenario_limits()},
        .base = sf(snapshot, "input_bundle"),
        .snapshot = snapshot,
        .scenario = scenario,
        .policy = policy,
        .resources = resources,
        .plan = plan,
        .support = support};
    if (!sdoc(&f.c))
        return f.c.status;
    (void)schema(&f.c, "base", "CalculationSnapshot", snapshot);
    (void)schema(&f.c, "whole_life", "ExtensionScenarioRevision", scenario);
    (void)schema(&f.c, "whole_life", "ExtensionPolicy", policy);
    (void)schema(&f.c, "whole_life", "CalculationPlan", plan);
    if (f.c.status == BC_OK)
        f.c.status = bc_calculation_validate_base(a, schemas, f.base, error);
    (void)seal_check(&f.c, BC_CANONICAL_BASE, snapshot, "result", "result_hash");
    (void)seal_check(&f.c, BC_CANONICAL_WHOLE_LIFE, scenario, "record", "content_hash");
    (void)seal_check(&f.c, BC_CANONICAL_WHOLE_LIFE, sf(scenario, "state"), "state", "state_hash");
    (void)seal_check(&f.c, BC_CANONICAL_WHOLE_LIFE, policy, "record", "content_hash");
    yyjson_val *state = sf(scenario, "state"), *basepin = sf(state, "base_pin");
    if (!spin(sf(basepin, "scenario_revision_ref"), sf(f.base, "scenario_revision")) ||
        !seq(sf(basepin, "base_input_hash"), sf(f.base, "input_hash")) ||
        !spin(sf(state, "policy_ref"), policy) ||
        !spin(sf(policy, "base_methodology_profile_ref"), sf(f.base, "methodology_profile")))
        (void)serr(&f.c, BC_INVALID_INPUT, "EXTENSION_STATE_PIN_MISMATCH", "state",
                   "EXT scenario must pin this exact base calculation and policy");
    if (!seq(sf(scenario, "project_id"), sf(f.base, "project_id")) ||
        !seq(sf(scenario, "workspace_id"), sf(f.base, "workspace_id")))
        (void)serr(&f.c, BC_INVALID_INPUT, "PROJECT_SCOPE_MISMATCH", "scenario_revision",
                   "EXT scenario belongs to another project or workspace");
    yyjson_val *pins = sf(state, "resource_revision_refs");
    if (yyjson_arr_size(resources) != yyjson_arr_size(pins))
        (void)serr(&f.c, BC_INVALID_INPUT, "RESOURCE_PIN_MISMATCH", "resource_revisions",
                   "EXT resource selection must equal all exact scenario pins");
    yyjson_mut_val *required = sarr(&f.c);
    for (size_t i = 0; i < yyjson_arr_size(resources) && step(&f.c); ++i) {
        yyjson_val *r = yyjson_arr_get(resources, i);
        (void)schema(&f.c, "whole_life", "ExtensionResourceRevision", r);
        (void)seal_check(&f.c, BC_CANONICAL_WHOLE_LIFE, r, "record", "content_hash");
        bool matched = false;
        for (size_t j = 0; j < yyjson_arr_size(pins) && step(&f.c); ++j) {
            yyjson_val *p = yyjson_arr_get(pins, j);
            if (seq(sf(p, "resource_type"), sf(r, "resource_type")) && spin(sf(p, "revision"), r))
                matched = true;
        }
        for (size_t j = 0; j < i; ++j)
            if (seq(sf(yyjson_arr_get(resources, j), "resource_type"), sf(r, "resource_type")))
                (void)serr(&f.c, BC_INVALID_INPUT, "DUPLICATE_RESOURCE_TYPE", "resource_revisions",
                           "EXT scenario has multiple revisions of one resource slot");
        if (!matched || !seq(sf(r, "project_id"), sf(f.base, "project_id")) ||
            !seq(sf(r, "workspace_id"), sf(f.base, "workspace_id")))
            (void)serr(&f.c, BC_INVALID_INPUT, "RESOURCE_PIN_MISMATCH", "resource_revisions",
                       "EXT source resource differs from its exact scope and pin");
        (void)sapp(&f.c, required, scopy(&f.c, sf(r, "resource_type")));
        for (size_t k = 0; k < sizeof(extension_bindings) / sizeof(*extension_bindings); ++k) {
            yyjson_val *rows = sf(sf(r, "payload"), extension_bindings[k].array);
            for (size_t j = 0; j < yyjson_arr_size(rows) && step(&f.c); ++j) {
                yyjson_val *v = yyjson_arr_get(rows, j);
                (void)extension(&f, extension_bindings[k].definition, sf(v, "id"));
                for (size_t n = 0; n < j; ++n)
                    if (seq(sf(v, "id"), sf(yyjson_arr_get(rows, n), "id")))
                        (void)serr(&f.c, BC_INVALID_INPUT, "DUPLICATE_ENTITY_ID", "resource_revisions",
                                   "Extension entity identity is duplicated");
            }
        }
    }
    for (size_t i = 0; i < yyjson_arr_size(support) && step(&f.c); ++i) {
        yyjson_val *s = yyjson_arr_get(support, i);
        (void)schema(&f.c, "whole_life", "BaseSupportRecord", s);
        yyjson_val *r = sf(s, "record");
        if (sf(r, "content_hash"))
            (void)seal_check(&f.c, BC_CANONICAL_BASE, r, "record", "content_hash");
        (void)base_record(&f, sf(s, "definition"), sf(r, "id"));
    }
    yyjson_val *keys = sf(plan, "base_line_keys"), *lines = sf(snapshot, "lines");
    for (size_t i = 0; i < yyjson_arr_size(keys) && step(&f.c); ++i) {
        yyjson_val *key = yyjson_arr_get(keys, i);
        size_t matches = 0;
        for (size_t j = 0; j < yyjson_arr_size(lines) && step(&f.c); ++j)
            if (seq(key, sf(yyjson_arr_get(lines, j), "stable_line_key")))
                ++matches;
        for (size_t j = 0; j < i; ++j)
            if (seq(key, yyjson_arr_get(keys, j)))
                matches = 0;
        if (matches != 1)
            (void)serr(&f.c, BC_INVALID_INPUT, "BASE_LINE_SELECTION_MISMATCH", "base_line_keys",
                       "Each selected core line must resolve exactly once in the embedded source snapshot");
    }
    walk(&f, resources, 0);
    walk(&f, plan, 0);
    walk(&f, sf(policy, "module_mappings"), 0);
    if (f.c.status == BC_OK && !strcmp(purpose, "calculation_input"))
        selected_owners(&f);
    yyjson_mut_val *root = sobj(&f.c);
    (void)sput(&f.c, root, "id", sstr(&f.c, metadata->bundle_id));
    (void)sput(&f.c, root, "workspace_id", scopy(&f.c, sf(f.base, "workspace_id")));
    (void)sput(&f.c, root, "project_id", scopy(&f.c, sf(f.base, "project_id")));
    (void)sput(&f.c, root, "created_at", sstr(&f.c, metadata->created_at));
    (void)sput(&f.c, root, "contract_version", sstr(&f.c, "0.3.0"));
    (void)sput(&f.c, root, "base_contract_version", sstr(&f.c, "0.3.0"));
    (void)sput(&f.c, root, "base_bundle", scopy(&f.c, f.base));
    (void)sput(&f.c, root, "base_calculation_snapshot", scopy(&f.c, snapshot));
    (void)sput(&f.c, root, "scenario_revision", scopy(&f.c, scenario));
    (void)sput(&f.c, root, "policy", scopy(&f.c, policy));
    (void)sput(&f.c, root, "resource_revisions", scopy(&f.c, resources));
    (void)sput(&f.c, root, "purpose", sstr(&f.c, purpose));
    (void)sput(&f.c, root, "required_resource_types", required);
    (void)sput(&f.c, root, "calculation_plan", scopy(&f.c, plan));
    (void)sput(&f.c, root, "base_support_records", scopy(&f.c, support));
    (void)sput(&f.c, root, "canonicalization_version", sstr(&f.c, "whole-life-inputs-canonical-v3"));
    (void)sput(&f.c, root, "immutable", yyjson_mut_true(f.c.doc));
    (void)sseal(&f.c, root, BC_CANONICAL_WHOLE_LIFE, "input", "input_hash");
    BcStatus st = sfinish(&f.c, root, out);
    if (st == BC_OK) {
        st = bc_schema_validate(schemas, "whole_life", "ExtensionInputBundle", yyjson_doc_get_root(out->doc),
                                error);
        if (st == BC_OK && !strcmp(purpose, "calculation_input")) {
            BcCalculationLimits inventory_limits = bc_calculation_limits();
            inventory_limits.max_reference_checks = f.c.limits.max_reference_checks;
            inventory_limits.cancelled = f.c.limits.cancelled;
            inventory_limits.cancellation_context = f.c.limits.cancellation_context;
            BcCalculationDiagnostics inventory_diagnostics = {0};
            st = bc_completeness_validate(a, schemas, yyjson_doc_get_root(out->doc),
                                          &inventory_limits, &inventory_diagnostics, error);
        }
        if (st != BC_OK)
            bc_json_free(out);
    }
    return st;
}

/* Keep the original entry point's strict calculation-input behavior. */
BcStatus bc_scenario_build_whole_life(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *snapshot,
                                      yyjson_val *scenario, yyjson_val *policy, yyjson_val *resources,
                                      yyjson_val *plan, yyjson_val *support,
                                      const BcScenarioMetadata *metadata, const BcScenarioLimits *limits,
                                      BcJson *out, BcError *error) {
    return bc_scenario_build_whole_life_purpose(a, schemas, snapshot, scenario, policy, resources, plan,
                                                support, "calculation_input", metadata, limits, out, error);
}
