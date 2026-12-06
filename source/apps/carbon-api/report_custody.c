#include "bc/pv_numeric_sources.h"
#include "report_custody.h"
#include "report_store.h"
#include "bc/epd_source_set_store.h"
#include "bc/operational_model_sources.h"
#include "bc/declared_maintenance_sources.h"
#include "bc/average_replacement_store.h"
#include "bc/average_v2_capture.h"
#include "bc/water_cycle_sources.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    uint64_t key;
    yyjson_mut_val *item;
} ReceiptEntry;
typedef struct {
    BcStore *store;
    BcSchemaRegistry *schemas;
    const char *project;
    yyjson_mut_doc *doc;
    yyjson_mut_val *receipts;
    BcStatus status;
    BcError *error;
    ReceiptEntry *receipt_index;
    size_t receipt_capacity, receipt_count;
    bool verified_average_v2;
} Custody;

static yyjson_val *get(yyjson_val *value, const char *key) { return yyjson_obj_get(value, key); }
static BcStatus fail(Custody *c, BcStatus status, const char *code) {
    if (c->status == BC_OK) c->status = bc_api_error(c->error, status, code);
    return c->status;
}
static uint64_t receipt_key(const char *ns, const char *kind, const char *id) {
    uint64_t hash=UINT64_C(14695981039346656037);
    const char *parts[]={ns,kind,id};
    for(size_t p=0;p<3;p++) {
        for(size_t i=0;parts[p][i];i++) {hash^=(unsigned char)parts[p][i];hash*=UINT64_C(1099511628211);}
        hash^=UINT64_C(255);hash*=UINT64_C(1099511628211);
    }
    return hash;
}
static ReceiptEntry *receipt_slot(Custody *c,const char *ns,const char *kind,const char *id) {
    if(c->status!=BC_OK)return NULL;
    uint64_t key=receipt_key(ns,kind,id);
    /* An existing exact receipt needs no growth, including at the finite
     * index boundary. Its full record hash is still checked by add_receipt. */
    if(c->receipt_capacity && c->receipt_count>=c->receipt_capacity/2) {
        size_t at=(size_t)key&(c->receipt_capacity-1);
        while(c->receipt_index[at].item) {
            yyjson_mut_val *item=c->receipt_index[at].item,*revision=yyjson_mut_obj_get(item,"revision");
            if(c->receipt_index[at].key==key &&
                !strcmp(ns,yyjson_mut_get_str(yyjson_mut_obj_get(item,"namespace"))) &&
                !strcmp(kind,yyjson_mut_get_str(yyjson_mut_obj_get(item,"kind"))) &&
                !strcmp(id,yyjson_mut_get_str(yyjson_mut_obj_get(revision,"id"))))return &c->receipt_index[at];
            at=(at+1)&(c->receipt_capacity-1);
        }
    }
    if(!c->receipt_capacity || c->receipt_count+1>c->receipt_capacity/2) {
        size_t capacity=c->receipt_capacity?c->receipt_capacity*2:64,bytes=0;
        if(capacity>131072 || !bc_size_multiply(capacity,sizeof(ReceiptEntry),&bytes)) {
            (void)fail(c,BC_RESOURCE_LIMIT,"REPORT_CUSTODY_RECEIPT_LIMIT");return NULL;
        }
        ReceiptEntry *next=bc_alloc(c->store->allocator,bytes);
        if(!next){(void)fail(c,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");return NULL;}
        memset(next,0,bytes);
        for(size_t i=0;i<c->receipt_capacity;i++)if(c->receipt_index[i].item) {
            size_t at=(size_t)c->receipt_index[i].key&(capacity-1);
            while(next[at].item)at=(at+1)&(capacity-1);
            next[at]=c->receipt_index[i];
        }
        bc_free(c->store->allocator,c->receipt_index);c->receipt_index=next;c->receipt_capacity=capacity;
    }
    size_t at=(size_t)key&(c->receipt_capacity-1);
    while(c->receipt_index[at].item) {
        yyjson_mut_val *item=c->receipt_index[at].item,*revision=yyjson_mut_obj_get(item,"revision");
        if(c->receipt_index[at].key==key &&
            !strcmp(ns,yyjson_mut_get_str(yyjson_mut_obj_get(item,"namespace"))) &&
            !strcmp(kind,yyjson_mut_get_str(yyjson_mut_obj_get(item,"kind"))) &&
            !strcmp(id,yyjson_mut_get_str(yyjson_mut_obj_get(revision,"id"))))break;
        at=(at+1)&(c->receipt_capacity-1);
    }
    c->receipt_index[at].key=key;return &c->receipt_index[at];
}
static bool string(Custody *c, yyjson_mut_val *v, const char *key, const char *value) {
    bool ok = c->status == BC_OK && bc_api_put_string(c->doc, v, key, value);
    if (!ok && c->status == BC_OK) (void)fail(c, BC_OUT_OF_MEMORY, "REPORT_CUSTODY_MEMORY");
    return ok;
}
static BcStatus capacity_profile(Custody *c,yyjson_mut_val *root) {
    if(c->status==BC_OK && yyjson_mut_arr_size(c->receipts)>RW_CUSTODY_RECEIPTS) {
        if(!c->verified_average_v2)return fail(c,BC_RESOURCE_LIMIT,"REPORT_CUSTODY_RECEIPT_LIMIT");
        (void)string(c,root,"receipt_capacity_profile",RW_CUSTODY_AVERAGE_V2_PROFILE);
    }
    return c->status;
}
static void inherit_capacity(Custody *c,const RwCustody *inherited) {
    /* Only the recursive native reader's owned verified capture grants this
     * capacity. The serialized document marker is never an authority input. */
    if(c->status==BC_OK && inherited->average_v2_capture.doc)c->verified_average_v2=true;
}
static bool copy(Custody *c, yyjson_mut_val *v, const char *key, yyjson_val *value) {
    bool ok = c->status == BC_OK && value && yyjson_mut_obj_add_val(c->doc, v, key, yyjson_val_mut_copy(c->doc, value));
    if (!ok && c->status == BC_OK) (void)fail(c, BC_OUT_OF_MEMORY, "REPORT_CUSTODY_MEMORY");
    return ok;
}
static yyjson_mut_val *pin(Custody *c, const char *id, const char *hash) {
    yyjson_mut_val *v = c->status == BC_OK ? yyjson_mut_obj(c->doc) : NULL;
    if (!v && c->status == BC_OK) (void)fail(c, BC_OUT_OF_MEMORY, "REPORT_CUSTODY_MEMORY");
    if (v) { (void)string(c, v, "id", id); (void)string(c, v, "content_hash", hash); }
    return v;
}
static BcStatus schema(Custody *c, const char *definition, yyjson_val *value) {
    if (c->status == BC_OK)
        c->status = bc_schema_validate_ex(c->schemas, "export_rt", definition, value,
                                           BC_CALCULATION_PRIVATE_SCHEMA_STEPS, c->error);
    return c->status;
}
static const char *average_definition(const char *kind) {
    const char *kinds[]={"AverageReplacementSourceAnchor","AverageReplacementModelRevision",
        "AverageReplacementCandidate","AverageReplacementBinding","AverageReplacementSnapshotCapture"};
    const char *definitions[]={"SourceAnchorPreparation","ModelRevision","PreparedCandidate","Binding","SnapshotCapture"};
    for(size_t i=0;i<5;i++)if(!strcmp(kind,kinds[i]))return definitions[i];
    return NULL;
}
static const char *receipt_family(const char *ns, const char *kind) {
    if(!strcmp(ns,"base")&&!strcmp(kind,"AverageReplacementSnapshotCaptureIndexV2"))return "average_v2_rt";
    if(!strcmp(ns,"base")&&(!strcmp(kind,"WaterCycleModelRevision")||!strcmp(kind,"WaterCycleBinding")||!strcmp(kind,"WaterCycleSnapshotCapture")))return "water_cycle_rt";
    if (!strcmp(ns, "base") && !strcmp(kind, "ReviewDecision")) return "base";
    if (!strcmp(ns, "whole_life") && !strcmp(kind, "InputReviewDecision")) return "whole_life";
    if (!strcmp(ns, "whole_life") && !strcmp(kind, "InputAcceptanceReview")) return "whole_life_rt";
    if (!strcmp(ns, "base") && (!strcmp(kind, "EpdSourceSet") || !strcmp(kind, "EpdSourceSetReview") || !strcmp(kind, "EpdProgrammeStatus"))) return "epd_set_rt";
    if (!strcmp(ns, "base") && !strcmp(kind, "EpdSourceCapture")) return "export_rt";
    if (!strcmp(ns, "base") && !strcmp(kind, "OperationalEnergySnapshotCapture")) return "energy_rt";
    if (!strcmp(ns, "base") && !strcmp(kind, "PvNumericSnapshotCapture")) return "pv_numeric_rt";
    if (!strcmp(ns, "base") && (!strcmp(kind, "DeclaredMaintenanceBinding") || !strcmp(kind, "DeclaredMaintenanceCapture"))) return "maintenance_rt";
    if (!strcmp(ns,"base")&&average_definition(kind))return "average_rt";
    return NULL;
}
static const char *receipt_definition(const char *kind) {
    if(!strcmp(kind,"AverageReplacementSnapshotCaptureIndexV2"))return "SnapshotCaptureIndex";
    if(!strcmp(kind,"WaterCycleModelRevision"))return "PreparedModel";
    if(!strcmp(kind,"WaterCycleBinding"))return "Binding";
    if(!strcmp(kind,"WaterCycleSnapshotCapture"))return "SnapshotCapture";
    const char *average=average_definition(kind);if(average)return average;
    return !strcmp(kind, "EpdSourceSet") ? "SourceSet" : !strcmp(kind, "EpdSourceSetReview") ? "SourceSetReview"
           : !strcmp(kind, "EpdProgrammeStatus") ? "ProgrammeStatus" : !strcmp(kind, "EpdSourceCapture") ? "EpdCapture"
           : !strcmp(kind, "PvNumericSnapshotCapture") ? "SnapshotCapture"
           : !strcmp(kind, "OperationalEnergySnapshotCapture") ? "SnapshotCapture"
           : !strcmp(kind, "DeclaredMaintenanceBinding") ? "Binding"
           : !strcmp(kind, "DeclaredMaintenanceCapture") ? "Capture" : kind;
}
static const char *base_subject_kind(yyjson_val *record) {
    const char *types[]={"evidence_anchor","quantity_observation","impact_observation","mapping_decision","methodology_profile_revision"};
    const char *kinds[]={"Evidence","QuantityObservation","ImpactObservation","MappingDecision","MethodologyProfileRevision"};
    for(size_t i=0;i<5;i++)if(!strcmp(rw_text(record,"subject_type"),types[i]))return kinds[i];
    return NULL;
}
static BcStatus add_receipt(Custody *c, const char *ns, const char *kind, yyjson_val *record, const char *expected) {
    if (c->status != BC_OK) return c->status;
    const char *family = receipt_family(ns, kind), *id = rw_text(record, "id");
    if (!family || !bc_api_identifier(id) || (get(record, "workspace_id") && strcmp(rw_text(record, "workspace_id"), c->store->workspace)) ||
        (get(record, "project_id") && strcmp(rw_text(record, "project_id"), c->project)))
        return fail(c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_RECEIPT_SCOPE");
    c->status = bc_schema_validate_ex(c->schemas, family, receipt_definition(kind), record,
                                      BC_CALCULATION_PRIVATE_SCHEMA_STEPS, c->error);
    char hash[65] = {0};
    if (c->status == BC_OK)
        c->status = bc_canonical_digest_ex(c->store->allocator, !strcmp(ns, "whole_life") ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE,
                                           record, "record", RW_CUSTODY_BYTES, hash, c->error);
    if (c->status == BC_OK && ((expected && strcmp(expected, hash)) ||
        (get(record, "content_hash") && strcmp(rw_text(record, "content_hash"), hash))))
        return fail(c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_RECEIPT_HASH");
    ReceiptEntry *entry=receipt_slot(c,ns,kind,id);
    if(!entry)return c->status;
    if(entry->item) {
        const char *old_hash=yyjson_mut_get_str(yyjson_mut_obj_get(yyjson_mut_obj_get(entry->item,"revision"),"content_hash"));
        return old_hash&&!strcmp(hash,old_hash)?c->status:fail(c,BC_STORAGE_FAILURE,"REPORT_CUSTODY_RECEIPT_AMBIGUOUS");
    }
    size_t maximum=c->verified_average_v2?RW_CUSTODY_AVERAGE_V2_RECEIPTS:RW_CUSTODY_RECEIPTS;
    if (yyjson_mut_arr_size(c->receipts) >= maximum) return fail(c, BC_RESOURCE_LIMIT, "REPORT_CUSTODY_RECEIPT_LIMIT");
    yyjson_mut_val *item = c->status == BC_OK ? yyjson_mut_obj(c->doc) : NULL, *revision = pin(c, id, hash);
    bool ok = item && revision && string(c, item, "namespace", ns) && string(c, item, "kind", kind) &&
              string(c, item, "disclosure", "exact_record") && copy(c, item, "record", record) &&
              yyjson_mut_obj_add_val(c->doc, item, "revision", revision) && yyjson_mut_arr_append(c->receipts, item);
    if (!ok && c->status == BC_OK) (void)fail(c, BC_OUT_OF_MEMORY, "REPORT_CUSTODY_MEMORY");
    if(c->status==BC_OK){entry->item=item;++c->receipt_count;}
    return c->status;
}
static BcStatus exact_receipt(Custody *c, const char *ns, const char *kind, const char *id, const char *hash,
                              const char *subject_ns, const char *subject_kind, const char *subject_id) {
    BcRecordRef ref = {ns, kind, id, hash, "record"};
    BcString bytes = {0}; BcJson record = {0};
    if (c->status == BC_OK) c->status = bc_store_record_get(c->store, c->project, &ref, &bytes, c->error);
    if (c->status == BC_OK) c->status = bc_calculation_private_parse(c->store->allocator, bytes.data, bytes.len, &record, c->error);
    yyjson_val *value = yyjson_doc_get_root(record.doc);
    if (c->status == BC_OK && subject_id) {
        const char *actual_id = !strcmp(kind, "ReviewDecision") ? rw_text(value, "subject_id")
                                : !strcmp(kind, "InputReviewDecision") ? rw_text(get(value,"reviewed_subject"),"id")
                                : rw_text(get(get(value, "subject"), "revision"), "id");
        if (strcmp(actual_id, subject_id)) (void)fail(c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_REVIEW_SUBJECT");
        if(!strcmp(kind,"ReviewDecision")) {
            const char *actual_kind=base_subject_kind(value);
            if(!actual_kind||!subject_ns||!subject_kind||strcmp(subject_ns,"base")||strcmp(actual_kind,subject_kind))
                (void)fail(c,BC_STORAGE_FAILURE,"REPORT_CUSTODY_REVIEW_SUBJECT");
        }
        if (!strcmp(kind, "InputAcceptanceReview") &&
            (strcmp(rw_text(get(value, "subject"), "namespace"), subject_ns) ||
             strcmp(rw_text(get(value, "subject"), "definition"), subject_kind)))
            (void)fail(c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_REVIEW_SUBJECT");
        if (!strcmp(kind,"InputReviewDecision") && (!subject_ns || strcmp(subject_ns,"whole_life") ||
            strcmp(rw_text(get(value,"reviewed_subject"),"definition"),subject_kind)))
            (void)fail(c,BC_STORAGE_FAILURE,"REPORT_CUSTODY_REVIEW_SUBJECT");
    }
    if (c->status == BC_OK) (void)add_receipt(c, ns, kind, value, hash);
    bc_string_free(&bytes); bc_json_free(&record); return c->status;
}
static BcStatus declared_receipts(Custody *c,BcArtifactStore *fs,yyjson_val *snapshot,yyjson_val *index) {
    BcJson capture={0};
    if(c->status==BC_OK)c->status=bc_declared_maintenance_sources_read(c->store,c->schemas,fs,
        snapshot,index,&capture,c->error);
    yyjson_val *value=yyjson_doc_get_root(capture.doc),*bindings=get(value,"binding_revisions");
    if(c->status==BC_OK&&yyjson_is_obj(value))
        (void)add_receipt(c,"base","DeclaredMaintenanceCapture",value,rw_text(value,"content_hash"));
    for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(bindings);i++) {
        yyjson_val *revision=yyjson_arr_get(bindings,i);BcJson binding={0};BcString raw={0};
        BcRecordRef ref={"base","DeclaredMaintenanceBinding",rw_text(revision,"id"),rw_text(revision,"content_hash"),"record"};
        c->status=bc_store_record_get(c->store,c->project,&ref,&raw,c->error);
        if(c->status==BC_OK)c->status=bc_calculation_private_parse(c->store->allocator,raw.data,raw.len,&binding,c->error);
        yyjson_val *record=yyjson_doc_get_root(binding.doc),*heads=get(record,"current_heads");
        if(c->status==BC_OK)(void)add_receipt(c,"base","DeclaredMaintenanceBinding",record,ref.hash);
        /* The captured head list names historical records. Export never asks
         * the mutable heads table to replace a receipt after calculation. */
        for(size_t j=0;c->status==BC_OK&&j<yyjson_arr_size(heads);j++) {
            yyjson_val *head=yyjson_arr_get(heads,j),*pin_value=get(head,"revision");
            const char *kind=rw_text(head,"kind");
            if(strcmp(kind,"ReviewDecision")&&strcmp(kind,"InputReviewDecision")&&strcmp(kind,"InputAcceptanceReview"))continue;
            (void)exact_receipt(c,rw_text(head,"namespace"),kind,rw_text(pin_value,"id"),
                rw_text(pin_value,"content_hash"),NULL,NULL,NULL);
        }
        bc_string_free(&raw);bc_json_free(&binding);
    }
    bc_json_free(&capture);return c->status;
}
/* These descriptors come only from the exact native snapshot reader above
 * this boundary. That reader has rechecked current source ACL, DB metadata,
 * original byte hashes and captured at-time authority. No new grant is made. */
static BcStatus admitted_source(Custody *c,yyjson_mut_val *sources,yyjson_val *descriptor,bool *allowed) {
    const char *id=rw_text(descriptor,"artifact_id"),*hash=rw_text(descriptor,"sha256");
    if(c->status!=BC_OK)return c->status;
    if(!bc_api_identifier(id)||strlen(hash)!=64)return fail(c,BC_STORAGE_FAILURE,"REPORT_CAPTURE_SOURCE_PIN");
    if(strcmp(rw_text(descriptor,"redistribution"),"allowed"))*allowed=false;
    for(size_t i=0;i<yyjson_mut_arr_size(sources);i++) {
        yyjson_mut_val *old=yyjson_mut_arr_get(sources,i);
        if(!strcmp(id,yyjson_mut_get_str(yyjson_mut_obj_get(old,"artifact_id"))))
            return !strcmp(hash,yyjson_mut_get_str(yyjson_mut_obj_get(old,"content_hash")))?c->status:
                fail(c,BC_STORAGE_FAILURE,"REPORT_CUSTODY_SOURCE_AMBIGUOUS");
    }
    if(yyjson_mut_arr_size(sources)>=20000)return fail(c,BC_RESOURCE_LIMIT,"REPORT_CUSTODY_SOURCE_LIMIT");
    yyjson_mut_val *source=yyjson_mut_obj(c->doc);
    if(!source||!string(c,source,"artifact_id",id)||!string(c,source,"content_hash",hash)||
        !yyjson_mut_arr_append(sources,source))return fail(c,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");
    return c->status;
}
static BcStatus admitted_receipt_pins(Custody *c,yyjson_val *pins) {
    for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(pins);i++) {
        yyjson_val *ref=yyjson_arr_get(pins,i);const char *ns=rw_text(ref,"namespace"),*kind=rw_text(ref,"kind");
        if(!receipt_family(ns,kind))continue;
        (void)exact_receipt(c,ns,kind,rw_text(ref,"id"),rw_text(ref,"content_hash"),NULL,NULL,NULL);
    }
    return c->status;
}
static BcStatus water_receipts(Custody *c,BcArtifactStore *fs,yyjson_val *snapshot,
                               yyjson_mut_val *sources,bool *allowed) {
    BcJson checks={0};
    if(c->status==BC_OK)c->status=bc_water_cycle_sources_snapshot(c->store,c->schemas,fs,
        rw_text(snapshot,"id"),rw_text(snapshot,"result_hash"),&checks,c->error);
    yyjson_val *capture=get(yyjson_doc_get_root(checks.doc),"capture");
    if(c->status==BC_OK&&yyjson_is_obj(capture)) {
        (void)add_receipt(c,"base","WaterCycleSnapshotCapture",capture,rw_text(capture,"content_hash"));
        (void)admitted_receipt_pins(c,get(capture,"record_pins"));
        yyjson_val *artifacts=get(capture,"source_artifacts");
        for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(artifacts);i++)
            (void)admitted_source(c,sources,yyjson_arr_get(artifacts,i),allowed);
    }
    bc_json_free(&checks);return c->status;
}
static BcStatus average_receipts(Custody *c,BcArtifactStore *fs,yyjson_val *snapshot,
                                 const BcRecordRef *index,yyjson_mut_val *sources,
                                 bool *allowed,BcJson *v2_capture,BcJson *v2_rows) {
    BcJson v2_custody={0};bool v2_found=false;
    if(c->status==BC_OK)c->status=bc_average_v2_store_report_data(c->store,c->schemas,fs,c->project,
        index,NULL,v2_capture,&v2_custody,v2_rows,&v2_found,c->error);
    if(c->status==BC_OK&&v2_found) {
        c->verified_average_v2=true;
        yyjson_val *value=yyjson_doc_get_root(v2_capture->doc),*custody=yyjson_doc_get_root(v2_custody.doc);
        (void)add_receipt(c,"base","AverageReplacementSnapshotCaptureIndexV2",value,rw_text(value,"content_hash"));
        (void)admitted_receipt_pins(c,get(custody,"record_pins"));
        (void)admitted_source(c,sources,get(value,"custody_document"),allowed);
        yyjson_val *pages=get(value,"pages"),*artifacts=get(custody,"source_artifacts");
        for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(pages);i++)
            (void)admitted_source(c,sources,get(yyjson_arr_get(pages,i),"artifact"),allowed);
        for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(artifacts);i++)
            (void)admitted_source(c,sources,yyjson_arr_get(artifacts,i),allowed);
    }
    bc_json_free(&v2_custody);
    if(c->status!=BC_OK||v2_found)return c->status;
    BcJson capture={0},period={0};bool found=false;
    if(c->status==BC_OK)c->status=bc_average_replacement_capture_read(c->store,c->schemas,fs,
        c->project,index,&capture,&found,c->error);
    yyjson_val *value=yyjson_doc_get_root(capture.doc);
    /* This also refuses a recognized period source whose exact index edge or
     * capture is missing. There is no current-head replacement for a receipt. */
    if(c->status==BC_OK)c->status=bc_average_replacement_period_view(c->store->allocator,c->schemas,
        found?value:NULL,snapshot,&period,c->error);
    if(c->status==BC_OK&&found)(void)add_receipt(c,"base","AverageReplacementSnapshotCapture",value,
        rw_text(value,"content_hash"));
    yyjson_val *bindings=get(value,"bindings");
    for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(bindings);i++) {
        yyjson_val *binding=yyjson_arr_get(bindings,i),*proposal=get(binding,"proposal"),
                   *model=get(proposal,"model"),*anchor=get(get(model,"source_context"),"source_anchor");
        const char *kinds[]={"AverageReplacementBinding","AverageReplacementCandidate",
                            "AverageReplacementModelRevision","AverageReplacementSourceAnchor"};
        yyjson_val *records[]={binding,proposal,model,anchor};
        for(size_t j=0;c->status==BC_OK&&j<4;j++)
            (void)exact_receipt(c,"base",kinds[j],rw_text(records[j],"id"),rw_text(records[j],"content_hash"),NULL,NULL,NULL);
    }
    yyjson_val *pins=get(value,"record_pins");
    for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(pins);i++) {
        yyjson_val *ref=yyjson_arr_get(pins,i);const char *ns=rw_text(ref,"namespace"),*kind=rw_text(ref,"kind");
        if(!receipt_family(ns,kind))continue;
        (void)exact_receipt(c,ns,kind,rw_text(ref,"id"),rw_text(ref,"content_hash"),NULL,NULL,NULL);
    }
    yyjson_val *artifacts=get(value,"source_artifacts");
    for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(artifacts);i++) {
        yyjson_val *artifact=yyjson_arr_get(artifacts,i);size_t matches=0;
        for(size_t j=0;j<yyjson_mut_arr_size(sources);j++) {
            yyjson_mut_val *source=yyjson_mut_arr_get(sources,j);
            if(!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(source,"artifact_id")),rw_text(artifact,"artifact_id"))&&
                !strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(source,"content_hash")),rw_text(artifact,"sha256")))matches++;
        }
        if(matches!=1)(void)fail(c,BC_STORAGE_FAILURE,"REPORT_AVERAGE_SOURCE_CUSTODY");
    }
    bc_json_free(&period);bc_json_free(&capture);return c->status;
}
static BcStatus custody_freeze(Custody *c,yyjson_mut_doc *doc,BcJson *out) {
    if(!c->verified_average_v2)return rw_freeze(c->store->allocator,doc,RW_CUSTODY_BYTES,out,c->error);
    *out=(BcJson){0};
    if(!doc)return bc_api_error(c->error,BC_OUT_OF_MEMORY,"REPORT_MEMORY");
    BcAllocator *a=c->store->allocator;
    yyjson_alc alc={a->allocate,a->resize,a->release,a->context};size_t length=0;
    char *raw=yyjson_mut_write_opts(doc,0,&alc,&length,NULL);
    if(!raw)return bc_api_error(c->error,BC_OUT_OF_MEMORY,"REPORT_MEMORY");
    BcJsonLimits limits=bc_json_limits();limits.max_bytes=RW_CUSTODY_BYTES;
    limits.max_nodes=RW_CUSTODY_AVERAGE_V2_NODES;
    BcStatus status=bc_json_parse(a,raw,length,&limits,out,c->error);
    bc_free(a,raw);return status;
}
static BcStatus seal(Custody *c, yyjson_mut_doc *doc, const char *definition, BcJson *out, char hash[65]) {
    BcJson unsealed = {0};
    if (c->status == BC_OK) c->status = custody_freeze(c,doc,&unsealed);
    if (c->status == BC_OK) c->status = bc_canonical_digest_ex(c->store->allocator, BC_CANONICAL_BASE,
        yyjson_doc_get_root(unsealed.doc), "record", RW_CUSTODY_BYTES, hash, c->error);
    if (c->status == BC_OK && !bc_api_put_string(doc, yyjson_mut_doc_get_root(doc), "content_hash", hash))
        (void)fail(c, BC_OUT_OF_MEMORY, "REPORT_CUSTODY_MEMORY");
    if (c->status == BC_OK) c->status = custody_freeze(c,doc,out);
    if (c->status == BC_OK) (void)schema(c, definition, yyjson_doc_get_root(out->doc));
    bc_json_free(&unsealed); return c->status;
}
typedef struct {const char *ns,*kind,*id,*hash;} ReceiptPin;
static int pin_order(const void *left,const void *right) {
    const ReceiptPin *a=left,*b=right;int n=strcmp(a->ns,b->ns);if(n)return n;
    n=strcmp(a->kind,b->kind);if(n)return n;n=strcmp(a->id,b->id);return n?n:strcmp(a->hash,b->hash);
}
static bool pinned(ReceiptPin *pins,size_t count,const char *ns,const char *kind,const char *id,const char *hash) {
    ReceiptPin wanted={ns,kind,id,hash};return count&&bsearch(&wanted,pins,count,sizeof(*pins),pin_order)!=NULL;
}
/* An empty or partial legacy review table is not full custody merely because a
 * newer empty EPD capture happens to exist. Check the exact frozen ordinary
 * reviews and accepted Context subjects, without consulting current heads. */
