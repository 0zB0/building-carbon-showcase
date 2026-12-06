#include "ifc_interpretations.h"
#include "internal.h"
#include <stdio.h>
#include <string.h>

static const char *text(yyjson_val *v, const char *key) {
    yyjson_val *value = yyjson_obj_get(v, key);
    return yyjson_is_str(value) && !memchr(yyjson_get_str(value), 0, yyjson_get_len(value))
               ? yyjson_get_str(value)
               : "";
}
static void headers(yyjson_val *value, const char *definition, BcApiResponse *out) {
    (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", text(value, "content_hash"));
    const char *segment = !strcmp(definition, "Receipt")                   ? "interpretations"
                          : !strcmp(definition, "QuantityDerivationProof") ? "quantity-derivations"
                                                                           : "quantity-interpretations";
    const char *id = !strcmp(definition, "QuantityDerivationProof")
                         ? text(yyjson_obj_get(value, "quantity"), "id")
                         : text(value, "id");
    (void)snprintf(out->location, sizeof(out->location), "/api/v1/runtime/ifc/0.1.0/%s/%s", segment, id);
    (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", text(value, "project_id"));
}
static BcStatus response(BcSchemaRegistry *schemas, const char *definition, BcJson *receipt, unsigned status,
                         BcApiResponse *out, BcError *error) {
    BcStatus result = bc_api_json_response_for(schemas, "ifc_rt", definition, receipt, status, out, error);
    if (result == BC_OK)
        headers(yyjson_doc_get_root(receipt->doc), definition, out);
    return result;
}
BcStatus bc_api_ifc_interpretation_get(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                                       const BcApiRequest *request, const char *id, BcApiResponse *out,
                                       BcError *error) {
    if (!config || !config->artifacts || !request || request->query_count || !bc_api_identifier(id))
        return bc_api_error(error, BC_INVALID_INPUT, "IFC_INTERPRETATION_ARGUMENT");
    BcJson receipt = {0};
    BcStatus result = bc_ifc_interpretation_get(store, schemas, config->artifacts, id, &receipt,
                                                out->authorized_project, error);
    if (result == BC_OK)
        result = response(schemas, "Receipt", &receipt, 200, out, error);
    bc_json_free(&receipt);
    return result;
}
static BcStatus create(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                       const BcApiRequest *request, const char *project_id, yyjson_val *input,
                       BcApiResponse *out, BcError *error, bool quantitative) {
    if (!config || !config->artifacts || !request || request->query_count || !bc_api_identifier(project_id))
        return bc_api_error(error, BC_INVALID_INPUT, "IFC_INTERPRETATION_ARGUMENT");
    /* Inclusion authors domain data and explicitly accepts a source quantity.
     * Membership roles are independent, so require both on every write/replay. */
    const char *operation = quantitative ? "interpretIfcQuantity" : "interpretIfcMaterial";
    const char *input_type = quantitative ? "QuantityInterpretationInput" : "Input";
    const char *output_type = quantitative ? "QuantityInterpretationReceipt" : "Receipt";
    BcStatus result = bc_store_require_role(store, BC_ROLE_REVIEWER, error);
    if (result == BC_OK)
        result = bc_store_require_role(store, BC_ROLE_EDITOR, error);
    if (result == BC_OK)
        result = bc_schema_validate(schemas, "ifc_rt", input_type, input, error);
    char request_hash[65] = {0};
    bool replayed = false;
    if (result == BC_OK)
        result = bc_api_replay(store, request, operation, request->path, input, request_hash, &replayed, out,
                               error);
    if (result == BC_OK && replayed) {
        BcJson previous = {0}, verified = {0};
        result = bc_json_parse(store->allocator, out->body.data, out->body.len, NULL, &previous, error);
        yyjson_val *value = yyjson_doc_get_root(previous.doc);
        if (result == BC_OK)
            result = bc_schema_validate(schemas, "ifc_rt", output_type, value, error);
        if (result == BC_OK)
            result =
                quantitative
                    ? bc_ifc_quantity_interpretation_get(store, schemas, config->artifacts, text(value, "id"),
                                                         &verified, out->authorized_project, error)
                    : bc_ifc_interpretation_get(store, schemas, config->artifacts, text(value, "id"),
                                                &verified, out->authorized_project, error);
        if (result == BC_OK &&
            strcmp(text(value, "content_hash"), text(yyjson_doc_get_root(verified.doc), "content_hash")))
            result = bc_api_error(error, BC_STORAGE_FAILURE, "IFC_RECEIPT_REPLAY_PIN");
        if (result == BC_OK)
            headers(yyjson_doc_get_root(verified.doc), output_type, out);
        bc_json_free(&verified);
        bc_json_free(&previous);
        return result;
    }
    BcJson current = {0}, receipt = {0};
    if (result == BC_OK)
        result = bc_api_project_guard(store, request, project_id, true, &current, error);
    yyjson_val *project = yyjson_doc_get_root(current.doc),
               *expected = yyjson_obj_get(input, "expected_project_revision");
    if (result == BC_OK && (strcmp(text(project, "id"), text(expected, "id")) ||
                            strcmp(text(project, "content_hash"), text(expected, "content_hash"))))
        result = bc_api_error(error, BC_CONFLICT, "STALE_PROJECT");
    char identifiers[8][37] = {{0}}, now[32] = {0};
    for (size_t i = 0; result == BC_OK && i < 8; i++)
        result = bc_api_new_id(identifiers[i], error);
    if (result == BC_OK && !bc_api_timestamp(now))
        result = bc_api_error(error, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcIfcInterpretationMetadata metadata = {.receipt_id = identifiers[0],
                                            .material_use_id = identifiers[1],
                                            .quantity_id = identifiers[2],
                                            .selection_id = identifiers[3],
                                            .review_id = identifiers[4],
                                            .dataset_revision_id = identifiers[5],
                                            .project_revision_id = identifiers[6],
                                            .quantity_resource_id = identifiers[7],
                                            .created_at = now};
    if (result == BC_OK)
        result = quantitative
                     ? bc_ifc_quantity_interpretation_publish(store, schemas, config->artifacts, project_id,
                                                              input, &metadata, &receipt, error)
                     : bc_ifc_interpretation_publish(store, schemas, config->artifacts, project_id, input,
                                                     &metadata, &receipt, error);
    if (result == BC_OK)
        result = response(schemas, output_type, &receipt, 201, out, error);
    if (result == BC_OK)
        result = bc_store_idempotency_finish(store, operation, request->path, request->idempotency_key,
                                             request_hash, 201, (BcStringView){out->body.data, out->body.len},
                                             error);
    bc_json_free(&current);
    bc_json_free(&receipt);
    return result;
}
BcStatus bc_api_ifc_interpretation_create(const BcApiConfig *config, BcStore *store,
                                          BcSchemaRegistry *schemas, const BcApiRequest *request,
                                          const char *project_id, yyjson_val *input, BcApiResponse *out,
                                          BcError *error) {
    return create(config, store, schemas, request, project_id, input, out, error, false);
}
BcStatus bc_api_ifc_quantity_interpretation_create(const BcApiConfig *config, BcStore *store,
                                                   BcSchemaRegistry *schemas, const BcApiRequest *request,
                                                   const char *project_id, yyjson_val *input,
                                                   BcApiResponse *out, BcError *error) {
    return create(config, store, schemas, request, project_id, input, out, error, true);
}
static BcStatus quantity_read(const BcApiConfig *config, BcStore *store, BcSchemaRegistry *schemas,
                              const BcApiRequest *request, const char *id, BcApiResponse *out, BcError *error,
                              bool proof) {
    if (!config || !config->artifacts || !request || request->query_count || !bc_api_identifier(id))
        return bc_api_error(error, BC_INVALID_INPUT, "IFC_QUANTITY_ARGUMENT");
    BcJson result = {0};
    BcStatus st = proof ? bc_ifc_quantity_derivation_get(store, schemas, config->artifacts, id, &result,
                                                         out->authorized_project, error)
                        : bc_ifc_quantity_interpretation_get(store, schemas, config->artifacts, id, &result,
                                                             out->authorized_project, error);
    if (st == BC_OK)
        st = response(schemas, proof ? "QuantityDerivationProof" : "QuantityInterpretationReceipt", &result,
                      200, out, error);
    bc_json_free(&result);
    return st;
}
BcStatus bc_api_ifc_quantity_interpretation_get(const BcApiConfig *config, BcStore *store,
                                                BcSchemaRegistry *schemas, const BcApiRequest *request,
                                                const char *id, BcApiResponse *out, BcError *error) {
    return quantity_read(config, store, schemas, request, id, out, error, false);
}
BcStatus bc_api_ifc_quantity_derivation_get(const BcApiConfig *config, BcStore *store,
                                            BcSchemaRegistry *schemas, const BcApiRequest *request,
                                            const char *id, BcApiResponse *out, BcError *error) {
    return quantity_read(config, store, schemas, request, id, out, error, true);
}
