#define _POSIX_C_SOURCE 200809L
#include "bc/calculation.h"
#include "bc/decimal.h"
#include "bc/support_context.h"
#include "calculations.h"
#include "average_replacements.h"
#include "average_replacements_v2.h"
#include "comparisons.h"
#include "completeness.h"
#include "declared_maintenance.h"
#include "declared_maintenance_choices.h"
#include "epd_contexts.h"
#include "epd_source_sets.h"
#include "history.h"
#include "ifc_interpretations.h"
#include "ifc_replacement_imports.h"
#include "ifc_replacements.h"
#include "imports.h"
#include "internal.h"
#include "operational_model_sources.h"
#include "pv_numeric_sources.h"
#include "physical_previews.h"
#include "policy_views.h"
#include "rebases.h"
#include "reports.h"
#include "scenario_subjects.h"
#include "source_urls.h"
#include "transport_allocations.h"
#include "water_cycles.h"
#include "review_batches.h"
#include "whole_life.h"
#include "whole_life_comparisons.h"
#include "whole_life_imports.h"
#include "whole_life_resources.h"
#include <errno.h>
#include <limits.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
typedef struct {
    const char *method, *path, *operation, *family, *query_names;
} BcApiRoute;
#include "generated/routes.inc"
#include "epd_ai.h"
#include "workbench.h"
/* Additive runtime representations. The 88 frozen contract routes and their
 * full immutable payloads retain their original meanings. */
static const BcApiRoute ui_routes[] = {
    {"GET", "/api/v1/runtime/public-guest/0.1.0/selection", "getPublicGuestSelection", "guest_access_rt", ""},
    {"PUT", "/api/v1/runtime/public-guest/0.1.0/selection", "selectPublicGuestProject", "guest_access_rt", ""},
    {"GET", "/api/v1/runtime/workbench/0.1.0/projects/{project_id}/processing", "listWorkbenchProcessing", "workbench_rt", ""},
    {"POST", "/api/v1/runtime/workbench/0.1.0/projects/{project_id}/processing", "startWorkbenchProcessing", "workbench_rt", ""},
    {"GET", "/api/v1/runtime/workbench/0.1.0/projects/{project_id}/state", "getWorkbenchState", "workbench_rt", ""},
    {"PUT", "/api/v1/runtime/workbench/0.1.0/projects/{project_id}/state", "saveWorkbenchState", "workbench_rt", ""},
    {"POST", "/api/v1/runtime/workbench/0.1.0/projects/{project_id}/sources", "uploadWorkbenchSource", "workbench_rt", ""},
    {"GET", "/api/v1/runtime/epd-ai/0.1.0/capabilities", "getEpdAiCapabilities", "epd_ai_rt", ""},
    {"POST", "/api/v1/runtime/epd-ai/0.1.0/projects/{project_id}/extractions", "extractEpdAi", "epd_ai_rt", ""},
#include "generated/average_replacement_v2_routes.inc"
#include "generated/water_cycle_routes.inc"
#include "generated/review_batch_routes.inc"
#include "generated/pv_numeric_routes.inc"
    {"POST", "/api/v1/runtime/average-replacements/0.1.0/projects/{project_id}/proposals",
     "prepareAverageReplacement", "average_rt", ""},
    {"GET", "/api/v1/runtime/average-replacements/0.1.0/proposals/{proposal_id}",
     "getAverageReplacementProposal", "average_rt", ""},
    {"POST", "/api/v1/runtime/average-replacements/0.1.0/projects/{project_id}/bindings",
     "bindAverageReplacement", "average_rt", ""},
    {"GET", "/api/v1/runtime/average-replacements/0.1.0/bindings/{binding_id}",
     "getAverageReplacementBinding", "average_rt", ""},
    {"GET", "/api/v1/runtime/average-replacements/0.1.0/snapshots/{snapshot_id}/period-attributions",
     "getAverageReplacementAttributions", "average_rt", ""},
    {"GET", "/api/v1/runtime/maintenance/0.1.0/projects/{project_id}/binding-sources",
     "listDeclaredMaintenanceSources", "maintenance_rt", "|kind||cursor||limit|"},
    {"POST", "/api/v1/runtime/maintenance/0.1.0/projects/{project_id}/bindings",
     "writeDeclaredMaintenanceBinding", "maintenance_rt", ""},
    {"GET", "/api/v1/runtime/maintenance/0.1.0/bindings/{id}",
     "getDeclaredMaintenanceBinding", "maintenance_rt", ""},
    {"GET", "/api/v1/runtime/physical/0.1.0/calculations/{snapshot_id}/transport-allocations/{stable_line_key}",
     "getTransportAllocationPage", "physical_rt", "|result_hash||cursor||limit|"},
    {"POST", "/api/v1/runtime/energy-models/0.1.0/projects/{project_id}/sources",
     "uploadOperationalEnergySource", "energy_rt", ""},
    {"GET", "/api/v1/runtime/energy-models/0.1.0/snapshots/{snapshot_id}/source-checks",
     "getOperationalEnergySourceChecks", "energy_rt", ""},
    {"GET", "/api/v1/runtime/physical/0.1.0/change-previews/{preview_id}/physical-records",
     "getPhysicalPreviewRecords", "physical_rt", "|kind||cursor||limit|"},
    {"POST", "/api/v1/runtime/physical/0.1.0/projects/{project_id}/lifecycle-resources",
     "writePhysicalLifecycleResource", "physical_rt", ""},
    {"GET", "/api/v1/runtime/sources/0.1.0/capabilities", "getSourceRetrievalCapabilities", "source_rt", ""},
    {"GET", "/api/v1/runtime/sources/0.1.0/retrievals/{source_id}", "getSourceRetrieval", "source_rt", ""},
    {"GET", "/api/v1/runtime/ifc/0.1.0/quantity-derivations/{quantity_id}", "getIfcQuantityDerivation",
     "ifc_rt", ""},
    {"POST", "/api/v1/runtime/ifc/0.1.0/projects/{project_id}/quantity-interpretations",
     "interpretIfcQuantity", "ifc_rt", ""},
    {"GET", "/api/v1/runtime/ifc/0.1.0/quantity-interpretations/{id}", "getIfcQuantityInterpretation",
     "ifc_rt", ""},
    {"GET", "/api/v1/runtime/epd-source-sets/0.1.0/projects/{project_id}/source-sets", "listEpdSourceSets",
     "epd_set_rt", "|cursor||limit|"},
    {"POST", "/api/v1/runtime/epd-source-sets/0.1.0/projects/{project_id}/source-sets", "createEpdSourceSet",
     "epd_set_rt", ""},
    {"GET", "/api/v1/runtime/epd-source-sets/0.1.0/source-sets/{source_set_id}", "getEpdSourceSet",
     "epd_set_rt", ""},
    {"POST", "/api/v1/runtime/epd-source-sets/0.1.0/source-sets/{source_set_id}/reviews",
     "reviewEpdSourceSet", "epd_set_rt", ""},
    {"POST", "/api/v1/runtime/epd-source-sets/0.1.0/source-sets/{source_set_id}/programme-status",
     "recordEpdProgrammeStatus", "epd_set_rt", ""},
    {"POST", "/api/v1/runtime/ifc/0.1.0/projects/{project_id}/replacement-previews",
     "createIfcReplacementPreview", "ifc_rt", ""},
    {"GET", "/api/v1/runtime/ifc/0.1.0/replacement-previews/{id}", "getIfcReplacementPreview", "ifc_rt", ""},
    {"POST", "/api/v1/runtime/ifc/0.1.0/replacement-previews/{id}/identity-mappings",
     "proposeIfcIdentityMapping", "ifc_rt", ""},
    {"GET", "/api/v1/runtime/ifc/0.1.0/identity-mappings/{id}", "getIfcIdentityMapping", "ifc_rt", ""},
    {"POST", "/api/v1/runtime/ifc/0.1.0/identity-mappings/{id}/confirm", "confirmIfcIdentityMapping",
     "ifc_rt", ""},
    {"POST", "/api/v1/runtime/ifc/0.1.0/replacement-previews/{id}/commit", "commitIfcReplacement", "ifc_rt",
     ""},
    {"GET", "/api/v1/runtime/ifc/0.1.0/replacement-receipts/{id}", "getIfcReplacementReceipt", "ifc_rt", ""},
    {"POST", "/api/v1/runtime/ifc/0.1.0/projects/{project_id}/replacement-imports",
     "prepareIfcReplacementImport", "ifc_rt", ""},
    {"POST", "/api/v1/runtime/completeness/0.1.0/projects/{project_id}/declarations",
     "authorInventoryDeclaration", "inventory_rt", ""},
    {"GET", "/api/v1/runtime/completeness/0.1.0/declarations/{id}", "getInventoryDeclaration", "inventory_rt",
     ""},
    {"POST", "/api/v1/runtime/ifc/0.1.0/projects/{project_id}/interpretations", "interpretIfcMaterial",
     "ifc_rt", ""},
    {"GET", "/api/v1/runtime/ifc/0.1.0/interpretations/{id}", "getIfcInterpretation", "ifc_rt", ""},
    {"GET", "/api/v1/runtime/epd/0.1.0/projects/{project_id}/contexts", "listEpdNormalizationContexts",
     "epd_rt", "|cursor||limit||source_artifact_id|"},
    {"POST", "/api/v1/runtime/epd/0.1.0/projects/{project_id}/contexts", "createEpdNormalizationContext",
     "epd_rt", ""},
    {"GET", "/api/v1/runtime/epd/0.1.0/contexts/{id}", "getEpdNormalizationContext", "epd_rt", ""},
    {"POST", "/api/v1/runtime/epd/0.1.0/contexts/{id}/reviews", "reviewEpdNormalizationContext", "epd_rt",
     ""},
    {"GET", "/api/v1/runtime/whole-life/0.1.0/policies/{id}/bindings/{kind}", "getWholeLifePolicyBindingPage",
     "policy_rt", "|cursor||limit|"},
    {"POST", "/api/v1/runtime/whole-life/0.1.0/projects/{project_id}/policies", "configureWholeLifePolicy",
     "whole_life_rt", ""},
    {"GET", "/api/v1/ui/0.1.0/reports/{id}/manifest", "getReportManifest", "ui", ""},
    {"GET", "/api/v1/ui/0.1.0/reports/{id}/bundle", "getReportBundle", "ui", ""},
    {"GET", "/api/v1/ui/0.1.0/whole-life/reports/{id}/manifest", "getReportManifest", "whole_life", ""},
    {"GET", "/api/v1/ui/0.1.0/whole-life/reports/{id}/bundle", "getReportBundle", "whole_life", ""},
    {"GET", "/api/v1/ui/0.1.0/scenarios/{id}/subjects/{kind}", "getScenarioSubjectPage", "ui",
     "|cursor||limit||record_id||material_use_id||product_variant_id|"},
    {"POST", "/api/v1/ui/0.1.0/comparisons", "createComparisonSummary", "ui", ""},
    {"GET", "/api/v1/ui/0.1.0/comparisons/{id}/items/{kind}", "getComparisonItemPage", "ui",
     "|cursor||limit|"},
    {"GET", "/api/v1/ui/0.1.0/comparisons/{id}/full", "getFullComparison", "base", ""},
    {"GET", "/api/v1/ui/0.1.0/comparisons/{id}/diff", "getComparisonDiff", "ui", ""},
    {"GET", "/api/v1/ui/0.1.0/comparisons/{id}", "getComparisonSummary", "ui", ""},
    {"GET", "/api/v1/ui/0.1.0/assessment-revisions/{id}/reviews", "getAssessmentInputReviewPage", "ui",
     "|cursor||limit|"},
    {"GET", "/api/v1/ui/0.1.0/calculations/{id}/coverage/{kind}", "getCalculationCoveragePage", "ui",
     "|cursor||limit|"},
    {"GET", "/api/v1/ui/0.1.0/projects/{id}/scenarios", "listScenarioSummaries", "ui",
     "|cursor||limit||scenario_id|"},
    {"GET", "/api/v1/ui/0.1.0/calculations/{id}", "getCalculationSummary", "ui", ""},
    {"GET", "/api/v1/ui/0.1.0/scenarios/{id}/full", "getFullScenarioRevision", "base", ""}};