static BcStatus frozen_receipt_closure(Custody *c,yyjson_val *bundle,bool ext,bool *complete) {
    size_t count=yyjson_mut_arr_size(c->receipts);
    if(count>SIZE_MAX/(2u*sizeof(ReceiptPin)))return fail(c,BC_RESOURCE_LIMIT,"REPORT_CUSTODY_RECEIPT_LIMIT");
    ReceiptPin *pins=count?bc_alloc(c->store->allocator,count*2u*sizeof(*pins)):NULL;size_t used=0;
    if(count&&!pins)return fail(c,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");
    for(size_t i=0;i<count;i++) {
        yyjson_mut_val *item=yyjson_mut_arr_get(c->receipts,i),*revision=yyjson_mut_obj_get(item,"revision");
        pins[used++]=(ReceiptPin){yyjson_mut_get_str(yyjson_mut_obj_get(item,"namespace")),yyjson_mut_get_str(yyjson_mut_obj_get(item,"kind")),
            yyjson_mut_get_str(yyjson_mut_obj_get(revision,"id")),yyjson_mut_get_str(yyjson_mut_obj_get(revision,"content_hash"))};
        if(!strcmp(pins[used-1].kind,"InputAcceptanceReview")) {
            yyjson_mut_val *record=yyjson_mut_obj_get(item,"record"),*subject=yyjson_mut_obj_get(record,"subject"),*pin=yyjson_mut_obj_get(subject,"revision");
            if(yyjson_mut_equals_str(yyjson_mut_obj_get(record,"decision"),"accepted"))
                pins[used++]=(ReceiptPin){yyjson_mut_get_str(yyjson_mut_obj_get(subject,"namespace")),yyjson_mut_get_str(yyjson_mut_obj_get(subject,"definition")),
                    yyjson_mut_get_str(yyjson_mut_obj_get(pin,"id")),yyjson_mut_get_str(yyjson_mut_obj_get(pin,"content_hash"))};
        }
    }
    for(size_t i=0;i<used;i++)if(!pins[i].ns||!pins[i].kind||!pins[i].id||!pins[i].hash){bc_free(c->store->allocator,pins);return fail(c,BC_STORAGE_FAILURE,"REPORT_CUSTODY_REVIEW_SUBJECT");}
    if(used)qsort(pins,used,sizeof(*pins),pin_order);
    yyjson_val *base=ext?get(bundle,"base_bundle"):bundle,*reviews=get(base,"review_decisions");
    for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(reviews);i++) {
        yyjson_val *review=yyjson_arr_get(reviews,i);char hash[65];
        c->status=bc_canonical_digest_ex(c->store->allocator,BC_CANONICAL_BASE,review,"record",RW_CUSTODY_BYTES,hash,c->error);
        if(c->status==BC_OK&&!pinned(pins,used,"base","ReviewDecision",rw_text(review,"id"),hash))*complete=false;
    }
    if(ext) {
        reviews=get(bundle,"review_decisions");
        for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(reviews);i++) {
            yyjson_val *review=yyjson_arr_get(reviews,i);char hash[65];
            c->status=bc_canonical_digest_ex(c->store->allocator,BC_CANONICAL_WHOLE_LIFE,review,"record",RW_CUSTODY_BYTES,hash,c->error);
            if(c->status==BC_OK&&!pinned(pins,used,"whole_life","InputReviewDecision",rw_text(review,"id"),hash))*complete=false;
        }
        yyjson_val *resources=get(bundle,"resource_revisions");
        for(size_t i=0;c->status==BC_OK&&i<yyjson_arr_size(resources);i++) {
            yyjson_val *resource=yyjson_arr_get(resources,i);if(strcmp(rw_text(resource,"resource_type"),"project_context"))continue;
            yyjson_val *contexts=get(get(resource,"payload"),"contexts");
            for(size_t j=0;c->status==BC_OK&&j<yyjson_arr_size(contexts);j++) {
                yyjson_val *context=yyjson_arr_get(contexts,j);
                if(!strcmp(rw_text(context,"review_state"),"accepted")) {
                    char hash[65];c->status=bc_canonical_digest_ex(c->store->allocator,BC_CANONICAL_WHOLE_LIFE,context,"record",RW_CUSTODY_BYTES,hash,c->error);
                    if(c->status==BC_OK&&!pinned(pins,used,"whole_life","ProjectContext",rw_text(context,"id"),hash))*complete=false;
                }
            }
        }
    }
    bc_free(c->store->allocator,pins);return c->status;
}

