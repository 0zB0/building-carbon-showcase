#include "internal.h"

static int identity_id_order(const void *a, const void *b) {
    return strcmp(ms(*(yyjson_val *const *)a), ms(*(yyjson_val *const *)b));
}
static int identity_ref_order(const void *a, const void *b) {
    yyjson_val *x = *(yyjson_val *const *)a, *y = *(yyjson_val *const *)b;
    int order = strcmp(ms(mf(x,"id")),ms(mf(y,"id")));
    return order ? order : strcmp(ms(mf(x,"content_hash")),ms(mf(y,"content_hash")));
}
static void dataset_sections(Map *m, yyjson_val *source) {
    yyjson_val *sections = mf(source,"sections");
    for (size_t i = 0; i < yyjson_arr_size(sections) && mstep(m); i++) {
        yyjson_val *section = yyjson_arr_get(sections,i), *refs = mf(section,"record_refs");
        size_t count = yyjson_arr_size(refs), size = 0; char digits[32];
        (void)snprintf(digits,sizeof(digits),"%zu",count);
        BcStringView declared = bc_json_number(mf(section,"record_count"));
        if (declared.len != strlen(digits) || memcmp(declared.data,digits,declared.len))
            (void)mfail(m,BC_INVALID_INPUT,"LIBRARY_SOURCE_SECTION_COUNT","sections","Catalogue section count must equal its exact record inventory");
        if (count > m->limits.max_records || !bc_size_multiply(count,sizeof(yyjson_val *),&size))
            (void)mfail(m,BC_RESOURCE_LIMIT,"MAPPING_RECORD_LIMIT","sections","Catalogue section exceeds the source record budget");
        yyjson_val **ordered = m->status == BC_OK ? bc_alloc(m->allocator,size ? size : 1) : NULL;
        if (!ordered && m->status == BC_OK) moom(m);
        for (size_t j = 0; j < count && mstep(m); j++) ordered[j] = yyjson_arr_get(refs,j);
        if (m->status == BC_OK) qsort(ordered,count,sizeof(*ordered),identity_ref_order);
        yyjson_mut_val *preimage = mobj(m), *records = marr(m);
        for (size_t j = 0; j < count && mstep(m); j++) {
            if (j && meq(mf(ordered[j],"id"),mf(ordered[j-1],"id")))
                (void)mfail(m,BC_INVALID_INPUT,"LIBRARY_SOURCE_SECTION_AMBIGUOUS","sections","One source section cannot bind one immutable record ID to multiple digests");
            (void)mappend(m,records,mcopy(m,ordered[j]));
        }
        (void)mput(m,preimage,"records",records);
        BcJson frozen = {0}; char hash[65] = {0}; (void)mfreeze(m,preimage,&frozen);
        if (m->status == BC_OK) m->status = bc_canonical_digest(m->allocator,BC_CANONICAL_BASE,yyjson_doc_get_root(frozen.doc),"record",hash,m->error);
        if (m->status == BC_OK && !mis(mf(section,"section_hash"),hash))
            (void)mfail(m,BC_INVALID_INPUT,"LIBRARY_SOURCE_SECTION_HASH","sections","Catalogue section hash must seal its exact sorted record pins");
        bc_json_free(&frozen); bc_free(m->allocator,ordered);
    }
}

/* Named local catalogue convention. An external identifier is a reviewed
 * assertion on a product, never an interpretation of a UUID or product name. */
