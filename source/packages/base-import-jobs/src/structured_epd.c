#include "structured_epd.h"
#include "bc/decimal.h"
#include "internal.h"
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <libxml/xmlreader.h>
#include <stdio.h>
#include <string.h>

#define EPD_MAX_CELLS 512u
#define EPD_NS_P "http://lca.jrc.it/ILCD/Process"
#define EPD_NS_C "http://lca.jrc.it/ILCD/Common"
#define EPD_NS_E "http://www.iai.kit.edu/EPD/2013"

typedef struct {
    BcAllocator *allocator;
    BcSchemaRegistry *schemas;
    const char *workspace;
    const BcBaseImportMetadata *metadata;
    const BcBaseImportSource *source;
    const BcStructuredEpdContext *context;
    yyjson_mut_doc *doc;
    yyjson_mut_val *records, *issues, *evidence, *impacts;
    size_t cells;
} Normalizer;

static const char *text(yyjson_val *v) {
    return yyjson_is_str(v) && !memchr(yyjson_get_str(v), 0, yyjson_get_len(v)) ? yyjson_get_str(v) : "";
}
static bool same(yyjson_val *v, const char *s) {
    return s && !strcmp(text(v), s);
}
static bool has(yyjson_val *array, const char *s) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (same(v, s))
            return true;
    return false;
}
static yyjson_val *find(yyjson_val *array, const char *key, const char *s) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *v, *result = NULL;
    while ((v = yyjson_arr_iter_next(&it)))
        if (!strcmp(bi_text(v, key), s)) {
            if (result)
                return NULL;
            result = v;
        }
    return result;
}
static BcStatus issue(Normalizer *p, const char *code, const char *path, const char *message, BcError *e) {
    if (yyjson_mut_arr_size(p->issues) >= EPD_MAX_CELLS)
        return bi_error(e, BC_RESOURCE_LIMIT, "EPD_ISSUE_LIMIT");
    return bi_issue(
        p->doc, p->issues, code, "blocking", path, message,
        "Provide an exact-source reviewed catalog and explicit profile binding; inspect the original source.",
        e);
}
static BcStatus sealed(Normalizer *p, yyjson_val *v, const char *kind, BcError *e) {
    BcStatus status = bc_schema_validate(p->schemas, "base", kind, v, e);
    char hash[65];
    if (status == BC_OK)
        status = bc_canonical_digest(p->allocator, BC_CANONICAL_BASE, v, "record", hash, e);
    if (status == BC_OK &&
        (strcmp(hash, bi_text(v, "content_hash")) || strcmp(p->workspace, bi_text(v, "workspace_id"))))
        status = bi_error(e, BC_INVALID_INPUT, "EPD_CONTEXT_RECORD_BINDING");
    return status;
}
static yyjson_val *registry(Normalizer *p) {
    return yyjson_obj_get(p->context->profile, "module_registry");
}
static yyjson_val *unit(Normalizer *p, const char *id) {
    return find(yyjson_obj_get(registry(p), "units"), "unit_id", id);
}
static BcStatus context_valid(Normalizer *p, BcError *e) {
    const BcStructuredEpdContext *c = p->context;
    if (!c->source_artifact_id || strcmp(c->source_artifact_id, p->source->artifact_id) ||
        !c->source_sha256 || strcmp(c->source_sha256, p->source->artifact.sha256) || !c->source_identity ||
        !*c->source_identity || strlen(c->source_identity) > 200 || !c->source_version ||
        !*c->source_version || strlen(c->source_version) > 200 || !c->source_scenario ||
        !*c->source_scenario || strlen(c->source_scenario) > 200 || !c->representativeness ||
        !c->source_reference_unit || !yyjson_is_arr(c->bindings) || !yyjson_arr_size(c->bindings) ||
        yyjson_arr_size(c->bindings) > 128)
        return bi_error(e, BC_INVALID_INPUT, "EPD_NORMALIZATION_CONTEXT_INVALID");
    BcStatus status = sealed(p, c->profile, "MethodologyProfileRevision", e);
    if (status == BC_OK)
        status = sealed(p, registry(p), "ModuleRegistryRevision", e);
    if (status == BC_OK)
        status = sealed(p, c->product, "ProductRevision", e);
    if (status == BC_OK)
        status = sealed(p, c->declaration, "DeclarationRevision", e);
    yyjson_val *basis = yyjson_obj_get(c->product, "reference_basis"),
               *ref_unit = yyjson_obj_get(basis, "unit");
    yyjson_val *definition = unit(p, bi_text(ref_unit, "unit_id"));
    if (status == BC_OK &&
        (!has(yyjson_obj_get(c->product, "declaration_revision_ids"), bi_text(c->declaration, "id")) ||
         strcmp(bi_text(c->product, "product_variant_id"), bi_text(basis, "product_variant_id")) ||
         strcmp(bi_text(ref_unit, "registry_revision_id"), bi_text(registry(p), "id")) || !definition ||
         strcmp(bi_text(ref_unit, "dimension"), bi_text(definition, "dimension"))))
        status = bi_error(e, BC_INVALID_INPUT, "EPD_CATALOG_REFERENCE_BINDING");
    if (status != BC_OK)
        return status;
    yyjson_arr_iter modules = yyjson_arr_iter_with(yyjson_obj_get(registry(p), "modules"));
    yyjson_val *module;
    while ((module = yyjson_arr_iter_next(&modules))) {
        if (!find(yyjson_obj_get(registry(p), "modules"), "module_id", bi_text(module, "module_id")))
            return bi_error(e, BC_INVALID_INPUT, "EPD_PROFILE_ATOMIC_COVERAGE_INVALID");
        yyjson_arr_iter atoms = yyjson_arr_iter_with(yyjson_obj_get(module, "atomic_module_ids"));
        yyjson_val *atom;
        while ((atom = yyjson_arr_iter_next(&atoms))) {
            yyjson_val *atomic_definition =
                find(yyjson_obj_get(registry(p), "modules"), "module_id", text(atom));
            yyjson_val *coverage = yyjson_obj_get(atomic_definition, "atomic_module_ids");
            if (!atomic_definition || yyjson_arr_size(coverage) != 1 ||
                !same(yyjson_arr_get(coverage, 0), text(atom)))
                return bi_error(e, BC_INVALID_INPUT, "EPD_PROFILE_ATOMIC_COVERAGE_INVALID");
        }
    }
    yyjson_arr_iter it = yyjson_arr_iter_with(c->bindings);
    yyjson_val *b;
    while ((b = yyjson_arr_iter_next(&it))) {
        const char *fields[] = {"source_method",      "source_indicator", "source_unit",
                                "method_revision_id", "indicator_id",     "numerator_unit_id"};
        for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
            if (!*bi_text(b, fields[i]) || strlen(bi_text(b, fields[i])) > 200)
                return bi_error(e, BC_INVALID_INPUT, "EPD_PROFILE_BINDING_INVALID");
        yyjson_val *source_method_version = yyjson_obj_get(b, "source_method_version");
        if (!yyjson_is_str(source_method_version) || yyjson_get_len(source_method_version) > 200 ||
            memchr(yyjson_get_str(source_method_version), 0, yyjson_get_len(source_method_version)) ||
            yyjson_obj_size(b) != 8 || !yyjson_is_arr(yyjson_obj_get(b, "modules")) ||
            !yyjson_arr_size(yyjson_obj_get(b, "modules")) ||
            yyjson_arr_size(yyjson_obj_get(b, "modules")) > 64)
            return bi_error(e, BC_INVALID_INPUT, "EPD_PROFILE_BINDING_INVALID");
        const char *mid = bi_text(b, "method_revision_id");
        yyjson_val *method = find(yyjson_obj_get(c->profile, "allowed_methods"), "method_revision_id", mid);
        yyjson_val *registered = find(yyjson_obj_get(registry(p), "methods"), "method_revision_id", mid);
        char a[65], z[65];
        if (!method || !registered || !unit(p, bi_text(b, "numerator_unit_id")) ||
            !has(yyjson_obj_get(c->profile, "allowed_indicators"), bi_text(b, "indicator_id")))
            return bi_error(e, BC_INVALID_INPUT, "EPD_PROFILE_BINDING_NOT_ALLOWED");
        status = bc_canonical_digest(p->allocator, BC_CANONICAL_BASE, method, "record", a, e);
        if (status == BC_OK)
            status = bc_canonical_digest(p->allocator, BC_CANONICAL_BASE, registered, "record", z, e);
        if (status != BC_OK)
            return status;
        if (strcmp(a, z))
            return bi_error(e, BC_INVALID_INPUT, "EPD_PROFILE_METHOD_MISMATCH");
        if (!strncmp(bi_text(b, "indicator_id"), "GWP-", 4) &&
            strcmp(bi_text(unit(p, bi_text(b, "numerator_unit_id")), "dimension"), "climate_impact"))
            return bi_error(e, BC_INVALID_INPUT, "EPD_NUMERATOR_UNIT_INCOMPATIBLE");
        /* The bundled arithmetic profile is never a real LCIA alias. This
         * remains true even if a caller incorrectly proposes such a binding. */
        if (!strcmp(bi_text(method, "characterization_package"), "synthetic-arithmetic-only") &&
            strcmp(bi_text(b, "source_method"), "synthetic-gwp100 fixture-v1"))
            return bi_error(e, BC_INVALID_INPUT, "EPD_SYNTHETIC_PROFILE_MISMATCH");
        yyjson_arr_iter mi = yyjson_arr_iter_with(yyjson_obj_get(b, "modules"));
        yyjson_val *m;
        while ((m = yyjson_arr_iter_next(&mi)))
            if (yyjson_obj_size(m) != 2 || !*bi_text(m, "source_module") ||
                strlen(bi_text(m, "source_module")) > 40 ||
                !find(yyjson_obj_get(registry(p), "modules"), "module_id", bi_text(m, "target_module_id")))
                return bi_error(e, BC_INVALID_INPUT, "EPD_MODULE_BINDING_INVALID");
    }
    return BC_OK;
}
static bool base(Normalizer *p, yyjson_mut_doc *d, yyjson_mut_val *v, const char *id) {
    return bi_string(d, v, "id", id) && bi_string(d, v, "workspace_id", p->workspace) &&
           bi_string(d, v, "created_at", p->metadata->created_at) &&
           bi_string(d, v, "created_by", p->metadata->created_by);
}
static BcStatus append(Normalizer *p, yyjson_mut_doc *d, yyjson_mut_val *v, const char *kind,
                       yyjson_mut_val *array, BcError *e) {
    BcJson frozen = {0};
    BcStatus status = bi_seal(p->allocator, d, v, "content_hash", "record", &frozen, e);
    if (status == BC_OK)
        status = bc_schema_validate(p->schemas, "base", kind, yyjson_doc_get_root(frozen.doc), e);
    if (status == BC_OK &&
        !yyjson_mut_arr_append(array, yyjson_val_mut_copy(p->doc, yyjson_doc_get_root(frozen.doc))))
        status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    bc_json_free(&frozen);
    return status;
}
static BcStatus evidence(Normalizer *p, const char *path, bool xml, const char *raw, char id[37],
                         BcError *e) {
    char name[1400];
    int n = snprintf(name, sizeof(name), "structured:%s:%s", p->source->artifact_id, path);
    if (n < 0 || (size_t)n >= sizeof(name) || strlen(raw) > 65536)
        return bi_error(e, BC_RESOURCE_LIMIT, "EPD_LOCATOR_LIMIT");
    BcStatus status = bi_uuid(p->metadata->import_id, name, id, e);
    yyjson_mut_doc *d = bi_doc(p->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *locator = d ? yyjson_mut_obj(d) : NULL;
    bool ok =
        v && locator && base(p, d, v, id) && bi_string(d, v, "source_document_id", p->source->artifact_id) &&
        bi_string(d, v, "source_content_hash", p->source->artifact.sha256) &&
        bi_string(d, v, "source_text", raw) &&
        bi_string(
            d, v, "supported_claim",
            "Exact structured source cell. Candidate interpretation requires independent human review.") &&
        bi_string(d, locator, "kind", xml ? "xml" : "json") &&
        bi_string(d, locator, xml ? "xpath" : "pointer", path);
    if (xml) {
        yyjson_mut_val *ns = d ? yyjson_mut_obj(d) : NULL;
        ok = ok && ns && bi_string(d, ns, "p", EPD_NS_P) && bi_string(d, ns, "c", EPD_NS_C) &&
             bi_string(d, ns, "epd", EPD_NS_E) && yyjson_mut_obj_add_val(d, locator, "namespaces", ns);
    }
    ok = ok && yyjson_mut_obj_add_val(d, v, "locator", locator);
    if (status == BC_OK)
        status = ok ? append(p, d, v, "Evidence", p->evidence, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    return status;
}
static yyjson_val *binding(Normalizer *p, const char *method, const char *version, const char *indicator,
                           const char *u, const char *module, yyjson_val **target) {
    yyjson_arr_iter it = yyjson_arr_iter_with(p->context->bindings);
    yyjson_val *b, *result = NULL;
    *target = NULL;
    while ((b = yyjson_arr_iter_next(&it))) {
        if (strcmp(bi_text(b, "source_method"), method) ||
            strcmp(bi_text(b, "source_method_version"), version) ||
            strcmp(bi_text(b, "source_indicator"), indicator) || strcmp(bi_text(b, "source_unit"), u))
            continue;
        yyjson_arr_iter mi = yyjson_arr_iter_with(yyjson_obj_get(b, "modules"));
        yyjson_val *m;
        while ((m = yyjson_arr_iter_next(&mi))) {
            if (strcmp(bi_text(m, "source_module"), module))
                continue;
            if (result) {
                *target = NULL;
                return NULL;
            }
            result = b;
            *target =
                find(yyjson_obj_get(registry(p), "modules"), "module_id", bi_text(m, "target_module_id"));
        }
    }
    return result;
}
static BcStatus cell(Normalizer *p, const char *path, bool xml, const char *method, const char *version,
                     const char *indicator, const char *u, const char *module, const char *scenario,
                     BcStringView numeric, const char *raw, const char *evidence_text, bool not_declared,
                     BcError *e) {
    if (p->cells++ >= EPD_MAX_CELLS)
        return bi_error(e, BC_RESOURCE_LIMIT, "EPD_CELL_LIMIT");
    char eid[37];
    BcStatus status = evidence(p, path, xml, evidence_text, eid, e);
    yyjson_val *target = NULL, *b = binding(p, method, version, indicator, u, module, &target);
    if (status != BC_OK)
        return status;
    if (!b || !target)
        return issue(p, "EPD_CELL_BINDING_UNRESOLVED", path,
                     "Exact method, indicator, unit and module binding is missing or ambiguous; no factor "
                     "was inferred.",
                     e);
    BcString value = {0};
    if (!not_declared) {
        status = bc_decimal_normalize_number(p->allocator, numeric, &value, e);
        if (status == BC_OUT_OF_MEMORY)
            return status;
        if (status != BC_OK) {
            if (e)
                *e = (BcError){0};
            return issue(p, "EPD_CELL_VALUE_INVALID", path,
                         "Cell is not a bounded exact finite decimal. No zero or estimate was substituted.",
                         e);
        }
    }
    yyjson_val *allowed = find(yyjson_obj_get(p->context->profile, "allowed_methods"), "method_revision_id",
                               bi_text(b, "method_revision_id"));
    yyjson_val *ud = unit(p, bi_text(b, "numerator_unit_id"));
    const char *sid = scenario && *scenario ? scenario : p->context->source_scenario;
    for (size_t i = 0; i < yyjson_mut_arr_size(p->impacts); i++) {
        yyjson_mut_val *previous = yyjson_mut_arr_get(p->impacts, i);
        const char *pm = yyjson_mut_get_str(
            yyjson_mut_obj_get(yyjson_mut_obj_get(previous, "method"), "method_revision_id"));
        const char *pi = yyjson_mut_get_str(yyjson_mut_obj_get(previous, "indicator_id"));
        const char *ps = yyjson_mut_get_str(yyjson_mut_obj_get(previous, "source_scenario_id"));
        if (strcmp(pm, bi_text(b, "method_revision_id")) || strcmp(pi, bi_text(b, "indicator_id")) ||
            strcmp(ps, sid))
            continue;
        yyjson_mut_val *coverage = yyjson_mut_obj_get(previous, "covered_module_ids");
        for (size_t j = 0; j < yyjson_mut_arr_size(coverage); j++) {
            if (has(yyjson_obj_get(target, "atomic_module_ids"),
                    yyjson_mut_get_str(yyjson_mut_arr_get(coverage, j)))) {
                bc_string_free(&value);
                return issue(p, "EPD_CELL_COVERAGE_OVERLAP", path,
                             "Two cells overlap for the same method, indicator and source scenario. "
                             "Aggregate and atomic values were not summed or reconciled.",
                             e);
            }
        }
    }
    char name[1800], id[37];
    int n =
        snprintf(name, sizeof(name), "structured:%s:%s:%s:%s:%s", p->source->artifact_id, path,
                 bi_text(p->context->profile, "content_hash"), bi_text(p->context->product, "content_hash"),
                 bi_text(p->context->declaration, "content_hash"));
    status = n < 0 || (size_t)n >= sizeof(name) ? bi_error(e, BC_RESOURCE_LIMIT, "EPD_LOCATOR_LIMIT")
                                                : bi_uuid(p->metadata->import_id, name, id, e);
    yyjson_mut_doc *d = bi_doc(p->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *nu = d ? yyjson_mut_obj(d) : NULL,
                   *ev = d ? yyjson_mut_arr(d) : NULL, *ds = d ? yyjson_mut_obj(d) : NULL;
    bool ok =
        v && nu && ev && ds && base(p, d, v, id) &&
        bi_copy(d, v, "product_variant_id", yyjson_obj_get(p->context->product, "product_variant_id")) &&
        bi_copy(d, v, "declaration_revision_id", yyjson_obj_get(p->context->declaration, "id")) &&
        bi_copy(d, v, "method", allowed) && bi_string(d, v, "indicator_id", bi_text(b, "indicator_id")) &&
        bi_string(d, nu, "registry_revision_id", bi_text(registry(p), "id")) &&
        bi_string(d, nu, "unit_id", bi_text(ud, "unit_id")) &&
        bi_string(d, nu, "dimension", bi_text(ud, "dimension")) &&
        yyjson_mut_obj_add_val(d, v, "numerator_unit", nu) &&
        bi_string(d, v, "module_registry_revision_id", bi_text(registry(p), "id")) &&
        bi_copy(d, v, "covered_module_ids", yyjson_obj_get(target, "atomic_module_ids")) &&
        bi_string(d, v, "source_scenario_id", sid) &&
        bi_copy(d, v, "reference_basis", yyjson_obj_get(p->context->product, "reference_basis")) &&
        bi_string(d, v, "declaration_state", not_declared ? "not_declared" : "declared") &&
        bi_string(d, v, "raw_code", not_declared ? "null" : "") && yyjson_mut_arr_add_strcpy(d, ev, eid) &&
        yyjson_mut_obj_add_val(d, v, "evidence_ids", ev) &&
        bi_string(d, ds, "acquisition", "structured_import") && bi_string(d, ds, "review", "candidate") &&
        bi_string(d, ds, "representativeness", p->context->representativeness) &&
        yyjson_mut_obj_add_val(d, v, "status", ds);
    if (!not_declared)
        ok = ok && bi_string(d, v, "value", value.data) && bi_string(d, v, "raw_value", raw);
    if (status == BC_OK)
        status = ok ? append(p, d, v, "ImpactObservation", p->impacts, e)
                    : bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    bc_string_free(&value);
    return status;
}
static bool pointer_part(char *out, size_t cap, const char *s) {
    size_t at = 0;
    for (; *s; s++) {
        if (at + 3 > cap)
            return false;
        if (*s == '~' || *s == '/') {
            out[at++] = '~';
            out[at++] = *s == '~' ? '0' : '1';
        } else
            out[at++] = *s;
    }
    out[at] = 0;
    return true;
}
static BcStatus openepd(Normalizer *p, BcStringView bytes, BcError *e) {
    BcJson source = {0};
    BcStatus status = bc_json_parse(p->allocator, bytes.data, bytes.len, NULL, &source, e);
    if (status != BC_OK)
        return status;
    yyjson_val *root = yyjson_doc_get_root(source.doc), *declared = yyjson_obj_get(root, "declared_unit");
    BcString version = {0}, qty = {0};
    status = bc_decimal_normalize_number(p->allocator, bc_json_number(yyjson_obj_get(root, "version")),
                                         &version, e);
    if (status == BC_OK)
        status = bc_decimal_normalize_number(p->allocator, bc_json_number(yyjson_obj_get(declared, "qty")),
                                             &qty, e);
    bool identity =
        status == BC_OK && yyjson_is_raw(yyjson_obj_get(root, "version")) &&
        yyjson_is_raw(yyjson_obj_get(declared, "qty")) && !strcmp(bi_text(root, "doctype"), "openEPD") &&
        !strcmp(bi_text(root, "openepd_version"), "0.1") &&
        !strcmp(bi_text(root, "id"), p->context->source_identity) &&
        !strcmp(version.data, p->context->source_version) &&
        !strcmp(bi_text(root, "product_name"), bi_text(p->context->product, "name")) &&
        !strcmp(bi_text(root, "program_operator_doc_id"),
                bi_text(p->context->declaration, "program_document_id")) &&
        !strcmp(bi_text(yyjson_obj_get(root, "program_operator"), "website"),
                bi_text(p->context->declaration, "program_operator_namespace")) &&
        !strcmp(bi_text(declared, "unit"), p->context->source_reference_unit) &&
        !strcmp(qty.data, bi_text(yyjson_obj_get(p->context->product, "reference_basis"), "quantity"));
    bc_string_free(&version);
    bc_string_free(&qty);
    if (status != BC_OK && status != BC_OUT_OF_MEMORY) {
        if (e)
            *e = (BcError){0};
        status = BC_OK;
    }
    if (status == BC_OK && !identity)
        status = issue(p, "EPD_SOURCE_CATALOG_MISMATCH", "/",
                       "Source identity, revision, declaration namespace, variant label or reference basis "
                       "differs from reviewed exact-source context.",
                       e);
    yyjson_val *impacts = yyjson_obj_get(root, "impacts");
    if (status == BC_OK && identity && !yyjson_is_obj(impacts))
        status = issue(p, "EPD_IMPACTS_MISSING", "/impacts",
                       "Source has no structured impact object; no observations were fabricated.", e);
    yyjson_obj_iter mi = yyjson_obj_iter_with(impacts);
    yyjson_val *mk;
    while (identity && status == BC_OK && (mk = yyjson_obj_iter_next(&mi))) {
        yyjson_val *mv = yyjson_obj_iter_get_val(mk);
        if (!yyjson_is_obj(mv)) {
            status = issue(p, "EPD_IMPACT_SET_INVALID", "/impacts",
                           "Method entries require explicit indicator objects; no value was inferred from "
                           "another shape.",
                           e);
            continue;
        }
        yyjson_obj_iter ii = yyjson_obj_iter_with(mv);
        yyjson_val *ik;
        while (status == BC_OK && (ik = yyjson_obj_iter_next(&ii))) {
            yyjson_val *iv = yyjson_obj_iter_get_val(ik);
            if (!yyjson_is_obj(iv)) {
                status = issue(p, "EPD_IMPACT_SET_INVALID", "/impacts",
                               "Indicator entries require explicit module objects; no value was inferred "
                               "from another shape.",
                               e);
                continue;
            }
            yyjson_obj_iter si = yyjson_obj_iter_with(iv);
            yyjson_val *sk;
            while (status == BC_OK && (sk = yyjson_obj_iter_next(&si))) {
                yyjson_val *sv = yyjson_obj_iter_get_val(sk);
                char method[420], ind[420], module[420], path[1400];
                if (!pointer_part(method, sizeof(method), text(mk)) ||
                    !pointer_part(ind, sizeof(ind), text(ik)) ||
                    !pointer_part(module, sizeof(module), text(sk))) {
                    status = bi_error(e, BC_RESOURCE_LIMIT, "EPD_LOCATOR_LIMIT");
                    break;
                }
                int n = snprintf(path, sizeof(path), "/impacts/%s/%s/%s", method, ind, module);
                if (n < 0 || (size_t)n >= sizeof(path)) {
                    status = bi_error(e, BC_RESOURCE_LIMIT, "EPD_LOCATOR_LIMIT");
                    break;
                }
                /* Time spans and scenario arrays carry additional semantics;
                 * they cannot be treated as numeric module measurements. */
                if (!strcmp(text(sk), "C_scenarios") && yyjson_is_arr(sv) && !yyjson_arr_size(sv))
                    continue;
                if (strstr(text(sk), "_years") || !strcmp(text(sk), "C_scenarios")) {
                    status = issue(p, "EPD_SCOPE_CONTEXT_REQUIRES_REVIEW", path,
                                   "Time-span or scenario-set semantics require an explicit reviewed "
                                   "normalization; they were not flattened.",
                                   e);
                    continue;
                }
                BcString raw = {0};
                status = bi_bytes(p->allocator, sv, 65536, &raw, e);
                if (status == BC_OK) {
                    bool missing = yyjson_is_null(sv);
                    const char *u = missing ? NULL : bi_text(sv, "unit");
                    /* Explicit null has no unit; its unique profile binding
                     * must still identify a unit. Ambiguity remains blocking. */
                    if (missing) {
                        yyjson_arr_iter bi = yyjson_arr_iter_with(p->context->bindings);
                        yyjson_val *b;
                        size_t matches = 0;
                        while ((b = yyjson_arr_iter_next(&bi)))
                            if (!strcmp(bi_text(b, "source_method"), text(mk)) &&
                                !strcmp(bi_text(b, "source_method_version"), "") &&
                                !strcmp(bi_text(b, "source_indicator"), text(ik))) {
                                u = bi_text(b, "source_unit");
                                matches++;
                            }
                        if (matches != 1)
                            u = "";
                    }
                    BcStringView number = bc_json_number(yyjson_obj_get(sv, "mean"));
                    if (!missing && (!yyjson_is_obj(sv) || yyjson_is_str(yyjson_obj_get(sv, "mean")) ||
                                     !number.len || !*u))
                        status = issue(p, "EPD_CELL_SHAPE_INVALID", path,
                                       "A declared cell requires a numeric mean and explicit unit. Strings, "
                                       "ranges and missing values are not guessed.",
                                       e);
                    else {
                        BcString raw_number = {0};
                        if (!missing)
                            status = bi_bytes(p->allocator, yyjson_obj_get(sv, "mean"), 2048, &raw_number, e);
                        if (status == BC_OK) {
                            status = cell(p, path, false, text(mk), "", text(ik), u, text(sk), NULL, number,
                                          missing ? "null" : raw_number.data, raw.data, missing, e);
                        }
                        bc_string_free(&raw_number);
                    }
                }
                bc_string_free(&raw);
            }
        }
    }
    if (status == BC_OK && identity && !p->cells)
        status = issue(
            p, "EPD_IMPACTS_MISSING", "/impacts",
            "No supported numeric or explicitly null cells were found; no observations were fabricated.", e);
    bc_json_free(&source);
    return status;
}
static bool node(xmlNode *n, const char *name, const char *ns) {
    return n && n->type == XML_ELEMENT_NODE && n->ns && n->ns->href && !xmlStrcmp(n->name, BAD_CAST name) &&
           !xmlStrcmp(n->ns->href, BAD_CAST ns);
}
static xmlNode *child(xmlNode *parent, const char *name, const char *ns) {
    xmlNode *result = NULL;
    for (xmlNode *n = parent ? parent->children : NULL; n; n = n->next)
        if (node(n, name, ns)) {
            if (result)
                return NULL;
            result = n;
        }
    return result;
}
static bool xml_string(xmlNode *n, char *out, size_t cap) {
    for (xmlNode *child_node = n ? n->children : NULL; child_node; child_node = child_node->next) {
        if (child_node->type == XML_ELEMENT_NODE) {
            if (cap)
                out[0] = 0;
            return false;
        }
    }
    xmlChar *s = n ? xmlNodeGetContent(n) : NULL;
    size_t len = s ? strlen((char *)s) : 0;
    bool valid = s && len < cap;
    if (valid)
        memcpy(out, s, len + 1);
    else if (cap)
        out[0] = 0;
    xmlFree(s);
    return valid;
}
static bool attr(xmlNode *n, const char *name, const char *ns, char *out, size_t cap) {
    xmlChar *s =
        n ? (ns ? xmlGetNsProp(n, BAD_CAST name, BAD_CAST ns) : xmlGetNoNsProp(n, BAD_CAST name)) : NULL;
    size_t len = s ? strlen((char *)s) : 0;
    bool valid = s && len < cap;
    if (valid)
        memcpy(out, s, len + 1);
    else if (cap)
        out[0] = 0;
    xmlFree(s);
    return valid;
}
static BcStatus xml_preflight(BcStringView bytes, BcError *e) {
    if (memchr(bytes.data, 0, bytes.len))
        return bi_error(e, BC_INVALID_INPUT, "EPD_XML_ENCODING_UNSUPPORTED");
    xmlTextReader *r = xmlReaderForMemory(bytes.data, (int)bytes.len, NULL, NULL,
                                          XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (!r)
        return bi_error(e, BC_INVALID_INPUT, "EPD_XML_INVALID");
    (void)xmlTextReaderSetParserProp(r, XML_PARSER_LOADDTD, 0);
    (void)xmlTextReaderSetParserProp(r, XML_PARSER_SUBST_ENTITIES, 0);
    BcStatus status = BC_OK;
    size_t nodes = 0;
    int result;
    while ((result = xmlTextReaderRead(r)) == 1) {
        int type = xmlTextReaderNodeType(r);
        if (type == XML_READER_TYPE_DOCUMENT_TYPE || type == XML_READER_TYPE_ENTITY ||
            type == XML_READER_TYPE_ENTITY_REFERENCE) {
            status = bi_error(e, BC_INVALID_INPUT, "EPD_XML_DTD_ENTITY_FORBIDDEN");
            break;
        }
        if (++nodes > 100000 || xmlTextReaderDepth(r) > 64 || xmlTextReaderAttributeCount(r) > 64) {
            status = bi_error(e, BC_RESOURCE_LIMIT, "EPD_XML_STRUCTURE_LIMIT");
            break;
        }
    }
    if (status == BC_OK && result < 0)
        status = bi_error(e, BC_INVALID_INPUT, "EPD_XML_INVALID");
    xmlFreeTextReader(r);
    return status;
}
static BcStatus ilcd(Normalizer *p, BcStringView bytes, BcError *e) {
    BcStatus status = xml_preflight(bytes, e);
    if (status != BC_OK)
        return status;
    xmlDoc *d = xmlReadMemory(bytes.data, (int)bytes.len, NULL, NULL,
                              XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (!d)
        return bi_error(e, BC_INVALID_INPUT, "EPD_XML_INVALID");
    xmlNode *root = xmlDocGetRootElement(d), *info = child(root, "processInformation", EPD_NS_P),
            *identity = child(info, "dataSetInformation", EPD_NS_P),
            *admin = child(root, "administrativeInformation", EPD_NS_P),
            *owner = child(admin, "publicationAndOwnership", EPD_NS_P);
    char id[201] = {0}, version[201] = {0}, format[20] = {0}, reference[80] = {0};
    bool valid = node(root, "processDataSet", EPD_NS_P) &&
                 attr(root, "version", NULL, format, sizeof(format)) && !strcmp(format, "1.1") &&
                 xml_string(child(identity, "UUID", EPD_NS_C), id, sizeof(id)) &&
                 !strcmp(id, p->context->source_identity) &&
                 xml_string(child(owner, "dataSetVersion", EPD_NS_C), version, sizeof(version)) &&
                 !strcmp(version, p->context->source_version) &&
                 xml_string(child(child(info, "quantitativeReference", EPD_NS_P), "referenceToReferenceFlow",
                                  EPD_NS_P),
                            reference, sizeof(reference));
    xmlNode *exchanges = child(root, "exchanges", EPD_NS_P), *flow = NULL;
    size_t refs = 0;
    for (xmlNode *n = exchanges ? exchanges->children : NULL; n; n = n->next) {
        char internal[80];
        if (node(n, "exchange", EPD_NS_P) && attr(n, "dataSetInternalID", NULL, internal, sizeof(internal)) &&
            !strcmp(internal, reference)) {
            flow = n;
            refs++;
        }
    }
    xmlNode *flow_ref = child(flow, "referenceToFlowDataSet", EPD_NS_P);
    char flowid[201] = {0}, flowversion[201] = {0}, amount[2049] = {0};
    BcString normalized = {0};
    valid = valid && refs == 1 && p->context->reference_flow_id && p->context->reference_flow_version &&
            attr(flow_ref, "refObjectId", NULL, flowid, sizeof(flowid)) &&
            attr(flow_ref, "version", NULL, flowversion, sizeof(flowversion)) &&
            !strcmp(flowid, p->context->reference_flow_id) &&
            !strcmp(flowversion, p->context->reference_flow_version) &&
            xml_string(child(flow, "meanAmount", EPD_NS_P), amount, sizeof(amount));
    if (valid)
        status =
            bc_decimal_normalize_number(p->allocator, (BcStringView){amount, strlen(amount)}, &normalized, e);
    if (status == BC_OK && valid)
        valid = !strcmp(normalized.data,
                        bi_text(yyjson_obj_get(p->context->product, "reference_basis"), "quantity"));
    bc_string_free(&normalized);
    if (status != BC_OK && status != BC_OUT_OF_MEMORY) {
        if (e)
            *e = (BcError){0};
        status = BC_OK;
        valid = false;
    }
    if (status == BC_OK && !valid)
        status = issue(p, "EPD_SOURCE_CATALOG_MISMATCH", "/p:processDataSet",
                       "ILCD dataset identity/version or exact versioned reference-flow quantity differs "
                       "from reviewed source context.",
                       e);
    xmlNode *results = child(root, "LCIAResults", EPD_NS_P);
    size_t index = 0;
    for (xmlNode *n = results ? results->children : NULL; valid && status == BC_OK && n; n = n->next) {
        if (!node(n, "LCIAResult", EPD_NS_P))
            continue;
        index++;
        char method[201] = {0}, method_version[201] = {0}, u[201] = {0};
        xmlNode *mr = child(n, "referenceToLCIAMethodDataSet", EPD_NS_P),
                *other = child(n, "other", EPD_NS_C),
                *ug = child(other, "referenceToUnitGroupDataSet", EPD_NS_E);
        bool method_ok = attr(mr, "refObjectId", NULL, method, sizeof(method)) && bi_id(method) &&
                         attr(mr, "version", NULL, method_version, sizeof(method_version)) &&
                         *method_version && attr(ug, "refObjectId", NULL, u, sizeof(u)) && bi_id(u);
        size_t ai = 0;
        for (xmlNode *a = other ? other->children : NULL; status == BC_OK && a; a = a->next) {
            if (!node(a, "amount", EPD_NS_E))
                continue;
            ai++;
            char module[41] = {0}, scenario[201] = {0}, raw[2049] = {0}, path[256] = {0};
            int len = snprintf(path, sizeof(path),
                               "/p:processDataSet/p:LCIAResults/p:LCIAResult[%zu]/c:other/epd:amount[%zu]",
                               index, ai);
            bool cell_ok = len > 0 && (size_t)len < sizeof(path) &&
                           attr(a, "module", EPD_NS_E, module, sizeof(module)) && *module &&
                           xml_string(a, raw, sizeof(raw));
            (void)attr(a, "scenario", EPD_NS_E, scenario, sizeof(scenario));
            if (!method_ok || !cell_ok) {
                status = issue(p, "EPD_ILCD_REFERENCE_UNRESOLVED", path,
                               "LCIA UUID/version, UnitGroup UUID, module or exact amount is missing. "
                               "Display names and external URIs are not used as substitutes.",
                               e);
                continue;
            }
            BcStringView number = {raw, strlen(raw)};
            while (number.len && (number.data[0] == ' ' || number.data[0] == '\t' || number.data[0] == '\r' ||
                                  number.data[0] == '\n')) {
                number.data++;
                number.len--;
            }
            while (number.len && (number.data[number.len - 1] == ' ' || number.data[number.len - 1] == '\t' ||
                                  number.data[number.len - 1] == '\r' || number.data[number.len - 1] == '\n'))
                number.len--;
            status = cell(p, path, true, method, method_version, method, u, module, scenario, number, raw,
                          raw, false, e);
        }
    }
    if (status == BC_OK && valid && !p->cells)
        status = issue(p, "EPD_IMPACTS_MISSING", "/p:processDataSet/p:LCIAResults",
                       "No LCIA result cells were declared; no observations were fabricated.", e);
    xmlFreeDoc(d);
    return status;
}
BcStatus bc_structured_epd_normalize(BcAllocator *a, BcSchemaRegistry *schemas, const char *kind,
                                     const char *workspace, const BcBaseImportMetadata *m,
                                     const BcBaseImportSource *source, BcStringView bytes,
                                     const BcStructuredEpdContext *context, BcJson *records, BcJson *issues,
                                     BcError *e) {
    if (records)
        *records = (BcJson){0};
    if (issues)
        *issues = (BcJson){0};
    if (!a || !schemas || !kind || (strcmp(kind, "openepd") && strcmp(kind, "ilcd_epd")) ||
        !bi_id(workspace) || !m || !bi_id(m->import_id) || !m->created_at || !m->created_by || !source ||
        !bi_id(source->artifact_id) || !records || !issues || !bytes.data || !bytes.len ||
        bytes.len > BC_BASE_IMPORT_SOURCE_BYTES)
        return bi_error(e, BC_INVALID_INPUT, "EPD_NORMALIZE_ARGUMENT");
    char hash[65];
    BcStatus status = bc_sha256(bytes.data, bytes.len, hash, e);
    if (status == BC_OK &&
        (bytes.len != source->artifact.byte_length || strcmp(hash, source->artifact.sha256)))
        status = bi_error(e, BC_INVALID_INPUT, "SOURCE_HASH_MISMATCH");
    yyjson_mut_doc *d = bi_doc(a);
    yyjson_mut_val *r = d ? yyjson_mut_obj(d) : NULL, *list = d ? yyjson_mut_arr(d) : NULL,
                   *ev = d ? yyjson_mut_arr(d) : NULL, *im = d ? yyjson_mut_arr(d) : NULL;
    bool ok = r && list && ev && im && yyjson_mut_obj_add_val(d, r, "products", yyjson_mut_arr(d)) &&
              yyjson_mut_obj_add_val(d, r, "declarations", yyjson_mut_arr(d)) &&
              yyjson_mut_obj_add_val(d, r, "evidence", ev) && yyjson_mut_obj_add_val(d, r, "impacts", im);
    if (status == BC_OK && !ok)
        status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    Normalizer p = {a, schemas, workspace, m, source, context, d, r, list, ev, im, 0};
    if (status == BC_OK && !context)
        status = issue(&p, "EPD_PROFILE_BINDING_REQUIRED", "/files",
                       "Structured source is preserved, but exact-source reviewed catalog and profile "
                       "bindings are required before typed candidate normalization.",
                       e);
    else if (status == BC_OK) {
        status = context_valid(&p, e);
        if (status == BC_OK)
            status = !strcmp(kind, "openepd") ? openepd(&p, bytes, e) : ilcd(&p, bytes, e);
        if (status == BC_OK && yyjson_mut_arr_size(im)) {
            ok = yyjson_mut_arr_append(yyjson_mut_obj_get(r, "products"),
                                       yyjson_val_mut_copy(d, context->product)) &&
                 yyjson_mut_arr_append(yyjson_mut_obj_get(r, "declarations"),
                                       yyjson_val_mut_copy(d, context->declaration));
            if (!ok)
                status = bi_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        }
    }
    if (status == BC_OK)
        status = bi_freeze(a, d, r, BC_BASE_IMPORT_SOURCE_BYTES, records, e);
    if (status == BC_OK)
        status = bi_freeze(a, d, list, BC_BASE_IMPORT_RECORD_BYTES, issues, e);
    if (status != BC_OK) {
        bc_json_free(records);
        bc_json_free(issues);
    }
    yyjson_mut_doc_free(d);
    return status;
}
