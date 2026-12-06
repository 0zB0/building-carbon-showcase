#include "../native/step.h"
#include "../native/ocr_profile.h"
#include "../native/zip.h"
#include "internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static yyjson_val *get(yyjson_val *v, const char *k) {
    return yyjson_obj_get(v, k);
}
static const char *str(yyjson_val *v, const char *k) {
    return yyjson_get_str(get(v, k));
}
static bool string(yyjson_val *v, size_t min, size_t max) {
    const char *s = yyjson_get_str(v);
    size_t n = yyjson_get_len(v);
    return s && n >= min && n <= max && strlen(s) == n;
}
static bool equal(yyjson_val *v, const char *key, const char *expected) {
    return string(get(v, key), strlen(expected), strlen(expected)) && !strcmp(str(v, key), expected);
}
static bool number(yyjson_val *v, size_t maximum, size_t *out) {
    BcStringView raw = bc_json_number(v);
    if (!raw.data || !raw.len)
        return false;
    size_t n = 0;
    for (size_t i = 0; i < raw.len; i++) {
        if (raw.data[i] < '0' || raw.data[i] > '9')
            return false;
        size_t digit = (size_t)(raw.data[i] - '0');
        if (digit > maximum || n > (maximum - digit) / 10)
            return false;
        n = n * 10 + digit;
    }
    *out = n;
    return true;
}
static bool geometry(yyjson_val *v, bool positive, double *out) {
    if (!string(v, 1, 32))
        return false;
    const char *s = yyjson_get_str(v);
    bool dot = false;
    for (size_t i = 0; s[i]; i++) {
        if (s[i] == '.' && !dot && i && s[i + 1])
            dot = true;
        else if (s[i] < '0' || s[i] > '9')
            return false;
    }
    char *end = NULL;
    double x = strtod(s, &end);
    if (!end || *end || !isfinite(x) || x < 0 || (positive && x <= 0) || x > 1000000)
        return false;
    *out = x;
    return true;
}
static bool ocr_provenance(yyjson_val *v) {
    yyjson_val *data = get(v, "trained_data_sha256"), *bounds = get(v, "pixel_bounds");
    size_t width = 0, height = 0, confidence = 0, x = 0, y = 0, w = 0, h = 0, dpi = 0, resolution = 0;
    return yyjson_is_obj(v) && yyjson_obj_size(v) == 11 && equal(v, "engine", "tesseract") &&
           equal(v, "version", DP_OCR_VERSION) && equal(v, "languages", DP_OCR_LANGUAGES) &&
           equal(v, "raster_profile", DP_OCR_RASTER_PROFILE) && yyjson_is_obj(data) &&
           yyjson_obj_size(data) == 2 && equal(data, "eng", DP_OCR_ENGLISH_SHA256) &&
           equal(data, "slv", DP_OCR_SLOVENIAN_SHA256) &&
           number(get(v, "mean_confidence"), 100, &confidence) &&
           number(get(v, "canvas_width"), DP_OCR_MAX_DIMENSION, &width) && width &&
           number(get(v, "canvas_height"), DP_OCR_MAX_DIMENSION, &height) && height &&
           width * height <= DP_OCR_MAX_PIXELS && yyjson_is_obj(bounds) && yyjson_obj_size(bounds) == 4 &&
           number(get(bounds, "x"), 0, &x) && number(get(bounds, "y"), 0, &y) &&
           number(get(bounds, "width"), DP_OCR_MAX_DIMENSION, &w) && w == width &&
           number(get(bounds, "height"), DP_OCR_MAX_DIMENSION, &h) && h == height &&
           number(get(v, "target_dpi"), DP_OCR_TARGET_DPI, &dpi) && dpi == DP_OCR_TARGET_DPI &&
           number(get(v, "resolution_hint"), DP_OCR_TARGET_DPI, &resolution) && resolution;
}
static bool type_equal(DpStepView source, const char *type) {
    if (source.length != strlen(type))
        return false;
    for (size_t i = 0; i < source.length; i++) {
        char a = source.data[i], b = type[i];
        if (a >= 'a' && a <= 'z')
            a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z')
            b = (char)(b - 'a' + 'A');
        if (a != b)
            return false;
    }
    return true;
}
static bool step_ref(DpStepView v, size_t expected) {
    if (v.length < 2 || v.data[0] != '#')
        return false;
    size_t n = 0;
    for (size_t i = 1; i < v.length; i++) {
        if (v.data[i] < '0' || v.data[i] > '9')
            return false;
        size_t d = (size_t)(v.data[i] - '0');
        if (n > (UINT32_MAX - d) / 10)
            return false;
        n = n * 10 + d;
    }
    return n == expected;
}
static bool list_ref(DpStepView v, size_t expected) {
    if (v.length < 3 || v.data[0] != '(' || v.data[v.length - 1] != ')')
        return false;
    size_t i = 1;
    while (i < v.length - 1) {
        while (i < v.length - 1 && (v.data[i] == ' ' || v.data[i] == '\t' || v.data[i] == '\r' ||
                                    v.data[i] == '\n' || v.data[i] == ','))
            i++;
        size_t start = i;
        if (i < v.length - 1 && v.data[i] == '#')
            i++;
        else
            return false;
        while (i < v.length - 1 && v.data[i] >= '0' && v.data[i] <= '9')
            i++;
        if (step_ref((DpStepView){v.data + start, i - start}, expected))
            return true;
        if (i < v.length - 1 && v.data[i] != ',' && v.data[i] != ' ' && v.data[i] != '\t' &&
            v.data[i] != '\r' && v.data[i] != '\n')
            return false;
    }
    return false;
}
typedef struct {
    size_t id;
    yyjson_val *record;
} Entry;
static int compare(const void *a, const void *b) {
    size_t x = ((const Entry *)a)->id, y = ((const Entry *)b)->id;
    return x < y ? -1 : x > y ? 1 : 0;
}
static yyjson_val *lookup(Entry *entries, size_t n, size_t id) {
    Entry key = {id, NULL};
    Entry *found = bsearch(&key, entries, n, sizeof(*entries), compare);
    return found ? found->record : NULL;
}
static DpStepView raw_step(yyjson_val *r) {
    yyjson_val *v = get(r, "source_step");
    return (DpStepView){yyjson_get_str(v), yyjson_get_len(v)};
}
static BcStatus ifc(BcStringView source, yyjson_val *records, const BcDocumentLimits *limits, BcError *e) {
    Entry entries[BC_DOCUMENT_MAX_RECORDS];
    size_t count = 0, total = 0;
    yyjson_arr_iter it = yyjson_arr_iter_with(records);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it))) {
        if (limits->stop && atomic_load(limits->stop))
            return dp_error(e, BC_CANCELLED, "DOCUMENT_CANCELLED");
        size_t id = 0, start = 0, length = 0;
        const char *type = str(v, "ifc_class"), *kind = str(v, "kind");
        if (!yyjson_is_obj(v) || !string(get(v, "kind"), 1, 32) || !type || strlen(type) < 4 ||
            strlen(type) > 80 || strncmp(type, "Ifc", 3) || !number(get(v, "step_id"), INT32_MAX, &id) ||
            !id || !number(get(v, "source_start"), source.len, &start) ||
            !number(get(v, "source_length"), 65536, &length) || !length || length > source.len - start ||
            !string(get(v, "source_step"), length, length) ||
            memcmp(str(v, "source_step"), source.data + start, length) ||
            length > limits->max_text_bytes - total)
            return dp_error(e, BC_INVALID_INPUT, "IFC_SOURCE_BINDING_INVALID");
        total += length;
        uint32_t actual = 0;
        DpStepView name = {0};
        size_t end = 0;
        if (!ds_identity(raw_step(v), &actual, &name) || actual != id || !type_equal(name, type) ||
            !ds_record_end(raw_step(v), 0, &end) || end != length)
            return dp_error(e, BC_INVALID_INPUT, "IFC_STEP_IDENTITY_INVALID");
        char path[64];
        int n = snprintf(path, sizeof(path), "ifc-step:#%zu", id);
        if (n < 0 || (size_t)n >= sizeof(path) || !equal(v, "path", path))
            return dp_error(e, BC_INVALID_INPUT, "IFC_PATH_INVALID");
        if (!strcmp(kind, "ifc_entity") || !strcmp(kind, "ifc_element")) {
            if (yyjson_obj_size(v) != 9 ||
                (!yyjson_is_null(get(v, "global_id")) && !string(get(v, "global_id"), 1, 128)) ||
                (!yyjson_is_null(get(v, "name")) && !string(get(v, "name"), 1, 4096)))
                return dp_error(e, BC_INVALID_INPUT, "IFC_ENTITY_INVALID");
            if (!yyjson_is_null(get(v, "global_id"))) {
                DpStepView guid = {0};
                size_t size = yyjson_get_len(get(v, "global_id"));
                if (!ds_argument(raw_step(v), 0, &guid) || size != 22 || guid.length != size + 2 ||
                    guid.data[0] != '\'' || guid.data[guid.length - 1] != '\'' ||
                    memcmp(guid.data + 1, str(v, "global_id"), size))
                    return dp_error(e, BC_INVALID_INPUT, "IFC_GUID_SOURCE_INVALID");
            }
            entries[count++] = (Entry){id, v};
        } else if (strcmp(kind, "ifc_property") || yyjson_obj_size(v) != 17)
            return dp_error(e, BC_INVALID_INPUT, "IFC_RECORD_INVALID");
    }
    qsort(entries, count, sizeof(*entries), compare);
    for (size_t i = 1; i < count; i++)
        if (entries[i - 1].id == entries[i].id)
            return dp_error(e, BC_INVALID_INPUT, "IFC_ENTITY_DUPLICATE");
    it = yyjson_arr_iter_with(records);
    while ((v = yyjson_arr_iter_next(&it))) {
        if (strcmp(str(v, "kind"), "ifc_property"))
            continue;
        size_t owner = 0, set = 0, relation = 0, index = 0, id = 0, unit = 0;
        if (!number(get(v, "owner_step_id"), INT32_MAX, &owner) || !owner ||
            !number(get(v, "property_set_step_id"), INT32_MAX, &set) || !set ||
            !number(get(v, "relationship_step_id"), INT32_MAX, &relation) || !relation ||
            !number(get(v, "value_attribute_index"), 63, &index) ||
            !number(get(v, "step_id"), INT32_MAX, &id) || !string(get(v, "raw_value"), 1, 4096) ||
            !string(get(v, "property_set_name"), 0, 4096) || !string(get(v, "property_name"), 1, 4096) ||
            !string(get(v, "value_attribute"), 1, 64))
            return dp_error(e, BC_INVALID_INPUT, "IFC_PROPERTY_INVALID");
        yyjson_val *o = lookup(entries, count, owner), *s = lookup(entries, count, set),
                   *r = lookup(entries, count, relation);
        if (!o || !s || !r || strcmp(str(s, "ifc_class"), "IfcElementQuantity") ||
            strcmp(str(r, "ifc_class"), "IfcRelDefinesByProperties") ||
            !bc_json_equal(get(o, "global_id"), get(v, "owner_global_id")))
            return dp_error(e, BC_INVALID_INPUT, "IFC_RELATION_BINDING_INVALID");
        DpStepView value = {0}, set_arg = {0}, owner_arg = {0}, quantity_arg = {0}, unit_arg = {0};
        if (!ds_argument(raw_step(v), index, &value) || value.length != yyjson_get_len(get(v, "raw_value")) ||
            memcmp(value.data, str(v, "raw_value"), value.length) || !ds_argument(raw_step(r), 5, &set_arg) ||
            !step_ref(set_arg, set) || !ds_argument(raw_step(r), 4, &owner_arg) ||
            !list_ref(owner_arg, owner) || !ds_argument(raw_step(s), 5, &quantity_arg) ||
            !list_ref(quantity_arg, id) || !ds_argument(raw_step(v), 2, &unit_arg))
            return dp_error(e, BC_INVALID_INPUT, "IFC_PROPERTY_SOURCE_INVALID");
        const char *type = str(v, "ifc_class"), *attribute = str(v, "value_attribute");
        bool typed =
            (index == 3) && ((!strcmp(type, "IfcQuantityVolume") && !strcmp(attribute, "VolumeValue")) ||
                             (!strcmp(type, "IfcQuantityArea") && !strcmp(attribute, "AreaValue")) ||
                             (!strcmp(type, "IfcQuantityLength") && !strcmp(attribute, "LengthValue")) ||
                             (!strcmp(type, "IfcQuantityWeight") && !strcmp(attribute, "WeightValue")) ||
                             (!strcmp(type, "IfcQuantityCount") && !strcmp(attribute, "CountValue")) ||
                             (!strcmp(type, "IfcQuantityTime") && !strcmp(attribute, "TimeValue")));
        if (!typed)
            return dp_error(e, BC_INVALID_INPUT, "IFC_QUANTITY_TYPE_INVALID");
        if (yyjson_is_null(get(v, "unit_step_id"))) {
            if (unit_arg.length != 1 || unit_arg.data[0] != '$')
                return dp_error(e, BC_INVALID_INPUT, "IFC_UNIT_BINDING_INVALID");
        } else if (!number(get(v, "unit_step_id"), INT32_MAX, &unit) || !unit ||
                   !lookup(entries, count, unit) || !step_ref(unit_arg, unit))
            return dp_error(e, BC_INVALID_INPUT, "IFC_UNIT_BINDING_INVALID");
    }
    return BC_OK;
}
BcStatus dp_validate(BcAllocator *allocator, BcDocumentKind kind, BcStringView source, const char *expected,
                              const BcDocumentLimits *provided, yyjson_val *root, BcError *e) {
    BcDocumentLimits limits;
    BcStatus status = dp_limits(provided, &limits, e);
    if (status != BC_OK)
        return status;
    if (!allocator || !source.data || !source.len || source.len > limits.max_input_bytes || !dp_hash(expected))
        return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_ARGUMENT_INVALID");
    char hash[65];
    status = bc_sha256(source.data, source.len, hash, e);
    if (status != BC_OK)
        return status;
    size_t bytes = 0, pages = 0;
    yyjson_val *adapter = get(root, "adapter"), *records = get(root, "records"),
               *issues = get(root, "issues");
    bool archived = kind == BC_DOCUMENT_IFC && dz_signature(source.data, source.len);
    if (strcmp(hash, expected) || !yyjson_is_obj(root) || yyjson_obj_size(root) != (archived ? 10u : 9u) ||
        !equal(root, "protocol", BC_DOCUMENT_PROTOCOL) ||
        !equal(root, "kind", kind == BC_DOCUMENT_PDF ? "pdf" : "ifc") ||
        !equal(root, "source_sha256", expected) ||
        !number(get(root, "source_byte_length"), limits.max_input_bytes, &bytes) || bytes != source.len ||
        !number(get(root, "page_count"), limits.max_pages, &pages) || !yyjson_is_obj(adapter) ||
        yyjson_obj_size(adapter) != 3 ||
        !equal(adapter, "name", kind == BC_DOCUMENT_PDF ? "pdfium" : "ifcopenshell") ||
        !equal(adapter, "version", kind == BC_DOCUMENT_PDF ? "158.0.8125.0" : "0.9.0post1") ||
        !string(get(adapter, "binary_sha256"), 64, 64) || !dp_hash(str(adapter, "binary_sha256")) ||
        !yyjson_is_arr(records) || yyjson_arr_size(records) > limits.max_records || !yyjson_is_arr(issues) ||
        yyjson_arr_size(issues) > 64)
        return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_EXTRACTION_INVALID");
    yyjson_arr_iter it = yyjson_arr_iter_with(issues);
    yyjson_val *v;
    bool review = false, geometry_gap = false, effective_crop = false, ocr_review = false, zip_bound = false;
    while ((v = yyjson_arr_iter_next(&it))) {
        if (!yyjson_is_obj(v) || yyjson_obj_size(v) != 3 || !string(get(v, "code"), 1, 80) ||
            !string(get(v, "message"), 1, 2048) ||
            !(equal(v, "severity", "warning") || equal(v, "severity", "blocking")))
            return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_ISSUE_INVALID");
        const char *code = str(v, "code");
        for (size_t i = 0; code[i]; i++)
            if (!((code[i] >= 'A' && code[i] <= 'Z') || (code[i] >= '0' && code[i] <= '9') || code[i] == '_'))
                return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_ISSUE_INVALID");
        if (!strcmp(code, kind == BC_DOCUMENT_PDF ? "PDF_TEXT_REVIEW_REQUIRED"
                                                  : "IFC_QUANTITY_NORMALIZATION_REQUIRED"))
            review = true;
        if (!strcmp(code, "IFC_GEOMETRY_NOT_PROCESSED"))
            geometry_gap = true;
        if (!strcmp(code, "PDF_INHERITED_BOX_EFFECTIVE_CROP") || !strcmp(code, "PDF_OCR_EFFECTIVE_CROP_BOX"))
            effective_crop = true;
        if (!strcmp(code, "PDF_OCR_REVIEW_REQUIRED"))
            ocr_review = true;
        if (!strcmp(code, "IFCZIP_ENTRY_SOURCE_BINDING"))
            zip_bound = true;
    }
    if (!review || (kind == BC_DOCUMENT_IFC && !geometry_gap))
        return dp_error(e, BC_INVALID_INPUT, "DOCUMENT_REVIEW_DISCLOSURE_REQUIRED");
    if (kind == BC_DOCUMENT_IFC) {
        if (pages || !(equal(root, "schema", "IFC2X3") || equal(root, "schema", "IFC4")))
            return dp_error(e, BC_INVALID_INPUT, "IFC_SCHEMA_INVALID");
        if (archived) {
            DpZipAllocator memory = {allocator->context, allocator->allocate, allocator->release};
            DpZip decoded = {0};
            int code = dz_decode(source.data, source.len, limits.max_input_bytes, &memory, &decoded);
            if (code)
                return dp_error(e, code == 5 ? BC_OUT_OF_MEMORY : code == 3 ? BC_RESOURCE_LIMIT : BC_INVALID_INPUT,
                                code == 5 ? "ALLOCATION_FAILED" : "IFCZIP_PROFILE_INVALID");
            yyjson_val *container = get(root, "container");
            size_t entry_length = 0;
            BcStatus bound = bc_sha256(decoded.bytes, decoded.length, hash, e);
            if (bound == BC_OK &&
                (!zip_bound || !yyjson_is_obj(container) || yyjson_obj_size(container) != 4 ||
                 !equal(container, "format", "ifczip") || !equal(container, "entry_name", decoded.name) ||
                 !equal(container, "entry_sha256", hash) ||
                 !number(get(container, "entry_byte_length"), limits.max_input_bytes, &entry_length) ||
                 entry_length != decoded.length))
                bound = dp_error(e, BC_INVALID_INPUT, "IFCZIP_ENTRY_BINDING_INVALID");
            if (bound == BC_OK)
                bound = ifc((BcStringView){decoded.bytes, decoded.length}, records, &limits, e);
            dz_release(&memory, &decoded);
            return bound;
        }
        return ifc(source, records, &limits, e);
    }
    if (kind != BC_DOCUMENT_PDF || !pages || !yyjson_is_null(get(root, "schema")))
        return dp_error(e, BC_INVALID_INPUT, "PDF_PAGE_COUNT_INVALID");
    it = yyjson_arr_iter_with(records);
    size_t previous = 0, text = 0;
    bool first = true;
    while ((v = yyjson_arr_iter_next(&it))) {
        if (limits.stop && atomic_load(limits.stop))
            return dp_error(e, BC_CANCELLED, "DOCUMENT_CANCELLED");
        size_t page = 0, rotation = 0;
        double width = 0, height = 0;
        yyjson_val *rectangles = get(v, "rectangles");
        bool ocr = equal(v, "kind", "pdf_ocr_text");
        if (!yyjson_is_obj(v) || yyjson_obj_size(v) != (ocr ? 10u : 9u) ||
            !(ocr || equal(v, "kind", "pdf_text")) ||
            (ocr && (!ocr_review || !equal(v, "box_type", "crop_box") || !ocr_provenance(get(v, "ocr")))) ||
            !number(get(v, "page_index"), pages - 1, &page) || (!first && page <= previous) ||
            !number(get(v, "rotation_degrees"), 270, &rotation) || rotation % 90 ||
            !geometry(get(v, "page_width"), true, &width) ||
            !geometry(get(v, "page_height"), true, &height) ||
            !equal(v, "coordinate_origin", "bottom_left") ||
            !(equal(v, "box_type", "media_box") ||
              (equal(v, "box_type", "crop_box") && effective_crop)) ||
            !string(get(v, "text"), 1, 65536) || !yyjson_is_arr(rectangles) ||
            yyjson_arr_size(rectangles) != 1 || yyjson_get_len(get(v, "text")) > limits.max_text_bytes - text)
            return dp_error(e, BC_INVALID_INPUT, "PDF_TEXT_RECORD_INVALID");
        previous = page;
        first = false;
        text += yyjson_get_len(get(v, "text"));
        yyjson_val *rect = yyjson_arr_get(rectangles, 0);
        double x = 0, y = 0, w = 0, h = 0;
        if (!yyjson_is_obj(rect) || yyjson_obj_size(rect) != 4 || !geometry(get(rect, "x"), false, &x) ||
            !geometry(get(rect, "y"), false, &y) || !geometry(get(rect, "width"), true, &w) ||
            !geometry(get(rect, "height"), true, &h) || x != 0 || y != 0 || w != width || h != height)
            return dp_error(e, BC_INVALID_INPUT, "PDF_PAGE_RECTANGLE_INVALID");
    }
    return BC_OK;
}
BcStatus bc_document_validate(BcDocumentKind kind, BcStringView source, const char *expected,
                              const BcDocumentLimits *limits, yyjson_val *root, BcError *e) {
    return dp_validate(&bc_system_allocator, kind, source, expected, limits, root, e);
}
