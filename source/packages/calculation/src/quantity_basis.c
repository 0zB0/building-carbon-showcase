#include "bc/quantity_basis.h"
#include <string.h>
static bool is(yyjson_val *v,const char *key,const char *expected) {
    yyjson_val *value=yyjson_obj_get(v,key);
    return yyjson_is_str(value) && yyjson_get_len(value)==strlen(expected) && !memcmp(yyjson_get_str(value),expected,strlen(expected));
}
BcStatus bc_quantity_basis_semantics(yyjson_val *quantity,yyjson_val *basis,bool *required,bool *compatible,BcError *e) {
    if(required)*required=false;
    if(compatible)*compatible=false;
    if(!quantity || !basis || !required || !compatible)
        return bc_error(e,BC_INVALID_INPUT,"QUANTITY_BASIS_ARGUMENT","","Exact quantity and factor basis are required");
    static const char *meanings[]={"installed_net_side_area","installed_gross_side_area","installed_net_footprint_area",
        "installed_gross_footprint_area","installed_total_surface_area","installed_net_mass","installed_gross_mass",
        "layer_net_volume","constituent_net_volume","assembly_net_volume",
        "installed_dry_mass","installed_wet_mass","installed_gross_volume"};
    *required=is(quantity,"method","geometry") || is(quantity,"method","assembly_derivation");
    for(size_t i=0;i<sizeof(meanings)/sizeof(meanings[0]);i++)if(is(quantity,"quantity_semantics",meanings[i]))*required=true;
    yyjson_val *conditions=yyjson_obj_get(basis,"conditions"),*semantics=yyjson_obj_get(quantity,"quantity_semantics");
    if(!yyjson_is_arr(conditions) || !yyjson_is_str(semantics))
        return bc_error(e,BC_INVALID_INPUT,"QUANTITY_BASIS_CONDITION_INVALID","conditions","Basis conditions and exact quantity semantics are required");
    if(yyjson_arr_size(conditions)>4096)
        return bc_error(e,BC_RESOURCE_LIMIT,"QUANTITY_BASIS_CONDITION_LIMIT","conditions","Factor basis condition limit exceeded");
    size_t matches=0;bool matches_value=false;yyjson_arr_iter it=yyjson_arr_iter_with(conditions);yyjson_val *condition;
    while((condition=yyjson_arr_iter_next(&it))) {
        if(!is(condition,"property_namespace","urn:building-carbon:quantity-semantics") || !is(condition,"property_id","quantity_semantics"))continue;
        matches++;
        yyjson_val *value=yyjson_obj_get(condition,"value"),*evidence=yyjson_obj_get(condition,"evidence_ids");
        matches_value=is(condition,"property_revision","1") && is(condition,"operator","eq") &&
            yyjson_is_str(value) && yyjson_get_len(value)==yyjson_get_len(semantics) &&
            !memcmp(yyjson_get_str(value),yyjson_get_str(semantics),yyjson_get_len(value)) &&
            yyjson_is_arr(evidence) && yyjson_arr_size(evidence)>0;
    }
    *compatible=matches==1?matches_value:!matches && !*required;
    return BC_OK;
}

#include "bc/canonical.h"
#include "bc/decimal.h"
#include <stdio.h>

#define QB_NAMESPACE "urn:building-carbon:quantity-basis"
#define QB_LIMIT 4096u

