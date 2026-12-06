#include "internal.h"
#include "bc/epd_source_sets.h"
#include "bc/quantity_basis.h"

static const char *truth_name(MapTruth truth) { return truth == MAP_COMPATIBLE ? "compatible" : truth == MAP_INCOMPATIBLE ? "incompatible" : "unknown"; }
static void condition(Map *m, MapEvaluation *e, const char *id, MapTruth truth, const char *reason, yyjson_val *first, yyjson_val *second) {
    if (truth == MAP_INCOMPATIBLE || (truth == MAP_UNKNOWN && e->truth == MAP_COMPATIBLE)) e->truth = truth;
    (void)mappend(m, e->conditions, mcondition(m, id, truth_name(truth), reason, first, second));
}
static bool evidence(Map *m, yyjson_val *ids) {
    bool ready = true;
    for (size_t i = 0; i < yyjson_arr_size(ids) && mstep(m); i++) {
        yyjson_val *record = mresolve(m, "Evidence", yyjson_arr_get(ids, i));
        if (!record || !mreviewed(m, "Evidence", record, "evidence_anchor", "evidence_anchor")) ready = false;
    }
    return ready && m->status == BC_OK;
}
static BcStatus quantity_path_evidence(void *context, yyjson_val *ids, bool *accepted, BcError *error) {
    Map *m = context; (void)error; *accepted = evidence(m, ids); return m->status;
}
static BcStatus quantity_path_step(void *context, BcError *error) {
    Map *m = context; (void)error; (void)mstep(m); return m->status;
}
static BcQuantityBasisResult quantity_path(Map *m, yyjson_val *quantity, yyjson_val *material,
                                           yyjson_val *product, yyjson_val *target) {
    BcQuantityBasisResult result = {0};
    BcQuantityBasisContext context = {.allocator=m->allocator, .schemas=m->schemas,
        .quantity=quantity, .material_use=material, .product=product,
        .registry=mf(m->sources->methodology_profile,"module_registry"), .reference_basis=target,
        .evidence=quantity_path_evidence, .step=quantity_path_step, .context=m,
        .profile=m->sources->methodology_profile};
    if (m->status == BC_OK) m->status=bc_quantity_basis_resolve(&context,&result,m->error);
    return result;
}
static yyjson_val *unit(Map *m, yyjson_val *ref) {
    yyjson_val *registry = mresolve(m, "ModuleRegistryRevision", mf(ref, "registry_revision_id")), *found = NULL;
    yyjson_val *rows = mf(registry, "units");
    for (size_t i = 0; i < yyjson_arr_size(rows) && mstep(m); i++) {
        yyjson_val *candidate = yyjson_arr_get(rows, i);
        if (meq(mf(candidate, "unit_id"), mf(ref, "unit_id"))) {
            if (found && !meq(found, candidate)) { (void)mfail(m, BC_INVALID_INPUT, "MAPPING_UNIT_AMBIGUOUS", "unit_id", "Unit identity is ambiguous inside its exact registry"); return NULL; }
            found = candidate;
        }
    }
    if (m->status == BC_OK && (!found || !meq(mf(found, "dimension"), mf(ref, "dimension")))) (void)mfail(m, BC_INVALID_INPUT, "MAPPING_UNIT_UNRESOLVED", "unit", "Unit identity and dimension must resolve through their exact registry");
    return m->status == BC_OK ? found : NULL;
}
static bool compare_measurements(Map *m, yyjson_val *left, yyjson_val *right, int *comparison) {
    yyjson_val *a = mf(left, "unit"), *b = mf(right, "unit");
    yyjson_val *au = unit(m, a), *bu = unit(m, b);
    if (!au || !bu || !meq(mf(a, "dimension"), mf(b, "dimension")) || !meq(mf(au, "si_unit_id"), mf(bu, "si_unit_id"))) return false;
    if (meq(a, b)) {
        m->status = bc_decimal_compare_numbers(bc_json_string(mf(left, "value")), bc_json_string(mf(right, "value")), comparison, m->error);
        return m->status == BC_OK;
    }
    BcString av = {0}, bv = {0}; uint32_t af = 0, bf = 0;
    m->status = bc_decimal_calculate(m->allocator, BC_DECIMAL_MULTIPLY, BC_DECIMAL_STRICT_V1, bc_json_string(mf(left, "value")), bc_json_string(mf(au, "scale_to_si")), &av, &af, m->error);
    if (m->status == BC_OK) m->status = bc_decimal_calculate(m->allocator, BC_DECIMAL_MULTIPLY, BC_DECIMAL_STRICT_V1, bc_json_string(mf(right, "value")), bc_json_string(mf(bu, "scale_to_si")), &bv, &bf, m->error);
    bool exact = m->status == BC_OK && !(af & MPD_Inexact) && !(bf & MPD_Inexact);
    if (exact) m->status = bc_decimal_compare_numbers((BcStringView){av.data, av.len}, (BcStringView){bv.data, bv.len}, comparison, m->error);
    bc_string_free(&av); bc_string_free(&bv); return exact && m->status == BC_OK;
}
static MapTruth compare(Map *m, const char *operator, yyjson_val *actual, yyjson_val *expected, yyjson_val *upper) {
    if (!actual) return MAP_UNKNOWN;
    if (!strcmp(operator, "exists")) return yyjson_is_bool(expected) ? (yyjson_get_bool(expected) ? MAP_COMPATIBLE : MAP_INCOMPATIBLE) : MAP_UNKNOWN;
    if (!strcmp(operator, "in")) {
        if (!yyjson_is_arr(expected)) return MAP_UNKNOWN;
        return mcontains(expected, actual) ? MAP_COMPATIBLE : MAP_INCOMPATIBLE;
    }
    if (yyjson_is_obj(actual) || yyjson_is_obj(expected)) {
        if (!yyjson_is_obj(actual) || !yyjson_is_obj(expected)) return MAP_UNKNOWN;
        int order = 0;
        if (!compare_measurements(m, actual, expected, &order)) return MAP_UNKNOWN;
        if (!strcmp(operator, "eq")) return order == 0 ? MAP_COMPATIBLE : MAP_INCOMPATIBLE;
        if (!strcmp(operator, "gte")) return order >= 0 ? MAP_COMPATIBLE : MAP_INCOMPATIBLE;
        if (!strcmp(operator, "lte")) return order <= 0 ? MAP_COMPATIBLE : MAP_INCOMPATIBLE;
        if (!strcmp(operator, "between")) {
            int top = 0;
            if (!upper || !compare_measurements(m, actual, upper, &top)) return MAP_UNKNOWN;
            return order >= 0 && top <= 0 ? MAP_COMPATIBLE : MAP_INCOMPATIBLE;
        }
        return MAP_UNKNOWN;
    }
    if (!strcmp(operator, "eq")) {
        if (yyjson_get_type(actual) != yyjson_get_type(expected)) return MAP_UNKNOWN;
        return meq(actual, expected) ? MAP_COMPATIBLE : MAP_INCOMPATIBLE;
    }
    return MAP_UNKNOWN; /* No lexical ordering of untyped strings is a numeric comparison. */
}
static yyjson_val *selected_quantity(Map *m, yyjson_val *material) {
    if (m->source_trace) return msource_quantity(m, material);
    yyjson_val *selected = NULL;
    for (size_t i = 0; i < m->count && mstep(m); i++) {
        MapRecord *r = &m->records[i];
        if (strcmp(r->kind, "QuantitySelection") || !meq(mf(r->value, "material_use_id"), mf(material, "id"))) continue;
        if (selected && !meq(selected, r->value)) { (void)mfail(m, BC_INVALID_INPUT, "MAPPING_QUANTITY_AMBIGUOUS", "QuantitySelection", "Only one effective exact quantity selection is allowed for a material"); return NULL; }
        selected = mresolve(m, "QuantitySelection", mf(r->value, "id"));
    }
    return mresolve(m, "QuantityObservation", selected ? mf(selected, "quantity_observation_id") : mf(material, "quantity_observation_id"));
}
static bool scope(Map *m, yyjson_val *rule, yyjson_val *material, bool *known) {
    yyjson_val *kind = mf(rule, "scope"), *id = mf(rule, "scope_id"); *known = true;
    if (mis(kind, "material_use_override")) return meq(id, mf(material, "id"));
    if (mis(kind, "project")) return meq(id, mf(m->sources->project_revision, "project_id"));
    if (mis(kind, "workspace") || mis(kind, "confirmed_general") || mis(kind, "search_candidate")) return meq(id, mf(m->sources->project_revision, "workspace_id"));
    *known = false; return false; /* No external identity provenance binding is represented by the closed base records. */
}
static MapTruth predicate(Map *m, yyjson_val *test, yyjson_val *material, yyjson_val *quantity) {
    yyjson_val *actual = NULL, *field = mf(test, "field");
    if (mis(field, "unit_dimension")) actual = mf(mf(quantity, "unit"), "dimension");
    else if (mis(field, "application_id")) actual = mf(material, "application_requirements_revision_id");
    else if (mis(field, "ifc_class") && mf(material, "element_revision_id")) actual = mf(mresolve(m, "ElementRevision", mf(material, "element_revision_id")), "ifc_class");
    /* Material names/classification/technical properties and external plant/product
     * IDs are not properties of the closed MaterialUse/ElementRevision records.
     * Neither source text nor target product metadata is guessed as that fact. */
    return compare(m, ms(mf(test, "operator")), actual, mf(test, "value"), NULL);
}
static yyjson_val *property(Map *m, yyjson_val *product, yyjson_val *requirement, bool *ambiguous) {
    yyjson_val *found = NULL, *rows = mf(product, "properties"); *ambiguous = false;
    for (size_t i = 0; i < yyjson_arr_size(rows) && mstep(m); i++) {
        yyjson_val *candidate = yyjson_arr_get(rows, i);
        if (!meq(mf(candidate, "property_id"), mf(requirement, "property_id")) || !meq(mf(candidate, "property_namespace"), mf(requirement, "property_namespace")) || !meq(mf(candidate, "property_revision"), mf(requirement, "property_revision"))) continue;
        if (found && (!meq(found, candidate) || bc_categorical_order_required(requirement))) *ambiguous = true;
        found = candidate;
    }
    return found;
}
static bool test_method(yyjson_val *required, yyjson_val *actual) {
    if (!required) return true;
    if (!meq(mf(required, "kind"), mf(actual, "kind"))) return false;
    if (mis(mf(required, "kind"), "not_applicable")) return true;
    return meq(mf(required, "namespace"), mf(actual, "namespace")) && meq(mf(required, "method_id"), mf(actual, "method_id")) && meq(mf(required, "revision"), mf(actual, "revision"));
}
static bool equal_conditions(Map *m, yyjson_val *required, yyjson_val *actual) {
    if (yyjson_arr_size(required) != yyjson_arr_size(actual)) return false;
    for (size_t i = 0; i < yyjson_arr_size(actual) && mstep(m); i++) {
        yyjson_val *condition = yyjson_arr_get(actual, i); bool found = false;
        for (size_t j = 0; j < yyjson_arr_size(required) && mstep(m); j++) {
            yyjson_val *context = yyjson_arr_get(required, j);
            if (meq(mf(condition, "property_id"), mf(context, "property_id")) && meq(mf(condition, "property_namespace"), mf(context, "property_namespace")) && meq(mf(condition, "property_revision"), mf(context, "property_revision")) && meq(mf(condition, "operator"), mf(context, "operator")) && meq(mf(condition, "value"), mf(context, "value"))) found = true;
        }
        if (!found || !evidence(m, mf(condition, "evidence_ids"))) return false;
    }
    for (size_t i = 0; i < yyjson_arr_size(required) && mstep(m); i++) {
        yyjson_val *context = yyjson_arr_get(required, i); bool found = false;
        for (size_t j = 0; j < yyjson_arr_size(actual) && mstep(m); j++) {
            yyjson_val *condition = yyjson_arr_get(actual, j);
            if (meq(mf(condition, "property_id"), mf(context, "property_id")) && meq(mf(condition, "property_namespace"), mf(context, "property_namespace")) && meq(mf(condition, "property_revision"), mf(context, "property_revision")) && meq(mf(condition, "operator"), mf(context, "operator")) && meq(mf(condition, "value"), mf(context, "value"))) found = true;
        }
        if (!found || !evidence(m, mf(context, "evidence_ids"))) return false;
    }
    return m->status == BC_OK;
}
static void requirement(Map *m, MapEvaluation *e, yyjson_val *requirement) {
    bool ambiguous = false; yyjson_val *p = property(m, e->product, requirement, &ambiguous);
    MapTruth truth = MAP_UNKNOWN; const char *reason = "Točna lastnost, imenski prostor in revizija niso nedvoumno deklarirani.";
    char ordinal_reason[768];
    if (p && !ambiguous) {
        if (!test_method(mf(requirement, "required_test_method"), mf(p, "test_method"))) reason = "Zahtevana preizkusna metoda in njena revizija se ne ujemata.";
        else if (!equal_conditions(m, mf(requirement, "reference_conditions"), mf(p, "reference_conditions"))) reason = "Referenčni pogoji niso enakovredno dokazani; skaliranje ni bilo uporabljeno.";
        else if (yyjson_arr_size(mf(mf(p, "applicability"), "conditions")) && !equal_conditions(m, mf(requirement, "reference_conditions"), mf(mf(p, "applicability"), "conditions"))) reason = "Pogoji uporabljivosti niso dokazani za navedeni kontekst.";
        else if (!evidence(m, mf(requirement, "evidence_ids")) || !evidence(m, mf(p, "evidence_ids")) ||
                 !evidence(m, mf(mf(p, "test_method"), "evidence_ids")) || !evidence(m, mf(mf(requirement, "required_test_method"), "evidence_ids"))) reason = "Lastnost ali zahteva še nima točnega sprejetega pregleda dokazil.";
        else {
            if (bc_categorical_order_required(requirement)) {
                BcCategoricalOrderResult result;
                m->status = bc_categorical_order_compare(&m->categorical, requirement, mf(p, "value"), &result, m->error);
                if (m->status == BC_OK && result.state == BC_CATEGORICAL_ORDERED) {
                    bool pass = mis(mf(requirement, "comparator"), "gte") ? result.order >= 0 : result.order <= 0;
                    truth = pass ? MAP_COMPATIBLE : MAP_INCOMPATIBLE;
                }
                if (m->status == BC_OK && result.rule) {
                    (void)snprintf(ordinal_reason, sizeof(ordinal_reason),
                        "Register %s, categorical_class_order_v1@%s, %s; profil %s/%s. %s",
                        ms(mf(result.rule,"rule_id")),ms(mf(result.rule,"strategy_revision")),
                        ms(mf(result.rule,"verification_status")),ms(mf(m->categorical.profile,"id")),
                        ms(mf(m->categorical.profile,"content_hash")),
                        truth == MAP_COMPATIBLE ? "Razred izpolni registrirani vrstni red." :
                        truth == MAP_INCOMPATIBLE ? "Razred ne izpolni registriranega vrstnega reda." :
                        "Razred, preverjenost ali primerjalnik ni razrešen; ni leksikalne ali številčne pretvorbe.");
                    reason = ordinal_reason;
                } else reason = "Točen različeni register kategoričnih razredov manjka; primerjava ostane unknown.";
            } else {
                truth = compare(m, ms(mf(requirement, "comparator")), mf(p, "value"), mf(requirement, "expected"), mf(requirement, "upper_bound"));
                reason = truth == MAP_COMPATIBLE ? "Deklarirana lastnost izpolnjuje točno zahtevo pri navedenih enotah, metodi in pogojih." : truth == MAP_INCOMPATIBLE ? "Deklarirana lastnost ne izpolnjuje točne aplikacijske zahteve." : "Primerjave ni mogoče dokazati brez dodatne osnove ali natančne pretvorbe.";
            }
        }
    }
    condition(m, e, ms(mf(requirement, "requirement_id")), truth, reason, mf(requirement, "evidence_ids"), mf(p, "evidence_ids"));
    yyjson_mut_val *row = yyjson_mut_arr_get(e->conditions, yyjson_mut_arr_size(e->conditions) - 1);
    yyjson_mut_val *ids = yyjson_mut_obj_get(row, "evidence_ids");
    mcollect_evidence(m, ids, mf(requirement, "reference_conditions"), 0);
    mcollect_evidence(m, ids, mf(requirement, "required_test_method"), 0);
    mcollect_evidence(m, ids, mf(p, "reference_conditions"), 0);
    mcollect_evidence(m, ids, mf(p, "test_method"), 0);
    mcollect_evidence(m, ids, mf(p, "applicability"), 0);
}
static void requirements(Map *m, MapEvaluation *e, yyjson_val *set) {
    yyjson_val *rows = mf(set, "requirements");
    for (size_t i = 0; i < yyjson_arr_size(rows) && mstep(m); i++) {
        yyjson_val *r = yyjson_arr_get(rows, i);
        for (size_t j = 0; j < i && mstep(m); j++) if (meq(mf(r, "requirement_id"), mf(yyjson_arr_get(rows, j), "requirement_id"))) { (void)mfail(m, BC_INVALID_INPUT, "MAPPING_REQUIREMENT_AMBIGUOUS", "requirements", "Requirement identities must be unique within an exact set"); return; }
        requirement(m, e, r);
    }
}
static yyjson_val *module(Map *m, yyjson_val *registry, yyjson_val *id) {
    yyjson_val *rows = mf(registry, "modules"), *found = NULL;
    for (size_t i = 0; i < yyjson_arr_size(rows) && mstep(m); i++) if (meq(mf(yyjson_arr_get(rows, i), "module_id"), id)) {
        if (found && !meq(found, yyjson_arr_get(rows, i))) { (void)mfail(m, BC_INVALID_INPUT, "MAPPING_MODULE_AMBIGUOUS", "covered_module_ids", "Module identity is ambiguous"); return NULL; }
        found = yyjson_arr_get(rows, i);
    }
    if (!found && m->status == BC_OK) (void)mfail(m, BC_INVALID_INPUT, "MAPPING_MODULE_UNRESOLVED", "covered_module_ids", "Impact coverage must resolve through its exact module registry");
    return found;
}
static bool overlap(Map *m, yyjson_val *a, yyjson_val *b, yyjson_val *registry) {
    yyjson_val *left = mf(a, "covered_module_ids"), *right = mf(b, "covered_module_ids");
    for (size_t i = 0; i < yyjson_arr_size(left) && mstep(m); i++) {
        yyjson_val *atoms = mf(module(m, registry, yyjson_arr_get(left, i)), "atomic_module_ids");
        for (size_t j = 0; j < yyjson_arr_size(right) && mstep(m); j++) {
            yyjson_val *other = mf(module(m, registry, yyjson_arr_get(right, j)), "atomic_module_ids");
            for (size_t k = 0; k < yyjson_arr_size(atoms) && mstep(m); k++) if (mcontains(other, yyjson_arr_get(atoms, k))) return true;
        }
    }
    return false;
}
static bool method_allowed(Map *m, yyjson_val *factor) {
    return mcontains(mf(m->sources->methodology_profile, "allowed_methods"), mf(factor, "method")) &&
        mcontains(mf(mf(m->sources->methodology_profile, "module_registry"), "methods"), mf(factor, "method")) &&
        mcontains(mf(m->sources->methodology_profile, "allowed_indicators"), mf(factor, "indicator_id"));
}
static bool basis(Map *m, yyjson_val *a, yyjson_val *b) {
    yyjson_val *au = unit(m, mf(a, "unit")), *bu = unit(m, mf(b, "unit"));
    yyjson_val *left = mf(a, "included_component_ids"), *right = mf(b, "included_component_ids");
    bool components = yyjson_arr_size(left) == yyjson_arr_size(right);
    for (size_t i = 0; components && i < yyjson_arr_size(left) && mstep(m); i++) components = mcontains(right, yyjson_arr_get(left, i));
    return au && bu && meq(mf(au, "dimension"), mf(bu, "dimension")) && meq(mf(au, "si_unit_id"), mf(bu, "si_unit_id")) && meq(mf(a, "basis_kind"), mf(b, "basis_kind")) && meq(mf(a, "product_variant_id"), mf(b, "product_variant_id")) && components && mis(mf(a, "coverage_status"), "explicit") && mis(mf(b, "coverage_status"), "explicit") && equal_conditions(m, mf(a, "conditions"), mf(b, "conditions"));
}
static void impacts(Map *m, MapEvaluation *e,yyjson_val *quantity) {
    MapRecord *product = mrecord(m, "ProductRevision", ms(mf(e->product, "id")));
    bool same_semantics=product&&((!quantity&&!product->factor_quantity)||(quantity&&product->factor_quantity&&
        meq(mf(quantity,"unit"),mf(mf(e->product,"reference_basis"),"unit"))&&
        meq(mf(quantity,"method"),mf(product->factor_quantity,"method"))&&meq(mf(quantity,"quantity_semantics"),mf(product->factor_quantity,"quantity_semantics"))));
    if (product && product->factor_state&&same_semantics) {
        if(product->factor_semantics_required||!product->factor_semantics_compatible)condition(m,e,"mapping.factor_quantity_semantics",product->factor_semantics_compatible?MAP_COMPATIBLE:MAP_UNKNOWN,"Pomen količine mora imeti natančno dokazano vezavo v izbranem faktorju.",mf(quantity,"evidence_ids"),NULL);
        condition(m, e, "mapping.factor", product->factor_state > 0 ? MAP_COMPATIBLE : MAP_UNKNOWN,
            product->factor_state == -2 ? "Več pregledanih faktorjev prekriva isto metodo, kazalnik in module; izbira najnižjega vpliva ni dovoljena." : product->factor_state > 0 ? "Razrešen je pregledan faktor iste variante z dovoljeno metodo, kazalnikom, osnovo in veljavno deklaracijo ob pregledu." : "Pregledan faktor, deklaracija, metoda, kazalnik ali količinska osnova še niso nedvoumno razrešeni.", NULL, NULL);
        return;
    }
    bool *eligible = m->status == BC_OK ? bc_alloc(m->allocator, m->count ? m->count : 1) : NULL;
    if (!eligible && m->status == BC_OK) moom(m);
    if (eligible) memset(eligible, 0, m->count);
    size_t ready = 0; bool ambiguous = false,semantics_required=false,semantics_compatible=true;
    for (size_t i = 0; i < m->count && mstep(m); i++) {
        MapRecord *r = &m->records[i];
        if (strcmp(r->kind, "ImpactObservation") || !meq(mf(r->value, "product_variant_id"), mf(e->product, "product_variant_id"))) continue;
        yyjson_val *f = mresolve(m, "ImpactObservation", mf(r->value, "id"));
        if (!f || !method_allowed(m, f) || !mis(mf(mf(f, "status"), "review"), "accepted") || !mis(mf(f, "declaration_state"), "declared") || !mf(f, "value")) continue;
        yyjson_val *declaration = mresolve(m, "DeclarationRevision", mf(f, "declaration_revision_id"));
        yyjson_val *registry = mresolve(m, "ModuleRegistryRevision", mf(f, "module_registry_revision_id"));
        if (!declaration || !registry || !mcontains(mf(e->product, "declaration_revision_ids"), mf(declaration, "id")) || !mis(mf(declaration, "declaration_status"), "active") || !meq(mf(registry, "id"), mf(mf(m->sources->methodology_profile, "module_registry"), "id"))) continue;
        bool associated=false,selected=true;
        if(m->status==BC_OK)m->status=bc_epd_source_set_eligibility(m->allocator,m->schemas,m->metadata->epd_source_sets,declaration,e->product,f,&associated,&selected,m->error);
        if(m->status!=BC_OK||!selected)continue;
        const char *asof = m->metadata->checked_at ? m->metadata->checked_at : m->metadata->created_at;
        if (strlen(asof) < 10 || strlen(ms(mf(declaration, "valid_from"))) != 10 || strlen(ms(mf(declaration, "valid_until"))) != 10 || memcmp(asof, ms(mf(declaration, "valid_from")), 10) < 0 || memcmp(asof, ms(mf(declaration, "valid_until")), 10) > 0) continue;
        yyjson_val *numerator = unit(m, mf(f, "numerator_unit"));
        if (!numerator || !mis(mf(numerator, "dimension"), "climate_impact") ||
            !meq(mf(mf(f, "reference_basis"), "product_variant_id"), mf(f, "product_variant_id")) ||
            !meq(mf(mf(e->product, "reference_basis"), "product_variant_id"), mf(e->product, "product_variant_id")) ||
            !basis(m, mf(f, "reference_basis"), mf(e->product, "reference_basis")) ||
            !evidence(m, mf(mf(e->product, "reference_basis"), "evidence_ids")) ||
            !mreviewed(m, "ImpactObservation", f, "impact_observation", "impact_value") || !evidence(m, mf(declaration, "evidence_ids"))) continue;
        if(quantity){BcQuantityBasisResult path=quantity_path(m,quantity,e->material,e->product,mf(f,"reference_basis"));bool compatible=path.compatible;semantics_required=semantics_required||path.required;semantics_compatible=semantics_compatible&&compatible;bc_quantity_basis_result_free(&path);if(m->status!=BC_OK||!compatible)continue;}
        yyjson_val *coverage = mf(f, "covered_module_ids");
        for (size_t a = 0; a < yyjson_arr_size(coverage) && mstep(m); a++) {
            yyjson_val *atoms = mf(module(m, registry, yyjson_arr_get(coverage, a)), "atomic_module_ids");
            for (size_t b = 0; b < a && mstep(m); b++) {
                yyjson_val *other = mf(module(m, registry, yyjson_arr_get(coverage, b)), "atomic_module_ids");
                for (size_t c = 0; c < yyjson_arr_size(atoms) && mstep(m); c++)
                    if (mcontains(other, yyjson_arr_get(atoms, c))) ambiguous = true;
            }
        }
        for (size_t j = 0; j < i && mstep(m); j++) {
            MapRecord *prior = &m->records[j];
            if (eligible[j] && meq(mf(prior->value, "method"), mf(f, "method")) && meq(mf(prior->value, "indicator_id"), mf(f, "indicator_id")) && overlap(m, prior->value, f, registry)) ambiguous = true;
        }
        eligible[i] = true; ready++;
    }
    bc_free(m->allocator, eligible);
    if (ready) semantics_compatible = true;
    if(semantics_required||!semantics_compatible)condition(m,e,"mapping.factor_quantity_semantics",semantics_compatible?MAP_COMPATIBLE:MAP_UNKNOWN,"Pomen količine mora imeti natančno dokazano vezavo v izbranem faktorju.",mf(quantity,"evidence_ids"),NULL);
    if (product && m->status == BC_OK){product->factor_state = ambiguous ? -2 : ready&&semantics_compatible ? 1 : -1;product->factor_quantity=quantity;product->factor_semantics_required=semantics_required;product->factor_semantics_compatible=semantics_compatible;}
    condition(m, e, "mapping.factor", ready && !ambiguous&&semantics_compatible ? MAP_COMPATIBLE : MAP_UNKNOWN, ambiguous ? "Več pregledanih faktorjev prekriva isto metodo, kazalnik in module; izbira najnižjega vpliva ni dovoljena." : ready ? "Razrešen je pregledan faktor iste variante z dovoljeno metodo, kazalnikom, osnovo in veljavno deklaracijo ob pregledu." : "Pregledan faktor, deklaracija, metoda, kazalnik ali količinska osnova še niso nedvoumno razrešeni.", NULL, NULL);
}
void mevaluate(Map *m, yyjson_val *material, yyjson_val *rule, MapEvaluation *e) {
    *e = (MapEvaluation){.material = material, .rule = rule, .conditions = marr(m), .truth = MAP_COMPATIBLE, .potentially_matches = true};
    yyjson_val *product = mresolve(m, "ProductRevision", mf(rule, "target_product_revision")); e->product = product;
    yyjson_val *application = mresolve(m, "ApplicationRequirementSet", mf(material, "application_requirements_revision_id"));
    yyjson_val *rule_application = mresolve(m, "ApplicationRequirementSet", mf(rule, "application_requirements_revision"));
    yyjson_val *quantity = selected_quantity(m, material);
    if (!mis(mf(material, "inclusion"), "included"))
        condition(m, e, "mapping.inclusion", mis(mf(material, "inclusion"), "excluded") ? MAP_INCOMPATIBLE : MAP_UNKNOWN,
                  "Material mora imeti izrecno vključen fizični obseg; izključitev ali nerazrešen obseg se ne spremeni s preslikavo.", NULL, NULL);
    BcStringView number = bc_json_number(mf(rule, "priority"));
    for (size_t i = 0; i < number.len; i++) e->priority = e->priority * 10u + (uint64_t)(number.data[i] - '0');
    bool known = false, selected = scope(m, rule, material, &known);
    condition(m, e, "mapping.scope", known ? (selected ? MAP_COMPATIBLE : MAP_INCOMPATIBLE) : MAP_UNKNOWN, selected ? "Pravilo velja za izrecno navedeni fizični, projektni ali delovni obseg." : known ? "Pravilo ne velja za pregledovani obseg." : "Zunanja identiteta nima pripete avtoritativne vezave v zaprtih zapisih.", NULL, NULL);
    if (known && !selected) e->potentially_matches = false;
    bool identity_candidate = midentity_candidate(m, rule);
    if (!mis(mf(rule, "review_state"), "accepted") && !identity_candidate) condition(m, e, "mapping.rule_review", MAP_UNKNOWN, "Pravilo še nima izrecno sprejetega stanja; kandidat ni potrjena povezava.", NULL, NULL);
    if (identity_candidate) condition(m, e, "mapping.library_identity", MAP_COMPATIBLE,
        "Kandidat uporablja točno izrecno identiteto iz pripete revizije kataloga in trenutna pregledana dokazila; potrditev je ločen ukaz.", mf(m->identity_property, "evidence_ids"), NULL);
    yyjson_val *tests = mf(rule, "conditions");
    for (size_t i = 0; i < yyjson_arr_size(tests) && mstep(m); i++) {
        char id[96]; (void)snprintf(id, sizeof(id), "mapping.predicate.%.16s.%zu", ms(mf(rule, "content_hash")), i);
        MapTruth truth = predicate(m, yyjson_arr_get(tests, i), material, quantity);
        condition(m, e, id, truth, truth == MAP_COMPATIBLE ? "Pripeti izvorni podatek izpolnjuje točen pogoj pravila." : truth == MAP_INCOMPATIBLE ? "Pripeti izvorni podatek ne izpolnjuje pogoja pravila." : "Zahtevani izvorni podatek ni nedvoumno predstavljen; ime, enota ali cilj ga ne nadomestijo.", NULL, NULL);
        if (truth == MAP_INCOMPATIBLE) e->potentially_matches = false;
    }
    bool physical = quantity && (meq(mf(quantity, "subject_id"), mf(material, "id")) || (mf(material, "element_revision_id") && meq(mf(quantity, "subject_id"), mf(material, "element_revision_id"))));
    bool known_quantity = quantity && mis(mf(quantity, "value_state"), "known") && mf(quantity, "unit") && mf(quantity, "value");
    int quantity_order = 0;
    if (known_quantity && m->status == BC_OK)
        m->status = bc_decimal_compare_numbers(bc_json_string(mf(quantity, "value")), (BcStringView){"0", 1}, &quantity_order, m->error);
    bool quantity_reviewed = known_quantity && quantity_order >= 0 && mis(mf(mf(quantity, "status"), "review"), "accepted") && mreviewed(m, "QuantityObservation", quantity, "quantity_observation", "quantity_value");
    condition(m, e, "mapping.quantity", physical && quantity_reviewed ? MAP_COMPATIBLE : MAP_UNKNOWN, physical && quantity_reviewed ? "Točna znana količina istega fizičnega materiala ima veljavno potrdilo pregleda." : "Znana količina istega fizičnega materiala in njeno točno potrdilo še nista razrešena.", mf(quantity, "evidence_ids"), NULL);
    if (known_quantity && product) {
        BcQuantityBasisResult path=quantity_path(m,quantity,material,product,mf(product,"reference_basis"));
        if(path.required||!path.compatible)condition(m,e,"mapping.quantity_semantics",path.compatible?MAP_COMPATIBLE:MAP_UNKNOWN,"Pomen izvorne količine in izhodne osnove mora biti izrecno vezan na točen produkt in fizični obseg.",mf(quantity,"evidence_ids"),mf(mf(product,"reference_basis"),"evidence_ids"));
        condition(m, e, "mapping.quantity_basis", path.compatible ? MAP_COMPATIBLE : MAP_UNKNOWN,
            path.compatible ? "Količina ima isto pripeto osnovo ali izbrano dokazano pretvorbo iz pregledanih lastnosti točnega produkta." : "Med količino in deklarirano osnovo ni izrecno dokazljive pretvorbene poti; gostota, debelina ali masa nista ugibani.", mf(quantity,"evidence_ids"), mf(mf(product,"reference_basis"),"evidence_ids"));
        if(path.profile_marker[0])condition(m,e,path.profile_marker,path.compatible?MAP_COMPATIBLE:MAP_UNKNOWN,
            BC_QUANTITY_BASIS_MARKER_REASON,mf(quantity,"evidence_ids"),mf(mf(product,"reference_basis"),"evidence_ids"));
        bc_quantity_basis_result_free(&path);
    }
    if (product && application) requirements(m, e, application);
    if (product && rule_application && !meq(rule_application, application)) requirements(m, e, rule_application);
    bool ordinal_required = false, ordinal_rule_required = false;
    if (m->status == BC_OK)
        m->status = bc_categorical_order_requirements(&m->categorical, application, &ordinal_required, m->error);
    if (m->status == BC_OK)
        m->status = bc_categorical_order_requirements(&m->categorical, rule_application, &ordinal_rule_required, m->error);
    if (m->status == BC_OK && (ordinal_required || ordinal_rule_required)) {
        char marker[BC_CATEGORICAL_MARKER_BYTES];
        m->status = bc_categorical_order_marker(&m->categorical, marker, m->error);
        if (m->status == BC_OK)
            condition(m,e,marker,MAP_COMPATIBLE,"Kategorični register pripada točnemu profilu ID/SHA; vsak rezultat zahteve navaja njegovo pravilo, različico in preverjenost.",NULL,NULL);
    }
    if (product) impacts(m, e,quantity);
}