static bool route_path(const char *pattern, const char *path) {
    while (*pattern && *path) {
        if (*pattern == '{') {
            const char *end = strchr(pattern, '}');
            if (!end)
                return false;
            pattern = end + 1;
            const char *segment = path;
            while (*path && *path != '/')
                path++;
            if (path == segment || (size_t)(path - segment) > 200)
                return false;
        } else if (*pattern++ != *path++)
            return false;
    }
    return !*pattern && !*path;
}
static const BcApiRoute *route_find(const char *method, const char *path) {
    for (size_t i = 0; i < sizeof(bc_routes) / sizeof(bc_routes[0]); i++)
        if (!strcmp(bc_routes[i].method, method) && route_path(bc_routes[i].path, path))
            return &bc_routes[i];
    for (size_t i = 0; i < sizeof(ui_routes) / sizeof(ui_routes[0]); i++)
        if (!strcmp(ui_routes[i].method, method) && route_path(ui_routes[i].path, path))
            return &ui_routes[i];
    return NULL;
}
static const char *read_definition(const char *operation) {
    static const struct {
        const char *operation, *definition;
    } readers[] = {{"getDatasetManifest", "DatasetManifest"},
                   {"getCalculationSnapshot", "CalculationSnapshot"},
                   {"getImportPreview", "ImportPreview"},
                   {"getQuantityInventoryRevision", "InventoryRevision"},
                   {"getQuantityInventoryImportPreview", "ImportPreview"},
                   {"getQuantityInventoryCommit", "ImportReceipt"},
                   {"getQuantitySupportContextRevision", "SupportContext"},
                   {"getQuantityProvenanceRebasePreview", "RebasePreview"},
                   {"getQuantityProvenanceRebaseReceipt", "RebaseReceipt"},
                   {"getWholeLifeResourceRevision", "ExtensionResourceRevision"},
                   {"getWholeLifePolicy", "ExtensionPolicy"},
                   {"getWholeLifeChangePreview", "ExtensionChangePreview"},
                   {"getWholeLifeScenarioRevision", "ExtensionScenarioRevision"},
                   {"getWholeLifeInputBundle", "ExtensionInputBundle"},
                   {"getWholeLifeImportPreview", "ExtensionImportPreview"},
                   {"getWholeLifeCalculation", "ExtendedCalculationSnapshot"},
                   {"getWholeLifeComparison", "ExtendedComparison"}};
    for (size_t i = 0; i < sizeof(readers) / sizeof(readers[0]); i++)
        if (!strcmp(operation, readers[i].operation))
            return readers[i].definition;
    return NULL;
}
static bool route_segment(const BcApiRoute *route, const char *path, const char *name, char *value,
                          size_t expected_length) {
    const char *pattern = route->path;
    while (*pattern && *path) {
        if (*pattern != '{') {
            if (*pattern++ != *path++)
                return false;
            continue;
        }
        const char *end = strchr(pattern, '}'), *segment_end = strchr(path, '/');
        if (!end)
            return false;
        size_t size = segment_end ? (size_t)(segment_end - path) : strlen(path);
        if ((size_t)(end - pattern - 1) == strlen(name) && !memcmp(pattern + 1, name, strlen(name))) {
            if (size != expected_length)
                return false;
            memcpy(value, path, size);
            value[size] = 0;
            return true;
        }
        pattern = end + 1;
        path += size;
    }
    return false;
}
static bool route_parameter(const BcApiRoute *route, const char *path, const char *name, char id[37]) {
    return route_segment(route, path, name, id, 36) && bc_api_identifier(id);
}
static bool route_hash_parameter(const BcApiRoute *route, const char *path, const char *name,
                                char hash[65]) {
    if (!route_segment(route, path, name, hash, 64))
        return false;
    for (size_t i = 0; i < 64; i++)
        if (!((hash[i] >= '0' && hash[i] <= '9') || (hash[i] >= 'a' && hash[i] <= 'f')))
            return false;
    return true;
}
static bool route_identifier(const BcApiRoute *route, const char *path, char id[37]) {
    return route_parameter(route, path, "id", id);
}
static const char *query_value(const BcApiRequest *req, const char *key) {
    for (size_t i = 0; i < req->query_count; i++)
        if (!strcmp(req->queries[i].name, key))
            return req->queries[i].value;
    return NULL;
}

