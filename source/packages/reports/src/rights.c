#include "internal.h"

static int source_order(const void *a, const void *b) {
    return rp_view_order(bc_json_string(((const RpSource *)a)->id),
                         bc_json_string(((const RpSource *)b)->id));
}
static RpSource *source_find(Rp *r, yyjson_val *id, size_t count) {
    if (!rp_step(r))
        return NULL;
    BcStringView key = bc_json_string(id);
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (rp_view_order(bc_json_string(r->sources[mid].id), key) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < count && !rp_view_order(bc_json_string(r->sources[lo].id), key) ? &r->sources[lo] : NULL;
}
static BcStatus source_add(Rp *r, const RpSource *source) {
    if (!rp_step(r))
        return r->status;
    if (r->source_count >= r->limits.max_records)
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_RECORD_LIMIT", "source_artifacts",
                       "Source rights collection exceeds its finite record limit");
    if (r->source_count == r->source_capacity) {
        size_t n = r->source_capacity ? r->source_capacity * 2 : 32, bytes = 0;
        if (n < r->source_capacity || n > r->limits.max_records)
            n = r->limits.max_records;
        if (!bc_size_multiply(n, sizeof(RpSource), &bytes))
            return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_SIZE_OVERFLOW", "source_artifacts",
                           "Source rights table size overflow");
        void *p = bc_resize(r->a, r->sources, r->source_capacity * sizeof(RpSource), bytes);
        if (!p)
            return rp_oom(r);
        r->sources = p;
        r->source_capacity = n;
    }
    r->sources[r->source_count++] = *source;
    return r->status;
}
static BcStatus source_sort(Rp *r) {
    if (r->status != BC_OK)
        return r->status;
    if (r->source_count)
        qsort(r->sources, r->source_count, sizeof(RpSource), source_order);
    size_t used = 0;
    for (size_t i = 0; i < r->source_count && rp_step(r); ++i) {
        RpSource *row = &r->sources[i];
        if (used && rp_equal(r->sources[used - 1].id, row->id)) {
            RpSource *previous = &r->sources[used - 1];
            if (!rp_equal(previous->hash, row->hash) ||
                (previous->media_type && row->media_type && !rp_equal(previous->media_type, row->media_type)))
                return rp_fail(r, BC_INVALID_INPUT, "REPORT_SOURCE_PIN_CONFLICT", "source_artifacts",
                               "One source artifact identity has different bytes or media metadata");
            previous->allowed &= row->allowed;
            previous->frozen |= row->frozen;
            if (!previous->media_type)
                previous->media_type = row->media_type;
        } else
            r->sources[used++] = *row;
    }
    r->source_count = used;
    return r->status;
}
static BcStatus source_metadata(Rp *r, yyjson_val *array, bool frozen) {
    if (array && !yyjson_is_arr(array))
        return rp_fail(r, BC_INVALID_INPUT, "REPORT_CONTEXT_INVALID", "source_artifacts",
                       "Source metadata must be a borrowed strict array");
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *record;
    while ((record = yyjson_arr_iter_next(&it)) && rp_step(r)) {
        yyjson_val *id = rp_get(record, "artifact_id"), *hash = rp_get(record, "content_hash"),
                   *media = rp_get(record, "media_type"), *rights = rp_get(record, "redistribution");
        if (!yyjson_is_obj(record) || !yyjson_is_str(media) || !yyjson_get_len(media) ||
            (!rp_is(rights, "allowed") && !rp_is(rights, "reference_only") && !rp_is(rights, "unknown")))
            return rp_fail(
                r, BC_INVALID_INPUT, "REPORT_SOURCE_METADATA_INVALID", "source_artifacts",
                "Exact artifact ID/hash, media type and explicit redistribution rights are required");
        r->status = bc_schema_validate(r->schemas, "base", "Id", id, r->error);
        if (r->status == BC_OK)
            r->status = bc_schema_validate(r->schemas, "base", "Hash", hash, r->error);
        RpSource row = {id, hash, media, rp_is(rights, "allowed"), frozen};
        if (r->status == BC_OK)
            (void)source_add(r, &row);
    }
    return r->status;
}
bool rp_evidence_allowed(Rp *r, yyjson_val *id) {
    yyjson_val *evidence = rp_find(r, &r->evidence, id);
    if (!evidence) {
        if (r->status == BC_OK)
            (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_EVIDENCE_UNRESOLVED", "evidence",
                          "Export citation is absent from the exact frozen evidence collection");
        return false;
    }
    RpSource *source = source_find(r, rp_get(evidence, "source_document_id"), r->source_count);
    if (source && !rp_equal(source->hash, rp_get(evidence, "source_content_hash"))) {
        (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_SOURCE_PIN_CONFLICT", "source_artifacts",
                      "Evidence content hash differs from the scoped source metadata");
        return false;
    }
    return source && source->allowed;
}
bool rp_citations_allowed(Rp *r, yyjson_val *array, bool extension) {
    bool allowed = true;
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *value;
    while ((value = yyjson_arr_iter_next(&it)) && rp_step(r)) {
        yyjson_val *id = extension ? rp_get(rp_get(value, "revision"), "id") : value;
        bool permitted = rp_evidence_allowed(r, id);
        if (extension) {
            yyjson_val *record = rp_find(r, &r->evidence, id);
            if (r->status == BC_OK && (!rp_is(rp_get(value, "definition"), "Evidence") ||
                                       !rp_equal(rp_get(record, "content_hash"),
                                                 rp_get(rp_get(value, "revision"), "content_hash"))))
                (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_EVIDENCE_PIN_MISMATCH", "evidence_refs",
                              "Export citation does not bind the exact frozen evidence revision");
        }
        allowed &= permitted;
    }
    return r->status == BC_OK && allowed;
}
bool rp_factor_allowed(Rp *r, yyjson_val *factor, bool extension) {
    bool allowed = !extension || rp_is(rp_get(factor, "source_license"), "allowed");
    bool citations =
        rp_citations_allowed(r, rp_get(factor, extension ? "evidence_refs" : "evidence_ids"), extension);
    return r->status == BC_OK && allowed && citations;
}
bool rp_disclosable(Rp *r, yyjson_val *value, size_t depth) {
    if (!rp_step(r))
        return false;
    if (depth > 64) {
        (void)rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_DEPTH_LIMIT", "",
                      "Rights projection exceeds the finite nesting limit");
        return false;
    }
    bool allowed = true;
    if (yyjson_is_obj(value)) {
        if (rp_get(value, "source_document_id") && rp_get(value, "source_content_hash")) {
            if (rp_is(rp_get(r->request, "source_distribution"), "references_only"))
                return false;
            RpSource *source = source_find(r, rp_get(value, "source_document_id"), r->source_count);
            allowed &=
                source && source->allowed && rp_equal(source->hash, rp_get(value, "source_content_hash"));
        }
        if (rp_get(value, "source_license"))
            allowed &= rp_is(rp_get(value, "source_license"), "allowed");
        if (rp_get(value, "redistribution"))
            allowed &= rp_is(rp_get(value, "redistribution"), "allowed");
        if (rp_get(value, "evidence_ids"))
            allowed &= rp_citations_allowed(r, rp_get(value, "evidence_ids"), false);
        if (rp_get(value, "evidence_refs"))
            allowed &= rp_citations_allowed(r, rp_get(value, "evidence_refs"), true);
        yyjson_obj_iter it = yyjson_obj_iter_with(value);
        yyjson_val *key;size_t leaves=0;
        while ((key = yyjson_obj_iter_next(&it)) && r->status == BC_OK) {
            if (!allowed)
                break;
            yyjson_val *item=yyjson_obj_iter_get_val(key);
            if(depth>=64 || yyjson_is_obj(item) || yyjson_is_arr(item))
                allowed &= rp_disclosable(r,item,depth+1);
            else if((leaves++%64)==0 && !rp_step(r))break;
        }
    } else if (yyjson_is_arr(value)) {
        yyjson_arr_iter it = yyjson_arr_iter_with(value);
        yyjson_val *row;size_t leaves=0;
        while ((row = yyjson_arr_iter_next(&it)) && r->status == BC_OK) {
            if (!allowed)
                break;
            if(depth>=64 || yyjson_is_obj(row) || yyjson_is_arr(row))
                allowed &= rp_disclosable(r,row,depth+1);
            else if((leaves++%64)==0 && !rp_step(r))break;
        }
    }
    return r->status == BC_OK && allowed;
}
BcStatus rp_prepare_rights(Rp *r) {
    (void)source_metadata(r, rp_get(r->base, "source_artifacts"), true);
    if (r->status == BC_OK)
        (void)source_metadata(r, r->context.source_artifacts, false);
    (void)source_sort(r);
    size_t metadata_count = r->source_count;
    for (size_t i = 0; i < r->evidence.count && rp_step(r); ++i) {
        yyjson_val *evidence = r->evidence.entries[i].value;
        RpSource *found = source_find(r, rp_get(evidence, "source_document_id"), metadata_count);
        if (found) {
            if (!rp_equal(found->hash, rp_get(evidence, "source_content_hash")))
                (void)rp_fail(r, BC_INVALID_INPUT, "REPORT_SOURCE_PIN_CONFLICT", "source_artifacts",
                              "Frozen evidence and source metadata content hashes differ");
        } else {
            RpSource missing = {rp_get(evidence, "source_document_id"),
                                rp_get(evidence, "source_content_hash"), NULL, false, false};
            (void)source_add(r, &missing);
        }
    }
    (void)source_sort(r);
    r->diagnostics.source_references = r->source_count;
    bool attach = rp_is(rp_get(r->request, "source_distribution"), "allowed_sources_only");
    for (size_t i = 0; i < r->source_count && rp_step(r); ++i) {
        RpSource *source = &r->sources[i];
        yyjson_mut_val *row = rp_object(r);
        (void)rp_value(r, row, "artifact_id", source->id);
        (void)rp_value(r, row, "content_hash", source->hash);
        (void)rp_value(r, row, "media_type", source->media_type);
        (void)rp_bool(r, row, "frozen_metadata_present", source->frozen);
        (void)rp_bool(r, row, "redistribution_allowed", source->allowed);
        (void)rp_word(r, row, "action",
                      attach && source->allowed ? "authorized_copy_required" : "reference_only");
        (void)rp_push(r, r->rights_rows, row);
        if (attach && source->allowed) {
            yyjson_mut_val *plan = rp_object(r);
            (void)rp_value(r, plan, "artifact_id", source->id);
            (void)rp_value(r, plan, "content_hash", source->hash);
            (void)rp_value(r, plan, "media_type", source->media_type);
            (void)rp_push(r, r->attachment_plan, plan);
        }
    }
    if (r->portable_requested) {
        r->full_export_allowed = attach && rp_disclosable(r, r->snapshot, 0);
        for (size_t i = 0; i < r->record_count && rp_step(r); ++i)
            r->records[i].allowed = rp_disclosable(r, r->records[i].record, 0);
    }
    return r->status;
}
