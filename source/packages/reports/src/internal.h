#ifndef BC_REPORTS_INTERNAL_H
#define BC_REPORTS_INTERNAL_H
#include "bc/canonical.h"
#include "bc/decimal.h"
#include "bc/reports.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    yyjson_val *value;
    BcStringView key;
} RpEntry;
typedef struct {
    RpEntry *entries;
    size_t count, capacity;
} RpIndex;
typedef struct {
    yyjson_val *record;
    BcCanonicalProfile profile;
    const char *collection;
    bool allowed;
} RpRecord;
typedef struct {
    yyjson_val *id, *hash, *media_type;
    bool allowed, frozen;
} RpSource;
typedef struct {
    yyjson_val *value, *factor, *factor_value, *factor_amount, *factor_unit, *factor_numerator;
    yyjson_val *activity, *activity_unit, *module, *evidence;
    yyjson_val *flow, *event, *scope, *element, *origin;
    yyjson_val *period_attribution;
    yyjson_val *pv_allocation;
    bool factor_allowed;
    char hash[65];
} RpLine;
typedef struct {
    BcAllocator *a;
    BcSchemaRegistry *schemas;
    BcError *error;
    BcStatus status;
    BcReportFamily family;
    BcReportLimits limits;
    BcReportDiagnostics diagnostics;
    const BcReportMetadata *metadata;
    BcReportContext context;
    yyjson_val *request, *snapshot, *bundle, *base, *profile, *registry, *project, *scope;
    yyjson_mut_doc *doc;
    RpIndex base_factors, ext_factors, evidence, flows, events, materials, elements, base_lines;
    RpIndex conversions, reports, plan_reports, modules, areas, scopes, entities;
    RpIndex average_periods;
    BcJson average_period_view;
    BcJson pv_numeric_view;
    bool average_periods_v2;
    RpRecord *records;
    size_t record_count, record_capacity;
    RpSource *sources;
    size_t source_count, source_capacity;
    RpLine *lines;
    size_t line_count;
    size_t total_bytes;
    yyjson_mut_val *diagnostic_rows, *attachment_plan, *rights_rows;
    bool csv_requested, portable_requested, pdf_requested, full_export_allowed;
} Rp;
typedef struct {
    char *data;
    size_t len, capacity;
    Rp *report;
} RpBuffer;

yyjson_mut_val *rp_integer(Rp *, size_t);

static inline yyjson_val *rp_get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static inline const char *rp_text(yyjson_val *v) {
    const char *text = yyjson_get_str(v);
    return text ? text : "";
}
static inline bool rp_is(yyjson_val *v, const char *s) {
    return yyjson_is_str(v) && yyjson_get_len(v) == strlen(s) &&
           !memcmp(yyjson_get_str(v), s, yyjson_get_len(v));
}
static inline bool rp_equal(yyjson_val *a, yyjson_val *b) {
    return a && b && bc_json_equal(a, b);
}
static inline BcStatus rp_fail(Rp *r, BcStatus status, const char *code, const char *path,
                               const char *message) {
    if (r->status == BC_OK)
        r->status = bc_error(r->error, status, code, path, message);
    return r->status;
}
static inline BcStatus rp_oom(Rp *r) {
    return rp_fail(r, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Report allocation failed");
}
static inline bool rp_step(Rp *r) {
    if (r->status != BC_OK)
        return false;
    if (r->limits.cancelled && r->limits.cancelled(r->limits.cancellation_context)) {
        (void)rp_fail(r, BC_CANCELLED, "REPORT_CANCELLED", "", "Report preparation was cancelled");
        return false;
    }
    if (r->diagnostics.reference_checks >= r->limits.max_reference_checks) {
        (void)rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_REFERENCE_LIMIT", "",
                      "Report exceeds its reference-work budget");
        return false;
    }
    ++r->diagnostics.reference_checks;
    return true;
}
static inline yyjson_mut_val *rp_object(Rp *r) {
    yyjson_mut_val *v = r->status == BC_OK ? yyjson_mut_obj(r->doc) : NULL;
    if (!v && r->status == BC_OK)
        (void)rp_oom(r);
    return v;
}
static inline yyjson_mut_val *rp_array(Rp *r) {
    yyjson_mut_val *v = r->status == BC_OK ? yyjson_mut_arr(r->doc) : NULL;
    if (!v && r->status == BC_OK)
        (void)rp_oom(r);
    return v;
}
static inline yyjson_mut_val *rp_copy(Rp *r, yyjson_val *v) {
    if (r->status != BC_OK)
        return NULL;
    yyjson_mut_val *copy = v ? yyjson_val_mut_copy(r->doc, v) : yyjson_mut_null(r->doc);
    if (!copy)
        (void)rp_oom(r);
    return copy;
}
static inline bool rp_put(Rp *r, yyjson_mut_val *object, const char *key, yyjson_mut_val *value) {
    if (r->status != BC_OK)
        return false;
    yyjson_mut_val *name = yyjson_mut_strcpy(r->doc, key);
    if (!name || !value || !yyjson_mut_obj_add(object, name, value)) {
        (void)rp_oom(r);
        return false;
    }
    return true;
}
static inline bool rp_value(Rp *r, yyjson_mut_val *object, const char *key, yyjson_val *value) {
    return rp_put(r, object, key, rp_copy(r, value));
}
static inline bool rp_word(Rp *r, yyjson_mut_val *object, const char *key, const char *value) {
    yyjson_mut_val *v = r->status == BC_OK ? yyjson_mut_strcpy(r->doc, value) : NULL;
    return rp_put(r, object, key, v);
}
static inline bool rp_bool(Rp *r, yyjson_mut_val *object, const char *key, bool value) {
    return rp_put(r, object, key, r->status == BC_OK ? yyjson_mut_bool(r->doc, value) : NULL);
}
static inline bool rp_uint(Rp *r, yyjson_mut_val *object, const char *key, size_t value) {
    return rp_put(r, object, key, rp_integer(r, value));
}
static inline bool rp_push(Rp *r, yyjson_mut_val *array, yyjson_mut_val *value) {
    if (r->status != BC_OK)
        return false;
    if (!value || !yyjson_mut_arr_append(array, value)) {
        (void)rp_oom(r);
        return false;
    }
    return true;
}