typedef struct {
    const BcQuantityBasisContext *input;
    BcQuantityBasisResult *result;
    BcError *error;
    BcStatus status;
    yyjson_mut_doc *doc;
    yyjson_mut_val *conversions, *evidence;
    yyjson_val *route, *rule;
    const char *path, *source_meaning;
    char source_digest[65];
    char rule_digest[65];
} QuantityPath;
static yyjson_val *qf(yyjson_val *v, const char *key) { return yyjson_obj_get(v, key); }
static bool qe(yyjson_val *a, yyjson_val *b) { return a && b && bc_json_equal(a, b); }
static void *qmalloc(void *context, size_t size) { return bc_alloc(context, size); }
static void *qresize(void *context, void *p, size_t old, size_t size) { return bc_resize(context, p, old, size); }
static void qfree(void *context, void *p) { bc_free(context, p); }
static BcStatus qoom(QuantityPath *p) {
    if (p->status == BC_OK)
        p->status = bc_error(p->error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Quantity conversion allocation failed");
    return p->status;
}
static bool qstep(QuantityPath *p) {
    if (p->status == BC_OK && p->input->step)
        p->status = p->input->step(p->input->context, p->error);
    return p->status == BC_OK;
}
static bool qreject(QuantityPath *p, const char *code) {
    p->result->compatible = false;
    p->result->code = code;
    return false;
}
static yyjson_mut_val *qo(QuantityPath *p) {
    yyjson_mut_val *v = p->status == BC_OK ? yyjson_mut_obj(p->doc) : NULL;
    if (!v && p->status == BC_OK) (void)qoom(p);
    return v;
}
static yyjson_mut_val *qa(QuantityPath *p) {
    yyjson_mut_val *v = p->status == BC_OK ? yyjson_mut_arr(p->doc) : NULL;
    if (!v && p->status == BC_OK) (void)qoom(p);
    return v;
}
static yyjson_mut_val *qc(QuantityPath *p, yyjson_val *v) {
    yyjson_mut_val *out = p->status == BC_OK && v ? yyjson_val_mut_copy(p->doc, v) : NULL;
    if (!out && p->status == BC_OK) (void)qoom(p);
    return out;
}
static yyjson_mut_val *qs(QuantityPath *p, const char *s) {
    yyjson_mut_val *v = p->status == BC_OK && s ? yyjson_mut_strcpy(p->doc, s) : NULL;
    if (!v && p->status == BC_OK) (void)qoom(p);
    return v;
}
static void qp(QuantityPath *p, yyjson_mut_val *obj, const char *key, yyjson_mut_val *v) {
    if (p->status != BC_OK) return;
    yyjson_mut_val *k = yyjson_mut_strcpy(p->doc, key);
    if (!k || !v || !yyjson_mut_obj_add(obj, k, v)) (void)qoom(p);
}
static void qappend(QuantityPath *p, yyjson_mut_val *array, yyjson_mut_val *v) {
    if (p->status == BC_OK && (!v || !yyjson_mut_arr_append(array, v))) (void)qoom(p);
}
static yyjson_doc *qimmutable(QuantityPath *p, yyjson_mut_val *v) {
    if (p->status != BC_OK) return NULL;
    yyjson_alc allocator = {qmalloc, qresize, qfree, p->input->allocator};
    yyjson_doc *doc = yyjson_mut_val_imut_copy(v, &allocator);
    if (!doc) (void)qoom(p);
    return doc;
}
static bool qdigest(QuantityPath *p, yyjson_mut_val *v, const char *kind, char out[65]) {
    yyjson_doc *doc = qimmutable(p, v);
    if (doc && kind) p->status = bc_canonical_digest(p->input->allocator, BC_CANONICAL_BASE,
                                                   yyjson_doc_get_root(doc), kind, out, p->error);
    else if (doc) {
        BcString encoded={0};
        p->status=bc_canonical_encode(p->input->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(doc),NULL,&encoded,p->error);
        if(p->status==BC_OK)p->status=bc_sha256(encoded.data,encoded.len,out,p->error);
        bc_string_free(&encoded);
    }
    yyjson_doc_free(doc);
    return p->status == BC_OK;
}
static bool qpositive(QuantityPath *p, yyjson_val *v) {
    int order = 0;
    if (p->status != BC_OK || !yyjson_is_str(v)) return false;
    p->status = bc_decimal_compare_numbers(bc_json_string(v), (BcStringView){"0", 1}, &order, p->error);
    return p->status == BC_OK && order > 0;
}
static bool qevidence(QuantityPath *p, yyjson_val *ids) {
    if (!yyjson_is_arr(ids) || !yyjson_arr_size(ids) || yyjson_arr_size(ids) > QB_LIMIT)
        return qreject(p, "QUANTITY_CONVERSION_EVIDENCE_REQUIRED");
    bool accepted = false;
    if (p->input->evidence)
        p->status = p->input->evidence(p->input->context, ids, &accepted, p->error);
    if (p->status != BC_OK || !accepted) return qreject(p, "QUANTITY_CONVERSION_EVIDENCE_UNREVIEWED");
    yyjson_arr_iter it = yyjson_arr_iter_with(ids); yyjson_val *id;
    while ((id = yyjson_arr_iter_next(&it)) && qstep(p)) {
        if (!yyjson_is_str(id)) return qreject(p, "QUANTITY_CONVERSION_EVIDENCE_REQUIRED");
        bool found = false; yyjson_mut_arr_iter existing = yyjson_mut_arr_iter_with(p->evidence);
        yyjson_mut_val *old;
        while ((old = yyjson_mut_arr_iter_next(&existing))) {
            if (yyjson_mut_get_len(old) == yyjson_get_len(id) &&
                !memcmp(yyjson_mut_get_str(old), yyjson_get_str(id), yyjson_get_len(id))) found = true;
        }
        if (!found) qappend(p, p->evidence, qc(p, id));
    }
    return p->status == BC_OK;
}
static yyjson_val *qunit(QuantityPath *p, yyjson_val *ref) {
    if (!yyjson_is_obj(ref) || !qe(qf(ref, "registry_revision_id"), qf(p->input->registry, "id")))
        return NULL;
    yyjson_val *units = qf(p->input->registry, "units"), *found = NULL;
    if (yyjson_arr_size(units) > QB_LIMIT) { (void)qreject(p, "QUANTITY_CONVERSION_UNIT_LIMIT"); return NULL; }
    yyjson_arr_iter it = yyjson_arr_iter_with(units); yyjson_val *unit;
    while ((unit = yyjson_arr_iter_next(&it)) && qstep(p)) {
        if (!qe(qf(unit, "unit_id"), qf(ref, "unit_id"))) continue;
        if (found || !qe(qf(unit, "dimension"), qf(ref, "dimension"))) return NULL;
        found = unit;
    }
    return found && qpositive(p, qf(found, "scale_to_si")) ? found : NULL;
}
static yyjson_mut_val *qunit_ref(QuantityPath *p, const char *id, const char *dimension) {
    yyjson_mut_val *r = qo(p);
    qp(p, r, "registry_revision_id", qc(p, qf(p->input->registry, "id")));
    qp(p, r, "unit_id", qs(p, id)); qp(p, r, "dimension", qs(p, dimension));
    return r;
}
static bool qcanonical_unit(QuantityPath *p, const char *id, const char *dimension) {
    yyjson_mut_val *ref = qunit_ref(p, id, dimension); yyjson_doc *doc = qimmutable(p, ref);
    yyjson_val *u = doc ? qunit(p, yyjson_doc_get_root(doc)) : NULL;
    bool okay = u && is(u, "si_unit_id", id) && is(u, "scale_to_si", "1");
    yyjson_doc_free(doc);
    return okay || qreject(p, "QUANTITY_CONVERSION_UNIT_UNAVAILABLE");
}
static yyjson_val *qproperty(QuantityPath *p, const char *id) {
    yyjson_val *properties = qf(p->input->product, "properties"), *found = NULL;
    if (yyjson_arr_size(properties) > QB_LIMIT) { (void)qreject(p, "QUANTITY_CONVERSION_PROPERTY_LIMIT"); return NULL; }
    yyjson_arr_iter it = yyjson_arr_iter_with(properties); yyjson_val *property;
    while ((property = yyjson_arr_iter_next(&it)) && qstep(p)) {
        if (!is(property, "property_namespace", QB_NAMESPACE) || !is(property, "property_id", id)) continue;
        if (found) { (void)qreject(p, "QUANTITY_CONVERSION_PROPERTY_AMBIGUOUS"); return NULL; }
        found = property;
    }
    if (!found) { (void)qreject(p, "QUANTITY_CONVERSION_PROPERTY_MISSING"); return NULL; }
    yyjson_val *test = qf(found, "test_method"), *app = qf(found, "applicability"), *scaling = qf(found, "scaling");
    if (!is(found, "property_revision", "1") || !is(scaling, "mode", "forbidden") ||
        !yyjson_is_arr(qf(scaling, "validity_conditions")) || yyjson_arr_size(qf(scaling, "validity_conditions")) ||
        !yyjson_is_arr(qf(app, "conditions")) || yyjson_arr_size(qf(app, "conditions")) ||
        !yyjson_is_obj(test) || !yyjson_get_len(qf(test, "kind")) ||
        (is(test, "kind", "not_applicable") && !yyjson_get_len(qf(test, "reason")))) {
        (void)qreject(p, "QUANTITY_CONVERSION_PROPERTY_UNRESOLVED"); return NULL;
    }
    return qevidence(p, qf(found, "evidence_ids")) ? found : NULL;
}
static bool qcondition_value(QuantityPath *p, yyjson_val *conditions, const char *key, const char *value) {
    size_t matches = 0; bool okay = false;
    yyjson_arr_iter it = yyjson_arr_iter_with(conditions); yyjson_val *c;
    while ((c = yyjson_arr_iter_next(&it)) && qstep(p)) {
        if (!is(c, "property_namespace", QB_NAMESPACE) || !is(c, "property_id", key)) continue;
        matches++;
        okay = is(c, "property_revision", "1") && is(c, "operator", "eq") && is(c, "value", value) &&
               qevidence(p, qf(c, "evidence_ids"));
    }
    return matches == 1 && okay;
}
static bool qconditions_for(QuantityPath *p, yyjson_val *property, const char *input, const char *output,
                         const char *input_unit, const char *output_unit, const char *basis, const char *net_gross) {
    yyjson_val *conditions = qf(property, "reference_conditions");
    bool okay = yyjson_is_arr(conditions) && yyjson_arr_size(conditions) == (basis ? 6u : 3u) &&
        qcondition_value(p, conditions, "input_quantity_semantics", input) &&
        qcondition_value(p, conditions, "output_quantity_semantics", output) &&
        qcondition_value(p, conditions, "net_gross", net_gross);
    if (okay && basis) okay = qcondition_value(p, conditions, "input_unit_id", input_unit) &&
        qcondition_value(p, conditions, "output_unit_id", output_unit) && qcondition_value(p, conditions, "basis", basis);
    return okay || qreject(p, "QUANTITY_CONVERSION_CONDITIONS_MISMATCH");
}
static bool qconditions(QuantityPath *p, yyjson_val *property, const char *input, const char *output,
                         const char *input_unit, const char *output_unit, const char *basis) {
    return qconditions_for(p, property, input, output, input_unit, output_unit, basis, "net");
}
static bool qmeaning(QuantityPath *p, yyjson_val *basis, const char *meaning) {
    yyjson_val *conditions = qf(basis, "conditions"); size_t matches = 0; bool okay = false;
    if (yyjson_arr_size(conditions) > QB_LIMIT) return qreject(p, "QUANTITY_BASIS_CONDITION_LIMIT");
    yyjson_arr_iter it = yyjson_arr_iter_with(conditions); yyjson_val *c;
    while ((c = yyjson_arr_iter_next(&it)) && qstep(p)) {
        if (!is(c, "property_namespace", "urn:building-carbon:quantity-semantics") || !is(c, "property_id", "quantity_semantics")) continue;
        matches++;
        okay = is(c, "property_revision", "1") && is(c, "operator", "eq") && is(c, "value", meaning) &&
               qevidence(p, qf(c, "evidence_ids"));
    }
    return (matches == 1 && okay) || qreject(p, "QUANTITY_CONVERSION_OUTPUT_SEMANTICS_MISMATCH");
}
static void qcondition(QuantityPath *p, yyjson_mut_val *conditions, const char *key, yyjson_mut_val *value) {
    yyjson_mut_val *c = qo(p);
    qp(p, c, "property_namespace", qs(p, QB_NAMESPACE)); qp(p, c, "property_id", qs(p, key));
    qp(p, c, "property_revision", qs(p, "1")); qp(p, c, "operator", qs(p, "eq")); qp(p, c, "value", value);
    yyjson_mut_val *evidence = p->status == BC_OK ? yyjson_mut_val_mut_copy(p->doc, p->evidence) : NULL;
    if (!evidence && p->status == BC_OK) (void)qoom(p);
    qp(p, c, "evidence_ids", evidence); qappend(p, conditions, c);
}
static void qconversion(QuantityPath *p, const char *kind, yyjson_mut_val *input, yyjson_mut_val *output,
                          const char *multiplier, const char *input_meaning, const char *output_meaning) {
    yyjson_mut_val *record = qo(p), *conditions = qa(p);
    const char *fields[] = {"workspace_id", "created_at", "created_by"};
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i)
        qp(p, record, fields[i], qc(p, qf(p->input->quantity, fields[i])));
    qp(p, record, "kind", qs(p, kind)); qp(p, record, "input_unit", input); qp(p, record, "output_unit", output);
    qp(p, record, "multiplier", qs(p, multiplier));
    yyjson_val *sources[] = {p->input->product, p->input->quantity, p->input->material_use};
    const char *ids[] = {"product_revision_id", "quantity_observation_id", "material_use_revision_id"};
    const char *hashes[] = {"product_content_hash", "quantity_content_hash", "material_use_content_hash"};
    for (size_t i = 0; i < 3; ++i) {
        qcondition(p, conditions, ids[i], qc(p, qf(sources[i], "id")));
        qcondition(p, conditions, hashes[i], qc(p, qf(sources[i], "content_hash")));
    }
    qcondition(p, conditions, "physical_scope_id", qc(p, qf(p->input->material_use, "physical_scope_id")));
    qcondition(p, conditions, "registry_content_hash", qc(p, qf(p->input->registry, "content_hash")));
    qcondition(p, conditions, "source_properties_hash", qs(p, p->source_digest));
    qcondition(p, conditions, "conversion_path", qs(p, p->path));
    qcondition(p, conditions, "input_quantity_semantics", qs(p, input_meaning));
    qcondition(p, conditions, "output_quantity_semantics", qs(p, output_meaning));
    if (p->rule) {
        qcondition(p, conditions, "profile_revision_id", qc(p, qf(p->input->profile, "id")));
        qcondition(p, conditions, "profile_content_hash", qc(p, qf(p->input->profile, "content_hash")));
        qcondition(p, conditions, "profile_rule_id", qc(p, qf(p->rule, "rule_id")));
        qcondition(p, conditions, "profile_strategy_id", qc(p, qf(p->rule, "strategy_id")));
        qcondition(p, conditions, "profile_strategy_revision", qc(p, qf(p->rule, "strategy_revision")));
        qcondition(p, conditions, "profile_rule_hash", qs(p, p->rule_digest));
    }
    qp(p, record, "conditions", conditions);
    yyjson_mut_val *evidence = p->status == BC_OK ? yyjson_mut_val_mut_copy(p->doc, p->evidence) : NULL;
    if (!evidence && p->status == BC_OK) (void)qoom(p);
    qp(p, record, "evidence_ids", evidence);
    char hash[65], id[37];
    if (qdigest(p, record, NULL, hash)) {
        (void)snprintf(id, sizeof(id), "%.8s-%.4s-8%.3s-a%.3s-%.12s", hash, hash+8, hash+13, hash+17, hash+20);
        qp(p, record, "id", qs(p, id));
        if (qdigest(p, record, "record", hash)) qp(p, record, "content_hash", qs(p, hash));
    }
    yyjson_doc *check = qimmutable(p, record);
    if (check) p->status = bc_schema_validate(p->input->schemas, "base", "ConversionObservation", yyjson_doc_get_root(check), p->error);
    yyjson_doc_free(check);
    qappend(p, p->conversions, record);
}
static bool qsource_scope(QuantityPath *p) {
    yyjson_val *q = p->input->quantity, *use = p->input->material_use;
    return (qe(qf(q, "subject_id"), qf(use, "id")) || qe(qf(q, "subject_id"), qf(use, "element_revision_id"))) &&
        qe(qf(q, "workspace_id"), qf(use, "workspace_id")) && qe(qf(q, "workspace_id"), qf(p->input->product, "workspace_id")) &&
        yyjson_get_len(qf(use, "physical_scope_id")) && is(use, "inclusion", "included");
}
static bool qvolume(const char *s) {
    static const char *allowed[] = {"installed_net_volume", "layer_net_volume", "constituent_net_volume", "assembly_net_volume"};
    for (size_t i = 0; i < sizeof(allowed)/sizeof(allowed[0]); ++i) if (!strcmp(s, allowed[i])) return true;
    return false;
}
static bool qarea(const char *s) {
    return !strcmp(s, "installed_net_side_area") || !strcmp(s, "installed_net_footprint_area");
}
static yyjson_val *qfact(QuantityPath *p, const char *id, const char *unit, const char *dimension,
                           const char *input, const char *output, const char *in_unit, const char *out_unit, const char *basis) {
    yyjson_val *property = qproperty(p, id);
    if (!property || !qconditions(p, property, input, output, in_unit, out_unit, basis)) return NULL;
    yyjson_val *measurement = qf(property, "value"), *definition = qunit(p, qf(measurement, "unit"));
    if (!definition || !is(definition, "unit_id", unit) || !is(definition, "dimension", dimension) ||
        !is(definition, "si_unit_id", unit) || !is(definition, "scale_to_si", "1") || !qpositive(p, qf(measurement, "value"))) {
        (void)qreject(p, "QUANTITY_CONVERSION_MEASUREMENT_INVALID"); return NULL;
    }
    return property;
}
BcStatus bc_quantity_basis_transport_volume_mass(const BcQuantityBasisContext *input,
                                                  BcStringView activity,BcString *mass_kg,BcError *error) {
    if(mass_kg)*mass_kg=(BcString){0};
    if(!input||!mass_kg||!input->allocator||!input->schemas||!input->quantity||
       !input->material_use||!input->product||!input->registry||!input->reference_basis||!activity.data||!activity.len)
        return bc_error(error,BC_INVALID_INPUT,"TRANSPORT_DENSITY_ARGUMENT","mass","Exact selected volume, Product and reviewed density facts are required");
    BcQuantityBasisResult result={.code="TRANSPORT_VOLUME_DENSITY_UNSUPPORTED"};
    QuantityPath p={.input=input,.result=&result,.error=error};
    yyjson_val *product_basis=qf(input->product,"reference_basis");
    if(!qstep(&p))return p.status;
    if(!qsource_scope(&p)||!qe(input->reference_basis,product_basis))
        return bc_error(error,BC_INVALID_INPUT,"QUANTITY_CONVERSION_SCOPE_MISMATCH","mass","Transport density must retain the real selected Product and its volume EPD basis");
    yyjson_alc allocator={qmalloc,qresize,qfree,input->allocator};
    p.doc=yyjson_mut_doc_new(&allocator);
    if(!p.doc)return qoom(&p);
    p.evidence=qa(&p);
    yyjson_val *from=qunit(&p,qf(input->quantity,"unit")),*declared=qunit(&p,qf(product_basis,"unit"));
    p.source_meaning=yyjson_get_str(qf(input->quantity,"quantity_semantics"));
    bool okay=from&&declared&&is(from,"dimension","volume")&&is(from,"si_unit_id","m3")&&
        is(declared,"dimension","volume")&&is(declared,"si_unit_id","m3")&&
        is(input->quantity,"value_state","known")&&is(input->quantity,"net_gross","net")&&
        p.source_meaning&&qvolume(p.source_meaning)&&
        qe(qf(product_basis,"product_variant_id"),qf(input->product,"product_variant_id"))&&
        qevidence(&p,qf(input->quantity,"evidence_ids"))&&qevidence(&p,qf(product_basis,"evidence_ids"))&&
        qmeaning(&p,product_basis,p.source_meaning)&&qcanonical_unit(&p,"m3","volume")&&qcanonical_unit(&p,"kg","mass");
    p.route=okay?qproperty(&p,"conversion_path"):NULL;
    p.path=p.route?yyjson_get_str(qf(p.route,"value")):NULL;
    okay=okay&&p.path&&!strcmp(p.path,"VOLUME_DENSITY")&&
        qconditions(&p,p.route,p.source_meaning,"installed_net_mass",NULL,NULL,NULL);
    yyjson_val *density=okay?qfact(&p,"material_density","kg_per_m3","density",p.source_meaning,
        "installed_net_mass","m3","kg","mass_per_solid_volume"):NULL;
    okay=okay&&density;
    BcString volume={0};uint32_t flags=0;
    if(okay&&p.status==BC_OK){
        int order=0;p.status=bc_decimal_compare_numbers(activity,(BcStringView){"0",1},&order,error);
        if(p.status==BC_OK&&order<0){okay=false;result.code="TRANSPORT_NEGATIVE_VOLUME";}
    }
    if(okay&&p.status==BC_OK)p.status=bc_decimal_calculate(input->allocator,BC_DECIMAL_MULTIPLY,BC_DECIMAL_BASE_V1,
        activity,bc_json_string(qf(from,"scale_to_si")),&volume,&flags,error);
    if(okay&&p.status==BC_OK)p.status=bc_decimal_calculate(input->allocator,BC_DECIMAL_MULTIPLY,BC_DECIMAL_BASE_V1,
        (BcStringView){volume.data,volume.len},bc_json_string(qf(qf(density,"value"),"value")),mass_kg,&flags,error);
    bc_string_free(&volume);
    yyjson_mut_doc_free(p.doc);
    if(!okay&&p.status==BC_OK)p.status=bc_error(error,BC_INVALID_INPUT,
        result.code?result.code:"TRANSPORT_VOLUME_DENSITY_UNSUPPORTED","mass","Transport mass requires exact reviewed net solid-volume and density source facts");
    if(p.status!=BC_OK)bc_string_free(mass_kg);
    return p.status;
}
static BcStatus qlegacy(const BcQuantityBasisContext *input, BcQuantityBasisResult *out, BcError *error) {
    if (out) *out = (BcQuantityBasisResult){.code="QUANTITY_CONVERSION_PATH_MISSING"};
    if (!input || !out || !input->allocator || !input->schemas || !input->quantity || !input->reference_basis)
        return bc_error(error, BC_INVALID_INPUT, "QUANTITY_BASIS_ARGUMENT", "", "Exact source quantity and target basis are required");
    yyjson_val *source_unit = qf(input->quantity, "unit"), *target_unit = qf(input->reference_basis, "unit");
    /* No property/registry scan and no allocation for the ordinary same-unit path. */
    if (qe(source_unit, target_unit)) {
        BcStatus status = bc_quantity_basis_semantics(input->quantity, input->reference_basis, &out->required, &out->compatible, error);
        out->code = out->compatible ? NULL : "QUANTITY_PRODUCT_MEASUREMENT_SEMANTICS_MISMATCH";
        return status;
    }
    QuantityPath p = {.input=input, .result=out, .error=error}; out->required = true;
    if (!input->product || !input->material_use || !input->registry || !qsource_scope(&p)) {
        (void)qreject(&p, "QUANTITY_CONVERSION_SCOPE_MISMATCH"); return p.status;
    }
    yyjson_alc allocator = {qmalloc, qresize, qfree, input->allocator};
    p.doc = yyjson_mut_doc_new(&allocator);
    if (!p.doc) return qoom(&p);
    p.conversions = qa(&p); p.evidence = qa(&p);
    yyjson_val *from = qunit(&p, source_unit), *to = qunit(&p, target_unit);
    bool okay = from && to && is(input->quantity, "value_state", "known") &&
        qevidence(&p, qf(input->quantity, "evidence_ids")) && qevidence(&p, qf(qf(input->product, "reference_basis"), "evidence_ids")) &&
        qevidence(&p, qf(input->reference_basis, "evidence_ids"));
    yyjson_val *one = NULL, *two = NULL; const char *intermediate = NULL, *final_meaning = NULL;
    p.source_meaning = yyjson_get_str(qf(input->quantity, "quantity_semantics"));
    bool scale_only = okay && qe(qf(from, "dimension"), qf(to, "dimension")) && qe(qf(from, "si_unit_id"), qf(to, "si_unit_id"));
    if (scale_only) {
        bool required = false, compatible = false;
        p.status = bc_quantity_basis_semantics(input->quantity, input->reference_basis, &required, &compatible, error);
        okay = p.status == BC_OK && compatible; p.path = "UNIT_SCALE"; final_meaning = p.source_meaning;
    } else if (okay && p.source_meaning && is(to, "dimension", "mass") && is(to, "si_unit_id", "kg") && is(input->quantity, "net_gross", "net")) {
        p.route = qproperty(&p, "conversion_path");
        p.path = p.route ? yyjson_get_str(qf(p.route, "value")) : NULL;
        final_meaning = "installed_net_mass";
        yyjson_val *product_basis=qf(input->product,"reference_basis"),*product_unit=qunit(&p,qf(product_basis,"unit"));
        okay = product_unit && is(product_unit,"dimension","mass") && is(product_unit,"si_unit_id","kg") &&
            qe(qf(product_basis,"product_variant_id"),qf(input->product,"product_variant_id")) &&
            qe(qf(input->reference_basis,"product_variant_id"),qf(input->product,"product_variant_id")) &&
            p.path && qconditions(&p, p.route, p.source_meaning, final_meaning, NULL, NULL, NULL) &&
            qmeaning(&p, product_basis, final_meaning) && qmeaning(&p, input->reference_basis, final_meaning);
        if (okay && !strcmp(p.path, "VOLUME_DENSITY") && is(from, "dimension", "volume") && is(from, "si_unit_id", "m3") && qvolume(p.source_meaning)) {
            one = qfact(&p, "material_density", "kg_per_m3", "density", p.source_meaning, final_meaning, "m3", "kg", "mass_per_solid_volume");
            okay = one != NULL;
        } else if (okay && !strcmp(p.path, "AREA_MASS") && is(from, "dimension", "area") && is(from, "si_unit_id", "m2") && qarea(p.source_meaning)) {
            one = qfact(&p, "areal_mass", "kg_per_m2", "other", p.source_meaning, final_meaning, "m2", "kg", "mass_per_net_area"); okay = one != NULL;
        } else if (okay && !strcmp(p.path, "THICKNESS_DENSITY") && is(from, "dimension", "area") && is(from, "si_unit_id", "m2") && qarea(p.source_meaning)) {
            intermediate = "installed_net_volume";
            one = qfact(&p, "thickness", "m", "length", p.source_meaning, intermediate, "m2", "m3", "uniform_thickness_over_net_area");
            two = one ? qfact(&p, "material_density", "kg_per_m3", "density", intermediate, final_meaning, "m3", "kg", "mass_per_solid_volume") : NULL;
            okay = one && two;
        } else if (okay) okay = qreject(&p, "QUANTITY_CONVERSION_PATH_UNSUPPORTED");
    } else if (okay) okay = qreject(&p, "QUANTITY_CONVERSION_PATH_UNSUPPORTED");
    if (okay && p.status == BC_OK) {
        yyjson_mut_val *source_key = qa(&p);
        qappend(&p, source_key, qs(&p, "product-quantity-conversion-v1"));
        if (p.route) qappend(&p, source_key, qc(&p, p.route));
        if (one) qappend(&p, source_key, qc(&p, one));
        if (two) qappend(&p, source_key, qc(&p, two));
        (void)qdigest(&p, source_key, NULL, p.source_digest);
        if (scale_only) {
            BcString multiplier = {0}; uint32_t flags = 0;
            if (p.status == BC_OK) p.status = bc_decimal_calculate(input->allocator, BC_DECIMAL_DIVIDE, BC_DECIMAL_BASE_V1,
                bc_json_string(qf(from, "scale_to_si")), bc_json_string(qf(to, "scale_to_si")), &multiplier, &flags, error);
            qconversion(&p, "other", qc(&p, source_unit), qc(&p, target_unit), multiplier.data, p.source_meaning, final_meaning);
            bc_string_free(&multiplier);
        } else {
            const char *first_unit = is(from, "dimension", "volume") ? "m3" : "m2";
            const char *first_dimension = is(from, "dimension", "volume") ? "volume" : "area";
            okay = qcanonical_unit(&p, first_unit, first_dimension) && qcanonical_unit(&p, "kg", "mass");
            if (two && okay) okay = qcanonical_unit(&p, "m3", "volume");
            if (okay && !is(from, "unit_id", first_unit))
                qconversion(&p, "other", qc(&p, source_unit), qunit_ref(&p, first_unit, first_dimension), yyjson_get_str(qf(from, "scale_to_si")), p.source_meaning, p.source_meaning);
            if (okay) qconversion(&p, two ? "thickness" : !strcmp(p.path, "VOLUME_DENSITY") ? "material_density" : "other",
                qunit_ref(&p, first_unit, first_dimension), qunit_ref(&p, two ? "m3" : "kg", two ? "volume" : "mass"),
                yyjson_get_str(qf(qf(one, "value"), "value")), p.source_meaning, two ? intermediate : final_meaning);
            if (okay && two) qconversion(&p, "material_density", qunit_ref(&p, "m3", "volume"), qunit_ref(&p, "kg", "mass"),
                yyjson_get_str(qf(qf(two, "value"), "value")), intermediate, final_meaning);
            if (okay && !is(to, "unit_id", "kg")) {
                BcString multiplier = {0}; uint32_t flags = 0;
                if (p.status == BC_OK) p.status = bc_decimal_calculate(input->allocator, BC_DECIMAL_DIVIDE, BC_DECIMAL_BASE_V1,
                    (BcStringView){"1",1}, bc_json_string(qf(to, "scale_to_si")), &multiplier, &flags, error);
                qconversion(&p, "other", qunit_ref(&p, "kg", "mass"), qc(&p, target_unit), multiplier.data, final_meaning, final_meaning);
                bc_string_free(&multiplier);
            }
        }
    }
    if (okay && p.status == BC_OK) {
        yyjson_doc *doc = qimmutable(&p, p.conversions);
        if (doc) { out->conversions = (BcJson){doc, input->allocator}; out->converted=true; out->compatible=true; out->code=NULL; }
    }
    yyjson_mut_doc_free(p.doc);
    if (p.status != BC_OK) bc_quantity_basis_result_free(out);
    return p.status;
}
/* These two semantic transformations are deliberately separate from the
 * legacy three paths. A same-unit basis step is selected by exact generated
 * IDs, never by traversing a kg->kg edge in the unconditional unit graph. */
