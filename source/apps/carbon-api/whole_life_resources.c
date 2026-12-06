#include "bc/pv_numeric_sources.h"
#include "whole_life_resources.h"
#include "bc/operational_model_sources.h"
#include "completeness.h"
#include "internal.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *array, *kind;
} Binding;
static const Binding bindings[] = {{"contexts", "ProjectContext"},
                                   {"areas", "AreaRevision"},
                                   {"factors", "FactorRevision"},
                                   {"conversions", "PhysicalConversion"},
                                   {"construction_activities", "ConstructionActivity"},
                                   {"models", "OperationalModelRevision"},
                                   {"buildings", "BuildingDescription"},
                                   {"zones", "Zone"},
                                   {"envelope", "EnvelopeElement"},
                                   {"use_schedules", "UseSchedule"},
                                   {"climate", "ClimateInput"},
                                   {"systems", "TechnicalSystem"},
                                   {"equipment", "EquipmentInstance"},
                                   {"refrigerant_inventories", "RefrigerantInventory"},
                                   {"refrigerant_movements", "RefrigerantMovement"},
                                   {"demands", "EnergyDemand"},
                                   {"delivered", "DeliveredEnergy"},
                                   {"intensities", "EnergyIntensity"},
                                   {"demand_conversions", "DemandConversion"},
                                   {"energy_balances", "EnergyBalance"},
                                   {"water_inputs", "WaterInputExtension"},
                                   {"events", "LifecycleEventExtension"},
                                   {"declared_aggregations", "DeclaredEventAggregation"},
                                   {"treatment_flows", "TreatmentFlow"},
                                   {"shipments", "Shipment"},
                                   {"legs", "TransportLegExtension"},
                                   {"reviews", "InputReviewDecision"}};