int rp_view_order(BcStringView, BcStringView);
BcStatus rp_index(Rp *, yyjson_val *, const char *, RpIndex *);
BcStatus rp_index_append(Rp *, RpIndex *, yyjson_val *, const char *);
BcStatus rp_index_sort(Rp *, RpIndex *);
yyjson_val *rp_find(Rp *, const RpIndex *, yyjson_val *);
yyjson_val *rp_find_key(Rp *, const RpIndex *, BcStringView);
yyjson_val *rp_entity(Rp *, yyjson_val *, yyjson_val *);
BcStatus rp_entities(Rp *, yyjson_val *);
BcStatus rp_add(Rp *, BcString *, yyjson_val *);
BcStatus rp_calculate(Rp *, BcDecimalOperation, BcStringView, BcStringView, BcString *);
BcStatus rp_append(RpBuffer *, const char *, size_t);
BcStatus rp_literal(RpBuffer *, const char *);
BcStatus rp_html_text(RpBuffer *, BcStringView);
BcStatus rp_html_value(RpBuffer *, yyjson_val *);
BcStatus rp_json_value(Rp *, yyjson_val *, BcCanonicalProfile, BcString *);
BcStatus rp_json_mutable(Rp *, yyjson_mut_val *, BcString *);
BcStatus rp_digest_mutable(Rp *, yyjson_mut_val *, BcCanonicalProfile, const char *, char[65]);
BcStatus rp_diagnostic(Rp *, const char *, const char *, size_t);
BcStatus rp_validate(Rp *);
BcStatus rp_prepare_rights(Rp *);
bool rp_evidence_allowed(Rp *, yyjson_val *);
bool rp_citations_allowed(Rp *, yyjson_val *, bool);
bool rp_disclosable(Rp *, yyjson_val *, size_t);
bool rp_factor_allowed(Rp *, yyjson_val *, bool);
BcStatus rp_prepare_lines(Rp *);
BcStatus rp_prepare_average_periods(Rp *);
BcStatus rp_prepare_pv_numeric(Rp *);
BcStatus rp_prepare_average_periods_v2(Rp *);
BcStatus rp_html(Rp *, BcString *);
BcStatus rp_csv(Rp *, BcString *);
BcStatus rp_portable(Rp *, BcString *, bool *);
BcStatus rp_manifest(Rp *, BcReportPrepared *);
yyjson_mut_val *rp_source_pin(Rp *);
yyjson_mut_val *rp_factor_units(Rp *, const RpLine *);
yyjson_mut_val *rp_locator(Rp *, yyjson_val *);
BcStatus rp_record_seals(Rp *, yyjson_val *, BcCanonicalProfile, const char *, size_t);
void rp_cleanup(Rp *);
#endif