bool meffective_record(Map *m, const char *kind, yyjson_val *record) {
    const char *array = !strcmp(kind, "QuantitySelection") ? "quantity_selections"
                        : !strcmp(kind, "MaterialUseRevision") ? "material_uses" : NULL;
    if (!array || !m->effective.doc) return true;
    yyjson_val *rows = mf(yyjson_doc_get_root(m->effective.doc), array);
    for (size_t i = 0; i < yyjson_arr_size(rows) && mstep(m); i++)
        if (meq(record, yyjson_arr_get(rows, i))) return true;
    return false;
}
static bool pin_matches(yyjson_val *ref, yyjson_val *record) {
    return meq(mf(ref, "id"), mf(record, "id")) && meq(mf(ref, "content_hash"), mf(record, "content_hash"));
}
static bool owns(Map *m, yyjson_val *source, const char *kind, yyjson_val *record) {
    if (mis(mf(source, "resource_type"), "manual_catalog")) {
        yyjson_val *rows = mf(mf(source, "payload"), kind);
        for (size_t i = 0; i < yyjson_arr_size(rows) && mstep(m); i++)
            if (meq(record, yyjson_arr_get(rows, i))) return true;
    } else {
        const char *section = !strcmp(kind, "products") ? "product" : "evidence";
        yyjson_val *rows = mf(source, "sections");
        for (size_t i = 0; i < yyjson_arr_size(rows) && mstep(m); i++) {
            yyjson_val *row = yyjson_arr_get(rows, i);
            if (!mis(mf(row, "kind"), section)) continue;
            yyjson_val *refs = mf(row, "record_refs");
            for (size_t j = 0; j < yyjson_arr_size(refs) && mstep(m); j++)
                if (pin_matches(yyjson_arr_get(refs, j), record)) return true;
        }
    }
    return false;
}
static yyjson_val *identity_property(Map *m, yyjson_val *product, yyjson_val *identity) {
    char property[64];
    (void)snprintf(property, sizeof(property), "library_identity.%s", ms(mf(identity, "identity_kind")));
    yyjson_val *rows = mf(product, "properties"), *found = NULL;
    for (size_t i = 0; i < yyjson_arr_size(rows) && mstep(m); i++) {
        yyjson_val *row = yyjson_arr_get(rows, i);
        if (!mis(mf(row, "property_id"), property) ||
            !meq(mf(row, "property_namespace"), mf(identity, "namespace"))) continue;
        if (found) {
            (void)mfail(m, BC_INVALID_INPUT, "LIBRARY_IDENTITY_AMBIGUOUS", "identity",
                        "The selected product has multiple assertions for this exact namespace and identity kind");
            return NULL;
        }
        found = row;
    }
    if (m->status == BC_OK && (!found || !mis(mf(found, "property_revision"), "1") ||
        !yyjson_is_str(mf(found, "value")) || !meq(mf(found, "value"), mf(identity, "external_id")) ||
        !mis(mf(mf(found, "scaling"), "mode"), "forbidden") || mf(mf(found, "scaling"), "rule_id") ||
        yyjson_arr_size(mf(mf(found, "scaling"), "validity_conditions")) ||
        yyjson_arr_size(mf(found, "reference_conditions")) ||
        !mis(mf(mf(found, "test_method"), "kind"), "not_applicable") ||
        yyjson_arr_size(mf(mf(found, "applicability"), "conditions")) ||
        yyjson_arr_size(mf(mf(found, "applicability"), "limitations")) ||
        (mis(mf(identity, "identity_kind"), "plant") && !mf(product, "plant_id"))))
        (void)mfail(m, BC_INVALID_INPUT, "LIBRARY_IDENTITY_UNRESOLVED", "identity",
                    "Exact catalogue identity requires one unscaled explicit version-1 identity assertion on the selected product");
    return m->status == BC_OK ? found : NULL;
}
static void uuid_from_hash(const char hash[65], char id[37]) {
    char value[65]; memcpy(value, hash, 65); value[12] = '8';
    const char variants[] = "89ab";
    unsigned digit = (unsigned)(value[16] <= '9' ? value[16] - '0' : value[16] - 'a' + 10);
    value[16] = variants[digit & 3u];
    (void)snprintf(id, 37, "%.8s-%.4s-%.4s-%.4s-%.12s", value, value + 8, value + 12, value + 16, value + 20);
}
static yyjson_mut_val *candidate_rule(Map *m, yyjson_val *material, yyjson_val *product,
                                      yyjson_val *original_preview) {
    yyjson_val *application = mresolve(m, "ApplicationRequirementSet", mf(material, "application_requirements_revision_id"));
    yyjson_mut_val *key = mobj(m);
    (void)mstring(m, key, "policy", "exact-library-identity-v1");
    (void)mstring(m, key, "preview_id", original_preview ? ms(mf(original_preview, "id")) : m->metadata->preview_id);
    (void)mput(m, key, "source_revision", mpin(m, m->identity_source));
    (void)mput(m, key, "identity", mcopy(m, mf(m->identity_request, "identity")));
    (void)mput(m, key, "material_revision", mpin(m, material));
    (void)mput(m, key, "target_product_revision", mpin(m, product));
    (void)mput(m, key, "application_requirements_revision", mpin(m, application));
    BcJson preimage = {0}; char hash[65] = {0}, id[37] = {0};
    (void)mfreeze(m, key, &preimage);
    if (m->status == BC_OK) m->status = bc_canonical_digest(m->allocator, BC_CANONICAL_BASE,
        yyjson_doc_get_root(preimage.doc), "record", hash, m->error);
    if (m->status == BC_OK) uuid_from_hash(hash, id);
    bc_json_free(&preimage);
    yyjson_mut_val *rule = mobj(m), *tests = marr(m), *test = mobj(m);
    (void)mstring(m, rule, "id", id); (void)mstring(m, rule, "rule_id", id);
    (void)mput(m, rule, "workspace_id", mcopy(m, mf(material, "workspace_id")));
    (void)mstring(m, rule, "created_at", original_preview ? ms(mf(original_preview, "created_at")) : m->metadata->created_at);
    (void)mstring(m, rule, "created_by", original_preview ? ms(mf(original_preview, "created_by")) : m->metadata->created_by);
    (void)mstring(m, rule, "version", "1");
    (void)mstring(m, rule, "scope", "material_use_override");
    (void)mput(m, rule, "scope_id", mcopy(m, mf(material, "id")));
    (void)mput(m, rule, "priority", m->status == BC_OK ? yyjson_mut_rawcpy(m->doc, "1000000") : NULL);
    (void)mstring(m, test, "field", "application_id");
    (void)mstring(m, test, "operator", "eq");
    (void)mput(m, test, "value", mcopy(m, mf(application, "id")));
    (void)mappend(m, tests, test); (void)mput(m, rule, "conditions", tests);
    (void)mput(m, rule, "target_product_revision", mpin(m, product));
    (void)mput(m, rule, "application_requirements_revision", mpin(m, application));
    (void)mstring(m, rule, "review_state", "candidate");
    (void)mseal(m, rule, "record", "content_hash");
    return rule;
}
static void add_rules(Map *m, BcJson *rules) {
    yyjson_val *rows = yyjson_doc_get_root(rules->doc);
    for (size_t i = 0; i < yyjson_arr_size(rows) && mstep(m); i++) {
        yyjson_val *rule = yyjson_arr_get(rows, i);
        if (m->status == BC_OK) m->status = bc_schema_validate(m->schemas, "base", "MappingRule", rule, m->error);
        if (m->status == BC_OK) minsert(m, "MappingRule", rule);
        if (m->status == BC_OK) {
            MapRecord *entry = mrecord(m, "MappingRule", ms(mf(rule, "id")));
            if (entry && rules == &m->identity_rules) entry->identity_candidate = true;
            if (rules == &m->accepted_rules) {
                MapRecord *candidate = mrecord(m, "MappingRule", ms(mf(rule, "rule_id")));
                if (candidate) candidate->identity_accepted = rule;
            }
        }
    }
    mrefresh_reviews(m);
}
void midentity_prepare(Map *m, yyjson_val *request, yyjson_val *original_preview) {
    if (!mf(request, "identity") || m->status != BC_OK) return;
    m->status = bc_schema_validate(m->schemas, "base", "MappingPreviewRequest", request, m->error);
    if (m->status != BC_OK) return;
    m->identity_request = request;
    const char *source_id = ms(mf(request, "source_revision_id"));
    MapRecord *resource = mrecord(m, "RevisionedResource", source_id), *dataset = mrecord(m, "DatasetManifest", source_id);
    if ((!resource && !dataset) || (resource && dataset)) {
        (void)mfail(m, BC_INVALID_INPUT, "LIBRARY_SOURCE_UNRESOLVED", "source_revision_id", "One exact selected catalogue source is required"); return;
    }
    m->identity_source = mresolve(m, resource ? "RevisionedResource" : "DatasetManifest", mf(request, "source_revision_id"));
    if (m->status == BC_OK && (resource ? (!mis(mf(m->identity_source, "resource_type"), "manual_catalog") ||
        !meq(mf(m->identity_source, "project_id"), mf(m->sources->project_revision, "project_id")))
        : !mis(mf(m->identity_source, "state"), "accepted")))
        (void)mfail(m, BC_INVALID_INPUT, "LIBRARY_SOURCE_NOT_ACCEPTED", "source_revision_id", "Source must be the exact manual catalogue or an accepted dataset revision");
    if (m->status == BC_OK && dataset) dataset_sections(m,m->identity_source);
    yyjson_val *product = mresolve(m, "ProductRevision", mf(request, "proposed_target_revision"));
    yyjson_val *artifacts = mf(m->identity_source, "artifacts");
    if (yyjson_arr_size(artifacts) > 20000)
        (void)mfail(m, BC_RESOURCE_LIMIT, "LIBRARY_SOURCE_ARTIFACT_LIMIT", "artifacts", "Catalogue artifact inventory exceeds its explicit bound");
    for (size_t i = 0; i < yyjson_arr_size(artifacts) && mstep(m); i++) {
        yyjson_val *artifact = yyjson_arr_get(artifacts, i); bool found = false;
        for (size_t j = 0; j < yyjson_arr_size(m->sources->source_artifacts) && mstep(m); j++) {
            yyjson_val *selected = yyjson_arr_get(m->sources->source_artifacts, j);
            if (meq(mf(artifact, "artifact_id"), mf(selected, "artifact_id")) &&
                meq(mf(artifact, "content_hash"), mf(selected, "content_hash")) &&
                meq(mf(artifact, "media_type"), mf(selected, "media_type")) &&
                meq(mf(artifact, "redistribution"), mf(selected, "redistribution"))) found = true;
        }
        if (m->status == BC_OK && !found)
            (void)mfail(m, BC_INVALID_INPUT, "LIBRARY_SOURCE_ARTIFACT_MISSING", "source_artifacts", "Every exact catalogue artifact requires independently verified bytes and current access");
    }
    if (m->status == BC_OK && !owns(m, m->identity_source, "products", product))
        (void)mfail(m, BC_INVALID_INPUT, "LIBRARY_TARGET_NOT_OWNED", "proposed_target_revision", "The exact proposed product must be explicitly contained in the selected catalogue revision");
    if (m->status == BC_OK) m->identity_property = identity_property(m, product, mf(request, "identity"));
    yyjson_val *evidence = mf(m->identity_property, "evidence_ids");
    for (size_t i = 0; i < yyjson_arr_size(evidence) && mstep(m); i++) {
        yyjson_val *record = mresolve(m, "Evidence", yyjson_arr_get(evidence, i));
        if (m->status == BC_OK && (!owns(m, m->identity_source, "evidence", record) ||
            !mreviewed(m, "Evidence", record, "evidence_anchor", "evidence_anchor")))
            (void)mfail(m, BC_CONFLICT, "LIBRARY_IDENTITY_EVIDENCE_UNREVIEWED", "identity", "Identity evidence must belong to the exact source and have a current accepted exact review");
    }
    yyjson_val *materials = mf(request, "material_use_ids");
    if (yyjson_arr_size(materials) > m->limits.max_decisions)
        (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_DECISION_LIMIT", "material_use_ids", "Identity candidate count exceeds the decision budget");
    size_t count = yyjson_arr_size(materials), size = 0;
    if (!bc_size_multiply(count, sizeof(yyjson_val *), &size))
        (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_SIZE_OVERFLOW", "material_use_ids", "Identity selection size overflow");
    yyjson_val **ordered = m->status == BC_OK ? bc_alloc(m->allocator, size ? size : 1) : NULL;
    if (!ordered && m->status == BC_OK) moom(m);
    for (size_t i = 0; i < count && mstep(m); i++) ordered[i] = yyjson_arr_get(materials, i);
    if (m->status == BC_OK) qsort(ordered,count,sizeof(*ordered),identity_id_order);
    yyjson_mut_val *rules = marr(m);
    for (size_t i = 0; i < count && mstep(m); i++) {
        yyjson_val *material_id = ordered[i];
        if (i && meq(material_id,ordered[i-1]))
            (void)mfail(m, BC_INVALID_INPUT, "MAPPING_MATERIAL_DUPLICATE", "material_use_ids", "A material may occur only once in an identity request");
        yyjson_val *material = mresolve(m, "MaterialUseRevision", material_id);
        (void)mappend(m, rules, candidate_rule(m, material, product, original_preview));
    }
    bc_free(m->allocator,ordered);
    (void)mfreeze(m, rules, &m->identity_rules);
    if (m->status == BC_OK) add_rules(m, &m->identity_rules);
}
bool midentity_candidate(Map *m, yyjson_val *rule) {
    if (!m->identity_request) return false;
    MapRecord *entry = mrecord(m,"MappingRule",ms(mf(rule,"id")));
    return entry && entry->identity_candidate && meq(rule,entry->value);
}
yyjson_val *midentity_accepted_rule(Map *m, yyjson_val *candidate) {
    MapRecord *entry = mrecord(m,"MappingRule",ms(mf(candidate,"id")));
    return entry && entry->identity_accepted ? entry->identity_accepted : candidate;
}
void midentity_accept_rules(Map *m, yyjson_val *preview, yyjson_val *command) {
    if (!m->identity_request || m->status != BC_OK) return;
    yyjson_val *selection = mf(command, "accepted_decision_ids"), *decisions = mf(preview, "decisions");
    yyjson_mut_val *rules = marr(m);
    for (size_t i = 0; i < yyjson_arr_size(selection) && mstep(m); i++) {
        yyjson_val *decision = NULL;
        for (size_t j = 0; j < yyjson_arr_size(decisions) && mstep(m); j++)
            if (meq(yyjson_arr_get(selection, i), mf(yyjson_arr_get(decisions, j), "id"))) decision = yyjson_arr_get(decisions, j);
        if (!decision) { (void)mfail(m, BC_CONFLICT, "MAPPING_DECISION_BLOCKED", "accepted_decision_ids", "Selected candidate is absent"); break; }
        yyjson_val *candidate = mresolve(m, "MappingRule", mf(decision, "mapping_rule_revision"));
        if (!midentity_candidate(m, candidate)) { (void)mfail(m, BC_CONFLICT, "LIBRARY_RULE_MISMATCH", "mapping_rule_revision", "Selected decision must use the exact generated identity candidate rule"); break; }
        char id[37] = {0};
        if (m->status == BC_OK) m->status = m->metadata->record_id(m->metadata->record_id_context, "MappingRule",
            ms(mf(decision, "material_use_id")), ms(mf(candidate, "id")), id, m->error);
        if (m->status == BC_OK && (strlen(id) != 36 || mis(mf(candidate, "id"), id)))
            (void)mfail(m, BC_INVALID_INPUT, "MAPPING_IMMUTABLE_ID_REUSED", "id", "Accepted identity rule requires a new immutable UUID");
        yyjson_mut_val *accepted = mcopy(m, candidate);
        (void)mstring(m, accepted, "id", id); (void)mstring(m, accepted, "version", "2");
        (void)mstring(m, accepted, "created_at", m->metadata->created_at);
        (void)mstring(m, accepted, "created_by", m->metadata->created_by);
        (void)mstring(m, accepted, "review_state", "accepted");
        (void)mseal(m, accepted, "record", "content_hash"); (void)mappend(m, rules, accepted);
    }
    (void)mfreeze(m, rules, &m->accepted_rules);
    if (m->status == BC_OK) add_rules(m, &m->accepted_rules);
}
