#define _POSIX_C_SOURCE 200809L
#include "bc/pv_numeric_sources.h"
#include "whole_life_internal.h"
#include "bc/completeness.h"
#include "bc/operational_model_sources.h"
#include "epd_source_sets.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
/* Stop at BASE records: the exact embedded BASE bundle already owns its full
 * domain closure. Only explicit additional typed EXT -> BASE pins are support. */
static const char closure[] =
    "WITH RECURSIVE selected(namespace,kind,id,hash) AS(SELECT namespace,kind,id,content_hash FROM "
    "carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace='whole_life' AND "
    "kind='ExtensionScenarioRevision' AND id=$3::uuid UNION SELECT "
    "e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM carbon.record_edges e JOIN selected x "
    "ON(x.namespace,x.kind,x.id,x.hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE "
    "e.workspace_id=$1::uuid AND e.project_id=$2::uuid AND x.namespace='whole_life') ";
static bool inventory_hash_present(yyjson_val *values,const char *hash) {
    yyjson_arr_iter it=yyjson_arr_iter_with(values);yyjson_val *v;
    while((v=yyjson_arr_iter_next(&it)))if(yyjson_equals_str(v,hash))return true;
    return false;
}
static BcStatus inventory_acceptance(BcStore *s,BcSchemaRegistry *schemas,const char *project,
    const char *kind,yyjson_val *revision,yyjson_val *dependencies,bool context,BcError *e) {
    PGresult *r=NULL;char slot[128];
    (void)snprintf(slot,sizeof(slot),"review.%s",kind);
    BcStatus st=wl_sql(s,
        "SELECT h.record_kind,r.raw_bytes FROM carbon.heads h JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)="
        "(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) "
        "WHERE h.workspace_id=$1::uuid AND h.project_id=$2::uuid AND h.namespace='whole_life' "
        "AND h.slot_kind=$3 AND h.slot_id=$4::uuid AND octet_length(r.raw_bytes)<=16777216 FOR SHARE OF h",
        4,(const char *[]){s->workspace,project,slot,wl_text(revision,"id")},&r,e);
    if(st==BC_OK && (PQntuples(r)!=1 ||
        (strcmp(PQgetvalue(r,0,0),"InputAcceptanceReview") &&
         (context || strcmp(PQgetvalue(r,0,0),"InputReviewDecision")))))
        st=bc_api_error(e,BC_CONFLICT,"INVENTORY_CURRENT_INPUT_REVIEW_REQUIRED");
    BcJson review={0};bool exact=false;
    if(st==BC_OK){exact=!strcmp(PQgetvalue(r,0,0),"InputAcceptanceReview");st=bc_api_bytea_json(r,0,1,&review,e);}
    PQclear(r);
    yyjson_val *v=yyjson_doc_get_root(review.doc);
    if(st==BC_OK)st=bc_schema_validate(schemas,exact?"whole_life_rt":"whole_life",
        exact?"InputAcceptanceReview":"InputReviewDecision",v,e);
    if(st==BC_OK && strcmp(wl_text(v,"decision"),"accepted"))
        st=bc_api_error(e,BC_CONFLICT,"INVENTORY_CURRENT_INPUT_REVIEW_REQUIRED");
    if(st==BC_OK && exact){yyjson_val *subject=wl_get(v,"subject");
        /* Every inventory member/support type is a direct immutable fact with
         * no review_ref projection. Its interpreted value is its exact hash. */
        if(strcmp(wl_text(subject,"definition"),kind) || !bc_json_equal(wl_get(subject,"revision"),revision) ||
            strcmp(wl_text(v,"interpreted_value_hash"),wl_text(revision,"content_hash")))
            st=bc_api_error(e,BC_CONFLICT,"INVENTORY_CURRENT_INPUT_REVIEW_REQUIRED");
    }
    if(st==BC_OK && !exact){
        yyjson_val *subject=wl_get(v,"reviewed_subject");BcJson source={0},projection={0};char hash[65];
        if(strcmp(wl_text(subject,"definition"),kind) || strcmp(wl_text(subject,"id"),wl_text(revision,"id")))
            st=bc_api_error(e,BC_CONFLICT,"INVENTORY_CURRENT_INPUT_REVIEW_REQUIRED");
        if(st==BC_OK)st=wl_exact(s,project,"whole_life",kind,revision,&source,e);
        yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
        yyjson_mut_val *copy=d?yyjson_val_mut_copy(d,yyjson_doc_get_root(source.doc)):NULL;
        if(d)yyjson_mut_doc_set_root(d,copy);
        if(st==BC_OK && !copy)st=bc_api_error(e,BC_OUT_OF_MEMORY,"EXT_MEMORY");
        if(copy)yyjson_mut_obj_remove_key(copy,"review_ref");
        if(st==BC_OK)st=wl_freeze(d,&projection,e);
        if(st==BC_OK)st=bc_canonical_digest(s->allocator,BC_CANONICAL_WHOLE_LIFE,
            yyjson_doc_get_root(projection.doc),"record",hash,e);
        if(st==BC_OK && strcmp(hash,wl_text(v,"interpreted_value_hash")))
            st=bc_api_error(e,BC_CONFLICT,"INVENTORY_CURRENT_INPUT_REVIEW_REQUIRED");
        yyjson_mut_doc_free(d);bc_json_free(&projection);bc_json_free(&source);
    }
    yyjson_arr_iter it=yyjson_arr_iter_with(dependencies);yyjson_val *hash;
    while(st==BC_OK && (hash=yyjson_arr_iter_next(&it)))
        if(!inventory_hash_present(wl_get(v,"dependency_hashes"),yyjson_get_str(hash)))
            st=bc_api_error(e,BC_CONFLICT,"INVENTORY_INPUT_REVIEW_DEPENDENCIES_CHANGED");
    bc_json_free(&review);return st;
}
static BcStatus inventory_reviews(BcStore *s,BcSchemaRegistry *schemas,const char *project,
    yyjson_val *bundle,bool *enabled,BcError *e) {
    *enabled=false;yyjson_val *base=wl_get(bundle,"base_bundle"),*v;
    yyjson_arr_iter rules=yyjson_arr_iter_with(wl_get(wl_get(base,"methodology_profile"),"rules"));
    while((v=yyjson_arr_iter_next(&rules)))if(!strcmp(wl_text(v,"strategy_id"),"reviewed_inventory_coverage_v1"))*enabled=true;
    if(!*enabled)return BC_OK;
    BcStatus st=BC_OK;size_t selected=0;BcCalculationDiagnostics diagnostics={0};
    yyjson_arr_iter resources=yyjson_arr_iter_with(wl_get(bundle,"resource_revisions"));yyjson_val *resource;
    while(st==BC_OK && (resource=yyjson_arr_iter_next(&resources))){
        yyjson_arr_iter contexts=yyjson_arr_iter_with(wl_get(wl_get(resource,"payload"),"contexts"));yyjson_val *context;
        while(st==BC_OK && (context=yyjson_arr_iter_next(&contexts))){
            BcJson resolved={0};
            st=bc_inventory_context_closure(s->allocator,schemas,context,base,wl_get(bundle,"resource_revisions"),
                wl_get(bundle,"base_support_records"),NULL,&diagnostics,&resolved,e);
            if(st!=BC_OK && !strcmp(e->code,"INVENTORY_DECLARATION_REQUIRED")){
                st=BC_OK;*e=(BcError){0};bc_json_free(&resolved);continue;}
            yyjson_val *closure_value=yyjson_doc_get_root(resolved.doc);
            char hash[65]={0};
            if(st==BC_OK)st=bc_canonical_digest(s->allocator,BC_CANONICAL_WHOLE_LIFE,context,"record",hash,e);
            yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);yyjson_mut_val *pin=d?yyjson_mut_obj(d):NULL;
            bool ok=pin && bc_api_put_string(d,pin,"id",wl_text(context,"id")) && bc_api_put_string(d,pin,"content_hash",hash);
            if(d)yyjson_mut_doc_set_root(d,pin);
            BcJson reference={0};
            if(st==BC_OK)st=ok?wl_freeze(d,&reference,e):bc_api_error(e,BC_OUT_OF_MEMORY,"EXT_MEMORY");
            if(st==BC_OK)st=inventory_acceptance(s,schemas,project,"ProjectContext",yyjson_doc_get_root(reference.doc),
                wl_get(closure_value,"dependency_hashes"),true,e);
            yyjson_mut_doc_free(d);bc_json_free(&reference);
            const char *arrays[]={"member_refs","support_refs"};
            for(size_t k=0;st==BC_OK && k<2;++k){yyjson_arr_iter members=yyjson_arr_iter_with(wl_get(closure_value,arrays[k]));yyjson_val *member;
                while(st==BC_OK && (member=yyjson_arr_iter_next(&members)))
                    if(!strcmp(wl_text(member,"namespace"),"extension"))
                        st=inventory_acceptance(s,schemas,project,wl_text(member,"definition"),wl_get(member,"revision"),NULL,false,e);
            }
            yyjson_arr_iter reviews=yyjson_arr_iter_with(wl_get(closure_value,"review_refs"));yyjson_val *review;
            while(st==BC_OK && (review=yyjson_arr_iter_next(&reviews))){
                PGresult *r=NULL;
                st=wl_sql(s,
                    "SELECT 1 FROM carbon.records r JOIN carbon.record_edges edge ON"
                    "(edge.workspace_id,edge.project_id,edge.source_namespace,edge.source_kind,edge.source_id,edge.source_hash)="
                    "(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash) AND edge.relation='subject' "
                    "AND edge.target_namespace='base' AND edge.target_kind='Evidence' JOIN carbon.heads h ON"
                    "(h.workspace_id,h.project_id,h.namespace,h.slot_kind,h.slot_id,h.record_kind,h.record_id,h.content_hash)="
                    "(r.workspace_id,r.project_id,'base','review.Evidence',edge.target_id,"
                    "'ReviewDecision',r.id,r.content_hash) WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid "
                    "AND r.namespace='base' AND r.kind='ReviewDecision' AND r.id=$3::uuid AND r.content_hash=$4 FOR SHARE OF h",
                    4,(const char *[]){s->workspace,project,wl_text(review,"id"),wl_text(review,"content_hash")},&r,e);
                if(st==BC_OK && PQntuples(r)!=1)st=bc_api_error(e,BC_CONFLICT,"INVENTORY_CURRENT_ANCHOR_REVIEW_REQUIRED");
                PQclear(r);
            }
            if(st==BC_OK)++selected;
            bc_json_free(&resolved);
        }
    }
    if(st==BC_OK && selected!=1)st=bc_api_error(e,BC_INVALID_INPUT,"INVENTORY_DECLARATION_REQUIRED");
    return st;
}
static BcStatus inventory_sources_verify(const BcApiConfig *cfg,BcStore *s,const char *project,const char *id,BcError *e) {
    PGresult *r=NULL;
    BcStatus st=wl_sql(s,"SELECT sha256,byte_length::text FROM carbon.whole_life_input_sources "
        "WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND input_id=$3::uuid ORDER BY artifact_id LIMIT 50001",
        3,(const char *[]){s->workspace,project,id},&r,e);
    if(st==BC_OK && PQntuples(r)>50000)st=bc_api_error(e,BC_RESOURCE_LIMIT,"EXT_INPUT_SOURCE_LIMIT");
    for(int i=0;st==BC_OK && i<PQntuples(r);++i){
        BcArtifact artifact={0};int fd=-1;
        (void)snprintf(artifact.sha256,sizeof(artifact.sha256),"%s",PQgetvalue(r,i,0));
        artifact.byte_length=strtoull(PQgetvalue(r,i,1),NULL,10);
        st=bc_artifact_open_verified(cfg->artifacts,&artifact,&fd,e);
        if(fd>=0)(void)close(fd);
    }
    PQclear(r);return st;
}
static BcStatus support_records(BcStore *s, const char *project, const char *scenario, BcJson *out,
                                BcError *e) {
    char sql[4096];
    (void)snprintf(sql, sizeof(sql),
                   "%s SELECT r.kind,r.raw_bytes FROM selected x JOIN carbon.records r "
                   "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=($1::uuid,$2::"
                   "uuid,x.namespace,x.kind,x.id,x.hash) WHERE x.namespace='base' AND x.kind "
                   "IN('ModelRevision','Evidence','ReviewDecision','QuantityObservation','ProductRevision','"
                   "ImpactObservation') ORDER BY r.kind,r.id LIMIT 65537",
                   closure);
    PGresult *r = NULL;
    BcStatus st = wl_sql(s, sql, 3, (const char *[]){s->workspace, project, scenario}, &r, e);
    if (st == BC_OK && PQntuples(r) > 65536)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_SUPPORT_RECORD_LIMIT");
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *array = d ? yyjson_mut_arr(d) : NULL;
    bool ok = array != NULL;
    size_t total = 0;
    for (int i = 0; st == BC_OK && i < PQntuples(r); i++) {
        size_t bytes = 0;
        unsigned char *raw = PQunescapeBytea((unsigned char *)PQgetvalue(r, i, 1), &bytes);
        if (!raw) {
            st = bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
            break;
        }
        if (bytes > 16777216 || total > 67108864 - bytes)
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_SUPPORT_BYTE_LIMIT");
        BcJson j = {0};
        if (st == BC_OK)
            st = bc_json_parse(s->allocator, (char *)raw, bytes, NULL, &j, e);
        PQfreemem(raw);
        total += bytes;
        yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
        if (st == BC_OK)
            ok = ok && v && bc_api_put_string(d, v, "definition", PQgetvalue(r, i, 0)) &&
                 yyjson_mut_obj_add_val(d, v, "record", yyjson_val_mut_copy(d, yyjson_doc_get_root(j.doc))) &&
                 yyjson_mut_arr_append(array, v);
        bc_json_free(&j);
    }
    if (d)
        yyjson_mut_doc_set_root(d, array);
    BcString raw = {0};
    if (st == BC_OK)
        st = ok ? bc_api_serialize(d, &raw, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    if (st == BC_OK)
        st = bc_calculation_private_parse(s->allocator, raw.data, raw.len, out, e);
    bc_string_free(&raw);
    yyjson_mut_doc_free(d);
    PQclear(r);
    return st;
}
static BcStatus base_snapshot(BcStore *s, BcArtifactStore *fs, const char *project, yyjson_val *ref,
                              BcJson *out, char base_job[37], BcError *e) {
    PGresult *r = NULL;
    BcStatus st = wl_sql(
        s,
        "SELECT job_id::text FROM carbon.calculation_snapshots WHERE workspace_id=$1::uuid AND "
        "project_id=$2::uuid AND snapshot_id=$3::uuid AND result_hash=$4 AND namespace='base'",
        4, (const char *[]){s->workspace, project, wl_text(ref, "id"), wl_text(ref, "result_hash")}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "BASE_RESULT_PIN_MISMATCH");
    if (st == BC_OK)
        (void)snprintf(base_job, 37, "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    int fd = -1;
    uint64_t length = 0;
    char result[65] = {0}, scope[37] = {0};
    if (st == BC_OK)
        st = bc_calculation_snapshot_open(s, fs, wl_text(ref, "id"), &fd, &length, result, scope, e);
    if (st == BC_OK && (strcmp(scope, project) || strcmp(result, wl_text(ref, "result_hash"))))
        st = bc_api_error(e, BC_INVALID_INPUT, "BASE_RESULT_PIN_MISMATCH");
    char *bytes = st == BC_OK ? bc_alloc(s->allocator, (size_t)length + 1) : NULL;
    if (st == BC_OK && !bytes)
        st = bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    size_t got = 0;
    while (st == BC_OK && got < (size_t)length) {
        ssize_t n = pread(fd, bytes + got, (size_t)length - got, (off_t)got);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            st = bc_api_error(e, BC_STORAGE_FAILURE, "BASE_SNAPSHOT_READ_FAILED");
            break;
        }
        got += (size_t)n;
    }
    if (st == BC_OK)
        st = bc_calculation_private_parse(s->allocator, bytes, (size_t)length, out, e);
    if (fd >= 0)
        (void)close(fd);
    bc_free(s->allocator, bytes);
    return st;
}
BcStatus wl_input_access(BcStore *s, const char *id, char project[37], BcError *e) {
    PGresult *r = NULL;
    BcStatus st =
        wl_sql(s,
               "WITH grants AS MATERIALIZED(SELECT project_id,artifact_id FROM carbon.artifact_grants WHERE "
               "workspace_id=$1::uuid AND actor_iss=$3 AND actor_sub=$4 AND active FOR SHARE) SELECT "
               "i.project_id::text,NOT EXISTS(SELECT 1 FROM carbon.whole_life_input_sources x LEFT JOIN "
               "carbon.artifacts a "
               "ON(a.workspace_id,a.project_id,a.id,a.sha256,a.byte_length)=(x.workspace_id,x.project_id,x."
               "artifact_id,x.sha256,x.byte_length) "
               "WHERE(x.workspace_id,x.project_id,x.input_id)=(i.workspace_id,i.project_id,i.id) AND(a.id IS "
               "NULL OR NOT(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM grants g "
               "WHERE(g.project_id,g.artifact_id)=(a.project_id,a.id))))) FROM carbon.whole_life_inputs i "
               "WHERE i.workspace_id=$1::uuid AND i.id=$2::uuid ORDER BY i.project_id LIMIT 2",
               4, (const char *[]){s->workspace, id, s->issuer, s->subject}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_INPUT_BUNDLE_NOT_FOUND");
    if (st == BC_OK && strcmp(PQgetvalue(r, 0, 1), "t"))
        st = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    if (st == BC_OK)
        (void)snprintf(project, 37, "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    return st;
}
static BcStatus input_response(const BcApiConfig *cfg, BcStore *s, const char *id, unsigned status,
                               BcApiResponse *out, BcError *e) {
    char project[37] = {0};
    BcStatus st = wl_input_access(s, id, project, e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = wl_sql(s,
                    "SELECT sha256,byte_length::text,input_hash FROM carbon.whole_life_inputs WHERE "
                    "workspace_id=$1::uuid AND project_id=$2::uuid AND id=$3::uuid",
                    3, (const char *[]){s->workspace, project, id}, &r, e);
    BcArtifact a = {0};
    if (st == BC_OK) {
        (void)snprintf(a.sha256, sizeof(a.sha256), "%s", PQgetvalue(r, 0, 0));
        a.byte_length = strtoull(PQgetvalue(r, 0, 1), NULL, 10);
        if (!a.byte_length || a.byte_length > BC_CALCULATION_JOB_ARTIFACT_BYTES)
            st = bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_INPUT_BYTE_LIMIT");
    }
    if (st == BC_OK)
        st = bc_artifact_open_verified(cfg->artifacts, &a, &out->artifact_fd, e);
    if (st == BC_OK) {
        bc_string_free(&out->body);
        out->has_artifact_fd = true;
        out->artifact_length = a.byte_length;
        out->status = status;
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", PQgetvalue(r, 0, 2));
        (void)snprintf(out->location, sizeof(out->location),
                       "/api/v1/extensions/whole-life-inputs/0.3.0/input-bundles/%s", id);
        strcpy(out->content_type, "application/json");
    }
    PQclear(r);
    return st;
}
BcStatus bc_api_whole_life_input_read(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                      const char *id, BcApiResponse *out, BcError *e) {
    (void)schemas;
    if (!cfg || !cfg->artifacts)
        return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    return input_response(cfg, s, id, 200, out, e);
}
static BcStatus input_capture(BcStore *s, const char *project, const char *id, const char *scenario,
                              const char *base_job, bool strict, BcError *e) {
    PGresult *r = NULL;
    const char *p[] = {s->workspace, project, id};
    const char *base_parameters[] = {s->workspace, project, id, base_job};
    BcStatus st =
        wl_sql(s,
               "INSERT INTO "
               "carbon.whole_life_input_sources(workspace_id,project_id,input_id,artifact_id,sha256,byte_"
               "length) SELECT x.workspace_id,x.project_id,$3::uuid,x.artifact_id,x.sha256,a.byte_length "
               "FROM carbon.calculation_job_sources x JOIN carbon.artifacts a "
               "ON(a.workspace_id,a.project_id,a.id,a.sha256)=(x.workspace_id,x.project_id,x.artifact_id,x."
               "sha256) WHERE x.workspace_id=$1::uuid AND x.project_id=$2::uuid AND x.job_id=$4::uuid ON "
               "CONFLICT DO NOTHING",
               4, base_parameters, &r, e);
    PQclear(r);
    r = NULL;
    char sql[8192];
    (void)snprintf(sql, sizeof(sql),
                   "%s INSERT INTO "
                   "carbon.whole_life_input_sources(workspace_id,project_id,input_id,artifact_id,sha256,byte_"
                   "length) SELECT p.workspace_id,p.project_id,$4::uuid,p.artifact_id,p.sha256,p.byte_length "
                   "FROM selected x JOIN carbon.whole_life_record_sources p "
                   "ON(p.workspace_id,p.project_id,p.namespace,p.record_kind,p.record_id,p.record_hash)=($1::"
                   "uuid,$2::uuid,x.namespace,x.kind,x.id,x.hash) ON CONFLICT DO NOTHING",
                   closure);
    if (st == BC_OK)
        st = wl_sql(s, sql, 4, (const char *[]){s->workspace, project, scenario, id}, &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st = wl_sql(s,
                    "INSERT INTO "
                    "carbon.whole_life_input_reviews(workspace_id,project_id,input_id,subject_namespace,"
                    "subject_kind,subject_id,review_namespace,review_kind,review_id,review_hash) SELECT "
                    "workspace_id,project_id,$3::uuid,subject_namespace,subject_kind,subject_id,review_"
                    "namespace,review_kind,review_id,review_hash FROM carbon.calculation_job_reviews WHERE "
                    "workspace_id=$1::uuid AND project_id=$2::uuid AND job_id=$4::uuid",
                    4, base_parameters, &r, e);
    PQclear(r);
    r = NULL;
    /* Direct BASE evidence outside the embedded source needs its own current exact
     * anchor approval; a reviewed EXT value never silently approves that anchor. */
    (void)snprintf(
        sql, sizeof(sql),
        "%s , subjects AS(SELECT r.namespace,r.kind,r.id,r.content_hash FROM selected x JOIN carbon.records "
        "r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=($1::uuid,$2::uuid,x."
        "namespace,x.kind,x.id,x.hash) WHERE(x.namespace='whole_life' AND x.kind NOT "
        "IN('InputReviewDecision') AND octet_length(r.raw_bytes)<=16777216 AND "
        "convert_from(r.raw_bytes,'UTF8')::jsonb->>'review_state'='accepted') OR(x.namespace='base' AND "
        "x.kind='Evidence')), approvals AS(SELECT x.*,h.namespace review_namespace,h.record_kind "
        "review_kind,h.record_id review_id,h.content_hash review_hash FROM subjects x LEFT JOIN carbon.heads "
        "h "
        "ON(h.workspace_id,h.project_id,h.namespace,h.slot_kind,h.slot_id)=($1::uuid,$2::uuid,x.namespace,'"
        "review.'||x.kind,x.id) LEFT JOIN carbon.records review "
        "ON(review.workspace_id,review.project_id,review.namespace,review.kind,review.id,review.content_hash)"
        "=(h.workspace_id,h.project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) AND "
        "octet_length(review.raw_bytes)<=16777216 WHERE (h.record_kind='InputAcceptanceReview' AND "
        "convert_from(review.raw_bytes,'UTF8')::jsonb->>'decision'='accepted' AND "
        "convert_from(review.raw_bytes,'UTF8')::jsonb#>>'{subject,revision,content_hash}'=x.content_hash) "
        "OR(h.record_kind='InputReviewDecision' AND "
        "convert_from(review.raw_bytes,'UTF8')::jsonb->>'decision'='accepted' AND "
        "convert_from(review.raw_bytes,'UTF8')::jsonb#>>'{reviewed_subject,definition}'=x.kind AND "
        "convert_from(review.raw_bytes,'UTF8')::jsonb#>>'{reviewed_subject,id}'=x.id::text) "
        "OR(h.record_kind='ReviewDecision' AND "
        "convert_from(review.raw_bytes,'UTF8')::jsonb->>'decision'='accepted' AND "
        "convert_from(review.raw_bytes,'UTF8')::jsonb#>>'{subject_revision,content_hash}'=x.content_hash)) "
        "SELECT (SELECT count(*) FROM subjects)::text,(SELECT count(*) FROM approvals)::text",
        closure);
    if (st == BC_OK && strict)
        st = wl_sql(s, sql, 3, (const char *[]){s->workspace, project, scenario}, &r, e);
    if (st == BC_OK && strict && strcmp(PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1)))
        st = bc_api_error(e, BC_CONFLICT, "EXT_INPUT_REVIEW_UNAVAILABLE");
    PQclear(r);
    r = NULL;
    /* Store the exact heads represented by this frozen input. They are checked
     * again at enqueue, heartbeat and final publication, including revocation. */
    (void)snprintf(
        sql, sizeof(sql),
        "%s INSERT INTO "
        "carbon.whole_life_input_reviews(workspace_id,project_id,input_id,subject_namespace,subject_kind,"
        "subject_id,review_namespace,review_kind,review_id,review_hash) SELECT "
        "$1::uuid,$2::uuid,$4::uuid,x.namespace,x.kind,x.id,h.namespace,h.record_kind,h.record_id,h.content_"
        "hash FROM selected x JOIN carbon.heads h "
        "ON(h.workspace_id,h.project_id,h.namespace,h.slot_kind,h.slot_id)=($1::uuid,$2::uuid,x.namespace,'"
        "review.'||x.kind,x.id) WHERE h.record_kind "
        "IN('InputAcceptanceReview','InputReviewDecision','ReviewDecision') ON CONFLICT DO NOTHING",
        closure);
    if (st == BC_OK)
        st = wl_sql(s, sql, 4, (const char *[]){s->workspace, project, scenario, id}, &r, e);
    PQclear(r);
    r = NULL;
    if (st == BC_OK && strict)
        st = wl_sql(s,
                    "SELECT count(*)=count(h.matched) FROM carbon.whole_life_input_reviews r LEFT JOIN "
                    "LATERAL(SELECT 1 AS matched FROM carbon.heads h "
                    "WHERE(h.workspace_id,h.project_id,h.namespace,h.slot_kind,h.slot_id,h.record_kind,h."
                    "record_id,h.content_hash)=(r.workspace_id,r.project_id,r.review_namespace,'review.'||r."
                    "subject_kind,r.subject_id,r.review_kind,r.review_id,r.review_hash))h ON true WHERE "
                    "r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.input_id=$3::uuid",
                    3, p, &r, e);
    if (st == BC_OK && strict && strcmp(PQgetvalue(r, 0, 0), "t"))
        st = bc_api_error(e, BC_CONFLICT, "EXT_INPUT_APPROVAL_CHANGED");
    PQclear(r);
    r = NULL;
    if (st == BC_OK)
        st = wl_sql(s,
                    "SELECT count(*)<=50000 FROM carbon.whole_life_input_reviews WHERE workspace_id=$1::uuid "
                    "AND project_id=$2::uuid AND input_id=$3::uuid",
                    3, p, &r, e);
    if (st == BC_OK && strcmp(PQgetvalue(r, 0, 0), "t"))
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_INPUT_REVIEW_LIMIT");
    PQclear(r);
    return st;
}
BcStatus bc_api_whole_life_freeze(const BcApiConfig *cfg, BcStore *s, BcSchemaRegistry *schemas,
                                  const BcApiRequest *req, const char *scenario_id, yyjson_val *body,
                                  BcApiResponse *out, BcError *e) {
    if (!cfg || !cfg->artifacts)
        return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "ARTIFACT_STORE_UNAVAILABLE");
    BcStatus st = bc_store_require_role(s, BC_ROLE_EDITOR, e);
    if (st == BC_OK)
        st = bc_schema_validate(schemas, "whole_life", "FreezeRequest", body, e);
    char request_hash[65] = {0};
    bool replayed = false;
    if (st == BC_OK)
        st = bc_api_replay(s, req, "freezeWholeLifeInputs", scenario_id, body, request_hash, &replayed, out,
                           e);
    if (st == BC_OK && replayed) {
        BcJson receipt = {0};
        st = bc_json_parse(s->allocator, out->body.data, out->body.len, NULL, &receipt, e);
        if (st == BC_OK)
            st = input_response(cfg, s, wl_text(yyjson_doc_get_root(receipt.doc), "id"), 201, out, e);
        bc_json_free(&receipt);
        return st;
    }
    if (st != BC_OK)
        return st;
    BcJson scenario = {0}, current = {0}, policy = {0}, resources = {0}, source = {0}, support = {0},
           bundle = {0},epd_declarations={0},epd_facts={0},epd_capture={0};
    char project[37] = {0}, base_job[37] = {0};
    st = wl_lookup(s, "ExtensionScenarioRevision", scenario_id, &scenario, project, e);
    if (st == BC_OK)
        st = wl_project_lock(s, project, &current, e);
    yyjson_val *sc = yyjson_doc_get_root(scenario.doc);
    char etag[68];
    (void)snprintf(etag, sizeof(etag), "\"%s\"", wl_text(sc, "content_hash"));
    if (st == BC_OK && (!req->if_match || strcmp(req->if_match, etag) ||
                        strcmp(wl_text(body, "expected_scenario_content_hash"), wl_text(sc, "content_hash"))))
        st = bc_api_error(e, BC_CONFLICT, "STALE_SCENARIO");
    if (st == BC_OK)
        st = wl_access(s, project, "ExtensionScenarioRevision", sc, e);
    if (st == BC_OK)
        st = bc_api_heavy_guard(s, e);
    if (st == BC_OK)
        st = wl_state_sources(s, wl_get(sc, "state"), project, &policy, &resources, e);
    if (st == BC_OK)
        st = base_snapshot(s, cfg->artifacts, project, wl_get(body, "base_calculation_ref"), &source,
                           base_job, e);
    if (st == BC_OK)
        st = support_records(s, project, scenario_id, &support, e);
    /* Allocation authoring is explicit in the additive protocol. A plan cannot
     * introduce a new accepted proof merely by uploading it inside freeze. */
    yyjson_arr_iter allocations =
        yyjson_arr_iter_with(wl_get(wl_get(body, "calculation_plan"), "energy_source_allocations"));
    yyjson_val *allocation;
    while (st == BC_OK && (allocation = yyjson_arr_iter_next(&allocations))) {
        BcJson exact = {0};
        st = wl_exact(s, project, "whole_life", "EnergySourceAllocation", allocation, &exact, e);
        if (st == BC_OK && !bc_json_equal(allocation, yyjson_doc_get_root(exact.doc)))
            st = bc_api_error(e, BC_INVALID_INPUT, "ALLOCATION_PROOF_PIN_MISMATCH");
        if (st == BC_OK)
            st = wl_access(s, project, "EnergySourceAllocation", allocation, e);
        bc_json_free(&exact);
    }
    char id[37] = {0}, now[32] = {0};
    if (st == BC_OK)
        st = bc_api_new_id(id, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    BcScenarioMetadata metadata = {id, now, s->subject, "carbon-c17-0.3.0"};
    if (st == BC_OK)
        st = bc_scenario_build_whole_life_purpose(
            s->allocator, schemas, yyjson_doc_get_root(source.doc), sc, yyjson_doc_get_root(policy.doc),
            yyjson_doc_get_root(resources.doc), wl_get(body, "calculation_plan"),
            yyjson_doc_get_root(support.doc), wl_text(body, "purpose"), &metadata, NULL, &bundle, e);
    bool inventory_enabled=false;
    if(st==BC_OK && !strcmp(wl_text(body,"purpose"),"calculation_input"))
        st=inventory_reviews(s,schemas,project,yyjson_doc_get_root(bundle.doc),&inventory_enabled,e);
    BcJson operational_context = {0};
    if (st == BC_OK && !strcmp(wl_text(body, "purpose"), "calculation_input"))
        st = bc_operational_sources_check(s, schemas, cfg->artifacts, project,
                                           yyjson_doc_get_root(bundle.doc), NULL, &operational_context, e);
    bc_json_free(&operational_context);
    BcJson pv_numeric_context={0};
    if(st==BC_OK&&!strcmp(wl_text(body,"purpose"),"calculation_input"))st=bc_pv_numeric_sources_check(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(bundle.doc),NULL,&pv_numeric_context,e);
    bc_json_free(&pv_numeric_context);
    yyjson_val *epd_base=wl_get(yyjson_doc_get_root(source.doc),"input_bundle");
    if(st==BC_OK)st=bc_epd_source_set_bundle_declarations(s->allocator,epd_base,&epd_declarations,e);
    if(st==BC_OK)st=bc_epd_source_set_facts(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(epd_declarations.doc),&epd_facts,e);
    if(st==BC_OK&&!strcmp(wl_text(body,"purpose"),"calculation_input"))st=bc_epd_source_set_gate_bundle(s->allocator,schemas,yyjson_doc_get_root(epd_facts.doc),epd_base,e);
    BcEpdSourceSetMetadata epd_metadata={id,now,s->subject};
    if(st==BC_OK)st=bc_epd_source_capture_store(s,schemas,cfg->artifacts,project,yyjson_doc_get_root(epd_declarations.doc),yyjson_doc_get_root(epd_facts.doc),&epd_metadata,&epd_capture,e);
    BcArtifact artifact = {0};
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, yyjson_doc_get_root(bundle.doc)) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    BcString raw = {0};
    if (st == BC_OK)
        st = bc_api_serialize(d, &raw, e);
    if (st == BC_OK && raw.len > BC_CALCULATION_JOB_ARTIFACT_BYTES)
        st = bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_INPUT_BYTE_LIMIT");
    if (st == BC_OK)
        st = bc_artifact_put(cfg->artifacts, raw.data, raw.len, &artifact, e);
    bc_string_free(&raw);
    yyjson_mut_doc_free(d);
    d = NULL;
    PGresult *r = NULL;
    char length[32];
    (void)snprintf(length, sizeof(length), "%llu", (unsigned long long)artifact.byte_length);
    yyjson_val *b = yyjson_doc_get_root(bundle.doc), *base = wl_get(body, "base_calculation_ref");
    if (st == BC_OK)
        st = wl_sql(
            s,
            "INSERT INTO "
            "carbon.whole_life_inputs(workspace_id,project_id,id,scenario_id,scenario_revision_id,scenario_"
            "hash,input_hash,sha256,byte_length,base_snapshot_id,base_result_hash,purpose,created_at) "
            "VALUES($1::uuid,$2::uuid,$3::uuid,$4::uuid,$5::uuid,$6,$7,$8,$9::bigint,$10::uuid,$11,$12,$13::"
            "timestamptz)",
            13,
            (const char *[]){s->workspace, project, id, wl_text(sc, "scenario_id"), scenario_id,
                             wl_text(sc, "content_hash"), wl_text(b, "input_hash"), artifact.sha256, length,
                             wl_text(base, "id"), wl_text(base, "result_hash"), wl_text(body, "purpose"),
                             now},
            &r, e);
    PQclear(r);
    if (st == BC_OK)
        st = input_capture(s, project, id, scenario_id, base_job,
                           !strcmp(wl_text(body, "purpose"), "calculation_input"), e);
    if(st==BC_OK){
        r=NULL;st=wl_sql(s,"WITH RECURSIVE custody(namespace,kind,id,hash) AS(SELECT 'base'::text,'EpdSourceCapture'::text,$3::uuid,$4::text UNION SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM custody c JOIN carbon.record_edges e ON(e.workspace_id,e.project_id,e.source_namespace,e.source_kind,e.source_id,e.source_hash)=($1::uuid,$2::uuid,c.namespace,c.kind,c.id,c.hash)) INSERT INTO carbon.whole_life_input_sources(workspace_id,project_id,input_id,artifact_id,sha256,byte_length) SELECT DISTINCT $1::uuid,$2::uuid,$3::uuid,a.id,a.sha256,a.byte_length FROM custody c JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=($1::uuid,$2::uuid,c.namespace,c.kind,c.id,c.hash) JOIN carbon.artifacts a ON a.workspace_id=r.workspace_id AND a.project_id=r.project_id AND a.id=(r.projection->>'source_document_id')::uuid AND a.sha256=r.projection->>'source_content_hash' WHERE r.namespace='base' AND r.kind='Evidence' ON CONFLICT DO NOTHING",4,(const char *[]){s->workspace,project,id,wl_text(yyjson_doc_get_root(epd_capture.doc),"content_hash")},&r,e);PQclear(r);
    }
    if(st==BC_OK && inventory_enabled)
        st=inventory_sources_verify(cfg,s,project,id,e);
    char scope[37];
    if (st == BC_OK)
        st = wl_input_access(s, id, scope, e);
    d = yyjson_mut_doc_new(NULL);
    v = d ? yyjson_mut_obj(d) : NULL;
    bool ok = v && bc_api_put_string(d, v, "id", id) &&
              bc_api_put_string(d, v, "input_hash", wl_text(b, "input_hash"));
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (st == BC_OK)
        st = ok ? bc_api_serialize(d, &raw, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    if (st == BC_OK)
        st = bc_store_idempotency_finish(s, "freezeWholeLifeInputs", scenario_id, req->idempotency_key,
                                         request_hash, 201, (BcStringView){raw.data, raw.len}, e);
    if (st == BC_OK)
        st = input_response(cfg, s, id, 201, out, e);
    bc_string_free(&raw);
    yyjson_mut_doc_free(d);
    bc_json_free(&scenario);
    bc_json_free(&current);
    bc_json_free(&policy);
    bc_json_free(&resources);
    bc_json_free(&source);
    bc_json_free(&support);
    bc_json_free(&bundle);
    bc_json_free(&epd_declarations);bc_json_free(&epd_facts);bc_json_free(&epd_capture);
    return st;
}