void rw_custody_free(RwCustody *value) {
    if (value) { bc_json_free(&value->document); bc_json_free(&value->export_view); bc_string_free(&value->export_bytes); bc_json_free(&value->average_v2_capture); bc_json_free(&value->average_v2_rows); *value = (RwCustody){0}; }
}

BcStatus rw_custody_prepare(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *project,
                            yyjson_val *snapshot, const char *snapshot_sha, yyjson_val *request,
                            RwCustody *out, BcError *error) {
    if (!out) return bc_api_error(error, BC_INVALID_INPUT, "REPORT_CUSTODY_ARGUMENT");
    *out = (RwCustody){0};
    if (!s || !schemas || !fs || !bc_api_identifier(project) || !bc_api_identifier(rw_text(snapshot, "id")) ||
        !snapshot_sha || strlen(snapshot_sha) != 64)
        return bc_api_error(error, BC_INVALID_INPUT, "REPORT_CUSTODY_ARGUMENT");
    Custody c = {.store=s,.schemas=schemas,.project=project,.status=BC_OK,.error=error};
    const char *snapshot_id = rw_text(snapshot, "id"); char authorized[37] = {0};
    c.status = bc_calculation_snapshot_access(s, snapshot_id, authorized, error);
    if (c.status == BC_OK && strcmp(project, authorized)) (void)fail(&c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_SCOPE");
    PGresult *rows = NULL;
    if (c.status == BC_OK) c.status = bc_api_db_query(s,
        "SELECT c.job_id::text,c.input_hash,c.result_hash,c.namespace,c.artifact_sha256,c.artifact_length::text,j.payload "
        "FROM carbon.calculation_snapshots c JOIN carbon.jobs j ON(j.workspace_id,j.project_id,j.id)=(c.workspace_id,c.project_id,c.job_id) "
        "WHERE c.workspace_id=$1::uuid AND c.project_id=$2::uuid AND c.snapshot_id=$3::uuid LIMIT 2", 3,
        (const char *[]){s->workspace,project,snapshot_id}, &rows,error);
    if (c.status == BC_OK && PQntuples(rows) != 1) (void)fail(&c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_SNAPSHOT_MISSING");
    char job_id[37] = {0}, job_sha[65] = {0}; bool ext = false, complete = false, all_allowed = true;
    BcJson payload = {0}, index = {0}, capture = {0}, v2_capture = {0}, v2_rows = {0};
    if (c.status == BC_OK) {
        ext = !strcmp(PQgetvalue(rows,0,3),"whole_life_inputs_0_3");
        if ((!ext && strcmp(PQgetvalue(rows,0,3),"base")) || strcmp(PQgetvalue(rows,0,4),snapshot_sha) ||
            strcmp(PQgetvalue(rows,0,1),rw_text(get(snapshot,"input_bundle"),"input_hash")) ||
            strcmp(PQgetvalue(rows,0,2),rw_text(snapshot,"result_hash")) ||
            strcmp(PQgetvalue(rows,0,0),rw_text(get(snapshot,"publication_guard"),"job_id")))
            (void)fail(&c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_SNAPSHOT_BINDING");
        (void)snprintf(job_id,sizeof(job_id),"%s",PQgetvalue(rows,0,0));
    }
    BcArtifact snapshot_artifact = {0}; int fd = -1;
    if (c.status == BC_OK) {
        (void)snprintf(snapshot_artifact.sha256,sizeof(snapshot_artifact.sha256),"%s",snapshot_sha);
        snapshot_artifact.byte_length = strtoull(PQgetvalue(rows,0,5),NULL,10);
        c.status = bc_artifact_open_verified(fs,&snapshot_artifact,&fd,error);
    }
    if (fd >= 0) (void)close(fd);
    if (c.status == BC_OK) {
        size_t length = 0; unsigned char *raw = PQunescapeBytea((const unsigned char *)PQgetvalue(rows,0,6),&length);
        if (!raw || !length || length > 1024u*1024u) (void)fail(&c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_JOB_PAYLOAD");
        if (c.status == BC_OK) c.status = bc_sha256(raw,length,job_sha,error);
        if (c.status == BC_OK) c.status = bc_calculation_private_parse(s->allocator,(const char *)raw,length,&payload,error);
        PQfreemem(raw);
    }
    PQclear(rows); rows = NULL;
    yyjson_val *meta = get(yyjson_doc_get_root(payload.doc),"metadata");
    if (c.status == BC_OK && ((get(meta,"job_id")&&strcmp(rw_text(meta,"job_id"),job_id)) || (get(meta,"snapshot_id")&&strcmp(rw_text(meta,"snapshot_id"),snapshot_id)) ||
        (get(meta,"created_at")&&strcmp(rw_text(meta,"created_at"),rw_text(snapshot,"created_at"))) || (get(meta,"created_by")&&strcmp(rw_text(meta,"created_by"),rw_text(snapshot,"created_by")))))
        (void)fail(&c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_JOB_BINDING");
    const char *ns = ext ? "whole_life" : "base", *kind = ext ? "ExtendedCalculationSnapshotIndex" : "CalculationSnapshotIndex";
    if (c.status == BC_OK) c.status = bc_api_db_query(s,
        "SELECT raw_bytes,content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND namespace=$3 AND kind=$4 AND id=$5::uuid LIMIT 2",5,(const char *[]){s->workspace,project,ns,kind,snapshot_id},&rows,error);
    if (c.status == BC_OK && PQntuples(rows) != 1) (void)fail(&c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_INDEX_MISSING");
    if (c.status == BC_OK) c.status = bc_api_bytea_json(rows,0,0,&index,error);
    char index_hash[65] = {0}; yyjson_val *index_value = yyjson_doc_get_root(index.doc);
    if (c.status == BC_OK) c.status = bc_canonical_digest_ex(s->allocator,ext?BC_CANONICAL_WHOLE_LIFE:BC_CANONICAL_BASE,index_value,"record",RW_CUSTODY_BYTES,index_hash,error);
    if (c.status == BC_OK && (strcmp(index_hash,PQgetvalue(rows,0,1)) || strcmp(index_hash,rw_text(index_value,"content_hash")) ||
        strcmp(rw_text(index_value,"job_id"),job_id) || strcmp(rw_text(index_value,"result_hash"),rw_text(snapshot,"result_hash")) ||
        strcmp(rw_text(index_value,"input_hash"),rw_text(get(snapshot,"input_bundle"),"input_hash")) ||
        strcmp(rw_text(get(index_value,"artifact"),"sha256"),snapshot_sha)))
        (void)fail(&c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_INDEX_BINDING");
    PQclear(rows); rows = NULL;
    BcRecordRef index_ref = {ns,kind,snapshot_id,index_hash,"record"}; bool found = false;
    if (c.status == BC_OK) c.status = bc_epd_source_capture_read(s,schemas,fs,project,&index_ref,&capture,&found,error);
    yyjson_val *capture_value = yyjson_doc_get_root(capture.doc), *capture_pin = get(meta,"epd_source_capture");
    if (c.status == BC_OK && (capture_pin || found) && (!capture_pin || !found ||
        strcmp(rw_text(capture_pin,"id"),rw_text(capture_value,"id")) || strcmp(rw_text(capture_pin,"content_hash"),rw_text(capture_value,"content_hash")) ||
        strcmp(rw_text(capture_pin,"id"),job_id)))
        (void)fail(&c, BC_STORAGE_FAILURE, "REPORT_CUSTODY_CAPTURE_BINDING");
    complete = capture_pin && found && get(meta,"job_id") && get(meta,"snapshot_id") && get(meta,"created_at") && get(meta,"created_by");
    c.doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = c.doc ? yyjson_mut_obj(c.doc) : NULL, *sources = c.doc ? yyjson_mut_arr(c.doc) : NULL;
    c.receipts = c.doc ? yyjson_mut_arr(c.doc) : NULL;
    if (c.doc) yyjson_mut_doc_set_root(c.doc,root);
    if ((!root || !sources || !c.receipts) && c.status == BC_OK) (void)fail(&c,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");
    if (c.status == BC_OK) c.status = bc_api_db_query(s,
        "SELECT subject_namespace,subject_kind,subject_id::text,review_namespace,review_kind,review_id::text,review_hash "
        "FROM carbon.calculation_job_reviews WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND job_id=$3::uuid "
        "ORDER BY review_namespace COLLATE \"C\",review_kind COLLATE \"C\",review_id LIMIT 40001",3,
        (const char *[]){s->workspace,project,job_id},&rows,error);
    if (c.status == BC_OK && PQntuples(rows)>40000) (void)fail(&c,BC_RESOURCE_LIMIT,"REPORT_CUSTODY_RECEIPT_LIMIT");
    for (int i=0;c.status==BC_OK && i<PQntuples(rows);i++)
        (void)exact_receipt(&c,PQgetvalue(rows,i,3),PQgetvalue(rows,i,4),PQgetvalue(rows,i,5),PQgetvalue(rows,i,6),
                            PQgetvalue(rows,i,0),PQgetvalue(rows,i,1),PQgetvalue(rows,i,2));
    PQclear(rows); rows=NULL;
    if (c.status==BC_OK && found) (void)add_receipt(&c,"base","EpdSourceCapture",capture_value,rw_text(capture_value,"content_hash"));
    yyjson_val *facts = get(capture_value,"facts");
    for (size_t i=0;c.status==BC_OK && i<yyjson_arr_size(facts);i++) {
        yyjson_val *fact=yyjson_arr_get(facts,i);
        const char *names[]={"source_set","review","programme_status"}, *kinds[]={"EpdSourceSet","EpdSourceSetReview","EpdProgrammeStatus"};
        for (size_t j=0;c.status==BC_OK && j<3;j++) {
            yyjson_val *value=get(fact,names[j]); if (!yyjson_is_obj(value)) continue;
            (void)add_receipt(&c,"base",kinds[j],value,rw_text(value,"content_hash"));
            yyjson_val *refs=get(value,"evidence_review_refs");
            for (size_t k=0;c.status==BC_OK && k<yyjson_arr_size(refs);k++) {
                yyjson_val *p=yyjson_arr_get(refs,k);
                (void)exact_receipt(&c,"base","ReviewDecision",rw_text(p,"id"),rw_text(p,"content_hash"),NULL,NULL,NULL);
            }
        }
    }
    BcJson operational_view={0};
    if(c.status==BC_OK&&ext)c.status=bc_operational_sources_snapshot(s,schemas,fs,snapshot_id,&operational_view,error);
    yyjson_val *operational_capture=get(yyjson_doc_get_root(operational_view.doc),"capture");
    if(c.status==BC_OK&&yyjson_is_obj(operational_capture)) {
        (void)add_receipt(&c,"base","OperationalEnergySnapshotCapture",operational_capture,rw_text(operational_capture,"content_hash"));
        yyjson_val *pins=get(operational_capture,"record_pins");
        for(size_t i=0;c.status==BC_OK&&i<yyjson_arr_size(pins);i++) {
            yyjson_val *item=yyjson_arr_get(pins,i),*revision=get(item,"revision");
            const char *definition=rw_text(item,"definition");
            if(strcmp(definition,"ReviewDecision")&&strcmp(definition,"InputReviewDecision")&&strcmp(definition,"InputAcceptanceReview"))continue;
            (void)exact_receipt(&c,rw_text(item,"namespace"),definition,rw_text(revision,"id"),
                                rw_text(revision,"content_hash"),NULL,NULL,NULL);
        }
    }
    bc_json_free(&operational_view);
    BcJson pv_numeric_view={0};
    if(c.status==BC_OK&&ext)c.status=bc_pv_numeric_sources_snapshot(s,schemas,fs,snapshot_id,&pv_numeric_view,error);
    yyjson_val *pv_numeric_capture=get(yyjson_doc_get_root(pv_numeric_view.doc),"capture");
    if(c.status==BC_OK&&yyjson_is_obj(pv_numeric_capture)) {
        (void)add_receipt(&c,"base","PvNumericSnapshotCapture",pv_numeric_capture,rw_text(pv_numeric_capture,"content_hash"));
        yyjson_val *pins=get(pv_numeric_capture,"record_pins");
        for(size_t i=0;c.status==BC_OK&&i<yyjson_arr_size(pins);i++) {
            yyjson_val *item=yyjson_arr_get(pins,i),*revision=get(item,"revision");
            const char *definition=rw_text(item,"definition");
            if(strcmp(definition,"ReviewDecision")&&strcmp(definition,"InputReviewDecision")&&strcmp(definition,"InputAcceptanceReview"))continue;
            (void)exact_receipt(&c,rw_text(item,"namespace"),definition,rw_text(revision,"id"),
                                rw_text(revision,"content_hash"),NULL,NULL,NULL);
        }
    }
    bc_json_free(&pv_numeric_view);
    if(c.status==BC_OK)(void)declared_receipts(&c,fs,snapshot,index_value);
    if (c.status==BC_OK) c.status=rw_source_files(s,fs,snapshot_id,error);
    if (c.status==BC_OK) c.status=bc_api_db_query(s,
        "SELECT x.artifact_id::text,x.sha256,a.redistribution FROM carbon.calculation_job_sources x JOIN carbon.artifacts a "
        "ON(a.workspace_id,a.project_id,a.id,a.sha256)=(x.workspace_id,x.project_id,x.artifact_id,x.sha256) "
        "WHERE x.workspace_id=$1::uuid AND x.project_id=$2::uuid AND x.job_id=$3::uuid ORDER BY x.artifact_id LIMIT 20001",3,
        (const char *[]){s->workspace,project,job_id},&rows,error);
    if (c.status==BC_OK && PQntuples(rows)>20000) (void)fail(&c,BC_RESOURCE_LIMIT,"REPORT_CUSTODY_SOURCE_LIMIT");
    for (int i=0;c.status==BC_OK && i<PQntuples(rows);i++) {
        yyjson_mut_val *source=yyjson_mut_obj(c.doc);
        bool ok=source && string(&c,source,"artifact_id",PQgetvalue(rows,i,0)) && string(&c,source,"content_hash",PQgetvalue(rows,i,1)) && yyjson_mut_arr_append(sources,source);
        if (!ok && c.status==BC_OK) (void)fail(&c,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");
        if (strcmp(PQgetvalue(rows,i,2),"allowed")) all_allowed=false;
    }
    PQclear(rows);rows=NULL;
    yyjson_val *bundle=get(snapshot,"input_bundle"),*base=get(bundle,"base_bundle")?get(bundle,"base_bundle"):bundle;
    yyjson_val *frozen_sources=get(base,"source_artifacts");
    for(size_t i=0;i<yyjson_arr_size(frozen_sources);i++)
        if(strcmp(rw_text(yyjson_arr_get(frozen_sources,i),"redistribution"),"allowed"))all_allowed=false;
    /* The reused BASE result has its own historical approval capture. Keep
       those receipts as well; a fresh EXT approval is not a replacement for
       the authority of the BASE contribution frozen inside this snapshot. */
    if(c.status==BC_OK&&ext) {
        yyjson_val *ancestor=get(bundle,"base_calculation_snapshot"),*ancestor_pin=get(snapshot,"base_result_ref");
        if(!yyjson_is_obj(ancestor))complete=false;
        else {
            if(strcmp(rw_text(ancestor,"id"),rw_text(ancestor_pin,"id"))||strcmp(rw_text(ancestor,"result_hash"),rw_text(ancestor_pin,"result_hash")))
                (void)fail(&c,BC_STORAGE_FAILURE,"REPORT_CUSTODY_BASE_BINDING");
            if(c.status==BC_OK)c.status=bc_api_db_query(s,
                "SELECT artifact_sha256,result_hash FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
                "AND snapshot_id=$3::uuid AND namespace='base' LIMIT 2",3,(const char *[]){s->workspace,project,rw_text(ancestor,"id")},&rows,error);
            char ancestor_sha[65]={0};bool recorded=c.status==BC_OK&&PQntuples(rows)==1;
            if(c.status==BC_OK&&PQntuples(rows)>1)(void)fail(&c,BC_STORAGE_FAILURE,"REPORT_CUSTODY_BASE_BINDING");
            if(recorded) {
                (void)snprintf(ancestor_sha,sizeof(ancestor_sha),"%s",PQgetvalue(rows,0,0));
                if(strcmp(PQgetvalue(rows,0,1),rw_text(ancestor,"result_hash")))(void)fail(&c,BC_STORAGE_FAILURE,"REPORT_CUSTODY_BASE_BINDING");
            }else if(complete)(void)fail(&c,BC_STORAGE_FAILURE,"REPORT_CUSTODY_BASE_MISSING");
            else complete=false;
            PQclear(rows);rows=NULL;RwCustody inherited={0};
            if(c.status==BC_OK&&recorded)c.status=rw_custody_prepare(s,schemas,fs,project,ancestor,ancestor_sha,request,&inherited,error);
            if(c.status==BC_OK&&recorded) {
                inherit_capacity(&c,&inherited);
                yyjson_val *inherited_doc=yyjson_doc_get_root(inherited.document.doc),*items=get(inherited_doc,"receipts"),*source_pins=get(inherited_doc,"source_pins");
                complete=complete&&!strcmp(rw_text(inherited_doc,"capture_state"),"exact");all_allowed=all_allowed&&inherited.disclose_records;
                for(size_t i=0;c.status==BC_OK&&i<yyjson_arr_size(items);i++) {
                    yyjson_val *item=yyjson_arr_get(items,i);
                    (void)add_receipt(&c,rw_text(item,"namespace"),rw_text(item,"kind"),get(item,"record"),rw_text(get(item,"revision"),"content_hash"));
                }
                for(size_t i=0;c.status==BC_OK&&i<yyjson_arr_size(source_pins);i++) {
                    yyjson_val *source=yyjson_arr_get(source_pins,i);bool duplicate=false;
                    for(size_t j=0;j<yyjson_mut_arr_size(sources);j++) {
                        yyjson_mut_val *old=yyjson_mut_arr_get(sources,j);
                        if(!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(old,"artifact_id")),rw_text(source,"artifact_id"))) {
                            duplicate=true;
                            if(strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(old,"content_hash")),rw_text(source,"content_hash")))
                                (void)fail(&c,BC_STORAGE_FAILURE,"REPORT_CUSTODY_SOURCE_AMBIGUOUS");
                        }
                    }
                    if(!duplicate&&c.status==BC_OK) {
                        if(yyjson_mut_arr_size(sources)>=20000)(void)fail(&c,BC_RESOURCE_LIMIT,"REPORT_CUSTODY_SOURCE_LIMIT");
                        else if(!yyjson_mut_arr_append(sources,yyjson_val_mut_copy(c.doc,source)))(void)fail(&c,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");
                    }
                }
            }
            rw_custody_free(&inherited);
        }
    }
    if(c.status==BC_OK&&ext)(void)water_receipts(&c,fs,snapshot,sources,&all_allowed);
    if(c.status==BC_OK)(void)average_receipts(&c,fs,snapshot,&index_ref,sources,&all_allowed,&v2_capture,&v2_rows);
    if(c.status==BC_OK)(void)frozen_receipt_closure(&c,bundle,ext,&complete);
    yyjson_mut_val *snapshot_pin=c.status==BC_OK?yyjson_mut_obj(c.doc):NULL,*owner=c.status==BC_OK?yyjson_mut_obj(c.doc):NULL,*owner_pin=pin(&c,snapshot_id,index_hash);
    if ((!snapshot_pin || !owner || !owner_pin) && c.status==BC_OK) (void)fail(&c,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");
    if (c.status==BC_OK) {
        (void)string(&c,root,"format","snapshot-approval-custody-v1"); (void)string(&c,root,"id",snapshot_id);
        (void)string(&c,root,"workspace_id",s->workspace); (void)string(&c,root,"project_id",project);
        (void)copy(&c,root,"created_at",get(snapshot,"created_at")); (void)copy(&c,root,"created_by",get(snapshot,"created_by"));
        (void)string(&c,root,"authority_scope","captured_at_calculation"); (void)string(&c,root,"capture_state",complete?"exact":"legacy_unavailable");
        (void)string(&c,snapshot_pin,"namespace",ext?"whole_life_inputs_0_3":"base"); (void)string(&c,snapshot_pin,"id",snapshot_id);
        (void)copy(&c,snapshot_pin,"input_hash",get(get(snapshot,"input_bundle"),"input_hash")); (void)copy(&c,snapshot_pin,"result_hash",get(snapshot,"result_hash"));
        (void)string(&c,snapshot_pin,"artifact_sha256",snapshot_sha); (void)string(&c,snapshot_pin,"calculation_job_id",job_id); (void)string(&c,snapshot_pin,"job_payload_sha256",job_sha);
        (void)string(&c,owner,"namespace",ns); (void)string(&c,owner,"kind",kind);
        if (!yyjson_mut_obj_add_val(c.doc,owner,"revision",owner_pin) || !yyjson_mut_obj_add_val(c.doc,snapshot_pin,"index",owner) ||
            !yyjson_mut_obj_add_val(c.doc,root,"snapshot",snapshot_pin) || !yyjson_mut_obj_add_val(c.doc,root,"receipts",c.receipts) || !yyjson_mut_obj_add_val(c.doc,root,"source_pins",sources))
            (void)fail(&c,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");
    }
    RwCustody result={.average_v2_capture=v2_capture,.average_v2_rows=v2_rows};
    if(c.status==BC_OK)(void)capacity_profile(&c,root);
    if (c.status==BC_OK) (void)seal(&c,c.doc,"Document",&result.document,result.document_hash);
    yyjson_mut_doc *view=c.status==BC_OK?yyjson_doc_mut_copy(result.document.doc,NULL):NULL;
    if (!view && c.status==BC_OK) (void)fail(&c,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");
    bool disclose=all_allowed && !strcmp(rw_text(request,"source_distribution"),"allowed_sources_only");
    if (c.status==BC_OK) {
        yyjson_mut_val *v=yyjson_mut_doc_get_root(view),*list=yyjson_mut_arr(view),*limitations=yyjson_mut_arr(view),*doc_ref=yyjson_mut_obj(view);
        yyjson_mut_obj_remove_key(v,"content_hash"); yyjson_mut_obj_remove_key(v,"format"); yyjson_mut_obj_remove_key(v,"receipts");
        bool ok=list&&limitations&&doc_ref&&bc_api_put_string(view,v,"format","report-approval-custody-export-v1")&&
            bc_api_put_string(view,doc_ref,"id",snapshot_id)&&bc_api_put_string(view,doc_ref,"content_hash",result.document_hash)&&
            yyjson_mut_obj_add_val(view,v,"document_revision",doc_ref)&&bc_api_put_string(view,v,"source_distribution",rw_text(request,"source_distribution"))&&
            yyjson_mut_obj_add_bool(view,v,"complete_captured_records",complete&&disclose)&&yyjson_mut_obj_add_val(view,v,"receipts",list)&&yyjson_mut_obj_add_val(view,v,"limitations",limitations);
        yyjson_val *receipt_values=get(yyjson_doc_get_root(result.document.doc),"receipts");
        for (size_t i=0;ok&&i<yyjson_arr_size(receipt_values);i++) {
            yyjson_mut_val *receipt=yyjson_val_mut_copy(view,yyjson_arr_get(receipt_values,i));
            if (!disclose) {
                ok=ok&&receipt&&yyjson_mut_obj_put(receipt,yyjson_mut_str(view,"record"),yyjson_mut_null(view))&&
                    yyjson_mut_obj_put(receipt,yyjson_mut_str(view,"disclosure"),yyjson_mut_str(view,"reference_only"));
            }
            ok=ok&&receipt&&yyjson_mut_arr_append(list,receipt);
        }
        if (!disclose) ok=ok&&yyjson_mut_arr_add_strcpy(view,limitations,"Exact captured receipt records are omitted by source distribution/redistribution policy; pins are preserved and full custody is not claimed.");
        if (!complete) ok=ok&&yyjson_mut_arr_add_strcpy(view,limitations,"Legacy snapshot has no exact captured approval/source-set chain. Missing receipts are unavailable and are never resolved from current heads.");
        if (!ok) (void)fail(&c,BC_OUT_OF_MEMORY,"REPORT_CUSTODY_MEMORY");
    }
    if (c.status==BC_OK) (void)seal(&c,view,"Export",&result.export_view,result.export_hash);
    if (c.status==BC_OK) c.status=bc_canonical_encode_ex(s->allocator,BC_CANONICAL_JSON,yyjson_doc_get_root(result.export_view.doc),"",RW_CUSTODY_BYTES,&result.export_bytes,error);
    result.complete=complete&&disclose;
    result.disclose_records=disclose;
    bc_json_free(&payload);bc_json_free(&index);bc_json_free(&capture);bc_free(s->allocator,c.receipt_index);yyjson_mut_doc_free(c.doc);yyjson_mut_doc_free(view);
    if (c.status==BC_OK) *out=result; else rw_custody_free(&result);
    return c.status;
}

BcStatus rw_custody_publish(BcStore *s, BcSchemaRegistry *schemas, BcArtifactStore *fs, const char *project,
                            yyjson_val *snapshot, const char *snapshot_sha, yyjson_val *request,
                            const RwCustody *prepared, const BcRecordRef *report_index,
                            const char *artifact_id, const BcArtifact *artifact, BcError *error) {
    if (!prepared || !report_index || !artifact || !bc_api_identifier(artifact_id)) return bc_api_error(error,BC_INVALID_INPUT,"REPORT_CUSTODY_ARGUMENT");
    RwCustody checked={0}; BcStatus status=rw_custody_prepare(s,schemas,fs,project,snapshot,snapshot_sha,request,&checked,error);
    if (status==BC_OK && (strcmp(prepared->document_hash,checked.document_hash)||strcmp(prepared->export_hash,checked.export_hash)||
        prepared->export_bytes.len!=checked.export_bytes.len||memcmp(prepared->export_bytes.data,checked.export_bytes.data,checked.export_bytes.len)))
        status=bc_api_error(error,BC_CONFLICT,"REPORT_CUSTODY_CHANGED");
    char bytes_sha[65]={0};
    if (status==BC_OK) status=bc_sha256(prepared->export_bytes.data,prepared->export_bytes.len,bytes_sha,error);
    if (status==BC_OK && (strcmp(bytes_sha,artifact->sha256)||artifact->byte_length!=prepared->export_bytes.len)) status=bc_api_error(error,BC_STORAGE_FAILURE,"REPORT_CUSTODY_ARTIFACT_BINDING");
    BcString raw={0};yyjson_val *document=yyjson_doc_get_root(prepared->document.doc);
    if (status==BC_OK) status=bc_canonical_encode_ex(s->allocator,BC_CANONICAL_JSON,document,"",RW_CUSTODY_BYTES,&raw,error);
    BcRecordRef ref={"base","SnapshotApprovalCustody",rw_text(document,"id"),prepared->document_hash,"record"};
    BcJsonLimits limits=bc_calculation_private_json_limits();limits.max_bytes=RW_CUSTODY_BYTES;
    if (status==BC_OK) status=bc_store_record_put_ex(s,project,&ref,(BcStringView){raw.data,raw.len},&limits,RW_CUSTODY_BYTES,error);
    if (status==BC_OK) status=bc_store_link(s,project,report_index,"approval_custody",&ref,error);
    yyjson_val *owner=get(get(document,"snapshot"),"index"),*owner_pin=get(owner,"revision");
    BcRecordRef snapshot_index={rw_text(owner,"namespace"),rw_text(owner,"kind"),rw_text(owner_pin,"id"),rw_text(owner_pin,"content_hash"),"record"};
    if (status==BC_OK) status=bc_store_link(s,project,&ref,"captured_snapshot",&snapshot_index,error);
    yyjson_val *receipts=get(document,"receipts");
    for (size_t i=0;status==BC_OK&&i<yyjson_arr_size(receipts);i++) {
        yyjson_val *receipt=yyjson_arr_get(receipts,i),*revision=get(receipt,"revision");
        BcRecordRef target={rw_text(receipt,"namespace"),rw_text(receipt,"kind"),rw_text(revision,"id"),rw_text(revision,"content_hash"),"record"};
        status=bc_store_link(s,project,&ref,"captured_receipt",&target,error);
    }
    char length[32];(void)snprintf(length,sizeof(length),"%llu",(unsigned long long)artifact->byte_length);PGresult *row=NULL;
    if (status==BC_OK) status=bc_api_db_query(s,
        "INSERT INTO carbon.artifacts(workspace_id,project_id,id,sha256,byte_length,media_type,visibility,redistribution,parent_namespace,parent_kind,parent_id) "
        "VALUES($1::uuid,$2::uuid,$3::uuid,$4,$5::bigint,$6,'workspace_members','reference_only','base','ReportPublicationIndex',$7::uuid) RETURNING id",7,
        (const char *[]){s->workspace,project,artifact_id,artifact->sha256,length,RW_CUSTODY_MEDIA,report_index->id},&row,error);
    PQclear(row);bc_string_free(&raw);rw_custody_free(&checked);return status;
}

static bool unsigned_value(yyjson_val *value,uint64_t *out) {
    BcStringView text=bc_json_number(value);uint64_t number=0;
    if(!text.data||!text.len||text.len>20)return false;
    for(size_t i=0;i<text.len;i++) {
        if(text.data[i]<'0'||text.data[i]>'9')return false;
        unsigned digit=(unsigned)(text.data[i]-'0');
        if(number>(UINT64_MAX-digit)/10u)return false;
        number=number*10u+digit;
    }
    *out=number;return true;
}

BcStatus rw_custody_artifact_access(BcStore *s,BcArtifactStore *fs,const char *artifact_id,BcError *e) {
    if(!s||!bc_api_identifier(artifact_id))return bc_api_error(e,BC_INVALID_INPUT,"ARTIFACT_NOT_FOUND");
    if(!fs)return bc_api_error(e,BC_CAPABILITY_UNAVAILABLE,"ARTIFACT_STORE_UNAVAILABLE");
    PGresult *rows=NULL;BcStatus st=bc_api_db_query(s,
        "SELECT a.parent_id::text,a.project_id::text,a.sha256,a.byte_length::text,r.raw_bytes,r.content_hash "
        "FROM carbon.artifacts a JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id)="
        "(a.workspace_id,a.project_id,a.parent_namespace,a.parent_kind,a.parent_id) WHERE a.workspace_id=$1::uuid "
        "AND a.id=$2::uuid AND a.parent_namespace='base' AND a.parent_kind='ReportPublicationIndex' AND a.media_type=$3 LIMIT 2",3,
        (const char *[]){s->workspace,artifact_id,RW_CUSTODY_MEDIA},&rows,e);
    if(st==BC_OK&&PQntuples(rows)!=1)st=bc_api_error(e,BC_INVALID_INPUT,"ARTIFACT_NOT_FOUND");
    BcJson index={0},document={0};BcSchemaRegistry *schemas=NULL;char project[37]={0};BcArtifact export_artifact={0};
    if(st==BC_OK)st=bc_api_report_access(s,PQgetvalue(rows,0,0),project,e);
    if(st==BC_OK&&strcmp(project,PQgetvalue(rows,0,1)))st=bc_api_error(e,BC_STORAGE_FAILURE,"REPORT_CUSTODY_SCOPE");
    if(st==BC_OK)st=bc_api_bytea_json(rows,0,4,&index,e);
    yyjson_val *v=yyjson_doc_get_root(index.doc),*descriptor=get(v,"approval_custody_artifact");char hash[65]={0};
    if(st==BC_OK)st=bc_canonical_digest(s->allocator,BC_CANONICAL_BASE,v,"record",hash,e);
    if(st==BC_OK&&(strcmp(hash,PQgetvalue(rows,0,5))||strcmp(hash,rw_text(v,"content_hash"))||strcmp(rw_text(v,"id"),PQgetvalue(rows,0,0))))
        st=bc_api_error(e,BC_STORAGE_FAILURE,"REPORT_CUSTODY_INDEX_BINDING");
    if(st==BC_OK)st=bc_schema_registry_create(s->allocator,&schemas,e);
    if(st==BC_OK)st=bc_schema_validate(schemas,"export_rt","ArtifactRef",descriptor,e);
    uint64_t length=0;
    if(st==BC_OK&&(!unsigned_value(get(descriptor,"byte_length"),&length)||length!=(uint64_t)strtoull(PQgetvalue(rows,0,3),NULL,10)||
        strcmp(rw_text(descriptor,"artifact_id"),artifact_id)||strcmp(rw_text(descriptor,"sha256"),PQgetvalue(rows,0,2))))
        st=bc_api_error(e,BC_STORAGE_FAILURE,"REPORT_CUSTODY_ARTIFACT_BINDING");
    if(st==BC_OK) {
        (void)snprintf(export_artifact.sha256,sizeof(export_artifact.sha256),"%s",PQgetvalue(rows,0,2));
        export_artifact.byte_length=length;
    }
    yyjson_val *doc_pin=get(descriptor,"document_revision");BcString raw={0};
    BcRecordRef doc_ref={"base","SnapshotApprovalCustody",rw_text(doc_pin,"id"),rw_text(doc_pin,"content_hash"),"record"};
    if(st==BC_OK&&strcmp(doc_ref.id,rw_text(v,"snapshot_id")))st=bc_api_error(e,BC_STORAGE_FAILURE,"REPORT_CUSTODY_SNAPSHOT_BINDING");
    if(st==BC_OK)st=bc_store_record_get(s,project,&doc_ref,&raw,e);
    if(st==BC_OK&&raw.len>RW_CUSTODY_BYTES)st=bc_api_error(e,BC_RESOURCE_LIMIT,"REPORT_CUSTODY_DOCUMENT_LIMIT");
    if(st==BC_OK)st=bc_calculation_private_parse(s->allocator,raw.data,raw.len,&document,e);
    yyjson_val *doc=yyjson_doc_get_root(document.doc),*snapshot=get(doc,"snapshot");
    if(st==BC_OK)st=bc_schema_validate_ex(schemas,"export_rt","Document",doc,BC_CALCULATION_PRIVATE_SCHEMA_STEPS,e);
    if(st==BC_OK)st=bc_canonical_digest_ex(s->allocator,BC_CANONICAL_BASE,doc,"record",RW_CUSTODY_BYTES,hash,e);
    if(st==BC_OK&&(strcmp(hash,doc_ref.hash)||strcmp(hash,rw_text(doc,"content_hash"))||strcmp(rw_text(doc,"id"),doc_ref.id)||
        strcmp(rw_text(doc,"workspace_id"),s->workspace)||strcmp(rw_text(doc,"project_id"),project)||
        strcmp(rw_text(snapshot,"id"),rw_text(v,"snapshot_id"))||strcmp(rw_text(snapshot,"result_hash"),rw_text(v,"result_hash"))))
        st=bc_api_error(e,BC_STORAGE_FAILURE,"REPORT_CUSTODY_DOCUMENT_BINDING");
    PQclear(rows);rows=NULL;
    if(st==BC_OK)st=bc_api_db_query(s,
        "SELECT artifact_length::text FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
        "AND snapshot_id=$3::uuid AND artifact_sha256=$4 AND input_hash=$5 AND result_hash=$6 AND namespace=$7",7,
        (const char *[]){s->workspace,project,rw_text(snapshot,"id"),rw_text(snapshot,"artifact_sha256"),rw_text(snapshot,"input_hash"),rw_text(snapshot,"result_hash"),rw_text(snapshot,"namespace")},&rows,e);
    if(st==BC_OK&&PQntuples(rows)!=1)st=bc_api_error(e,BC_STORAGE_FAILURE,"REPORT_CUSTODY_SNAPSHOT_BINDING");
    if(st==BC_OK) {
        BcArtifact artifact={0};int fd=-1;(void)snprintf(artifact.sha256,sizeof(artifact.sha256),"%s",rw_text(snapshot,"artifact_sha256"));
        artifact.byte_length=strtoull(PQgetvalue(rows,0,0),NULL,10);st=bc_artifact_open_verified(fs,&artifact,&fd,e);if(fd>=0)(void)close(fd);
    }
    PQclear(rows);rows=NULL;BcString pins={0};
    if(st==BC_OK)st=rw_bytes(s->allocator,get(doc,"source_pins"),RW_CUSTODY_BYTES,&pins,e);
    if(st==BC_OK)st=bc_api_db_query(s,
        "SELECT a.sha256,a.byte_length::text,a.redistribution FROM jsonb_to_recordset($3::jsonb) AS x(artifact_id uuid,content_hash text) "
        "JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id,a.sha256)=($1::uuid,$2::uuid,x.artifact_id,x.content_hash) "
        "WHERE a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g "
        "WHERE(g.workspace_id,g.project_id,g.artifact_id)=(a.workspace_id,a.project_id,a.id) AND g.actor_iss=$4 AND g.actor_sub=$5 AND g.active)",5,
        (const char *[]){s->workspace,project,pins.data,s->issuer,s->subject},&rows,e);
    if(st==BC_OK&&(size_t)PQntuples(rows)!=yyjson_arr_size(get(doc,"source_pins")))st=bc_api_error(e,BC_INVALID_INPUT,"SOURCE_ACCESS_DENIED");
    bool disclosed=!strcmp(rw_text(descriptor,"receipt_disclosure"),"exact_record");
    for(int i=0;st==BC_OK&&i<PQntuples(rows);i++) {
        if(disclosed&&strcmp(PQgetvalue(rows,i,2),"allowed")){st=bc_api_error(e,BC_INVALID_INPUT,"SOURCE_REDISTRIBUTION_CHANGED");break;}
        BcArtifact artifact={0};int fd=-1;(void)snprintf(artifact.sha256,sizeof(artifact.sha256),"%s",PQgetvalue(rows,i,0));
        artifact.byte_length=strtoull(PQgetvalue(rows,i,1),NULL,10);st=bc_artifact_open_verified(fs,&artifact,&fd,e);if(fd>=0)(void)close(fd);
    }
    if(st==BC_OK) {int fd=-1;st=bc_artifact_open_verified(fs,&export_artifact,&fd,e);if(fd>=0)(void)close(fd);}
    PQclear(rows);bc_string_free(&raw);bc_string_free(&pins);bc_json_free(&index);bc_json_free(&document);bc_schema_registry_free(schemas);return st;
}
