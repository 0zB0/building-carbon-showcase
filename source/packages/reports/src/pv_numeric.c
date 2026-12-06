#include "internal.h"
#include "bc/pv_numeric.h"
/* The authorized caller supplied exact capture and current source ACL/FS checks.
 * Recheck every frozen source interpretation, line owner and numeric seal here.
 * This view discloses derived allocation results, never copies original factors. */
BcStatus rp_prepare_pv_numeric(Rp *r) {
    yyjson_val *capture=r->context.pv_numeric_capture;
    if(r->family==BC_REPORT_BASE) {
        if(capture&&!yyjson_is_null(capture))return rp_fail(r,BC_INVALID_INPUT,"REPORT_PV_CAPTURE_UNEXPECTED","pv_numeric_capture","PV operational capture belongs to EXT");
        return r->status;
    }
    if((!capture||yyjson_is_null(capture))&&!bc_pv_numeric_bundle_required(r->bundle))return r->status;
    if(!rp_step(r))return r->status;
    r->status=bc_pv_numeric_snapshot_check(r->a,r->schemas,capture,r->snapshot,r->error);
    if(r->status!=BC_OK||!capture||yyjson_is_null(capture))return r->status;
    yyjson_mut_val *view=rp_object(r),*rows=rp_array(r);
    (void)rp_word(r,view,"kind","pv-net-delivery-report-allocation-v1");
    (void)rp_value(r,view,"snapshot_id",rp_get(r->snapshot,"id"));
    (void)rp_value(r,view,"result_hash",rp_get(r->snapshot,"result_hash"));
    (void)rp_value(r,view,"capture_id",rp_get(capture,"id"));
    (void)rp_value(r,view,"capture_hash",rp_get(capture,"content_hash"));
    (void)rp_word(r,view,"ledger_scope","B6_self_consumption_only");
    (void)rp_word(r,view,"export_reporting","positive_outside_boundary_allocation_not_D_or_D2_credit");
    (void)rp_bool(r,view,"normative",false);
    yyjson_arr_iter checks=yyjson_arr_iter_with(rp_get(capture,"checks"));yyjson_val *check;
    while((check=yyjson_arr_iter_next(&checks))&&rp_step(r)) {
        yyjson_val *allocation=rp_get(check,"allocation"),*document=rp_get(check,"document");
        yyjson_mut_val *row=rp_object(r);
        (void)rp_value(r,row,"model_revision",rp_get(check,"model_revision"));
        (void)rp_value(r,row,"interval",rp_get(document,"interval"));
        const char *fields[]={"physical_origin_id","net_output_kwh","self_consumption_kwh","export_kwh","non_storage_losses_kwh",
            "self_consumption_kgco2e","outside_export_kgco2e","total_net_output_kgco2e","process_scope","grid_import_scope","contributes_to_ledger"};
        for(size_t i=0;i<sizeof(fields)/sizeof(*fields)&&rp_step(r);i++)(void)rp_value(r,row,fields[i],rp_get(allocation,fields[i]));
        (void)rp_push(r,rows,row);
    }
    (void)rp_put(r,view,"allocations",rows);
    /* Parse one bounded owned view so line pointers have a stable lifetime. */
    BcString bytes={0};if(r->status==BC_OK)(void)rp_json_mutable(r,view,&bytes);
    if(r->status==BC_OK)r->status=bc_json_parse(r->a,bytes.data,bytes.len,NULL,&r->pv_numeric_view,r->error);
    bc_string_free(&bytes);
    yyjson_val *values=rp_get(yyjson_doc_get_root(r->pv_numeric_view.doc),"allocations");
    for(size_t i=0;i<r->line_count&&rp_step(r);i++) {
        RpLine *line=&r->lines[i];yyjson_val *origin=rp_get(line->value,"origin"),*target=rp_get(origin,"target");
        if(!rp_is(rp_get(origin,"namespace"),"extension")||!rp_is(rp_get(target,"definition"),"DeliveredEnergy"))continue;
        /* Resolve the exact frozen owner without a guessed index key. */
       yyjson_arr_iter resources=yyjson_arr_iter_with(rp_get(r->bundle,"resource_revisions"));yyjson_val *resource;
        while((resource=yyjson_arr_iter_next(&resources))&&rp_step(r)) {
            yyjson_arr_iter delivered=yyjson_arr_iter_with(rp_get(rp_get(resource,"payload"),"delivered"));yyjson_val *item;
            while((item=yyjson_arr_iter_next(&delivered))&&rp_step(r))if(rp_equal(rp_get(item,"id"),rp_get(target,"id"))) {
                yyjson_arr_iter allocations=yyjson_arr_iter_with(values);yyjson_val *value;
                while((value=yyjson_arr_iter_next(&allocations))&&rp_step(r))if(rp_equal(rp_get(rp_get(item,"model_ref"),"id"),rp_get(rp_get(value,"model_revision"),"id")))line->pv_allocation=value;
            }
        }
    }
    return r->status;
}