static bool qsealed(QuantityPath *p, yyjson_val *record, const char *definition) {
    if (p->status != BC_OK) return false;
    p->status = bc_schema_validate(p->input->schemas, "base", definition, record, p->error);
    char hash[65];
    if (p->status == BC_OK)
        p->status = bc_canonical_digest(p->input->allocator, BC_CANONICAL_BASE, record, "record", hash, p->error);
    return p->status == BC_OK && (is(record, "content_hash", hash) || qreject(p, "QUANTITY_CONVERSION_SOURCE_SEAL_INVALID"));
}
static bool qprofile(QuantityPath *p) {
    yyjson_val *profile = p->input->profile;
    if (!profile || !qe(qf(profile, "module_registry"), p->input->registry) ||
        !qe(qf(profile, "workspace_id"), qf(p->input->quantity, "workspace_id")))
        return qreject(p, "QUANTITY_CONVERSION_PROFILE_REQUIRED");
    if (!qsealed(p, profile, "MethodologyProfileRevision") || !qsealed(p, p->input->registry, "ModuleRegistryRevision") ||
        !qsealed(p, p->input->quantity, "QuantityObservation") || !qsealed(p, p->input->material_use, "MaterialUseRevision") ||
        !qsealed(p, p->input->product, "ProductRevision")) return false;
    yyjson_val *rules = qf(profile, "rules");
    if (yyjson_arr_size(rules) > 8192u) return qreject(p, "QUANTITY_CONVERSION_PROFILE_RULE_LIMIT");
    yyjson_arr_iter it = yyjson_arr_iter_with(rules); yyjson_val *rule;
    while ((rule = yyjson_arr_iter_next(&it)) && qstep(p)) {
        if (!is(rule, "strategy_id", "source_quantity_basis_v2")) continue;
        if (p->rule) return qreject(p, "QUANTITY_CONVERSION_PROFILE_AMBIGUOUS");
        p->rule = rule;
    }
    if (!p->rule || !is(p->rule, "rule_kind", "other") || !is(p->rule, "strategy_revision", "1") ||
        !is(p->rule, "verification_status", "explicit_project_convention"))
        return qreject(p, "QUANTITY_CONVERSION_PROFILE_REQUIRED");
    yyjson_val *parameters = qf(p->rule, "parameters"), *paths = qf(parameters, "paths");
    if (!yyjson_is_obj(parameters) || yyjson_obj_size(parameters) != 4u ||
        !yyjson_is_true(qf(parameters, "quantity_semantics_required")) || !yyjson_is_false(qf(parameters, "normative")) ||
        yyjson_obj_size(qf(parameters, "arithmetic_recipe")) != 1u ||
        !is(qf(parameters, "arithmetic_recipe"), "literal", "base28_half_even_reciprocal_then_multiply_v1") ||
        !yyjson_is_arr(paths) || yyjson_arr_size(paths) != 5u)
        return qreject(p, "QUANTITY_CONVERSION_PROFILE_INVALID");
    static const char *allowed[] = {"VOLUME_DENSITY", "AREA_MASS", "THICKNESS_DENSITY", "VOLUME_SOLID_FRACTION_DENSITY", "MASS_MOISTURE"};
    unsigned mask = 0;
    for (size_t i = 0; i < yyjson_arr_size(paths) && qstep(p); ++i) {
        yyjson_val *v = yyjson_arr_get(paths, i); unsigned bit = 0;
        for (size_t j = 0; j < sizeof(allowed)/sizeof(allowed[0]); ++j)
            if (yyjson_is_str(v) && yyjson_get_len(v) == strlen(allowed[j]) &&
                !memcmp(yyjson_get_str(v), allowed[j], strlen(allowed[j]))) bit = 1u << (unsigned)j;
        if (!bit || (mask & bit)) return qreject(p, "QUANTITY_CONVERSION_PROFILE_INVALID");
        mask |= bit;
    }
    if (p->status != BC_OK || !qdigest(p, qc(p, p->rule), NULL, p->rule_digest)) return false;
    int n = snprintf(p->result->profile_marker, sizeof(p->result->profile_marker), "mapping.quantity_basis.v2.%s.%s",
                     yyjson_get_str(qf(profile, "id")), yyjson_get_str(qf(profile, "content_hash")));
    return (n > 0 && (size_t)n < sizeof(p->result->profile_marker)) || qreject(p, "QUANTITY_CONVERSION_PROFILE_INVALID");
}
static yyjson_val *qratio(QuantityPath *p, const char *id, const char *input, const char *output,
                           const char *in_unit, const char *out_unit, const char *basis,
                           const char *net_gross, bool allow_zero, bool below_one) {
    yyjson_val *property = qproperty(p, id);
    if (!property || !qconditions_for(p, property, input, output, in_unit, out_unit, basis, net_gross)) return NULL;
    yyjson_val *v = qf(property, "value"); int zero = 0, one = 0;
    if (!yyjson_is_str(v) || !bc_decimal_is_canonical(yyjson_get_str(v), yyjson_get_len(v))) {
        (void)qreject(p, "QUANTITY_CONVERSION_RATIO_INVALID"); return NULL;
    }
    p->status = bc_decimal_compare_numbers(bc_json_string(v), (BcStringView){"0",1}, &zero, p->error);
    if (p->status == BC_OK)
        p->status = bc_decimal_compare_numbers(bc_json_string(v), (BcStringView){"1",1}, &one, p->error);
    if (p->status != BC_OK || zero < 0 || (!allow_zero && zero == 0) ||
        (below_one ? one >= 0 : (!allow_zero && one > 0))) {
        (void)qreject(p, "QUANTITY_CONVERSION_RATIO_INVALID"); return NULL;
    }
    return property;
}
static BcStatus qadvanced(const BcQuantityBasisContext *input, BcQuantityBasisResult *out, BcError *error) {
    QuantityPath p = {.input=input, .result=out, .error=error}; out->required = true;
    if (!input->product || !input->material_use || !input->registry || !qsource_scope(&p)) {
        (void)qreject(&p, "QUANTITY_CONVERSION_SCOPE_MISMATCH"); return p.status;
    }
    yyjson_alc allocator = {qmalloc, qresize, qfree, input->allocator};
    p.doc = yyjson_mut_doc_new(&allocator);
    if (!p.doc) return qoom(&p);
    p.conversions = qa(&p); p.evidence = qa(&p);
    p.route = qproperty(&p, "conversion_path");
    p.path = p.route ? yyjson_get_str(qf(p.route, "value")) : NULL;
    bool gross = p.path && !strcmp(p.path, "VOLUME_SOLID_FRACTION_DENSITY");
    bool moisture = p.path && !strcmp(p.path, "MASS_MOISTURE");
    bool okay = p.route && (gross || moisture);
    if (p.route && !okay) (void)qreject(&p, "QUANTITY_CONVERSION_PATH_UNSUPPORTED");
    if (okay) okay = qprofile(&p);
    yyjson_val *source_unit = qf(input->quantity, "unit"), *target_unit = qf(input->reference_basis, "unit");
    yyjson_val *from = okay ? qunit(&p, source_unit) : NULL, *to = okay ? qunit(&p, target_unit) : NULL;
    p.source_meaning = yyjson_get_str(qf(input->quantity, "quantity_semantics"));
    const char *final_meaning = moisture ? "installed_wet_mass" : "installed_net_mass";
    const char *middle = gross ? "installed_net_volume" : "installed_dry_mass";
    const char *first_unit = gross ? "m3" : "kg", *first_dimension = gross ? "volume" : "mass";
    yyjson_val *product_basis = qf(input->product, "reference_basis");
    yyjson_val *product_unit = okay ? qunit(&p, qf(product_basis, "unit")) : NULL;
    if (okay) okay = from && to && product_unit && p.source_meaning && is(input->quantity, "value_state", "known") &&
        is(to, "dimension", "mass") && is(to, "si_unit_id", "kg") &&
        is(product_unit, "dimension", "mass") && is(product_unit, "si_unit_id", "kg") &&
        qe(qf(product_basis, "product_variant_id"), qf(input->product, "product_variant_id")) &&
        qe(qf(input->reference_basis, "product_variant_id"), qf(input->product, "product_variant_id")) &&
        qevidence(&p, qf(input->quantity, "evidence_ids")) && qevidence(&p, qf(product_basis, "evidence_ids")) &&
        qevidence(&p, qf(input->reference_basis, "evidence_ids")) &&
        qmeaning(&p, product_basis, final_meaning) && qmeaning(&p, input->reference_basis, final_meaning) &&
        qconditions_for(&p, p.route, p.source_meaning, final_meaning, NULL, NULL, NULL, gross ? "gross" : "net");
    yyjson_val *ratio = NULL, *density = NULL, *denominator = NULL;
    BcString multiplier = {0}, difference = {0}; uint32_t flags = 0;
    if (okay && gross) {
        okay = is(input->quantity, "net_gross", "gross") && is(from, "dimension", "volume") && is(from, "si_unit_id", "m3") &&
            !strcmp(p.source_meaning, "installed_gross_volume");
        if (okay) ratio = qratio(&p, "solid_volume_fraction", p.source_meaning, middle, "m3", "m3",
                                "solid_volume_per_gross_envelope_volume", "gross", false, false);
        density = ratio ? qfact(&p, "material_density", "kg_per_m3", "density", middle, final_meaning,
                               "m3", "kg", "mass_per_solid_volume") : NULL;
        okay = okay && ratio && density;
    } else if (okay && moisture) {
        okay = is(input->quantity, "net_gross", "net") && is(from, "dimension", "mass") && is(from, "si_unit_id", "kg") &&
            !strcmp(p.source_meaning, "installed_dry_mass");
        denominator = okay ? qproperty(&p, "moisture_basis") : NULL;
        const char *basis = denominator ? yyjson_get_str(qf(denominator, "value")) : NULL;
        bool dry = basis && !strcmp(basis, "dry_mass"), wet = basis && !strcmp(basis, "wet_mass");
        okay = okay && denominator && (dry || wet) &&
            qconditions(&p, denominator, p.source_meaning, final_meaning, NULL, NULL, NULL);
        if (okay) ratio = qratio(&p, "moisture_content", p.source_meaning, final_meaning, "kg", "kg",
                                dry ? "water_mass_per_dry_material_mass" : "water_mass_per_wet_material_mass", "net", true, wet);
        okay = okay && ratio;
        if (okay) p.status = bc_decimal_calculate(input->allocator, dry ? BC_DECIMAL_ADD : BC_DECIMAL_SUBTRACT,
            BC_DECIMAL_BASE_V1, (BcStringView){"1",1}, bc_json_string(qf(ratio, "value")), &difference, &flags, error);
        if (okay && p.status == BC_OK && wet)
            p.status = bc_decimal_calculate(input->allocator, BC_DECIMAL_DIVIDE, BC_DECIMAL_BASE_V1,
                (BcStringView){"1",1}, (BcStringView){difference.data,difference.len}, &multiplier, &flags, error);
        else if (okay && p.status == BC_OK) { multiplier = difference; difference = (BcString){0}; }
    }
    if (!okay && !out->code) (void)qreject(&p, "QUANTITY_CONVERSION_CONDITIONS_MISMATCH");
    if (okay && p.status == BC_OK) {
        yyjson_mut_val *key = qa(&p);
        qappend(&p, key, qs(&p, "product-quantity-conversion-v2"));
        qappend(&p, key, qc(&p, p.route)); qappend(&p, key, qc(&p, ratio));
        if (density) qappend(&p, key, qc(&p, density));
        if (denominator) qappend(&p, key, qc(&p, denominator));
        qappend(&p, key, qc(&p, input->profile));
        (void)qdigest(&p, key, NULL, p.source_digest);
        okay = qcanonical_unit(&p, first_unit, first_dimension) && qcanonical_unit(&p, "kg", "mass");
        if (okay && !is(from, "unit_id", first_unit))
            qconversion(&p, "other", qc(&p, source_unit), qunit_ref(&p, first_unit, first_dimension),
                        yyjson_get_str(qf(from, "scale_to_si")), p.source_meaning, p.source_meaning);
        if (okay) qconversion(&p, "other", qunit_ref(&p, first_unit, first_dimension), qunit_ref(&p, first_unit, first_dimension),
            gross ? yyjson_get_str(qf(ratio, "value")) : multiplier.data, p.source_meaning, gross ? middle : final_meaning);
        if (okay && density) qconversion(&p, "material_density", qunit_ref(&p, "m3", "volume"), qunit_ref(&p, "kg", "mass"),
            yyjson_get_str(qf(qf(density, "value"), "value")), middle, final_meaning);
        if (okay && !is(to, "unit_id", "kg")) {
            BcString scale = {0};
            if (p.status == BC_OK) p.status = bc_decimal_calculate(input->allocator, BC_DECIMAL_DIVIDE, BC_DECIMAL_BASE_V1,
                (BcStringView){"1",1}, bc_json_string(qf(to, "scale_to_si")), &scale, &flags, error);
            qconversion(&p, "other", qunit_ref(&p, "kg", "mass"), qc(&p, target_unit), scale.data, final_meaning, final_meaning);
            bc_string_free(&scale);
        }
        if (okay && p.status == BC_OK) {
            yyjson_doc *doc = qimmutable(&p, p.conversions);
            if (doc) { out->conversions=(BcJson){doc,input->allocator}; out->converted=true; out->compatible=true; out->code=NULL; }
        }
    }
    bc_string_free(&multiplier); bc_string_free(&difference); yyjson_mut_doc_free(p.doc);
    if (p.status != BC_OK) bc_quantity_basis_result_free(out);
    return p.status;
}
BcStatus bc_quantity_basis_resolve(const BcQuantityBasisContext *input, BcQuantityBasisResult *out, BcError *error) {
    if (!input || !out || !input->allocator || !input->schemas || !input->quantity || !input->reference_basis)
        return qlegacy(input, out, error);
    bool gross = is(input->quantity, "net_gross", "gross") && is(qf(input->quantity, "unit"), "dimension", "volume");
    bool dry = is(input->quantity, "quantity_semantics", "installed_dry_mass");
    /* Ordinary compatible same-unit quantities retain the original zero-allocation path. */
    if ((gross || dry) && qe(qf(input->quantity, "unit"), qf(input->reference_basis, "unit"))) {
        bool required = false, compatible = false;
        BcStatus status = bc_quantity_basis_semantics(input->quantity, input->reference_basis, &required, &compatible, error);
        if (status != BC_OK || compatible) return qlegacy(input, out, error);
    }
    if (!gross && !dry) return qlegacy(input, out, error);
    *out = (BcQuantityBasisResult){.code="QUANTITY_CONVERSION_PATH_MISSING"};
    return qadvanced(input, out, error);
}
BcStatus bc_quantity_basis_mapping(const BcQuantityBasisContext *input, const BcQuantityBasisResult *result,
                                    yyjson_val *mapping, BcError *error) {
    if (!input || !result || !mapping)
        return bc_error(error, BC_INVALID_INPUT, "QUANTITY_CONVERSION_MAPPING_REQUIRED", "condition_results", "Exact mapping and derived path are required");
    yyjson_val *conditions = qf(mapping, "condition_results");
    if (yyjson_arr_size(conditions) > QB_LIMIT)
        return bc_error(error, BC_RESOURCE_LIMIT, "QUANTITY_CONVERSION_MAPPING_LIMIT", "condition_results", "Mapping condition limit exceeded");
    size_t matches = 0; bool okay = false;
    yyjson_arr_iter it = yyjson_arr_iter_with(conditions); yyjson_val *row;
    const char *prefix = "mapping.quantity_basis.v2.";
    while ((row = yyjson_arr_iter_next(&it))) {
        if (input->step) { BcStatus s = input->step(input->context, error); if (s != BC_OK) return s; }
        yyjson_val *id = qf(row, "requirement_id");
        if (!yyjson_is_str(id) || yyjson_get_len(id) < strlen(prefix) || memcmp(yyjson_get_str(id), prefix, strlen(prefix))) continue;
        ++matches;
        okay = result->profile_marker[0] && is(row, "requirement_id", result->profile_marker) &&
            is(row, "status", "compatible") && is(row, "reason", BC_QUANTITY_BASIS_MARKER_REASON);
    }
    if ((!result->profile_marker[0] && !matches) || (result->profile_marker[0] && matches == 1 && okay)) return BC_OK;
    return bc_error(error, BC_INVALID_INPUT, "QUANTITY_CONVERSION_MAPPING_PROFILE_MISMATCH", "condition_results",
                    "Mapping review must bind the exact full profile of the selected source conversion strategy");
}
void bc_quantity_basis_result_free(BcQuantityBasisResult *result) {
    if (!result) return;
    bc_json_free(&result->conversions);
    *result = (BcQuantityBasisResult){0};
}