typedef struct {
    const char *kind, *id;
    yyjson_val *value;
    char hash[65];
    char (*dependencies)[65];
    size_t dependency_count, dependency_capacity;
    bool extra, needs_acceptance;
    BcJson inventory_closure;
} Entity;
typedef struct {
    BcStore *store;
    BcSchemaRegistry *schemas;
    const char *project;
    yyjson_val *reason;
    Entity *rows;
    size_t count, capacity, steps;
    yyjson_val *units;
    yyjson_val *project_revision;
    BcInventorySources inventory_sources;
    bool inventory_sources_loaded;
} Candidate;
typedef struct {
    char namespace_name[17], kind[101], id[37], hash[65];
    BcJson owned;
    yyjson_val *value;
} Target;
static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(v, key));
    return s ? s : "";
}
static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static BcStatus query(BcStore *s, const char *sql, int n, const char *const *p, PGresult **out, BcError *e) {
    *out = PQexecParams(s->connection, sql, n, NULL, p, NULL, NULL, 0);
    if (!*out || (PQresultStatus(*out) != PGRES_TUPLES_OK && PQresultStatus(*out) != PGRES_COMMAND_OK)) {
        PQclear(*out);
        *out = NULL;
        return bc_api_error(e, BC_STORAGE_FAILURE, "EXT_STORE_UNAVAILABLE");
    }
    return BC_OK;
}
static BcStatus freeze(yyjson_mut_doc *d, BcJson *out, BcError *e) {
    BcString raw = {0};
    BcStatus st = bc_api_serialize(d, &raw, e);
    if (st == BC_OK)
        st = bc_json_parse(&bc_system_allocator, raw.data, raw.len, NULL, out, e);
    bc_string_free(&raw);
    return st;
}
static BcStatus seal(yyjson_mut_doc *d, char hash[65], BcError *e) {
    BcJson json = {0};
    BcStatus st = freeze(d, &json, e);
    if (st == BC_OK)
        st = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(json.doc),
                                 "record", hash, e);
    if (st == BC_OK && !bc_api_put_string(d, yyjson_mut_doc_get_root(d), "content_hash", hash))
        st = bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    bc_json_free(&json);
    return st;
}
static yyjson_mut_val *pin(yyjson_mut_doc *d, yyjson_val *v) {
    if (!v)
        return yyjson_mut_null(d);
    yyjson_mut_val *p = yyjson_mut_obj(d);
    return p && bc_api_copy_member(d, p, "id", v) && bc_api_copy_member(d, p, "content_hash", v) ? p : NULL;
}
static BcStatus record(BcStore *s, const char *project, const char *kind, yyjson_val *v, const char *hash,
                       BcError *e) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    if (!d)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    yyjson_mut_doc_set_root(d, yyjson_val_mut_copy(d, v));
    BcString bytes = {0};
    BcStatus st = bc_api_serialize(d, &bytes, e);
    BcRecordRef ref = {"whole_life", kind, text(v, "id"), hash, "record"};
    if (st == BC_OK)
        st = bc_store_record_put(s, project, &ref, (BcStringView){bytes.data, bytes.len}, e);
    bc_string_free(&bytes);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus lock_project(BcStore *s, const char *project, BcJson *out, BcError *e) {
    PGresult *r = NULL;
    BcStatus st = query(s,
                        "SELECT 1 FROM carbon.heads WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
                        "namespace='base' AND slot_kind='project' AND slot_id=$2::uuid FOR UPDATE",
                        2, (const char *[]){s->workspace, project}, &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "PROJECT_NOT_FOUND");
    PQclear(r);
    if (st == BC_OK)
        st = bc_api_get_project(s, project, out, e);
    if (st == BC_OK && strcmp(text(yyjson_doc_get_root(out->doc), "status"), "active"))
        st = bc_api_error(e, BC_CONFLICT, "PROJECT_NOT_ACTIVE");
    return st;
}
static bool resource_type(const char *type) {
    const char *types[] = {"project_context",    "operational_models", "systems_equipment",
                           "operational_inputs", "lifecycle_inputs",   "transport_inputs",
                           "mapping_rules"};
    for (size_t i = 0; i < 7; i++)
        if (!strcmp(type, types[i]))
            return true;
    return false;
}
static BcStatus resource_get(BcStore *s, const char *project, const char *type, BcJson *out, bool *found,
                             BcError *e) {
    char slot[128];
    (void)snprintf(slot, sizeof(slot), "resource.%s", type);
    PGresult *r = NULL;
    BcStatus st = query(
        s,
        "SELECT r.raw_bytes FROM carbon.heads h JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h.project_id,"
        "h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE h.workspace_id=$1::uuid AND "
        "h.project_id=$2::uuid AND h.namespace='whole_life' AND h.slot_kind=$3 AND h.slot_id=$2::uuid AND "
        "r.kind='ExtensionResourceRevision' AND octet_length(r.raw_bytes)<=16777216",
        3, (const char *[]){s->workspace, project, slot}, &r, e);
    *found = st == BC_OK && PQntuples(r) == 1;
    if (*found)
        st = bc_api_bytea_json(r, 0, 0, out, e);
    PQclear(r);
    return st;
}
static BcStatus slot_response(BcSchemaRegistry *schemas, const char *project, const char *type,
                              yyjson_val *current, BcApiResponse *out, BcError *e) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    if (!d)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    yyjson_mut_val *v = yyjson_mut_obj(d);
    bool ok = v && bc_api_put_string(d, v, "project", project) && bc_api_put_string(d, v, "slot", type) &&
              yyjson_mut_obj_add_val(d, v, "current", pin(d, current));
    yyjson_mut_doc_set_root(d, v);
    BcJson p = {0};
    char hash[65];
    BcStatus st = ok ? freeze(d, &p, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    if (st == BC_OK)
        st = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(p.doc),
                                 "record", hash, e);
    bc_json_free(&p);
    v = yyjson_mut_obj(d);
    yyjson_mut_val *selected = current ? yyjson_mut_obj(d) : yyjson_mut_null(d);
    if (current)
        ok = ok && selected && bc_api_put_string(d, selected, "resource_type", type) &&
             yyjson_mut_obj_add_val(d, selected, "revision", pin(d, current));
    ok = ok && v && selected && bc_api_put_string(d, v, "project_id", project) &&
         bc_api_put_string(d, v, "resource_type", type) &&
         yyjson_mut_obj_add_val(d, v, "current_revision", selected) &&
         (st != BC_OK || bc_api_put_string(d, v, "slot_etag", hash));
    yyjson_mut_doc_set_root(d, v);
    if (st == BC_OK)
        st = ok ? bc_api_mut_response_for(schemas, "whole_life", "ResourceSlot", d, 200, out, e)
                : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    if (st == BC_OK)
        (void)snprintf(out->etag, sizeof(out->etag), "\"%s\"", hash);
    yyjson_mut_doc_free(d);
    return st;
}
BcStatus bc_api_whole_life_record_access(BcStore *s, const char *project, const BcRecordRef *ref,
                                         BcError *e) {
    if (!s || !s->authorized || !bc_api_identifier(project) || !ref)
        return bc_api_error(e, BC_INVALID_INPUT, "EXT_ACCESS_ARGUMENT");
    const char *p[] = {s->workspace, project,   ref->namespace_name, ref->kind,
                       ref->id,      ref->hash, s->issuer,           s->subject};
    PGresult *r = NULL;
    BcStatus st = query(
        s,
        "WITH RECURSIVE selected(namespace,kind,id,hash) AS(SELECT namespace,kind,id,content_hash FROM "
        "carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND namespace=$3 AND kind=$4 AND "
        "id=$5::uuid AND content_hash=$6 UNION SELECT "
        "e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM carbon.record_edges e JOIN selected "
        "x ON(x.namespace,x.kind,x.id,x.hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_hash) "
        "WHERE e.workspace_id=$1::uuid AND e.project_id=$2::uuid), sources(id,hash,length) AS(SELECT "
        "p.artifact_id,p.sha256,p.byte_length FROM selected x JOIN carbon.whole_life_record_sources p "
        "ON(p.workspace_id,p.project_id,p.namespace,p.record_kind,p.record_id,p.record_hash)=($1::uuid,$2::"
        "uuid,x.namespace,x.kind,x.id,x.hash) UNION SELECT "
        "(r.projection->>'source_document_id')::uuid,r.projection->>'source_content_hash',NULL::bigint FROM "
        "selected x JOIN carbon.records r "
        "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=($1::uuid,$2::uuid,x."
        "namespace,x.kind,x.id,x.hash) WHERE r.namespace='base' AND r.kind='Evidence'), grants AS "
        "MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE workspace_id=$1::uuid AND "
        "project_id=$2::uuid AND actor_iss=$7 AND actor_sub=$8 AND active FOR SHARE) SELECT EXISTS(SELECT 1 "
        "FROM selected) AND NOT EXISTS(SELECT 1 FROM sources x LEFT JOIN carbon.artifacts a "
        "ON(a.workspace_id,a.project_id,a.id,a.sha256)=($1::uuid,$2::uuid,x.id,x.hash) WHERE a.id IS NULL "
        "OR(x.length IS NOT NULL AND a.byte_length<>x.length) OR NOT(a.visibility='workspace_members' OR "
        "EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)))",
        8, p, &r, e);
    if (st == BC_OK && (PQntuples(r) != 1 || strcmp(PQgetvalue(r, 0, 0), "t")))
        st = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    PQclear(r);
    return st;
}
static int entity_compare(const void *a, const void *b) {
    const Entity *x = a, *y = b;
    int order = strcmp(x->kind, y->kind);
    return order ? order : strcmp(x->id, y->id);
}
static Entity *entity_find(Candidate *c, const char *kind, const char *id) {
    Entity key = {.kind = kind, .id = id};
    return bsearch(&key, c->rows, c->count, sizeof(*c->rows), entity_compare);
}
static void candidate_free(Candidate *c) {
    for (size_t i = 0; i < c->count; i++)
        { free(c->rows[i].dependencies); bc_json_free(&c->rows[i].inventory_closure); }
    bc_api_inventory_sources_free(&c->inventory_sources);
    free(c->rows);
    *c = (Candidate){0};
}
static BcStatus entity_add(Candidate *c, const char *kind, yyjson_val *value, bool extra, BcError *e) {
    if (!bc_api_identifier(text(value, "id")))
        return bc_api_error(e, BC_INVALID_INPUT, "EXT_ENTITY_ID_INVALID");
    if (c->count >= 20000)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_ENTITY_LIMIT");
    if (c->count == c->capacity) {
        size_t cap = c->capacity ? c->capacity * 2 : 64;
        Entity *rows = realloc(c->rows, cap * sizeof(*rows));
        if (!rows)
            return bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
        c->rows = rows;
        c->capacity = cap;
    }
    Entity *row = &c->rows[c->count];
    *row = (Entity){.kind = kind, .id = text(value, "id"), .value = value, .extra = extra};
    BcStatus st = bc_schema_validate(c->schemas, "whole_life", kind, value, e);
    if (st == BC_OK)
        st =
            bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_WHOLE_LIFE, value, "record", row->hash, e);
    if (st == BC_OK)
        c->count++;
    return st;
}
static BcStatus dependency_add(Entity *row, const char *hash, BcError *e) {
    if (strlen(hash) != 64)
        return bc_api_error(e, BC_INVALID_INPUT, "EXT_DEPENDENCY_HASH_INVALID");
    if (row->dependency_count >= 100000)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_DEPENDENCY_LIMIT");
    if (row->dependency_count == row->dependency_capacity) {
        size_t cap = row->dependency_capacity ? row->dependency_capacity * 2 : 16;
        void *values = realloc(row->dependencies, cap * sizeof(*row->dependencies));
        if (!values)
            return bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
        row->dependencies = values;
        row->dependency_capacity = cap;
    }
    memcpy(row->dependencies[row->dependency_count++], hash, 65);
    return BC_OK;
}
static BcStatus target(Candidate *c, const char *ns, const char *kind, const char *id, const char *expected,
                       bool load, Target *out, BcError *e) {
    *out = (Target){0};
    if (!bc_api_identifier(id) || strlen(ns) >= sizeof(out->namespace_name) ||
        strlen(kind) >= sizeof(out->kind))
        return bc_api_error(e, BC_INVALID_INPUT, "EXT_TYPED_REFERENCE_INVALID");
    strcpy(out->namespace_name, ns);
    strcpy(out->kind, kind);
    strcpy(out->id, id);
    Entity *row = !strcmp(ns, "whole_life") ? entity_find(c, kind, id) : NULL;
    if (row) {
        if (expected && strcmp(expected, row->hash))
            return bc_api_error(e, BC_INVALID_INPUT, "EXT_REFERENCE_HASH_MISMATCH");
        strcpy(out->hash, row->hash);
        out->value = row->value;
        return BC_OK;
    }
    PGresult *r = NULL;
    BcStatus st = query(c->store,
                        load ? "SELECT content_hash,raw_bytes FROM carbon.records WHERE "
                               "workspace_id=$1::uuid AND project_id=$2::uuid AND namespace=$3 AND kind=$4 "
                               "AND id=$5::uuid AND octet_length(raw_bytes)<=16777216"
                             : "SELECT content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND "
                               "project_id=$2::uuid AND namespace=$3 AND kind=$4 AND id=$5::uuid",
                        5, (const char *[]){c->store->workspace, c->project, ns, kind, id}, &r, e);
    if (st == BC_OK && (PQntuples(r) != 1 || (expected && strcmp(expected, PQgetvalue(r, 0, 0)))))
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_REFERENCE_UNRESOLVED");
    if (st == BC_OK) {
        (void)snprintf(out->hash, sizeof(out->hash), "%s", PQgetvalue(r, 0, 0));
        if (load) {
            st = bc_api_bytea_json(r, 0, 1, &out->owned, e);
            out->value = yyjson_doc_get_root(out->owned.doc);
        }
    }
    PQclear(r);
    return st;
}
static BcStatus source(Candidate *c, Entity *owner, const char *id, const char *hash, bool publish,
                       BcError *e) {
    PGresult *r = NULL;
    BcStatus st = query(
        c->store,
        "WITH grants AS MATERIALIZED(SELECT artifact_id FROM carbon.artifact_grants WHERE "
        "workspace_id=$1::uuid AND project_id=$2::uuid AND actor_iss=$5 AND actor_sub=$6 AND active FOR "
        "SHARE) SELECT byte_length::text FROM carbon.artifacts a WHERE workspace_id=$1::uuid AND "
        "project_id=$2::uuid AND id=$3::uuid AND sha256=$4 AND(visibility='workspace_members' OR "
        "EXISTS(SELECT 1 FROM grants g WHERE g.artifact_id=a.id)) FOR SHARE OF a",
        6, (const char *[]){c->store->workspace, c->project, id, hash, c->store->issuer, c->store->subject},
        &r, e);
    if (st == BC_OK && PQntuples(r) != 1)
        st = bc_api_error(e, BC_INVALID_INPUT, "SOURCE_ACCESS_DENIED");
    char length[32] = {0};
    if (st == BC_OK)
        (void)snprintf(length, sizeof(length), "%s", PQgetvalue(r, 0, 0));
    PQclear(r);
    r = NULL;
    if (st == BC_OK && !publish)
        st = dependency_add(owner, hash, e);
    if (st == BC_OK && publish)
        st = query(c->store,
                   "INSERT INTO "
                   "carbon.whole_life_record_sources(workspace_id,project_id,record_kind,record_id,record_"
                   "hash,artifact_id,sha256,byte_length) "
                   "VALUES($1::uuid,$2::uuid,$3,$4::uuid,$5,$6::uuid,$7,$8::bigint) ON CONFLICT DO NOTHING",
                   8,
                   (const char *[]){c->store->workspace, c->project, owner->kind, owner->id, owner->hash, id,
                                    hash, length},
                   &r, e);
    PQclear(r);
    return st;
}
static BcStatus references(Candidate *c, Entity *owner, yyjson_val *v, size_t depth, bool publish,
                           BcError *e) {
    if (depth > 64 || ++c->steps > 2000000)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_REFERENCE_LIMIT");
    if (yyjson_is_obj(v)) {
        yyjson_val *definition = get(v, "definition"), *revision = get(v, "revision"), *id = get(v, "id");
        if (yyjson_obj_size(v) == 2 && yyjson_is_str(definition) &&
            (yyjson_is_obj(revision) || yyjson_is_str(id))) {
            const char *kind = yyjson_get_str(definition),
                       *identifier = revision ? text(revision, "id") : yyjson_get_str(id),
                       *expected = revision ? text(revision, "content_hash") : NULL;
            if (!strcmp(kind, "SourceArtifact"))
                return source(c, owner, identifier, expected ? expected : "", publish, e);
            Target found = {0};
            BcStatus st =
                target(c, revision ? "base" : "whole_life", kind, identifier, expected, false, &found, e);
            if (st == BC_OK && !publish)
                st = dependency_add(owner, found.hash, e);
            if (st == BC_OK && publish) {
                BcRecordRef from = {"whole_life", owner->kind, owner->id, owner->hash, "record"},
                            to = {found.namespace_name, found.kind, found.id, found.hash, "record"};
                st = bc_store_link(c->store, c->project, &from, "reference", &to, e);
            }
            if (st == BC_OK && !strcmp(kind, "Evidence")) {
                PGresult *r = NULL;
                st = query(c->store,
                           "SELECT projection->>'source_document_id',projection->>'source_content_hash' FROM "
                           "carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid AND "
                           "namespace='base' AND kind='Evidence' AND id=$3::uuid AND content_hash=$4",
                           4, (const char *[]){c->store->workspace, c->project, identifier, found.hash}, &r,
                           e);
                if (st == BC_OK && (PQntuples(r) != 1 || PQgetisnull(r, 0, 0) || PQgetisnull(r, 0, 1)))
                    st = bc_api_error(e, BC_INVALID_INPUT, "EXT_EVIDENCE_SOURCE_INVALID");
                if (st == BC_OK)
                    st = source(c, owner, PQgetvalue(r, 0, 0), PQgetvalue(r, 0, 1), publish, e);
                PQclear(r);
            }
            bc_json_free(&found.owned);
            if (st != BC_OK)
                return st;
        }
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&it))) {
            BcStatus st = references(c, owner, yyjson_obj_iter_get_val(key), depth + 1, publish, e);
            if (st != BC_OK)
                return st;
        }
    } else if (yyjson_is_arr(v)) {
        yyjson_arr_iter it = yyjson_arr_iter_with(v);
        yyjson_val *item;
        while ((item = yyjson_arr_iter_next(&it))) {
            BcStatus st = references(c, owner, item, depth + 1, publish, e);
            if (st != BC_OK)
                return st;
        }
    }
    return BC_OK;
}
/* SourcePins live in a typed canonical source string, outside the ordinary
 * object reference walker. Resolve that explicit contract before accepting a
 * Context, then publish only Context/provenance links to those exact facts. */