BcStatus bc_api_error(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "", "Request cannot be completed");
}
static BcStatus monotonic_ms(uint64_t *out, BcError *error) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0 || now.tv_sec < 0 || now.tv_nsec < 0 ||
        now.tv_nsec >= 1000000000L || (uint64_t)now.tv_sec > (UINT64_MAX - 120999u) / 1000u)
        return bc_api_error(error, BC_INTERNAL_ERROR, "REQUEST_CLOCK_UNAVAILABLE");
    *out = (uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u;
    return BC_OK;
}
BcStatus bc_api_request_bound_deadline(const BcApiRequest *request, BcApiRequest *bound,
                                       BcError *error) {
    if (!request || !bound)
        return bc_api_error(error, BC_INVALID_INPUT, "REQUEST_REQUIRED");
    uint64_t now = 0;
    BcStatus status = monotonic_ms(&now, error);
    if (status != BC_OK)
        return status;
    *bound = *request;
    if (!bound->deadline_monotonic_ms || bound->deadline_monotonic_ms > now + 120000u)
        bound->deadline_monotonic_ms = now + 120000u;
    if (bound->deadline_monotonic_ms <= now)
        return bc_api_error(error, BC_CAPABILITY_UNAVAILABLE, "REQUEST_TIMEOUT");
    return BC_OK;
}
BcStatus bc_api_deadline_remaining(const BcApiRequest *request, uint64_t *remaining_ms,
                                   BcError *error) {
    if (remaining_ms)
        *remaining_ms = 0;
    if (!request || !request->deadline_monotonic_ms)
        return bc_api_error(error, BC_INTERNAL_ERROR, "REQUEST_DEADLINE_UNBOUND");
    uint64_t now = 0;
    BcStatus status = monotonic_ms(&now, error);
    if (status != BC_OK)
        return status;
    if (request->deadline_monotonic_ms <= now)
        return bc_api_error(error, BC_CAPABILITY_UNAVAILABLE, "REQUEST_TIMEOUT");
    if (remaining_ms)
        *remaining_ms = request->deadline_monotonic_ms - now;
    return BC_OK;
}
bool bc_api_identifier(const char *s) {
    if (!s || strlen(s) != 36)
        return false;
    for (size_t i = 0; i < 36; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-')
                return false;
        } else if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return false;
    }
    return true;
}
BcStatus bc_api_new_id(char out[37], BcError *e) {
    unsigned char bytes[16];
    if (RAND_bytes(bytes, sizeof(bytes)) != 1)
        return bc_api_error(e, BC_INTERNAL_ERROR, "REQUEST_ID_FAILED");
    bytes[6] = (unsigned char)((bytes[6] & 15u) | 64u);
    bytes[8] = (unsigned char)((bytes[8] & 63u) | 128u);
    static const char hex[] = "0123456789abcdef";
    size_t p = 0;
    for (size_t i = 0; i < 16; i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            out[p++] = '-';
        out[p++] = hex[bytes[i] >> 4];
        out[p++] = hex[bytes[i] & 15u];
    }
    out[p] = 0;
    return BC_OK;
}
bool bc_api_timestamp(char out[32]) {
    time_t now = time(NULL);
    struct tm utc;
    if (now == (time_t)-1 || !gmtime_r(&now, &utc))
        return false;
    return strftime(out, 32, "%Y-%m-%dT%H:%M:%SZ", &utc) > 0;
}
BcStatus bc_api_serialize(yyjson_mut_doc *doc, BcString *out, BcError *e) {
    memset(out, 0, sizeof(*out));
    size_t n = 0;
    char *text = yyjson_mut_write(doc, 0, &n);
    if (!text)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    *out = (BcString){text, n, &bc_system_allocator};
    return BC_OK;
}
bool bc_api_put_string(yyjson_mut_doc *d, yyjson_mut_val *o, const char *key, const char *value) {
    return value && yyjson_mut_obj_put(o, yyjson_mut_str(d, key), yyjson_mut_strcpy(d, value));
}
bool bc_api_copy_member(yyjson_mut_doc *d, yyjson_mut_val *o, const char *key, yyjson_val *source) {
    yyjson_val *v = yyjson_obj_get(source, key);
    return v && yyjson_mut_obj_put(o, yyjson_mut_str(d, key), yyjson_val_mut_copy(d, v));
}
void bc_api_response_free(BcApiResponse *r) {
    if (r) {
        if (r->has_artifact_fd && r->artifact_fd >= 0)
            (void)close(r->artifact_fd);
        bc_string_free(&r->body);
        memset(r, 0, sizeof(*r));
    }
}
BcStatus bc_api_problem(BcAllocator *a, unsigned status, const char *code, const char *detail,
                        BcApiResponse *out, BcError *e) {
    (void)a;
    if (!out || status < 400 || status > 599 || !code || !detail)
        return bc_api_error(e, BC_INVALID_INPUT, "PROBLEM_ARGUMENT");
    bc_api_response_free(out);
    out->status = status;
    BcStatus result = bc_api_new_id(out->request_id, e);
    if (result != BC_OK)
        return result;
    strcpy(out->content_type, "application/problem+json");
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    bool ok = root && bc_api_put_string(doc, root, "type", "urn:building-carbon:problem") &&
              bc_api_put_string(doc, root, "title", "Zahteva ni uspela") &&
              yyjson_mut_obj_add_uint(doc, root, "status", status) &&
              bc_api_put_string(doc, root, "code", code) && bc_api_put_string(doc, root, "detail", detail) &&
              bc_api_put_string(doc, root, "request_id", out->request_id) &&
              bc_api_put_string(doc, root, "data_path", "") &&
              bc_api_put_string(doc, root, "allowed_next_action",
                                status == 401                    ? "Ponovno se prijavi."
                                : status == 409 || status == 412 ? "Osveži podatke in preglej spremembo."
                                                                 : "Preveri zahtevo in stanje storitve.");
    result = ok ? bc_api_serialize(doc, &out->body, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    yyjson_mut_doc_free(doc);
    return result;
}
BcStatus bc_api_db_query(BcStore *s, const char *sql, int count, const char *const *p, PGresult **out,
                         BcError *e) {
    *out = PQexecParams(s->connection, sql, count, NULL, p, NULL, NULL, 0);
    if (!*out || PQresultStatus(*out) != PGRES_TUPLES_OK) {
        PQclear(*out);
        *out = NULL;
        return bc_api_error(e, BC_STORAGE_FAILURE, "DATABASE_UNAVAILABLE");
    }
    return BC_OK;
}
BcStatus bc_api_bytea_json(PGresult *r, int row, int column, BcJson *out, BcError *e) {
    size_t n = 0;
    unsigned char *bytes = PQunescapeBytea((unsigned char *)PQgetvalue(r, row, column), &n);
    if (!bytes)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    BcStatus status = bc_json_parse(&bc_system_allocator, (const char *)bytes, n, NULL, out, e);
    PQfreemem(bytes);
    return status;
}
BcStatus bc_api_generated_bytea_json(PGresult *r, int row, int column, BcJson *out, BcError *e) {
    if (!r || PQgetisnull(r, row, column))
        return bc_api_error(e, BC_STORAGE_FAILURE, "RECORD_BYTES_INVALID");
    if (PQfformat(r, column) == 1)
        return bc_calculation_private_parse(&bc_system_allocator, PQgetvalue(r, row, column),
                                            (size_t)PQgetlength(r, row, column), out, e);
    size_t n = 0;
    unsigned char *bytes = PQunescapeBytea((unsigned char *)PQgetvalue(r, row, column), &n);
    if (!bytes)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    BcStatus status = bc_calculation_private_parse(&bc_system_allocator, (const char *)bytes, n, out, e);
    PQfreemem(bytes);
    return status;
}
BcStatus bc_api_heavy_guard(BcStore *store, BcError *e) {
    const char *parameters[] = {store->workspace};
    PGresult *r = NULL;
    BcStatus status = bc_api_db_query(
        store, "SELECT pg_try_advisory_xact_lock(hashtextextended($1::text,1840911))", 1, parameters, &r, e);
    if (status == BC_OK && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), "t")))
        status = bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "WORKSPACE_HEAVY_OPERATION_BUSY");
    PQclear(r);
    return status;
}
static BcStatus json_response(BcSchemaRegistry *registry, const char *family, const char *type, BcJson *json,
                              bool generated, unsigned status, BcApiResponse *out, BcError *e) {
    BcStatus result = generated
                          ? bc_schema_validate_ex(registry, family, type, yyjson_doc_get_root(json->doc),
                                                  BC_CALCULATION_PRIVATE_SCHEMA_STEPS, e)
                          : bc_schema_validate(registry, family, type, yyjson_doc_get_root(json->doc), e);
    if (result != BC_OK)
        return result;
    yyjson_val *root = yyjson_doc_get_root(json->doc);
    const char *members[] = {"content_hash", "state_hash", "result_hash", "preview_hash", "input_hash"};
    const char *kinds[] = {"record", "state", "result", "preview", "input"};
    for (size_t i = 0; i < sizeof(members) / sizeof(members[0]); i++) {
        if ((i == 1 && strcmp(type, "PublishedReport") && strcmp(type, "AssessmentState") &&
             strcmp(type, "ExtensionState")) ||
            (i == 2 && strcmp(type, "CalculationSnapshot") && strcmp(type, "ExtendedCalculationSnapshot")) ||
            (i == 3 && strcmp(type, "ChangePreview") && strcmp(type, "ImportPreview") &&
             strcmp(type, "MappingPreview") && strcmp(type, "ExtensionChangePreview") &&
             strcmp(type, "ExtensionImportPreview") && strcmp(type, "RebasePreview") &&
             strcmp(type, "ReplacementPreview")) ||
            (i == 4 && strcmp(type, "CalculationInputBundle") && strcmp(type, "ExtensionInputBundle")))
            continue;
        yyjson_val *stored = yyjson_obj_get(root, members[i]);
        if (!stored)
            continue;
        char hash[65];
        BcCanonicalProfile profile =
            (!strcmp(family, "base") || !strcmp(family, "epd_rt") || !strcmp(family, "epd_set_rt") ||
             !strcmp(family, "ifc_rt") || !strcmp(family, "inventory_rt") || !strcmp(family, "source_rt") ||
             !strcmp(family, "export_rt") || !strcmp(family, "physical_rt") ||
             !strcmp(family, "energy_rt") || !strcmp(family, "pv_numeric_rt") || !strcmp(family, "maintenance_rt") ||
             !strcmp(family, "average_rt") || !strcmp(family, "average_v2_rt") ||
             !strcmp(family, "water_cycle_rt") || !strcmp(family, "review_batch_rt"))
                ? BC_CANONICAL_BASE
            : (!strcmp(family, "whole_life") || !strcmp(family, "whole_life_rt")) ? BC_CANONICAL_WHOLE_LIFE
                                            : BC_CANONICAL_QUANTITY;
        const char *kind = profile == BC_CANONICAL_QUANTITY && i ? members[i] : kinds[i];
        result = bc_canonical_digest_ex(
            &bc_system_allocator, profile, root, kind,
            generated ? BC_CALCULATION_PRIVATE_CANONICAL_BYTES : 32u * 1024u * 1024u, hash, e);
        if (result != BC_OK)
            return result;
        if (!yyjson_is_str(stored) || yyjson_get_len(stored) != 64 ||
            memcmp(yyjson_get_str(stored), hash, 64))
            return bc_api_error(e, BC_STORAGE_FAILURE, "RESPONSE_INTEGRITY_FAILED");
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
        break;
    }
    yyjson_mut_doc *doc = yyjson_doc_mut_copy(json->doc, NULL);
    if (!doc)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    result = bc_api_serialize(doc, &out->body, e);
    yyjson_mut_doc_free(doc);
    if (result != BC_OK)
        return result;
    yyjson_val *h = yyjson_obj_get(yyjson_doc_get_root(json->doc), "content_hash");
    if (yyjson_is_str(h) && yyjson_get_len(h) == 64)
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", yyjson_get_str(h));
    out->status = status;
    out->generated_document = generated;
    strcpy(out->content_type, "application/json");
    return BC_OK;
}
BcStatus bc_api_json_response_for(BcSchemaRegistry *registry, const char *family, const char *type,
                                  BcJson *json, unsigned status, BcApiResponse *out, BcError *e) {
    return json_response(registry, family, type, json, false, status, out, e);
}
BcStatus bc_api_generated_response(BcSchemaRegistry *registry, const char *type, BcJson *json,
                                   unsigned status, BcApiResponse *out, BcError *e) {
    if (strcmp(type, "ScenarioRevision") && strcmp(type, "ScenarioCreationResult") &&
        strcmp(type, "ScenarioPage") && strcmp(type, "ChangePreview"))
        return bc_api_error(e, BC_INVALID_INPUT, "GENERATED_RESPONSE_TYPE_INVALID");
    return json_response(registry, "base", type, json, true, status, out, e);
}
BcStatus bc_api_generated_response_for(BcSchemaRegistry *registry, const char *family, const char *type,
                                       BcJson *json, unsigned status, BcApiResponse *out, BcError *e) {
    if (!strcmp(family, "base"))
        return bc_api_generated_response(registry, type, json, status, out, e);
    bool quantity_receipt = !strcmp(family, "quantity") && !strcmp(type, "RebaseReceipt");
    bool source_set_view = !strcmp(family, "epd_set_rt") &&
                           (!strcmp(type, "SourceSetDetails") || !strcmp(type, "SourceSetPage"));
    if (!quantity_receipt && !source_set_view)
        return bc_api_error(e, BC_INVALID_INPUT, "GENERATED_RESPONSE_TYPE_INVALID");
    return json_response(registry, family, type, json, true, status, out, e);
}
BcStatus bc_api_mut_response_for(BcSchemaRegistry *registry, const char *family, const char *type,
                                 yyjson_mut_doc *doc, unsigned status, BcApiResponse *out, BcError *e) {
    BcString bytes = {0};
    BcJson json = {0};
    BcStatus result = bc_api_serialize(doc, &bytes, e);
    if (result == BC_OK)
        result = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &json, e);
    if (result == BC_OK)
        result = bc_api_json_response_for(registry, family, type, &json, status, out, e);
    bc_json_free(&json);
    bc_string_free(&bytes);
    return result;
}
BcStatus bc_api_json_response(BcSchemaRegistry *registry, const char *type, BcJson *json, unsigned status,
                              BcApiResponse *out, BcError *e) {
    return bc_api_json_response_for(registry, "base", type, json, status, out, e);
}
BcStatus bc_api_mut_response(BcSchemaRegistry *registry, const char *type, yyjson_mut_doc *doc,
                             unsigned status, BcApiResponse *out, BcError *e) {
    return bc_api_mut_response_for(registry, "base", type, doc, status, out, e);
}
BcStatus bc_api_seal(yyjson_mut_doc *doc, char hash[65], BcError *e) {
    BcString bytes = {0};
    BcJson json = {0};
    BcStatus result = bc_api_serialize(doc, &bytes, e);
    if (result == BC_OK)
        result = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, &json, e);
    if (result == BC_OK)
        result = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(json.doc),
                                     "record", hash, e);
    if (result == BC_OK && !bc_api_put_string(doc, yyjson_mut_doc_get_root(doc), "content_hash", hash))
        result = bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    bc_json_free(&json);
    bc_string_free(&bytes);
    return result;
}
static BcStatus request_hash(const BcApiRequest *req, yyjson_val *body, char out[65], BcError *e) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "REQUEST_MEMORY");
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    bool ok = root && bc_api_put_string(doc, root, "method", req->method) &&
              bc_api_put_string(doc, root, "path", req->path) &&
              bc_api_put_string(doc, root, "if_match", req->if_match ? req->if_match : "") &&
              yyjson_mut_obj_add_val(doc, root, "body",
                                     body ? yyjson_val_mut_copy(doc, body) : yyjson_mut_null(doc));
    BcString bytes = {0}, canonical = {0};
    BcJson parsed = {0};
    BcStatus status =
        ok ? bc_api_serialize(doc, &bytes, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "REQUEST_MEMORY");
    BcJsonLimits limits=bc_json_limits();
    const char *ai_prefix="/api/v1/runtime/epd-ai/0.1.0/";
    if(!strncmp(req->path,ai_prefix,strlen(ai_prefix))) limits.max_string_bytes=12u*1024u*1024u;
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, &limits, &parsed, e);
    if (status == BC_OK)
        status = bc_canonical_encode(&bc_system_allocator, BC_CANONICAL_JSON, yyjson_doc_get_root(parsed.doc),
                                     NULL, &canonical, e);
    if (status == BC_OK)
        status = bc_sha256(canonical.data, canonical.len, out, e);
    bc_string_free(&bytes);
    bc_string_free(&canonical);
    bc_json_free(&parsed);
    yyjson_mut_doc_free(doc);
    return status;
}
BcStatus bc_api_replay(BcStore *s, const BcApiRequest *req, const char *op, const char *target,
                       yyjson_val *body, char hash[65], bool *replayed, BcApiResponse *out, BcError *e) {
    if (!req->idempotency_key || !req->idempotency_key[0] || strlen(req->idempotency_key) > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "IDEMPOTENCY_KEY_REQUIRED");
    BcStatus status = request_hash(req, body, hash, e);
    if (status != BC_OK)
        return status;
    int code = 0;
    status = bc_store_idempotency(s, op, target, req->idempotency_key, hash, replayed, &code, &out->body, e);
    if (status == BC_OK && *replayed) {
        out->status = (unsigned)code;
        strcpy(out->content_type, "application/json");
        BcJson result = {0};
        status = bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &result, e);
        yyjson_val *h = result.doc ? yyjson_obj_get(yyjson_doc_get_root(result.doc), "content_hash") : NULL;
        if (status == BC_OK && yyjson_is_str(h) && yyjson_get_len(h) == 64)
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", yyjson_get_str(h));
        bc_json_free(&result);
    }
    return status;
}
BcStatus bc_api_get_project(BcStore *s, const char *project, BcJson *out, BcError *e) {
    BcSlot slot = {"base", "project", project};
    BcString bytes = {0};
    BcStatus status = bc_store_head_get(s, project, &slot, &bytes, e);
    if (status == BC_OK)
        status = bc_json_parse(&bc_system_allocator, bytes.data, bytes.len, NULL, out, e);
    bc_string_free(&bytes);
    return status;
}
static BcStatus list_records(BcStore *s, BcSchemaRegistry *registry, const BcApiRequest *req, bool profiles,
                             BcApiResponse *out, BcError *e) {
    if (req->limit > 200)
        return bc_api_error(e, BC_INVALID_INPUT, "PAGE_LIMIT_INVALID");
    size_t limit = req->limit ? req->limit : 50;
    if (req->cursor && !bc_api_identifier(req->cursor))
        return bc_api_error(e, BC_INVALID_INPUT, "CURSOR_INVALID");
    char count[8];
    (void)snprintf(count, sizeof(count), "%zu", limit + 1);
    const char *filter = query_value(req, "status"), *jurisdiction = query_value(req, "jurisdiction"),
               *purpose = query_value(req, "purpose");
    if (filter && ((profiles && strcmp(filter, "development_ready") && strcmp(filter, "draft") &&
                    strcmp(filter, "awaiting_source") && strcmp(filter, "reviewed")) ||
                   (!profiles && strcmp(filter, "active") && strcmp(filter, "archived") &&
                    strcmp(filter, "deletion_pending"))))
        return bc_api_error(e, BC_INVALID_INPUT, "QUERY_STATUS_INVALID");
    const char *p[] = {s->workspace, req->cursor ? req->cursor : "00000000-0000-0000-0000-000000000000",
                       count,        filter,
                       jurisdiction, purpose};
    PGresult *r = NULL;
    const char *sql =
        profiles ? "SELECT id::text,content_hash,octet_length(raw_bytes)::text,id::text FROM "
                   "carbon.library_records WHERE workspace_id=$1::uuid AND "
                   "namespace='base' "
                   "AND kind='MethodologyProfileRevision' AND id>$2::uuid AND ($4::text IS NULL OR "
                   "projection->>'status'=$4) "
                   "AND ($5::text IS NULL OR projection->>'jurisdiction'=$5) AND ($6::text IS NULL OR "
                   "projection->>'purpose'=$6) ORDER BY id LIMIT $3::integer"
                 : "SELECT r.id::text,r.content_hash,octet_length(r.raw_bytes)::text,h.project_id::text FROM "
                   "carbon.heads h JOIN carbon.records r ON "
                   "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h."
                   "project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) "
                   "WHERE h.workspace_id=$1::uuid AND h.namespace='base' AND h.slot_kind='project' AND "
                   "h.project_id>$2::uuid AND ($4::text IS NULL OR r.projection->>'status'=$4) ORDER BY "
                   "h.project_id LIMIT $3::integer";
    BcStatus status = bc_api_db_query(s, sql, profiles ? 6 : 4, p, &r, e);
    if (status != BC_OK)
        return status;
    int rows = PQntuples(r);
    size_t total = 0;
    for (int i = 0; i < rows && (size_t)i < limit; i++) {
        errno = 0;
        char *end = NULL;
        unsigned long long bytes = strtoull(PQgetvalue(r, i, 2), &end, 10);
        if (errno || !end || *end || bytes > 4u * 1024u * 1024u ||
            total > 4u * 1024u * 1024u - (size_t)bytes) {
            PQclear(r);
            return bc_error(e, BC_RESOURCE_LIMIT, "PAGE_BYTE_LIMIT", "",
                            "Stran presega 4 MiB. Zmanjšaj parameter limit.");
        }
        total += (size_t)bytes;
    }
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) {
        PQclear(r);
        return bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    }
    yyjson_mut_val *root = yyjson_mut_obj(doc), *items = yyjson_mut_arr(doc);
    yyjson_mut_doc_set_root(doc, root);
    bool ok = root && items && yyjson_mut_obj_add_val(doc, root, "items", items);
    for (int i = 0; status == BC_OK && i < rows && (size_t)i < limit; i++) {
        BcJson item = {0};
        const char *pin[] = {s->workspace, PQgetvalue(r, i, 0), PQgetvalue(r, i, 1), PQgetvalue(r, i, 3)};
        PGresult *body = NULL;
        status = bc_api_db_query(
            s,
            profiles
                ? "SELECT raw_bytes FROM carbon.library_records WHERE workspace_id=$1::uuid AND "
                  "namespace='base' AND kind='MethodologyProfileRevision' AND id=$2::uuid AND content_hash=$3"
                : "SELECT raw_bytes FROM carbon.records WHERE workspace_id=$1::uuid AND namespace='base' AND "
                  "kind='Project' AND id=$2::uuid AND content_hash=$3 AND project_id=$4::uuid",
            profiles ? 3 : 4, pin, &body, e);
        if (status == BC_OK && PQntuples(body) != 1)
            status = bc_api_error(e, BC_STORAGE_FAILURE, "PAGE_PIN_MISSING");
        if (status == BC_OK)
            status = bc_api_bytea_json(body, 0, 0, &item, e);
        PQclear(body);
        if (status == BC_OK) {
            yyjson_mut_val *v = yyjson_val_mut_copy(doc, yyjson_doc_get_root(item.doc));
            ok = ok && v && yyjson_mut_arr_append(items, v);
        }
        bc_json_free(&item);
    }
    if ((size_t)rows > limit)
        ok = ok && bc_api_put_string(doc, root, "next_cursor", PQgetvalue(r, (int)limit - 1, 3));
    else
        ok = ok && yyjson_mut_obj_add_null(doc, root, "next_cursor");
    if (status == BC_OK)
        status =
            ok ? bc_api_mut_response(registry, profiles ? "ProfilePage" : "ProjectPage", doc, 200, out, e)
               : bc_api_error(e, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
    yyjson_mut_doc_free(doc);
    PQclear(r);
    return status;
}
static BcStatus create_project(BcStore *s, BcSchemaRegistry *registry, const BcApiRequest *req,
                               yyjson_val *body, BcApiResponse *out, BcError *e) {
    BcStatus status = bc_schema_validate(registry, "base", "ProjectCreate", body, e);
    if (status != BC_OK)
        return status;
    char request_digest[65];
    bool repeated = false;
    status = bc_api_replay(s, req, "createProject", "workspace", body, request_digest, &repeated, out, e);
    if (status != BC_OK || repeated)
        return status;
    const char *profile_id = yyjson_get_str(yyjson_obj_get(body, "methodology_profile_revision_id"));
    const char *p[] = {s->workspace, profile_id};
    PGresult *r = NULL;
    status = bc_api_db_query(
        s,
        "SELECT raw_bytes,content_hash FROM carbon.library_records WHERE workspace_id=$1::uuid AND "
        "namespace='base' AND kind='MethodologyProfileRevision' AND id=$2::uuid AND "
        "octet_length(raw_bytes)<=1048576",
        2, p, &r, e);
    if (status == BC_OK && PQntuples(r) != 1)
        status = bc_api_error(e, BC_INVALID_INPUT, "PROFILE_NOT_AVAILABLE");
    BcJson method = {0};
    char method_hash[65];
    if (status == BC_OK)
        status = bc_api_bytea_json(r, 0, 0, &method, e);
    yyjson_val *method_root = method.doc ? yyjson_doc_get_root(method.doc) : NULL;
    if (status == BC_OK)
        status = bc_schema_validate(registry, "base", "MethodologyProfileRevision", method_root, e);
    if (status == BC_OK)
        status = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_BASE, method_root, "record",
                                     method_hash, e);
    if (status == BC_OK &&
        (strcmp(method_hash, PQgetvalue(r, 0, 1)) ||
         strcmp(method_hash, yyjson_get_str(yyjson_obj_get(method_root, "content_hash"))) ||
         strcmp(s->workspace, yyjson_get_str(yyjson_obj_get(method_root, "workspace_id"))) ||
         strcmp(profile_id, yyjson_get_str(yyjson_obj_get(method_root, "id")))))
        status = bc_api_error(e, BC_STORAGE_FAILURE, "PROFILE_INTEGRITY_FAILED");
    if (status == BC_OK) {
        yyjson_val *period = yyjson_obj_get(body, "reference_period"), *unit = yyjson_obj_get(period, "unit");
        yyjson_val *method_unit = yyjson_obj_get(yyjson_obj_get(method_root, "reference_period"), "unit");
        int comparison = 0;
        status = bc_decimal_compare_numbers(bc_json_string(yyjson_obj_get(period, "value")),
                                            (BcStringView){"0", 1}, &comparison, e);
        if (status == BC_OK && (comparison <= 0 || !bc_json_equal(unit, method_unit) ||
                                strcmp(yyjson_get_str(yyjson_obj_get(unit, "dimension")), "time")))
            status = bc_api_error(e, BC_INVALID_INPUT, "REFERENCE_PERIOD_INVALID");
    }
    bc_json_free(&method);
    PQclear(r);
    if (status != BC_OK)
        return status;
    char project[37], revision[37], now[32], hash[65];
    status = bc_api_new_id(project, e);
    if (status == BC_OK)
        status = bc_api_new_id(revision, e);
    if (status != BC_OK)
        return status;
    if (!bc_api_timestamp(now))
        return bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    yyjson_mut_val *root = yyjson_val_mut_copy(doc, body);
    yyjson_mut_doc_set_root(doc, root);
    bool ok = root && bc_api_put_string(doc, root, "id", revision) &&
              bc_api_put_string(doc, root, "project_id", project) &&
              bc_api_put_string(doc, root, "workspace_id", s->workspace) &&
              bc_api_put_string(doc, root, "created_at", now) &&
              bc_api_put_string(doc, root, "updated_at", now) &&
              bc_api_put_string(doc, root, "created_by", s->subject) &&
              bc_api_put_string(doc, root, "status", "active") &&
              yyjson_mut_obj_add_uint(doc, root, "version", 1) &&
              yyjson_mut_obj_add_arr(doc, root, "active_dataset_revision_refs");
    status = ok ? bc_api_seal(doc, hash, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    if (status == BC_OK)
        status = bc_api_mut_response(registry, "Project", doc, 201, out, e);
    if (status == BC_OK)
        status = bc_store_project_create(s, project, e);
    BcRecordRef ref = {"base", "Project", revision, hash, "record"};
    BcSlot slot = {"base", "project", project};
    if (status == BC_OK)
        status = bc_store_record_put(s, project, &ref, (BcStringView){out->body.data, out->body.len}, e);
    if (status == BC_OK)
        status = bc_store_head_cas(s, project, &slot, NULL, &ref, e);
    if (status == BC_OK)
        status =
            bc_store_idempotency_finish(s, "createProject", "workspace", req->idempotency_key, request_digest,
                                        201, (BcStringView){out->body.data, out->body.len}, e);
    if (status == BC_OK)
        (void)snprintf(out->location, sizeof(out->location), "/api/v1/projects/%s", project);
    yyjson_mut_doc_free(doc);
    return status;
}
static BcStatus patch_project(BcStore *s, BcSchemaRegistry *registry, const BcApiRequest *req,
                              const char *project, yyjson_val *body, BcApiResponse *out, BcError *e) {
    BcStatus status = bc_schema_validate(registry, "base", "ProjectPatch", body, e);
    if (status != BC_OK)
        return status;
    if (!req->if_match || !req->if_match[0])
        return bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    char request_digest[65];
    bool repeated = false;
    status = bc_api_replay(s, req, "patchProject", project, body, request_digest, &repeated, out, e);
    if (status != BC_OK || repeated)
        return status;
    BcJson current = {0};
    status = bc_api_get_project(s, project, &current, e);
    if (status != BC_OK)
        return status;
    yyjson_val *old = yyjson_doc_get_root(current.doc);
    const char *old_hash = yyjson_get_str(yyjson_obj_get(old, "content_hash"));
    const char *old_id = yyjson_get_str(yyjson_obj_get(old, "id"));
    char etag[68];
    (void)snprintf(etag, sizeof(etag), "\"%s\"", old_hash);
    if (strcmp(etag, req->if_match)) {
        bc_json_free(&current);
        return bc_api_error(e, BC_CONFLICT, "IF_MATCH_FAILED");
    }
    char revision[37], now[32], hash[65];
    status = bc_api_new_id(revision, e);
    if (status != BC_OK) {
        bc_json_free(&current);
        return status;
    }
    if (!bc_api_timestamp(now)) {
        bc_json_free(&current);
        return bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    }
    yyjson_mut_doc *doc = yyjson_doc_mut_copy(current.doc, NULL);
    if (!doc) {
        bc_json_free(&current);
        return bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    }
    yyjson_mut_val *root = yyjson_mut_doc_get_root(doc);
    bool ok = true;
    size_t i, max;
    yyjson_val *key, *v;
    yyjson_obj_foreach(body, i, max, key, v) {
        (void)v;
        ok = ok && bc_api_copy_member(doc, root, yyjson_get_str(key), body);
    }
    yyjson_val *version = yyjson_obj_get(old, "version");
    BcStringView number = bc_json_number(version);
    char text[32];
    if (!number.data || number.len >= sizeof(text)) {
        status = bc_api_error(e, BC_STORAGE_FAILURE, "PROJECT_VERSION_INVALID");
        goto done;
    }
    memcpy(text, number.data, number.len);
    text[number.len] = 0;
    errno = 0;
    char *end = NULL;
    unsigned long long next = strtoull(text, &end, 10);
    if (errno || !end || *end || next >= 9007199254740991ULL) {
        status = bc_api_error(e, BC_RESOURCE_LIMIT, "PROJECT_VERSION_LIMIT");
        goto done;
    }
    ok = ok && bc_api_put_string(doc, root, "id", revision) &&
         bc_api_put_string(doc, root, "updated_at", now) && bc_api_put_string(doc, root, "created_at", now) &&
         bc_api_put_string(doc, root, "created_by", s->subject) &&
         yyjson_mut_obj_put(root, yyjson_mut_str(doc, "version"), yyjson_mut_uint(doc, (uint64_t)next + 1));
    status = ok ? bc_api_seal(doc, hash, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "RECORD_MEMORY");
    if (status == BC_OK)
        status = bc_api_mut_response(registry, "Project", doc, 200, out, e);
    BcRecordRef previous = {"base", "Project", old_id, old_hash, "record"},
                ref = {"base", "Project", revision, hash, "record"};
    BcSlot slot = {"base", "project", project};
    if (status == BC_OK)
        status = bc_store_record_put(s, project, &ref, (BcStringView){out->body.data, out->body.len}, e);
    if (status == BC_OK) {
        const char *parameters[] = {s->workspace, project, previous.id, previous.hash, ref.id, ref.hash};
        PGresult *links = NULL;
        status = bc_api_db_query(
            s,
            "INSERT INTO carbon.record_edges(workspace_id,project_id,source_namespace,source_kind,"
            "source_id,source_hash,relation,target_namespace,target_kind,target_id,target_hash) "
            "SELECT workspace_id,project_id,'base','Project',$5::uuid,$6,relation,target_namespace,"
            "target_kind,target_id,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND source_namespace='base' AND source_kind='Project' "
            "AND source_id=$3::uuid AND source_hash=$4 RETURNING 1",
            6, parameters, &links, e);
        PQclear(links);
    }
    if (status == BC_OK)
        status = bc_store_head_cas(s, project, &slot, &previous, &ref, e);
    if (status == BC_OK)
        status = bc_jobs_support_refresh(s, registry, project, e);
    if (status == BC_OK)
        status = bc_store_idempotency_finish(s, "patchProject", project, req->idempotency_key, request_digest,
                                             200, (BcStringView){out->body.data, out->body.len}, e);
done:
    yyjson_mut_doc_free(doc);
    bc_json_free(&current);
    return status;
}
static unsigned error_status(const BcError *e) {
    if (!strcmp(e->code, "REQUEST_TIMEOUT"))
        return 408;
    if (!strcmp(e->code, "MEMBERSHIP_DENIED") || !strcmp(e->code, "MAPPING_EDITOR_REVIEWER_REQUIRED") ||
        !strcmp(e->code, "SELF_APPROVAL_FORBIDDEN"))
        return 403;
    if (!strcmp(e->code, "SOURCE_ACCESS_DENIED") || !strcmp(e->code, "ARTIFACT_ACCESS_DENIED"))
        return 403;
    if (strstr(e->code, "NOT_FOUND"))
        return 404;
    if (!strcmp(e->code, "IF_MATCH_REQUIRED"))
        return 428;
    if (!strcmp(e->code, "IF_MATCH_FAILED"))
        return 412;
    if (!strcmp(e->code, "EVENT_CURSOR_EXPIRED"))
        return 409;
    if (strstr(e->code, "REQUIRED") || strstr(e->code, "CURSOR") || strstr(e->code, "PAGE_LIMIT"))
        return 400;
    if (e->status == BC_CONFLICT)
        return 409;
    if (e->status == BC_INVALID_INPUT)
        return 422;
    if (e->status == BC_RESOURCE_LIMIT)
        return 413;
    if (e->status == BC_CAPABILITY_UNAVAILABLE || e->status == BC_STORAGE_FAILURE)
        return 503;
    return 500;
}
BcStatus bc_api_handle(const BcApiConfig *cfg, const BcApiRequest *req, BcApiResponse *out, BcError *error) {
    if (!out)
        return bc_api_error(error, BC_INVALID_INPUT, "API_OUTPUT_REQUIRED");
    memset(out, 0, sizeof(*out));
    BcError local = {0};
    if (!cfg || !req || !req->method || !req->path || !cfg->database_connection ||
        !bc_api_identifier(cfg->workspace_id) || cfg->token_clock_skew_seconds > 60 ||
        cfg->max_job_attempts > 20)
        return bc_api_problem(&bc_system_allocator, 503, "CONFIGURATION_UNAVAILABLE",
                              "Storitev ni pripravljena.", out, error);
    if (!req->actor || !req->actor->issuer[0] || !req->actor->subject[0] ||
        req->actor->expires_at <= (int64_t)time(NULL) - (int64_t)cfg->token_clock_skew_seconds)
        return bc_api_problem(&bc_system_allocator, 401, "AUTHENTICATION_REQUIRED",
                              "Potrebna je veljavna prijava.", out, error);
    BcApiRequest bound_request;
    if (bc_api_request_bound_deadline(req, &bound_request, &local) != BC_OK)
        return bc_api_problem(&bc_system_allocator, error_status(&local), local.code,
                              "Zahteva ni zaključena v dovoljenem času.", out, error);
    req = &bound_request;
    if (req->body.len > cfg->max_upload_bytes || req->body.len > 16u * 1024u * 1024u)
        return bc_api_problem(&bc_system_allocator, 413, "REQUEST_TOO_LARGE",
                              "Vhod presega dovoljeno velikost.", out, error);
    if (req->query_count > 32 || (req->query_count && !req->queries))
        return bc_api_problem(&bc_system_allocator, 400, "QUERY_LIMIT", "Preveč parametrov.", out, error);
    const BcApiRoute *route = route_find(req->method, req->path);
    for (size_t i = 0; i < req->query_count; i++) {
        char key[204];
        if (!req->queries[i].name || !req->queries[i].value || strlen(req->queries[i].name) > 200 ||
            strlen(req->queries[i].value) > 4096)
            return bc_api_problem(&bc_system_allocator, 400, "QUERY_INVALID", "Neveljaven parameter.", out,
                                  error);
        (void)snprintf(key, sizeof(key), "|%s|", req->queries[i].name);
        if (!route || !strstr(route->query_names, key))
            return bc_api_problem(&bc_system_allocator, 400, "QUERY_UNSUPPORTED",
                                  "Parameter ni podprt za to pot.", out, error);
        for (size_t j = 0; j < i; j++)
            if (!strcmp(req->queries[i].name, req->queries[j].name))
                return bc_api_problem(&bc_system_allocator, 400, "QUERY_DUPLICATE", "Podvojen parameter.",
                                      out, error);
    }
    BcStore store = {0};
    BcSchemaRegistry *registry = NULL;
    BcJson body = {0};
    BcStatus status = bc_store_open(&bc_system_allocator, cfg->database_connection, &store, &local);
    bool write = strcmp(req->method, "GET") != 0;
    BcActorScope scope = {cfg->workspace_id, req->actor->issuer, req->actor->subject};
    if (status == BC_OK)
        status = bc_store_begin(&store, &scope,
                                route && (!strcmp(route->operation, "transitionAssessmentRevision") ||
                                          !strcmp(route->operation, "transitionWholeLifeAssessment") ||
                                          !strcmp(route->operation, "transitionReport") ||
                                          !strcmp(route->operation, "transitionWholeLifeReport"))
                                    ? BC_ROLE_READ
                                : route && (!strcmp(route->operation, "reviewEvidence") ||
                                            !strcmp(route->operation, "createReviewBatch") ||
                                            !strcmp(route->operation, "reviewEpdNormalizationContext") ||
                                            !strcmp(route->operation, "reviewEpdSourceSet") ||
                                            !strcmp(route->operation, "reviewWaterCycleModel") ||
                                            !strcmp(route->operation, "recordEpdProgrammeStatus"))
                                    ? BC_ROLE_REVIEWER
                                : route && !strcmp(route->operation, "selectPublicGuestProject")
                                    ? BC_ROLE_ADMIN
                                : write ? BC_ROLE_EDITOR
                                        : BC_ROLE_READ,
                                &local);
    if (status == BC_OK)
        status = bc_schema_registry_create(&bc_system_allocator, &registry, &local);
    if (status == BC_OK && !route)
        status = bc_api_error(&local, BC_INVALID_INPUT, "ROUTE_NOT_FOUND");
    if (status == BC_OK && write && strcmp(route->family, "guest_access_rt") && strcmp(route->family, "workbench_rt") && strcmp(route->operation, "extractEpdAi") && strcmp(route->operation, "createProject") &&
        strcmp(route->operation, "patchProject") && strcmp(route->operation, "putProjectResource") &&
        strcmp(route->operation, "reviewEvidence") && strcmp(route->operation, "cancelJob") &&
        strcmp(route->operation, "createReviewBatch") &&
        strcmp(route->operation, "createQuantityInventory") &&
        strcmp(route->operation, "createScenarioRevision") &&
        strcmp(route->operation, "previewScenarioChange") &&
        strcmp(route->operation, "prepareMappingPreview") &&
        strcmp(route->operation, "commitMappingPreview") && strcmp(route->operation, "enqueueCalculation") &&
        strcmp(route->operation, "putWholeLifeResource") &&
        strcmp(route->operation, "createWholeLifePolicy") &&
        strcmp(route->operation, "configureWholeLifePolicy") &&
        strcmp(route->operation, "createEpdNormalizationContext") &&
        strcmp(route->operation, "reviewEpdNormalizationContext") &&
        strcmp(route->operation, "createEpdSourceSet") && strcmp(route->operation, "reviewEpdSourceSet") &&
        strcmp(route->operation, "recordEpdProgrammeStatus") &&
        strcmp(route->operation, "interpretIfcMaterial") &&
        strcmp(route->operation, "interpretIfcQuantity") &&
        strcmp(route->operation, "authorInventoryDeclaration") &&
        strcmp(route->operation, "writePhysicalLifecycleResource") &&
        strcmp(route->operation, "writeDeclaredMaintenanceBinding") &&
        strcmp(route->operation, "prepareAverageReplacement") &&
        strcmp(route->operation, "bindAverageReplacement") &&
        strcmp(route->operation, "prepareAverageReplacementSourcePlanV2") &&
        strcmp(route->operation, "prepareAverageReplacementModelV2") &&
        strcmp(route->operation, "bindAverageReplacementsV2") &&
        strcmp(route->operation, "uploadWaterCycleSource") &&
        strcmp(route->operation, "prepareWaterCycleModel") &&
        strcmp(route->operation, "reviewWaterCycleModel") &&
        strcmp(route->operation, "bindWaterCycleModel") &&
        strcmp(route->operation, "uploadOperationalEnergySource") &&
        strcmp(route->operation, "uploadPvNumericSource") &&
        strcmp(route->operation, "prepareIfcReplacementImport") &&
        strcmp(route->operation, "createIfcReplacementPreview") &&
        strcmp(route->operation, "proposeIfcIdentityMapping") &&
        strcmp(route->operation, "confirmIfcIdentityMapping") &&
        strcmp(route->operation, "commitIfcReplacement") &&
        strcmp(route->operation, "freezeWholeLifeInputs") &&
        strcmp(route->operation, "submitWholeLifeCalculation") &&
        strcmp(route->operation, "cancelWholeLifeJob") &&
        strcmp(route->operation, "previewWholeLifeInputChanges") &&
        strcmp(route->operation, "commitWholeLifeInputChanges") &&
        strcmp(route->operation, "transitionAssessmentRevision") &&
        strcmp(route->operation, "transitionWholeLifeAssessment") &&
        strcmp(route->operation, "enqueueReport") && strcmp(route->operation, "generateWholeLifeReport") &&
        strcmp(route->operation, "transitionReport") &&
        strcmp(route->operation, "transitionWholeLifeReport") &&
        strcmp(route->operation, "compareSnapshots") && strcmp(route->operation, "createComparisonSummary") &&
        strcmp(route->operation, "prepareImport") && strcmp(route->operation, "commitImport") &&
        strcmp(route->operation, "prepareQuantityInventoryImport") &&
        strcmp(route->operation, "commitQuantityInventoryImport") &&
        strcmp(route->operation, "previewQuantityProvenanceRebase") &&
        strcmp(route->operation, "commitQuantityProvenanceRebase") &&
        strcmp(route->operation, "prepareWholeLifeImport") &&
        strcmp(route->operation, "commitWholeLifeImport") &&
        strcmp(route->operation, "compareWholeLifeCalculations"))
        status = bc_api_error(&local, BC_CAPABILITY_UNAVAILABLE, "OPERATION_NOT_IMPLEMENTED");
    if (status == BC_OK && write && strcmp(route->operation, "uploadWorkbenchSource") && strcmp(route->operation, "prepareIfcReplacementImport") &&
        strcmp(route->operation, "uploadOperationalEnergySource") &&
        strcmp(route->operation, "uploadPvNumericSource") &&
        strcmp(route->operation, "uploadWaterCycleSource") &&
        strcmp(route->operation, "prepareQuantityInventoryImport") &&
        strcmp(route->operation, "prepareImport") && strcmp(route->operation, "prepareWholeLifeImport")) {
        if (route &&
            (!strcmp(route->operation, "createProject") || !strcmp(route->operation, "patchProject") ||
             !strcmp(route->operation, "createQuantityInventory")) &&
            req->body.len > 65536)
            status = bc_api_error(&local, BC_RESOURCE_LIMIT, "PROJECT_METADATA_LIMIT");
        else if (!req->content_type || strncasecmp(req->content_type, "application/json", 16) ||
                 (req->content_type[16] && req->content_type[16] != ';'))
            status = bc_api_error(&local, BC_INVALID_INPUT, "CONTENT_TYPE_JSON_REQUIRED");
        else {
            BcJsonLimits request_limits=bc_json_limits();
            if(!strcmp(route->family,"epd_ai_rt")) request_limits.max_string_bytes=12u*1024u*1024u;
            status = bc_json_parse(&bc_system_allocator, req->body.data, req->body.len, &request_limits, &body, &local);
        }
    }
    const char *path = req->path;
    const char *prefix = "/api/v1/projects/";
    if (status == BC_OK && !strcmp(route->family, "guest_access_rt")) {
        status = bc_api_guest_access(&store, req, yyjson_doc_get_root(body.doc), out, &local);
    } else if (status == BC_OK && !strcmp(route->family, "workbench_rt")) {
        char project[37]={0};
        if (!route_parameter(route,path,"project_id",project))
            status=bc_api_error(&local,BC_INVALID_INPUT,"WORKBENCH_PROJECT_ROUTE_INVALID");
        else if (!strcmp(route->operation,"listWorkbenchProcessing") || !strcmp(route->operation,"startWorkbenchProcessing"))
            status=bc_api_workbench_jobs(cfg,&store,req,project,yyjson_doc_get_root(body.doc),out,&local);
        else status=bc_api_workbench(cfg,&store,req,project,yyjson_doc_get_root(body.doc),out,&local);
    } else if (status == BC_OK && !strcmp(route->family, "epd_ai_rt")) {
        char project[37]={0};
        if (!strcmp(req->method,"POST") && !route_parameter(route,path,"project_id",project))
            status=bc_api_error(&local,BC_INVALID_INPUT,"AI_PROJECT_ROUTE_INVALID");
        else status=bc_api_epd_ai(cfg,&store,req,project,yyjson_doc_get_root(body.doc),out,&local);
    } else if (status == BC_OK && !strcmp(req->method, "GET") && !strcmp(path, "/api/v1/capabilities")) {
        const char *text =
            "{\"deployment_mode\":\"shared\",\"api_version\":\"v1\",\"contract_revision\":\"0.3.0\","
            "\"features\":[\"project_revision_store_v1\"],\"limits\":{\"max_"
            "page_size\":200,\"default_page_size\":50,"
            "\"max_upload_bytes\":16777216,\"max_job_attempts\":3},\"external_processing_policy\":"
            "\"forbidden\",\"model_mode\":\"local_v1_single_active_model\"}";
        BcJson json = {0};
        status = bc_json_parse(&bc_system_allocator, text, strlen(text), NULL, &json, &local);
        if (status == BC_OK) {
            yyjson_mut_doc *cap = yyjson_doc_mut_copy(json.doc, NULL);
            if (!cap)
                status = bc_api_error(&local, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
            else {
                yyjson_mut_val *cap_root=yyjson_mut_doc_get_root(cap);
                const char *cloud=getenv("BC_AI_ALLOW_CLOUD");
                if(cloud && !strcmp(cloud,"1") &&
                   !yyjson_mut_obj_put(cap_root,yyjson_mut_str(cap,"external_processing_policy"),
                                      yyjson_mut_str(cap,"project_configured")))
                    status=bc_api_error(&local,BC_OUT_OF_MEMORY,"RESPONSE_MEMORY");
                yyjson_mut_val *limits = yyjson_mut_obj_get(cap_root, "limits");
                size_t upload =
                    cfg->max_upload_bytes < 16u * 1024u * 1024u ? cfg->max_upload_bytes : 16u * 1024u * 1024u;
                if (!yyjson_mut_obj_put(limits, yyjson_mut_str(cap, "max_upload_bytes"),
                                        yyjson_mut_uint(cap, (uint64_t)upload)))
                    status = bc_api_error(&local, BC_OUT_OF_MEMORY, "RESPONSE_MEMORY");
                else if(status==BC_OK)
                    status = bc_api_mut_response(registry, "Capabilities", cap, 200, out, &local);
                yyjson_mut_doc_free(cap);
            }
        }
        bc_json_free(&json);
    } else if (status == BC_OK && !strcmp(req->method, "GET") && !strcmp(path, "/api/v1/projects"))
        status = list_records(&store, registry, req, false, out, &local);
    else if (status == BC_OK && !strcmp(req->method, "GET") && !strcmp(path, "/api/v1/methodology-profiles"))
        status = list_records(&store, registry, req, true, out, &local);
    else if (status == BC_OK && !strcmp(req->method, "POST") && !strcmp(path, "/api/v1/projects"))
        status = create_project(&store, registry, req, yyjson_doc_get_root(body.doc), out, &local);
    else if (status == BC_OK && (!strcmp(route->operation, "createIfcReplacementPreview") ||
                                 !strcmp(route->operation, "proposeIfcIdentityMapping") ||
                                 !strcmp(route->operation, "confirmIfcIdentityMapping") ||
                                 !strcmp(route->operation, "commitIfcReplacement"))) {
        char target[37];
        const char *parameter =
            !strcmp(route->operation, "createIfcReplacementPreview") ? "project_id" : "id";
        status = route_parameter(route, path, parameter, target)
                     ? bc_api_ifc_replacement_write(cfg, &store, registry, req, route->operation, target,
                                                    yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "IFC_REPLACEMENT_TARGET_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getIfcReplacementPreview") ||
                                   !strcmp(route->operation, "getIfcIdentityMapping") ||
                                   !strcmp(route->operation, "getIfcReplacementReceipt"))) {
        char id[37];
        const char *definition = !strcmp(route->operation, "getIfcReplacementPreview") ? "ReplacementPreview"
                                 : !strcmp(route->operation, "getIfcIdentityMapping")
                                     ? "IdentityMappingRevision"
                                     : "ReplacementReceipt";
        status = route_parameter(route, path, "id", id)
                     ? bc_api_ifc_replacement_read(cfg, &store, registry, req, definition, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "IFC_REPLACEMENT_TARGET_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "prepareIfcReplacementImport")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_ifc_replacement_import(cfg, &store, registry, req, project, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getSourceRetrievalCapabilities")) {
        status = bc_api_source_retrieval_capabilities(cfg, registry, req, out, &local);
    } else if (status == BC_OK && !strcmp(route->operation, "getSourceRetrieval")) {
        char id[37];
        status = route_parameter(route, path, "source_id", id)
                     ? bc_api_source_retrieval_get(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "SOURCE_RECEIPT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->family, "review_batch_rt")) {
        const char *parameter = !strcmp(route->operation, "createReviewBatch") ? "project_id" : "batch_id";
        char id[37];
        if (!route_parameter(route, path, parameter, id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "REVIEW_BATCH_TARGET_INVALID");
        else if (!strcmp(route->operation, "createReviewBatch"))
            status = bc_api_review_batch_create(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc), out, &local);
        else if (!strcmp(route->operation, "getReviewBatch"))
            status = bc_api_review_batch_get(cfg, &store, registry, req, id, out, &local);
        else
            status = bc_api_error(&local, BC_INVALID_INPUT, "REVIEW_BATCH_OPERATION_UNKNOWN");
    } else if (status == BC_OK && !strcmp(route->family, "water_cycle_rt")) {
        const char *parameter = strstr(route->path, "{project_id}") ? "project_id"
                                : strstr(route->path, "{model_id}") ? "model_id"
                                : strstr(route->path, "{binding_id}") ? "binding_id" : "snapshot_id";
        char id[37];
        if (!route_parameter(route, path, parameter, id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "WATER_CYCLE_TARGET_INVALID");
        else if (!strcmp(route->operation, "uploadWaterCycleSource"))
            status = bc_api_water_cycle_source_upload(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "prepareWaterCycleModel"))
            status = bc_api_water_cycle_prepare(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "getWaterCycleModel"))
            status = bc_api_water_cycle_model_get(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "getWaterCycleBindingSources"))
            status = bc_api_water_cycle_binding_sources(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "reviewWaterCycleModel"))
            status = bc_api_water_cycle_review(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "bindWaterCycleModel"))
            status = bc_api_water_cycle_bind(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "getWaterCycleBinding"))
            status = bc_api_water_cycle_binding_get(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "getWaterCycleSourceChecks"))
            status = bc_api_water_cycle_source_checks(cfg, &store, registry, req, id, out, &local);
        else
            status = bc_api_error(&local, BC_CAPABILITY_UNAVAILABLE, "WATER_CYCLE_OPERATION_UNSUPPORTED");
    } else if (status == BC_OK && !strcmp(route->family, "average_v2_rt")) {
        const char *parameter = strstr(route->path, "{project_id}") ? "project_id"
                                : strstr(route->path, "{source_plan_id}") ? "source_plan_id"
                                : strstr(route->path, "{candidate_id}") ? "candidate_id"
                                : strstr(route->path, "{binding_id}") ? "binding_id" : "snapshot_id";
        char id[37];
        if (!route_parameter(route, path, parameter, id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "AVERAGE_V2_TARGET_INVALID");
        else if (!strcmp(route->operation, "prepareAverageReplacementSourcePlanV2"))
            status = bc_api_average_v2_plan_prepare(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc), out, &local);
        else if (!strcmp(route->operation, "getAverageReplacementSourcePlanV2"))
            status = bc_api_average_v2_plan_get(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "getAverageReplacementSourceMaterialsV2"))
            status = bc_api_average_v2_materials_get(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "prepareAverageReplacementModelV2"))
            status = bc_api_average_v2_model_prepare(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc), out, &local);
        else if (!strcmp(route->operation, "getAverageReplacementCandidateV2"))
            status = bc_api_average_v2_candidate_get(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "bindAverageReplacementsV2"))
            status = bc_api_average_v2_bind_batch(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc), out, &local);
        else if (!strcmp(route->operation, "getAverageReplacementBindingV2"))
            status = bc_api_average_v2_binding_get(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "getAverageReplacementBindingProgressV2"))
            status = bc_api_average_v2_binding_progress_get(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "getAverageReplacementPeriodSummaryV2"))
            status = bc_api_average_v2_period_summary_get(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "getAverageReplacementPeriodRowsV2"))
            status = bc_api_average_v2_period_rows_get(cfg, &store, registry, req, id, out, &local);
        else
            status = bc_api_error(&local, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_OPERATION_UNSUPPORTED");
    } else if (status == BC_OK && !strcmp(route->operation, "prepareAverageReplacement")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_average_replacement_prepare(cfg, &store, registry, req, project,
                                                           yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getAverageReplacementProposal")) {
        char id[37];
        status = route_parameter(route, path, "proposal_id", id)
                     ? bc_api_average_replacement_proposal_get(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "AVERAGE_PROPOSAL_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "bindAverageReplacement")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_average_replacement_bind(cfg, &store, registry, req, project,
                                                        yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getAverageReplacementBinding")) {
        char id[37];
        status = route_parameter(route, path, "binding_id", id)
                     ? bc_api_average_replacement_binding_get(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "AVERAGE_BINDING_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getAverageReplacementAttributions")) {
        char id[37];
        status = route_parameter(route, path, "snapshot_id", id)
                     ? bc_api_average_replacement_attributions_get(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "CALCULATION_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "listDeclaredMaintenanceSources")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_declared_maintenance_choices(cfg, &store, registry, req, project, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "writeDeclaredMaintenanceBinding")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_declared_maintenance_binding_write(cfg, &store, registry, req, project,
                                                                 yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getDeclaredMaintenanceBinding")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_declared_maintenance_binding_get(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "MAINTENANCE_BINDING_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "uploadPvNumericSource")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
            ? bc_api_pv_numeric_source_upload(cfg,&store,registry,req,project,out,&local)
            : bc_api_error(&local,BC_INVALID_INPUT,"PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getPvNumericSourceChecks")) {
        char snapshot[37];
        status = route_parameter(route,path,"snapshot_id",snapshot)
            ? bc_api_pv_numeric_source_checks_read(cfg,&store,registry,req,snapshot,out,&local)
            : bc_api_error(&local,BC_INVALID_INPUT,"CALCULATION_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "uploadOperationalEnergySource")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_operational_source_upload(cfg, &store, registry, req, project, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getOperationalEnergySourceChecks")) {
        char snapshot[37];
        status = route_parameter(route, path, "snapshot_id", snapshot)
                     ? bc_api_operational_source_checks_read(cfg, &store, registry, req, snapshot, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "CALCULATION_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getTransportAllocationPage")) {
        char snapshot[37], line[65];
        status = route_parameter(route, path, "snapshot_id", snapshot) &&
                         route_hash_parameter(route, path, "stable_line_key", line)
                     ? bc_api_transport_allocations(cfg, &store, registry, req, snapshot, line, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "TRANSPORT_ALLOCATION_TARGET_INVALID");
    } else if (status == BC_OK && !strcmp(route->operation, "getPhysicalPreviewRecords")) {
        char id[37];
        status = route_parameter(route, path, "preview_id", id)
                     ? bc_api_physical_preview_records(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PHYSICAL_PREVIEW_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "writePhysicalLifecycleResource")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_physical_lifecycle_write(cfg, &store, registry, req, project,
                                                       yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "authorInventoryDeclaration")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_inventory_declaration_create(cfg, &store, registry, req, project,
                                                           yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getInventoryDeclaration")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_inventory_declaration_get(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "INVENTORY_RECEIPT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getIfcQuantityDerivation")) {
        char id[37];
        status = route_parameter(route, path, "quantity_id", id)
                     ? bc_api_ifc_quantity_derivation_get(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "IFC_QUANTITY_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getIfcQuantityInterpretation")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_ifc_quantity_interpretation_get(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "IFC_QUANTITY_RECEIPT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "interpretIfcQuantity")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_ifc_quantity_interpretation_create(cfg, &store, registry, req, project,
                                                                 yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "interpretIfcMaterial")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_ifc_interpretation_create(cfg, &store, registry, req, project,
                                                        yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getIfcInterpretation")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_ifc_interpretation_get(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "IFC_RECEIPT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "listEpdSourceSets") ||
                                   !strcmp(route->operation, "createEpdSourceSet"))) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_epd_source_sets(cfg, &store, registry, req, project,
                                              yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getEpdSourceSet") ||
                                   !strcmp(route->operation, "reviewEpdSourceSet") ||
                                   !strcmp(route->operation, "recordEpdProgrammeStatus"))) {
        char id[37];
        if (!route_parameter(route, path, "source_set_id", id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "EPD_SOURCE_SET_NOT_FOUND");
        else if (!strcmp(route->operation, "getEpdSourceSet"))
            status = bc_api_epd_source_set(cfg, &store, registry, req, id, out, &local);
        else if (!strcmp(route->operation, "reviewEpdSourceSet"))
            status = bc_api_epd_source_set_review(cfg, &store, registry, req, id,
                                                  yyjson_doc_get_root(body.doc), out, &local);
        else
            status = bc_api_epd_programme_status(cfg, &store, registry, req, id,
                                                 yyjson_doc_get_root(body.doc), out, &local);
    } else if (status == BC_OK && (!strcmp(route->operation, "listEpdNormalizationContexts") ||
                                   !strcmp(route->operation, "createEpdNormalizationContext"))) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_epd_contexts(cfg, &store, registry, req, project, yyjson_doc_get_root(body.doc),
                                           out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getEpdNormalizationContext") ||
                                   !strcmp(route->operation, "reviewEpdNormalizationContext"))) {
        char id[37];
        if (!route_parameter(route, path, "id", id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "EPD_CONTEXT_NOT_FOUND");
        else
            status = !strcmp(route->operation, "getEpdNormalizationContext")
                         ? bc_api_epd_context(cfg, &store, registry, req, id, out, &local)
                         : bc_api_epd_context_review(cfg, &store, registry, req, id,
                                                     yyjson_doc_get_root(body.doc), out, &local);
    } else if (status == BC_OK && !strcmp(route->operation, "getScenarioSubjectPage")) {
        char id[37];
        const char *kind = strrchr(path, '/');
        status = route_parameter(route, path, "id", id) && kind && kind[1]
                     ? bc_api_ui_scenario_subjects(&store, registry, req, id, kind + 1, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "SCENARIO_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "listWholeLifeProjectCalculations") ||
                                   !strcmp(route->operation, "listWholeLifeProjectJobs") ||
                                   !strcmp(route->operation, "listWholeLifeProjectImports") ||
                                   !strcmp(route->operation, "listWholeLifeProjectReports"))) {
        char project[37];
        const char *kind = strrchr(path, '/');
        status = route_parameter(route, path, "project_id", project) && kind && kind[1]
                     ? bc_api_history(&store, registry, req, project, kind + 1, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getAssessmentInputReviewPage")) {
        char id[37];
        if (!route_parameter(route, path, "id", id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "ASSESSMENT_NOT_FOUND");
        PGresult *family = NULL;
        if (status == BC_OK)
            status = bc_api_db_query(
                &store,
                "SELECT COALESCE(to_jsonb(c)->>'namespace','base') FROM carbon.calculation_snapshots c WHERE "
                "workspace_id=$1::uuid AND assessment_revision_id=$2::uuid",
                2, (const char *[]){store.workspace, id}, &family, &local);
        if (status == BC_OK && PQntuples(family) != 1)
            status = bc_api_error(&local, BC_INVALID_INPUT, "ASSESSMENT_NOT_FOUND");
        if (status == BC_OK)
            status = !strcmp(PQgetvalue(family, 0, 0), "base")
                         ? bc_api_ui_assessment_reviews(&store, registry, req, id, out, &local)
                         : bc_api_whole_life_assessment_reviews(&store, registry, req, id, out, &local);
        PQclear(family);
    } else if (status == BC_OK && (!strcmp(route->operation, "compareSnapshots") ||
                                   !strcmp(route->operation, "createComparisonSummary"))) {
        status = bc_api_compare(cfg, &store, registry, req, yyjson_doc_get_root(body.doc),
                                !strcmp(route->operation, "createComparisonSummary"), out, &local);
    } else if (status == BC_OK && (!strcmp(route->operation, "getComparisonSummary") ||
                                   !strcmp(route->operation, "getFullComparison") ||
                                   !strcmp(route->operation, "getComparisonDiff") ||
                                   !strcmp(route->operation, "getComparisonItemPage"))) {
        char id[37];
        const char *kind = !strcmp(route->operation, "getComparisonSummary") ? NULL : strrchr(path, '/');
        status =
            route_parameter(route, path, "id", id)
                ? bc_api_comparison_read(cfg, &store, registry, req, id, kind ? kind + 1 : NULL, out, &local)
                : bc_api_error(&local, BC_INVALID_INPUT, "COMPARISON_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getCalculationCoveragePage")) {
        char id[37];
        const char *kind = strrchr(path, '/');
        status = route_parameter(route, path, "id", id) && kind && kind[1]
                     ? bc_api_ui_coverage(&store, registry, req, id, kind + 1, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "CALCULATION_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "listScenarioSummaries") ||
                                   !strcmp(route->operation, "getCalculationSummary"))) {
        char id[37];
        if (!route_parameter(route, path, "id", id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_OR_CALCULATION_NOT_FOUND");
        else if (!strcmp(route->operation, "listScenarioSummaries"))
            status = bc_api_ui_scenarios(&store, registry, req, id, out, &local);
        else
            status = bc_api_ui_calculation(&store, registry, id, out, &local);
    } else if (status == BC_OK && !strcmp(route->operation, "getFullScenarioRevision")) {
        char id[37], project[37];
        BcJson record = {0};
        status = route_parameter(route, path, "id", id)
                     ? bc_api_record_lookup(&store, "base", "ScenarioRevision", id, &record, project, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "SCENARIO_NOT_FOUND");
        yyjson_val *root = yyjson_doc_get_root(record.doc);
        BcRecordRef ref = {"base", "ScenarioRevision", id,
                           yyjson_get_str(yyjson_obj_get(root, "content_hash")), "record"};
        if (status == BC_OK)
            status = bc_api_scenario_record_access(&store, project, &ref, &local);
        if (status == BC_OK)
            status = bc_api_generated_response(registry, "ScenarioRevision", &record, 200, out, &local);
        if (status == BC_OK)
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        bc_json_free(&record);
    } else if (status == BC_OK && (!strcmp(route->operation, "getWholeLifeResourceSlot") ||
                                   !strcmp(route->operation, "putWholeLifeResource"))) {
        char project[37];
        const char *resource = strrchr(path, '/');
        status = route_parameter(route, path, "project_id", project) && resource && resource[1]
                     ? (!strcmp(resource + 1, "mapping_rules")
                            ? bc_api_mapping_resource_slot(&store, registry, req, project, resource + 1,
                                                           yyjson_doc_get_root(body.doc), out, &local)
                            : bc_api_whole_life_resource_slot_with_sources(cfg->artifacts, &store, registry, req, project, resource + 1,
                                                              yyjson_doc_get_root(body.doc), out, &local))
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "prepareWholeLifeImport")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_whole_life_import_prepare(cfg, &store, registry, req, project, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getWholeLifeImportPreview") ||
                                   !strcmp(route->operation, "commitWholeLifeImport"))) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? (!strcmp(route->operation, "getWholeLifeImportPreview")
                            ? bc_api_whole_life_import_preview(cfg, &store, registry, req, id, out, &local)
                            : bc_api_whole_life_import_commit(cfg, &store, registry, req, id,
                                                              yyjson_doc_get_root(body.doc), out, &local))
                     : bc_api_error(&local, BC_INVALID_INPUT, "IMPORT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "compareWholeLifeCalculations")) {
        status =
            bc_api_whole_life_compare(cfg, &store, registry, req, yyjson_doc_get_root(body.doc), out, &local);
    } else if (status == BC_OK && !strcmp(route->operation, "getWholeLifeComparison")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_whole_life_comparison_read(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "COMPARISON_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getWholeLifePolicyBindingPage")) {
        char id[37];
        const char *kind = strrchr(path, '/');
        status = route_parameter(route, path, "id", id) && kind && kind[1]
                     ? bc_api_policy_bindings(&store, registry, req, id, kind + 1, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "POLICY_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "configureWholeLifePolicy")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_whole_life_policy_configure_with_sources(cfg->artifacts, &store, registry, req, project,
                                                          yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "listWholeLifePolicies") ||
                                   !strcmp(route->operation, "createWholeLifePolicy"))) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_whole_life_policies(&store, registry, req, project,
                                                  yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "previewWholeLifeInputChanges") ||
                                   !strcmp(route->operation, "listWholeLifeScenarios"))) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? (!strcmp(route->operation, "listWholeLifeScenarios")
                            ? bc_api_whole_life_scenarios(&store, registry, req, project, out, &local)
                            : bc_api_whole_life_preview(&store, registry, req, project,
                                                        yyjson_doc_get_root(body.doc), out, &local))
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getWholeLifeScenarioHead")) {
        char project[37], scenario[37];
        status = route_parameter(route, path, "project_id", project) &&
                         route_parameter(route, path, "scenario_id", scenario)
                     ? bc_api_whole_life_scenario_head(&store, registry, project, scenario, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "SCENARIO_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getWholeLifeChangePreview") ||
                                   !strcmp(route->operation, "commitWholeLifeInputChanges") ||
                                   !strcmp(route->operation, "getWholeLifeScenarioRevision"))) {
        char id[37];
        if (!route_parameter(route, path, "id", id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "SCENARIO_NOT_FOUND");
        else if (!strcmp(route->operation, "getWholeLifeChangePreview"))
            status = bc_api_whole_life_preview_read(&store, registry, id, out, &local);
        else if (!strcmp(route->operation, "commitWholeLifeInputChanges"))
            status = bc_api_whole_life_commit(&store, registry, req, id, yyjson_doc_get_root(body.doc), out,
                                              &local);
        else
            status = bc_api_whole_life_scenario_read(&store, registry, id, out, &local);
    } else if (status == BC_OK && !strcmp(route->operation, "getWholeLifePolicy")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_whole_life_policy_read(&store, registry, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "POLICY_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getWholeLifeResourceRevision")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_whole_life_resource_revision(&store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "RESOURCE_REVISION_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "enqueueReport") ||
                                   !strcmp(route->operation, "generateWholeLifeReport"))) {
        char id[37];
        status =
            route_parameter(route, path, "id", id)
                ? bc_api_report_enqueue(cfg, &store, registry, req, id, !strcmp(route->family, "whole_life"),
                                        yyjson_doc_get_root(body.doc), out, &local)
                : bc_api_error(&local, BC_INVALID_INPUT, "CALCULATION_NOT_FOUND");
    } else if (status == BC_OK &&
               (!strcmp(route->operation, "getReport") || !strcmp(route->operation, "getWholeLifeReport") ||
                !strcmp(route->operation, "getReportManifest") ||
                !strcmp(route->operation, "getReportBundle"))) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_report_read(cfg, &store, registry, id, !strcmp(route->family, "whole_life"),
                                          !strcmp(route->operation, "getReportManifest") ? "manifest"
                                          : !strcmp(route->operation, "getReportBundle") ? "bundle"
                                                                                         : NULL,
                                          out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "REPORT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "transitionReport") ||
                                   !strcmp(route->operation, "transitionWholeLifeReport"))) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_report_transition(cfg, &store, registry, req, id,
                                                !strcmp(route->family, "whole_life"),
                                                yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "REPORT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "transitionAssessmentRevision") ||
                                   !strcmp(route->operation, "transitionWholeLifeAssessment"))) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_calculation_assessment_require_namespace(
                           &store, id,
                           !strcmp(route->family, "whole_life") ? "whole_life_inputs_0_3" : "base", &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "ASSESSMENT_NOT_FOUND");
        if (status == BC_OK)
            status = bc_api_assessment_transition(cfg, &store, registry, req, id,
                                                  yyjson_doc_get_root(body.doc), out, &local);
        if (status == BC_OK && !strcmp(route->operation, "transitionWholeLifeAssessment"))
            status = bc_api_assessment_transition_view(&store, registry, id, out, &local);
    } else if (status == BC_OK && !strcmp(route->operation, "previewQuantityProvenanceRebase")) {
        char project[37], scenario[37];
        status = route_parameter(route, path, "project_id", project) &&
                         route_parameter(route, path, "scenario_id", scenario)
                     ? bc_api_rebase_preview(cfg, &store, registry, req, project, scenario,
                                             yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "SCENARIO_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "commitQuantityProvenanceRebase") &&
               strcmp(route->operation, "prepareWholeLifeImport") &&
               strcmp(route->operation, "commitWholeLifeImport") &&
               strcmp(route->operation, "compareWholeLifeCalculations")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_rebase_commit(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc),
                                            out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "REBASE_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "listQuantityProvenanceRebases")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_rebases(cfg, &store, registry, req, project, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getQuantityProvenanceRebasePreview") ||
                                   !strcmp(route->operation, "getQuantityProvenanceRebaseReceipt") ||
                                   !strcmp(route->operation, "getQuantityProvenanceRebase"))) {
        char id[37];
        const char *kind = !strcmp(route->operation, "getQuantityProvenanceRebase") ? "RebaseResource"
                           : !strcmp(route->operation, "getQuantityProvenanceRebasePreview")
                               ? "RebasePreview"
                               : "RebaseReceipt";
        status = route_parameter(route, path, "id", id)
                     ? bc_api_rebase_read(cfg, &store, registry, req, kind, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "REBASE_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "prepareImport")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_import_prepare(cfg, &store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getImportPreview")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_import_preview(&store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "IMPORT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "commitImport")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_import_commit(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc),
                                            out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "IMPORT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getStoredMappingPreview")) {
        char id[37], project[37];
        BcJson record = {0};
        status = route_parameter(route, path, "id", id)
                     ? bc_api_record_lookup(&store, "base", "MappingPreview", id, &record, project, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "MAPPING_PREVIEW_NOT_FOUND");
        yyjson_val *root = yyjson_doc_get_root(record.doc);
        BcRecordRef ref = {"base", "MappingPreview", id, yyjson_get_str(yyjson_obj_get(root, "preview_hash")),
                           "preview"};
        if (status == BC_OK)
            status = bc_api_scenario_record_access(&store, project, &ref, &local);
        if (status == BC_OK)
            status = bc_api_json_response(registry, "MappingPreview", &record, 200, out, &local);
        if (status == BC_OK)
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        bc_json_free(&record);
    } else if (status == BC_OK && (!strcmp(route->operation, "freezeWholeLifeInputs") ||
                                   !strcmp(route->operation, "submitWholeLifeCalculation"))) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? (!strcmp(route->operation, "freezeWholeLifeInputs")
                            ? bc_api_whole_life_freeze(cfg, &store, registry, req, id,
                                                       yyjson_doc_get_root(body.doc), out, &local)
                            : bc_api_whole_life_calculation_enqueue(
                                  cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc), out, &local))
                     : bc_api_error(&local, BC_INVALID_INPUT, "SCENARIO_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getWholeLifeInputBundle")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_whole_life_input_read(cfg, &store, registry, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "INPUT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getWholeLifeCalculation") ||
                                   !strcmp(route->operation, "getWholeLifeCalculationLines"))) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_whole_life_calculation_read(
                           cfg, &store, registry, req, id,
                           !strcmp(route->operation, "getWholeLifeCalculationLines"), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "CALCULATION_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getWholeLifeJob") ||
                                   !strcmp(route->operation, "cancelWholeLifeJob"))) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_job(&store, registry, req, id, yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "JOB_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getCalculationSnapshot") ||
                                   !strcmp(route->operation, "listCalculationLines"))) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_calculation_read(cfg, &store, registry, req, id,
                                               !strcmp(route->operation, "listCalculationLines"), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "CALCULATION_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getAssessmentRevision") ||
                                   !strcmp(route->operation, "getWholeLifeAssessmentRevision"))) {
        char id[37];
        BcJson view = {0};
        status = route_parameter(route, path, "id", id)
                     ? bc_calculation_assessment_require_namespace(
                           &store, id,
                           !strcmp(route->family, "whole_life") ? "whole_life_inputs_0_3" : "base", &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "ASSESSMENT_NOT_FOUND");
        if (status == BC_OK)
            status =
                bc_calculation_assessment_read(&store, registry, id, &view, out->authorized_project, &local);
        if (status == BC_OK)
            status = bc_api_json_response(registry, "AssessmentRevisionView", &view, 200, out, &local);
        if (status == BC_OK)
            (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"",
                           yyjson_get_str(yyjson_obj_get(
                               yyjson_obj_get(yyjson_doc_get_root(view.doc), "workflow"), "state_hash")));
        bc_json_free(&view);
    } else if (status == BC_OK && !strcmp(req->method, "GET") && read_definition(route->operation)) {
        char id[37], project[37];
        BcJson record = {0};
        const char *definition = read_definition(route->operation);
        if (!route_identifier(route, path, id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "RECORD_NOT_FOUND");
        else
            status = bc_api_record_lookup(&store, route->family, definition, id, &record, project, &local);
        if (status == BC_OK && !strcmp(route->family, "quantity"))
            status = bc_api_quantity_record_access(&store, project, definition, id, &local);
        if (status == BC_OK)
            status = bc_api_json_response_for(registry, route->family, definition, &record, 200, out, &local);
        if (status == BC_OK)
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        bc_json_free(&record);
    } else if (status == BC_OK && !strcmp(route->operation, "listDatasetRecords")) {
        char id[37];
        status = route_identifier(route, path, id)
                     ? bc_api_dataset_records(&store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "DATASET_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "listScenarioRevisions")) {
        char project[37];
        status = route_identifier(route, path, project)
                     ? bc_api_record_page(&store, registry, req, project, "base", "ScenarioRevision",
                                          "ScenarioPage", out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getQuantityCoreScenarioHead")) {
        char project[37], scenario[37];
        status = route_parameter(route, path, "project_id", project) &&
                         route_parameter(route, path, "scenario_id", scenario)
                     ? bc_api_scenario_head(&store, registry, project, scenario, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "SCENARIO_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "listQuantityInventoryRevisions")) {
        char id[37];
        status = route_parameter(route, path, "source_inventory_id", id)
                     ? bc_api_quantity_inventory_revisions(&store, registry, req, id, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "INVENTORY_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "getQuantityInventoryImport") ||
                                   !strcmp(route->operation, "listQuantityInventoryImports"))) {
        char id[37];
        bool list = !strcmp(route->operation, "listQuantityInventoryImports");
        status = route_parameter(route, path, list ? "project_id" : "id", id)
                     ? bc_api_quantity_import_read(&store, registry, req, list ? id : NULL, list ? NULL : id,
                                                   out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "IMPORT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "prepareQuantityInventoryImport")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_quantity_prepare(cfg, &store, registry, req, project, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "commitQuantityInventoryImport")) {
        char id[37];
        status = route_identifier(route, path, id)
                     ? bc_api_quantity_commit(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc),
                                              out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "IMPORT_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "prepareMappingPreview") ||
                                   !strcmp(route->operation, "commitMappingPreview"))) {
        char id[37];
        if (!route_parameter(route, path, "id", id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_OR_PREVIEW_NOT_FOUND");
        else if (!strcmp(route->operation, "prepareMappingPreview"))
            status = bc_api_mapping_prepare(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc),
                                            out, &local);
        else
            status = bc_api_mapping_commit(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc), out,
                                           &local);
    } else if (status == BC_OK && !strcmp(route->operation, "enqueueCalculation")) {
        char id[37];
        status = route_parameter(route, path, "id", id)
                     ? bc_api_calculation_enqueue(cfg, &store, registry, req, id,
                                                  yyjson_doc_get_root(body.doc), out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "SCENARIO_NOT_FOUND");
    } else if (status == BC_OK && (!strcmp(route->operation, "createScenarioRevision") ||
                                   !strcmp(route->operation, "previewScenarioChange"))) {
        char id[37];
        if (!route_identifier(route, path, id))
            status = bc_api_error(&local, BC_INVALID_INPUT, "SCENARIO_OR_PROJECT_NOT_FOUND");
        else if (!strcmp(route->operation, "createScenarioRevision"))
            status = bc_api_scenario_create(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc),
                                            out, &local);
        else
            status = bc_api_scenario_preview(cfg, &store, registry, req, id, yyjson_doc_get_root(body.doc),
                                             out, &local);
    } else if (status == BC_OK && !strcmp(route->operation, "getQuantitySupportContext")) {
        char project[37];
        status = route_parameter(route, path, "project_id", project)
                     ? bc_api_quantity_support(&store, registry, project, out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getWholeLifeInputCapabilities")) {
        const char capabilities[] =
            "{\"extension_version\":\"0.3.0\",\"base_contract_version\":\"0.3.0\","
            "\"input_schema_revision\":\"whole-life-inputs-0.3.0\",\"resource_types\":["
            "\"project_context\",\"operational_models\",\"systems_equipment\",\"operational_inputs\","
            "\"lifecycle_inputs\",\"transport_inputs\",\"mapping_rules\"],"
            "\"formats\":[{\"format_id\":\"canonical_extension_json\",\"format_revision\":\"0.3.0\","
            "\"state\":\"experimental\"}],\"calculation_engine_capability\":\"whole_life_inputs_v0_3\","
            "\"normative_compliance_claim\":false}";
        BcJson value = {0};
        status =
            bc_json_parse(&bc_system_allocator, capabilities, sizeof(capabilities) - 1, NULL, &value, &local);
        if (status == BC_OK)
            status =
                bc_api_json_response_for(registry, "whole_life", "Capabilities", &value, 200, out, &local);
        bc_json_free(&value);
    } else if (status == BC_OK && !strcmp(route->operation, "getQuantityInventoryCapabilities")) {
        const char capabilities[] =
            "{\"feature\":\"quantity_inventory_imports_v0_2\","
            "\"contract_version\":\"0.2.0\",\"state\":\"experimental\","
            "\"format_id\":\"material_schedule_csv_v1\",\"format_revision\":\"1.0.0\","
            "\"max_upload_bytes\":10485760,\"max_rows\":10000}";
        BcJson value = {0};
        status =
            bc_json_parse(&bc_system_allocator, capabilities, sizeof(capabilities) - 1, NULL, &value, &local);
        if (status == BC_OK)
            status = bc_api_json_response_for(registry, "quantity", "Capabilities", &value, 200, out, &local);
        bc_json_free(&value);
    } else if (status == BC_OK && (!strcmp(route->operation, "createQuantityInventory") ||
                                   !strcmp(route->operation, "listQuantityInventories") ||
                                   !strcmp(route->operation, "getQuantityInventory"))) {
        char id[37];
        bool get = !strcmp(route->operation, "getQuantityInventory");
        status =
            route_parameter(route, path, get ? "source_inventory_id" : "project_id", id)
                ? bc_api_inventory(&store, registry, req, get ? NULL : id, get ? id : NULL,
                                   body.doc ? yyjson_doc_get_root(body.doc) : NULL, out, &local)
                : bc_api_error(&local, BC_INVALID_INPUT, get ? "INVENTORY_NOT_FOUND" : "PROJECT_NOT_FOUND");
    } else if (status == BC_OK &&
               (!strcmp(route->operation, "getJob") || !strcmp(route->operation, "streamJobEvents") ||
                !strcmp(route->operation, "cancelJob"))) {
        char id[37];
        status = route_identifier(route, path, id)
                     ? bc_api_job(&store, registry, req, id, body.doc ? yyjson_doc_get_root(body.doc) : NULL,
                                  out, &local)
                     : bc_api_error(&local, BC_INVALID_INPUT, "JOB_NOT_FOUND");
    } else if (status == BC_OK && !strcmp(route->operation, "getArtifactContent")) {
        const char *start = path + strlen("/api/v1/artifacts/");
        char id[37];
        if (strlen(start) != 44 || strcmp(start + 36, "/content"))
            status = bc_api_error(&local, BC_INVALID_INPUT, "ARTIFACT_NOT_FOUND");
        else {
            memcpy(id, start, 36);
            id[36] = 0;
            status = bc_api_artifact_content(cfg, &store, id, out, &local);
        }
    } else if (status == BC_OK && !strcmp(route->operation, "reviewEvidence")) {
        const char *start = path + strlen("/api/v1/evidence/");
        char id[37];
        if (strlen(start) != 44 || strcmp(start + 36, "/reviews"))
            status = bc_api_error(&local, BC_INVALID_INPUT, "REVIEW_SUBJECT_NOT_FOUND");
        else {
            memcpy(id, start, 36);
            id[36] = 0;
            status = bc_api_review(cfg, &store, registry, req, id,
                                   body.doc ? yyjson_doc_get_root(body.doc) : NULL, out, &local);
        }
    } else if (status == BC_OK && (!strcmp(route->operation, "getProjectResource") ||
                                   !strcmp(route->operation, "putProjectResource"))) {
        char project[37];
        const char *start = path + strlen(prefix);
        if (strlen(start) < 48 || strncmp(start + 36, "/resources/", 11))
            status = bc_api_error(&local, BC_INVALID_INPUT, "RESOURCE_NOT_FOUND");
        else {
            memcpy(project, start, 36);
            project[36] = 0;
            status = bc_api_project_resource_with_config(cfg, &store, registry, req, project, start + 47,
                                                         body.doc ? yyjson_doc_get_root(body.doc) : NULL, out,
                                                         &local);
        }
    } else if (status == BC_OK && !strncmp(path, prefix, strlen(prefix)) &&
               bc_api_identifier(path + strlen(prefix))) {
        const char *project = path + strlen(prefix);
        if (!strcmp(req->method, "GET")) {
            BcJson json = {0};
            status = bc_api_get_project(&store, project, &json, &local);
            if (status == BC_OK)
                status = bc_api_json_response(registry, "Project", &json, 200, out, &local);
            bc_json_free(&json);
        } else if (!strcmp(req->method, "PATCH"))
            status =
                patch_project(&store, registry, req, project, yyjson_doc_get_root(body.doc), out, &local);
        else
            status = bc_api_error(&local, BC_CAPABILITY_UNAVAILABLE, "OPERATION_NOT_IMPLEMENTED");
    } else if (status == BC_OK)
        status = bc_api_error(&local, BC_CAPABILITY_UNAVAILABLE, "OPERATION_NOT_IMPLEMENTED");
    if (status == BC_OK)
        status = bc_api_response_access(&store, out, &local);
    if (status == BC_OK)
        status = bc_api_deadline_remaining(req, NULL, &local);
    if (status == BC_OK)
        status = bc_store_commit(&store, &local);
    else
        bc_store_rollback(&store);
    bc_store_close(&store);
    bc_schema_registry_free(registry);
    bc_json_free(&body);
    if (status != BC_OK) {
        unsigned http = error_status(&local);
        BcStatus problem =
            bc_api_problem(&bc_system_allocator, http, local.code[0] ? local.code : "REQUEST_FAILED",
                           local.message[0] ? local.message : "Zahteva ni uspela.", out, error);
        return problem;
    }
    return bc_api_new_id(out->request_id, error);
}