static BcStatus inventory_references(Candidate *c, Entity *row, bool publish, BcError *e) {
    if (strcmp(row->kind, "ProjectContext"))
        return BC_OK;
    BcStatus st = BC_OK;
    if (!publish) {
        bool inventory = false;
        yyjson_arr_iter refs = yyjson_arr_iter_with(get(row->value, "evidence_refs"));
        yyjson_val *v;
        while (st == BC_OK && (v = yyjson_arr_iter_next(&refs))) {
            yyjson_val *revision = get(v, "revision");
            PGresult *r = NULL;
            st = query(c->store,
                "SELECT a.media_type FROM carbon.records r JOIN carbon.artifacts a ON"
                "(a.workspace_id,a.project_id,a.id,a.sha256)=(r.workspace_id,r.project_id,"
                "(r.projection->>'source_document_id')::uuid,r.projection->>'source_content_hash') "
                "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='base' "
                "AND r.kind='Evidence' AND r.id=$3::uuid AND r.content_hash=$4",
                4, (const char *[]){c->store->workspace,c->project,text(revision,"id"),text(revision,"content_hash")}, &r,e);
            if (st == BC_OK && PQntuples(r) == 1 && !strcmp(PQgetvalue(r,0,0),BC_INVENTORY_DECLARATION_MEDIA_TYPE))
                inventory = true;
            PQclear(r);
        }
        if (st != BC_OK || !inventory)
            return st;
        if (!c->inventory_sources_loaded) {
            st = bc_api_inventory_sources_load(NULL,c->store,c->schemas,c->project,c->project_revision,
                                               &c->inventory_sources,e);
            if (st == BC_OK)
                c->inventory_sources_loaded = true;
        }
        BcCalculationDiagnostics diagnostics = {0};
        if (st == BC_OK)
            st = bc_inventory_context_closure(c->store->allocator,c->schemas,row->value,
                yyjson_doc_get_root(c->inventory_sources.base_context.doc),
                yyjson_doc_get_root(c->inventory_sources.resources.doc),
                yyjson_doc_get_root(c->inventory_sources.support.doc),NULL,&diagnostics,&row->inventory_closure,e);
    }
    if (st != BC_OK || !row->inventory_closure.doc)
        return st;
    yyjson_val *closure = yyjson_doc_get_root(row->inventory_closure.doc), *v;
    yyjson_arr_iter hashes = yyjson_arr_iter_with(get(closure,"dependency_hashes"));
    while (!publish && st == BC_OK && (v = yyjson_arr_iter_next(&hashes)))
        st = dependency_add(row, yyjson_get_str(v), e);
    const char *arrays[] = {"member_refs","support_refs","evidence_refs","review_refs"};
    for (size_t k=0; st == BC_OK && k<4; ++k) {
        yyjson_arr_iter refs = yyjson_arr_iter_with(get(closure,arrays[k]));
        while (st == BC_OK && (v=yyjson_arr_iter_next(&refs))) {
            yyjson_val *revision = k<2 ? get(v,"revision") : v;
            const char *ns = k>=2 || !strcmp(text(v,"namespace"),"base") ? "base" : "whole_life";
            const char *kind = k==2 ? "Evidence" : k==3 ? "ReviewDecision" : text(v,"definition");
            Target found = {0};
            st = target(c,ns,kind,text(revision,"id"),text(revision,"content_hash"),false,&found,e);
            if (st == BC_OK && publish) {
                BcRecordRef from={"whole_life",row->kind,row->id,row->hash,"record"},
                            to={ns,kind,found.id,found.hash,"record"};
                st=bc_store_link(c->store,c->project,&from,k==3?"inventory_anchor_review":"inventory_source",&to,e);
            }
            if (st == BC_OK && k==2) {
                yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
                yyjson_mut_val *reference=d?yyjson_mut_obj(d):NULL;
                bool ok=reference && bc_api_put_string(d,reference,"definition","Evidence") &&
                    yyjson_mut_obj_add_val(d,reference,"revision",yyjson_val_mut_copy(d,revision));
                BcJson parsed={0};
                if(d)yyjson_mut_doc_set_root(d,reference);
                st=ok?freeze(d,&parsed,e):bc_api_error(e,BC_OUT_OF_MEMORY,"EXT_MEMORY");
                if(st==BC_OK)st=references(c,row,yyjson_doc_get_root(parsed.doc),0,publish,e);
                bc_json_free(&parsed);yyjson_mut_doc_free(d);
            }
            bc_json_free(&found.owned);
        }
    }
    return st;
}
static BcStatus interpreted_hash(yyjson_val *subject, char hash[65], BcError *e) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    if (!d)
        return bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    yyjson_mut_val *v = yyjson_val_mut_copy(d, subject);
    yyjson_mut_doc_set_root(d, v);
    if (v)
        yyjson_mut_obj_remove_key(v, "review_ref");
    BcJson json = {0};
    BcStatus st = v ? freeze(d, &json, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    if (st == BC_OK)
        st = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(json.doc),
                                 "record", hash, e);
    bc_json_free(&json);
    yyjson_mut_doc_free(d);
    return st;
}
static bool hash_present(yyjson_val *values, const char *hash) {
    yyjson_arr_iter it = yyjson_arr_iter_with(values);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (yyjson_equals_str(v, hash))
            return true;
    return false;
}
static BcStatus review_validate(Candidate *c, Entity *row, BcError *e) {
    yyjson_val *review = row->value, *subject = get(review, "reviewed_subject");
    Target target_record = {0};
    BcStatus st = target(c, "whole_life", text(subject, "definition"), text(subject, "id"), NULL, true,
                         &target_record, e);
    char hash[65];
    if (st == BC_OK)
        st = interpreted_hash(target_record.value, hash, e);
    if (st == BC_OK && strcmp(hash, text(review, "interpreted_value_hash")))
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_REVIEW_SUBJECT_HASH_MISMATCH");
    yyjson_val *deps = get(review, "dependency_hashes"),
               *evidence = get(target_record.value, "evidence_refs");
    yyjson_arr_iter it = yyjson_arr_iter_with(evidence);
    yyjson_val *v;
    while (st == BC_OK && (v = yyjson_arr_iter_next(&it)))
        if (!hash_present(deps, text(get(v, "revision"), "content_hash")))
            st = bc_api_error(e, BC_INVALID_INPUT, "EXT_REVIEW_DEPENDENCY_MISMATCH");
    const char *kind = target_record.kind;
    if (st == BC_OK && !strcmp(kind, "OperationalModelRevision") &&
        !hash_present(deps, text(target_record.value, "model_input_hash")))
        st = bc_api_error(e, BC_INVALID_INPUT, "EXT_REVIEW_DEPENDENCY_MISMATCH");
    if (st == BC_OK && (!strcmp(kind, "ModuleMapping") || !strcmp(kind, "EnergySourceAllocation"))) {
        if (!c->units)
            st = bc_api_error(e, BC_INVALID_INPUT, "EXT_REVIEW_UNIT_CONTEXT_UNRESOLVED");
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *p = d ? yyjson_mut_obj(d) : NULL;
        bool ok = st == BC_OK && p && yyjson_mut_obj_add_val(d, p, "units", yyjson_val_mut_copy(d, c->units));
        if (d)
            yyjson_mut_doc_set_root(d, p);
        BcJson j = {0};
        if (st == BC_OK)
            st = ok ? freeze(d, &j, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
        if (st == BC_OK)
            st = bc_canonical_digest(&bc_system_allocator, BC_CANONICAL_WHOLE_LIFE,
                                     yyjson_doc_get_root(j.doc), "record", hash, e);
        if (st == BC_OK && !hash_present(deps, hash))
            st = bc_api_error(e, BC_INVALID_INPUT, "EXT_REVIEW_DEPENDENCY_MISMATCH");
        bc_json_free(&j);
        yyjson_mut_doc_free(d);
        const char *fields[] = {"source_ref", "event_ref", "origin", "factor"};
        for (size_t i = 0; st == BC_OK && i < 4; i++) {
            yyjson_val *ref = get(target_record.value, fields[i]);
            if (!ref)
                continue;
            if (get(ref, "target"))
                ref = get(ref, "target");
            const char *ns = get(ref, "revision") ? "base" : "whole_life";
            Target dependency = {0};
            st = target(c, ns, text(ref, "definition"),
                        get(ref, "revision") ? text(get(ref, "revision"), "id") : text(ref, "id"),
                        get(ref, "revision") ? text(get(ref, "revision"), "content_hash") : NULL, false,
                        &dependency, e);
            if (st == BC_OK && !hash_present(deps, dependency.hash))
                st = bc_api_error(e, BC_INVALID_INPUT, "EXT_REVIEW_DEPENDENCY_MISMATCH");
            bc_json_free(&dependency.owned);
        }
    }
    bc_json_free(&target_record.owned);
    return st;
}
static BcStatus current_review(Candidate *c, Entity *row, bool explicit_review, bool *accepted, BcError *e) {
    *accepted = false;
    yyjson_val *subject = explicit_review ? get(row->value, "reviewed_subject") : NULL;
    const char *kind = explicit_review ? text(subject, "definition") : row->kind,
               *id = explicit_review ? text(subject, "id") : row->id;
    char slot[128], interpreted[65] = {0};
    (void)snprintf(slot, sizeof(slot), "review.%s", kind);
    BcStatus st = explicit_review ? BC_OK : interpreted_hash(row->value, interpreted, e);
    PGresult *r = NULL;
    if (st == BC_OK)
        st = query(
            c->store,
            "SELECT "
            "h.record_kind,h.record_id::text,h.content_hash,convert_from(r.raw_bytes,'UTF8')::jsonb->>'"
            "decision',CASE WHEN h.record_kind='InputAcceptanceReview' THEN "
            "convert_from(r.raw_bytes,'UTF8')::jsonb#>>'{subject,revision,content_hash}' ELSE "
            "convert_from(r.raw_bytes,'UTF8')::jsonb->>'interpreted_value_hash' END,r.raw_bytes FROM carbon.heads h JOIN "
            "carbon.records r "
            "ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(h.workspace_id,h."
            "project_id,h.namespace,h.record_kind,h.record_id,h.content_hash) WHERE h.workspace_id=$1::uuid "
            "AND h.project_id=$2::uuid AND h.namespace='whole_life' AND h.slot_kind=$3 AND "
            "h.slot_id=$4::uuid AND h.record_kind IN('InputAcceptanceReview','InputReviewDecision') AND "
            "octet_length(r.raw_bytes)<=16777216 FOR SHARE OF h",
            4, (const char *[]){c->store->workspace, c->project, slot, id}, &r, e);
    if (st == BC_OK && PQntuples(r) == 1) {
        if (explicit_review)
            *accepted = !strcmp(PQgetvalue(r, 0, 0), "InputReviewDecision") &&
                        !strcmp(PQgetvalue(r, 0, 1), row->id) && !strcmp(PQgetvalue(r, 0, 2), row->hash);
        else
            *accepted =
                !strcmp(PQgetvalue(r, 0, 3), "accepted") &&
                !strcmp(PQgetvalue(r, 0, 4),
                        !strcmp(PQgetvalue(r, 0, 0), "InputAcceptanceReview") ? row->hash : interpreted);
        if (*accepted && row->inventory_closure.doc) {
            if (strcmp(PQgetvalue(r,0,0),"InputAcceptanceReview"))
                *accepted=false;
            else {
                BcJson review={0};
                st=bc_api_bytea_json(r,0,5,&review,e);
                yyjson_val *v=yyjson_doc_get_root(review.doc),*review_subject=get(v,"subject"),*deps=get(v,"dependency_hashes");
                if(st==BC_OK)st=bc_schema_validate(c->schemas,"whole_life_rt","InputAcceptanceReview",v,e);
                if(st==BC_OK && (strcmp(text(review_subject,"definition"),row->kind) ||
                    strcmp(text(get(review_subject,"revision"),"id"),row->id) ||
                    strcmp(text(v,"interpreted_value_hash"),interpreted)))
                    *accepted=false;
                yyjson_val *closure=yyjson_doc_get_root(row->inventory_closure.doc),*hash;
                yyjson_arr_iter required=yyjson_arr_iter_with(get(closure,"dependency_hashes"));
                while(st==BC_OK && *accepted && (hash=yyjson_arr_iter_next(&required)))
                    if(!hash_present(deps,yyjson_get_str(hash)))
                        *accepted=false;
                bc_json_free(&review);
            }
        }
    }
    PQclear(r);
    return st;
}
static BcStatus review_head(Candidate *c, const char *kind, const char *subject_id, const BcRecordRef *next,
                            BcError *e) {
    char slot[128];
    (void)snprintf(slot, sizeof(slot), "review.%s", kind);
    PGresult *r = NULL;
    BcStatus st = query(
        c->store,
        "SELECT record_kind,record_id::text,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid AND "
        "project_id=$2::uuid AND namespace='whole_life' AND slot_kind=$3 AND slot_id=$4::uuid FOR UPDATE",
        4, (const char *[]){c->store->workspace, c->project, slot, subject_id}, &r, e);
    BcRecordRef old = {"whole_life", NULL, NULL, NULL, "record"};
    bool found = st == BC_OK && PQntuples(r) == 1;
    if (found) {
        old.kind = PQgetvalue(r, 0, 0);
        old.id = PQgetvalue(r, 0, 1);
        old.hash = PQgetvalue(r, 0, 2);
    }
    BcSlot head = {"whole_life", slot, subject_id};
    if (st == BC_OK &&
        (!found || strcmp(old.kind, next->kind) || strcmp(old.id, next->id) || strcmp(old.hash, next->hash)))
        st = bc_store_head_cas(c->store, c->project, &head, found ? &old : NULL, next, e);
    PQclear(r);
    return st;
}
static int hash_compare(const void *a, const void *b) {
    return memcmp(a, b, 64);
}
static BcStatus acceptance_publish(Candidate *c, Entity *row, const BcRecordRef *resource, BcError *e) {
    if (!row->needs_acceptance)
        return BC_OK;
    char id[37] = {0}, now[32] = {0}, hash[65] = {0}, interpreted[65] = {0};
    BcStatus st = bc_api_new_id(id, e);
    if (st == BC_OK && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (st == BC_OK)
        st = interpreted_hash(row->value, interpreted, e);
    if (row->dependency_count > 1)
        qsort(row->dependencies, row->dependency_count, sizeof(*row->dependencies), hash_compare);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL, *subject = d ? yyjson_mut_obj(d) : NULL,
                   *revision = d ? yyjson_mut_obj(d) : NULL, *actor = d ? yyjson_mut_obj(d) : NULL,
                   *rp = d ? yyjson_mut_obj(d) : NULL, *deps = d ? yyjson_mut_arr(d) : NULL;
    bool ok = v && subject && revision && actor && rp && deps;
    for (size_t i = 0; ok && i < row->dependency_count; i++)
        if (!i || strcmp(row->dependencies[i - 1], row->dependencies[i]))
            ok = yyjson_mut_arr_add_strcpy(d, deps, row->dependencies[i]);
    ok = ok && bc_api_put_string(d, v, "id", id) &&
         bc_api_put_string(d, v, "workspace_id", c->store->workspace) &&
         bc_api_put_string(d, v, "project_id", c->project) && bc_api_put_string(d, v, "created_at", now) &&
         bc_api_put_string(d, v, "created_by", c->store->subject) &&
         bc_api_put_string(d, subject, "namespace", "whole_life") &&
         bc_api_put_string(d, subject, "definition", row->kind) &&
         bc_api_put_string(d, revision, "id", row->id) &&
         bc_api_put_string(d, revision, "content_hash", row->hash) &&
         yyjson_mut_obj_add_val(d, subject, "revision", revision) &&
         yyjson_mut_obj_add_val(d, v, "subject", subject) &&
         bc_api_put_string(d, v, "interpreted_value_hash", interpreted) &&
         yyjson_mut_obj_add_val(d, v, "dependency_hashes", deps) &&
         bc_api_put_string(d, v, "decision", "accepted") &&
         bc_api_put_string(d, actor, "issuer", c->store->issuer) &&
         bc_api_put_string(d, actor, "subject", c->store->subject) &&
         yyjson_mut_obj_add_val(d, v, "actor", actor) &&
         bc_api_put_string(d, v, "operation", "accept_whole_life_resource_input") &&
         yyjson_mut_obj_add_val(d, v, "reason", yyjson_val_mut_copy(d, c->reason)) &&
         bc_api_put_string(d, rp, "id", resource->id) &&
         bc_api_put_string(d, rp, "content_hash", resource->hash) &&
         yyjson_mut_obj_add_val(d, v, "resource_revision", rp);
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (st == BC_OK)
        st = ok ? seal(d, hash, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
    BcJson parsed = {0};
    if (st == BC_OK)
        st = freeze(d, &parsed, e);
    if (st == BC_OK)
        st = bc_schema_validate(c->schemas, "whole_life_rt", "InputAcceptanceReview",
                                yyjson_doc_get_root(parsed.doc), e);
    if (st == BC_OK)
        st = record(c->store, c->project, "InputAcceptanceReview", yyjson_doc_get_root(parsed.doc), hash, e);
    BcRecordRef review = {"whole_life", "InputAcceptanceReview", id, hash, "record"},
                subject_ref = {"whole_life", row->kind, row->id, row->hash, "record"};
    if (st == BC_OK)
        st = bc_store_link(c->store, c->project, &review, "subject", &subject_ref, e);
    if (st == BC_OK)
        st = review_head(c, row->kind, row->id, &review, e);
    bc_json_free(&parsed);
    yyjson_mut_doc_free(d);
    return st;
}
static BcStatus candidate_prepare(Candidate *c, yyjson_val *payload, const BcWholeLifeExtraEntity *extra,
                                  size_t extra_count, BcError *e) {
    BcStatus st = BC_OK;
    for (size_t i = 0; st == BC_OK && i < sizeof(bindings) / sizeof(bindings[0]); i++) {
        yyjson_arr_iter it = yyjson_arr_iter_with(get(payload, bindings[i].array));
        yyjson_val *v;
        while (st == BC_OK && (v = yyjson_arr_iter_next(&it)))
            st = entity_add(c, bindings[i].kind, v, false, e);
    }
    for (size_t i = 0; st == BC_OK && i < extra_count; i++)
        st = entity_add(c, extra[i].definition, extra[i].value, true, e);
    if (st != BC_OK)
        return st;
    if (c->count > 1)
        qsort(c->rows, c->count, sizeof(*c->rows), entity_compare);
    for (size_t i = 1; i < c->count; i++)
        if (!entity_compare(c->rows + i - 1, c->rows + i))
            return bc_api_error(e, BC_INVALID_INPUT, "EXT_DUPLICATE_ENTITY_ID");
    for (size_t i = 0; st == BC_OK && i < c->count; i++) {
        Entity *row = c->rows + i;
        PGresult *r = NULL;
        st = query(c->store,
                   "SELECT content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND "
                   "project_id=$2::uuid AND namespace='whole_life' AND kind=$3 AND id=$4::uuid",
                   4, (const char *[]){c->store->workspace, c->project, row->kind, row->id}, &r, e);
        if (st == BC_OK && PQntuples(r) && strcmp(PQgetvalue(r, 0, 0), row->hash))
            st = bc_api_error(e, BC_CONFLICT, "EXT_ENTITY_IMMUTABLE");
        PQclear(r);
        if (st == BC_OK)
            st = references(c, row, row->value, 0, false, e);
        if (st == BC_OK)
            st = inventory_references(c,row,false,e);
        bool explicit_review = !strcmp(row->kind, "InputReviewDecision"), accepted = false;
        if (st == BC_OK && (explicit_review || !strcmp(text(row->value, "review_state"), "accepted"))) {
            st = current_review(c, row, explicit_review, &accepted, e);
            if (st == BC_OK && !accepted) {
                st = bc_store_require_role(c->store, BC_ROLE_REVIEWER, e);
                if (st == BC_OK && explicit_review &&
                    !yyjson_equals_str(get(row->value, "actor"), c->store->subject))
                    st = bc_api_error(e, BC_INVALID_INPUT, "EXT_REVIEW_ACTOR_MISMATCH");
                if (st == BC_OK)
                    row->needs_acceptance = !explicit_review;
            }
            if (st == BC_OK && explicit_review)
                st = review_validate(c, row, e);
        }
    }
    if (st == BC_OK)
        st = bc_store_require_role(c->store, BC_ROLE_EDITOR, e);
    return st;
}
static BcStatus candidate_publish(Candidate *c, const BcRecordRef *resource, BcError *e) {
    BcStatus st = BC_OK;
    for (size_t i = 0; st == BC_OK && i < c->count; i++)
        st = record(c->store, c->project, c->rows[i].kind, c->rows[i].value, c->rows[i].hash, e);
    c->steps = 0;
    for (size_t i = 0; st == BC_OK && i < c->count; i++) {
        Entity *row = c->rows + i;
        st = references(c, row, row->value, 0, true, e);
        if (st == BC_OK)
            st = inventory_references(c,row,true,e);
        if (st == BC_OK && !row->extra) {
            BcRecordRef entity = {"whole_life", row->kind, row->id, row->hash, "record"};
            st = bc_store_link(c->store, c->project, resource, "entity", &entity, e);
        }
    }
    for (size_t i = 0; st == BC_OK && i < c->count; i++)
        if (strcmp(c->rows[i].kind, "InputReviewDecision"))
            st = acceptance_publish(c, c->rows + i, resource, e);
    /* Explicit review decisions win over generic accepted-value authoring. */
    for (size_t i = 0; st == BC_OK && i < c->count; i++) {
        Entity *row = c->rows + i;
        if (strcmp(row->kind, "InputReviewDecision"))
            continue;
        yyjson_val *subject = get(row->value, "reviewed_subject");
        BcRecordRef review = {"whole_life", "InputReviewDecision", row->id, row->hash, "record"};
        st = review_head(c, text(subject, "definition"), text(subject, "id"), &review, e);
    }
    return st;
}
static BcStatus next_version(yyjson_val *old, uint64_t *version, BcError *e) {
    *version = 1;
    if (!old)
        return BC_OK;
    BcStringView number = bc_json_number(get(old, "version"));
    char value[32];
    if (!number.data || !number.len || number.len >= sizeof(value))
        return bc_api_error(e, BC_STORAGE_FAILURE, "EXT_VERSION_INVALID");
    memcpy(value, number.data, number.len);
    value[number.len] = 0;
    errno = 0;
    char *end = NULL;
    unsigned long long previous = strtoull(value, &end, 10);
    if (errno || !end || *end || !previous || previous >= 9007199254740991ULL)
        return bc_api_error(e, BC_RESOURCE_LIMIT, "EXT_VERSION_LIMIT");
    *version = (uint64_t)previous + 1;
    return BC_OK;
}
static BcStatus resource_slot(BcArtifactStore *artifacts, BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                              const char *project, const char *type, yyjson_val *body,
                              const BcWholeLifeExtraEntity *extra, size_t extra_count, yyjson_val *units,
                              const char *operation, BcApiResponse *out, BcError *e) {
    if (!s || !s->authorized || !req || !bc_api_identifier(project) || !type || !resource_type(type))
        return bc_api_error(e, BC_INVALID_INPUT, "EXT_RESOURCE_ARGUMENT");
    if (!strcmp(type, "mapping_rules"))
        return bc_api_error(e, BC_CAPABILITY_UNAVAILABLE, "MAPPING_RESOURCE_ADAPTER_REQUIRED");
    bool writing =
             !strcmp(req->method, "PUT") || !strcmp(operation, "configureWholeLifePolicyReviewResource"),
         found = false, replayed = false;
    BcStatus st = writing ? bc_store_require_role(s, BC_ROLE_EDITOR, e) : BC_OK;
    if (st == BC_OK && writing)
        st = bc_schema_validate(schemas, "whole_life", "ResourceWriteRequest", body, e);
    yyjson_val *replacement = get(body, "replacement");
    if (st == BC_OK && writing && strcmp(type, text(replacement, "resource_type")))
        st = bc_api_error(e, BC_INVALID_INPUT, "RESOURCE_TYPE_MISMATCH");
    char request_hash[65];
    if (st == BC_OK && writing)
        st = bc_api_replay(s, req, operation, req->path, body, request_hash, &replayed, out, e);
    if (st != BC_OK)
        return st;
    if (replayed) {
        BcJson old = {0};
        st = bc_json_parse(&bc_system_allocator, out->body.data, out->body.len, NULL, &old, e);
        yyjson_val *v = yyjson_doc_get_root(old.doc);
        BcRecordRef ref = {"whole_life", "ExtensionResourceRevision", text(v, "id"), text(v, "content_hash"),
                           "record"};
        if (st == BC_OK)
            st = bc_api_whole_life_record_access(s, project, &ref, e);
        if (st == BC_OK && writing)
            st = bc_operational_sources_review(s, schemas, artifacts, project, get(v, "payload"), NULL, e);
        if (st == BC_OK && writing) st = bc_pv_numeric_sources_review(s,schemas,artifacts,project,get(v, "payload"),NULL,e);
        bc_json_free(&old);
        if (st == BC_OK)
            (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
        return st;
    }
    BcJson current = {0}, old = {0};
    BcApiResponse before = {0};
    st = writing ? lock_project(s, project, &current, e) : bc_api_get_project(s, project, &current, e);
    if (st == BC_OK)
        st = resource_get(s, project, type, &old, &found, e);
    yyjson_val *previous = old.doc ? yyjson_doc_get_root(old.doc) : NULL;
    if (st == BC_OK && previous) {
        BcRecordRef ref = {"whole_life", "ExtensionResourceRevision", text(previous, "id"),
                           text(previous, "content_hash"), "record"};
        st = bc_api_whole_life_record_access(s, project, &ref, e);
    }
    if (st == BC_OK)
        st = slot_response(schemas, project, type, previous, writing ? &before : out, e);
    if (st == BC_OK && writing && (!req->if_match || !req->if_match[0]))
        st = bc_api_error(e, BC_INVALID_INPUT, "IF_MATCH_REQUIRED");
    if (st == BC_OK && writing) {
        char expected[68];
        (void)snprintf(expected, sizeof(expected), "\"%s\"", text(body, "expected_slot_etag"));
        yyjson_val *pin_value = get(body, "expected_current_revision");
        if (strcmp(req->if_match, expected) || strcmp(req->if_match, before.etag))
            st = bc_api_error(e, BC_CONFLICT, "IF_MATCH_FAILED");
        else if ((found &&
                  (!yyjson_is_obj(pin_value) || strcmp(text(pin_value, "id"), text(previous, "id")) ||
                   strcmp(text(pin_value, "content_hash"), text(previous, "content_hash")))) ||
                 (!found && !yyjson_is_null(pin_value)))
            st = bc_api_error(e, BC_CONFLICT, "RESOURCE_PREVIOUS_REVISION_MISMATCH");
    }
    Candidate candidate = {
        .store = s, .schemas = schemas, .project = project, .reason = get(body, "reason"), .units = units,
        .project_revision = yyjson_doc_get_root(current.doc)};
    char id[37] = {0}, now[32] = {0}, hash[65] = {0};
    uint64_t version = 1;
    yyjson_mut_doc *d = NULL;
    BcJson sealed = {0};
    if (st == BC_OK && writing)
        st = candidate_prepare(&candidate, get(replacement, "payload"), extra, extra_count, e);
    if (st == BC_OK && writing)
        st = bc_operational_sources_review(s, schemas, artifacts, project, get(replacement, "payload"), NULL, e);
    if (st == BC_OK && writing) st = bc_pv_numeric_sources_review(s,schemas,artifacts,project,get(replacement, "payload"),NULL,e);
    if (st == BC_OK && writing)
        st = next_version(previous, &version, e);
    if (st == BC_OK && writing)
        st = bc_api_new_id(id, e);
    if (st == BC_OK && writing && !bc_api_timestamp(now))
        st = bc_api_error(e, BC_INTERNAL_ERROR, "CLOCK_UNAVAILABLE");
    if (st == BC_OK && writing) {
        d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
        bool ok =
            v && bc_api_put_string(d, v, "id", id) && bc_api_put_string(d, v, "workspace_id", s->workspace) &&
            bc_api_put_string(d, v, "project_id", project) &&
            bc_api_put_string(d, v, "resource_type", type) && bc_api_put_string(d, v, "created_at", now) &&
            bc_api_put_string(d, v, "created_by", s->subject) &&
            yyjson_mut_obj_add_uint(d, v, "version", version) &&
            yyjson_mut_obj_add_bool(d, v, "immutable", true) &&
            yyjson_mut_obj_add_val(d, v, "parent_revision", pin(d, previous)) &&
            bc_api_copy_member(d, v, "payload", replacement);
        if (d)
            yyjson_mut_doc_set_root(d, v);
        st = ok ? seal(d, hash, e) : bc_api_error(e, BC_OUT_OF_MEMORY, "EXT_MEMORY");
        if (st == BC_OK)
            st = freeze(d, &sealed, e);
        if (st == BC_OK)
            st = bc_schema_validate(schemas, "whole_life", "ExtensionResourceRevision",
                                    yyjson_doc_get_root(sealed.doc), e);
        if (st == BC_OK)
            st = record(s, project, "ExtensionResourceRevision", yyjson_doc_get_root(sealed.doc), hash, e);
        BcRecordRef resource = {"whole_life", "ExtensionResourceRevision", id, hash, "record"};
        if (st == BC_OK)
            st = candidate_publish(&candidate, &resource, e);
        if (st == BC_OK) {
            char slot[128];
            (void)snprintf(slot, sizeof(slot), "resource.%s", type);
            BcSlot head = {"whole_life", slot, project};
            BcRecordRef prior = {"whole_life", "ExtensionResourceRevision", text(previous, "id"),
                                 text(previous, "content_hash"), "record"};
            st = bc_store_head_cas(s, project, &head, found ? &prior : NULL, &resource, e);
        }
        if (st == BC_OK)
            st = bc_api_project_advance(s, schemas, project, &current, e);
        if (st == BC_OK)
            st = bc_api_whole_life_record_access(s, project, &resource, e);
        if (st == BC_OK)
            st = bc_api_json_response_for(schemas, "whole_life", "ExtensionResourceRevision", &sealed, 201,
                                          out, e);
        if (st == BC_OK)
            st = bc_store_idempotency_finish(s, operation, req->path, req->idempotency_key, request_hash, 201,
                                             (BcStringView){out->body.data, out->body.len}, e);
    }
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    candidate_free(&candidate);
    bc_json_free(&sealed);
    yyjson_mut_doc_free(d);
    bc_api_response_free(&before);
    bc_json_free(&old);
    bc_json_free(&current);
    return st;
}
BcStatus bc_api_whole_life_resource_slot(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                         const char *project, const char *type, yyjson_val *body,
                                         BcApiResponse *out, BcError *e) {
    return resource_slot(NULL, s, schemas, req, project, type, body, NULL, 0, NULL, "putWholeLifeResource", out, e);
}
BcStatus bc_api_whole_life_resource_slot_with_sources(BcArtifactStore *artifacts, BcStore *s,
                                                      BcSchemaRegistry *schemas, const BcApiRequest *req,
                                                      const char *project, const char *type, yyjson_val *body,
                                                      BcApiResponse *out, BcError *e) {
    return resource_slot(artifacts, s, schemas, req, project, type, body, NULL, 0, NULL,
                         "putWholeLifeResource", out, e);
}
BcStatus bc_api_whole_life_resource_configure(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                              const char *project, yyjson_val *body,
                                              const BcWholeLifeExtraEntity *extra, size_t n,
                                              yyjson_val *units, BcApiResponse *out, BcError *e) {
    if (strcmp(text(get(body, "replacement"), "resource_type"), "operational_models"))
        return bc_api_error(e, BC_INVALID_INPUT, "POLICY_REVIEW_RESOURCE_TYPE_INVALID");
    return resource_slot(NULL, s, schemas, req, project, "operational_models", body, extra, n, units,
                         "configureWholeLifePolicyReviewResource", out, e);
}
BcStatus bc_api_whole_life_resource_configure_with_sources(
    BcArtifactStore *artifacts, BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
    const char *project, yyjson_val *body, const BcWholeLifeExtraEntity *extra, size_t n,
    yyjson_val *units, BcApiResponse *out, BcError *e) {
    if (strcmp(text(get(body, "replacement"), "resource_type"), "operational_models"))
        return bc_api_error(e, BC_INVALID_INPUT, "POLICY_REVIEW_RESOURCE_TYPE_INVALID");
    return resource_slot(artifacts, s, schemas, req, project, "operational_models", body, extra, n, units,
                         "configureWholeLifePolicyReviewResource", out, e);
}
BcStatus bc_api_whole_life_resource_revision(BcStore *s, BcSchemaRegistry *schemas, const BcApiRequest *req,
                                             const char *id, BcApiResponse *out, BcError *e) {
    (void)req;
    BcJson json = {0};
    char project[37];
    BcStatus st = bc_api_record_lookup(s, "whole_life", "ExtensionResourceRevision", id, &json, project, e);
    yyjson_val *v = yyjson_doc_get_root(json.doc);
    BcRecordRef ref = {"whole_life", "ExtensionResourceRevision", text(v, "id"), text(v, "content_hash"),
                       "record"};
    if (st == BC_OK)
        st = bc_api_whole_life_record_access(s, project, &ref, e);
    if (st == BC_OK)
        st = bc_api_json_response_for(schemas, "whole_life", "ExtensionResourceRevision", &json, 200, out, e);
    if (st == BC_OK)
        (void)snprintf(out->authorized_project, sizeof(out->authorized_project), "%s", project);
    bc_json_free(&json);
    return st;
}
