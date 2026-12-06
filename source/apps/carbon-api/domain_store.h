#ifndef BC_DOMAIN_STORE_H
#define BC_DOMAIN_STORE_H
#include "internal.h"
typedef struct {
    char namespace_name[17], kind[101], hash[65];
    BcJson owned;
    yyjson_val *value;
    bool proposed, library, physical_witness_only;
} BcDomainEntry;
typedef struct {
    BcStore *store;
    BcSchemaRegistry *schemas;
    const char *project_id;
    BcDomainEntry *entries;
    size_t count, capacity, byte_count, dependency_count;
    size_t *index;
    bool physical_override_witness;
} BcDomainGraph;
void bc_domain_graph_free(BcDomainGraph *);
/* Active roots and exact immutable dependency edges only; arbitrary project
 * history is not an input source. The selected profile/registry is immutable. */
BcStatus bc_domain_graph_load(BcStore *, BcSchemaRegistry *, const char *, yyjson_val *, BcDomainGraph *,
                              BcError *);
BcStatus bc_domain_graph_load_revision(BcStore *, BcSchemaRegistry *, const char *, yyjson_val *,
                                       const BcRecordRef *, BcDomainGraph *, BcError *);
/* Current native V2 calculation only. document and stored_bytes come from the
 * same exact DB head read, never an HTTP-authored Scenario. The document stays
 * alive through graph_free; its root is borrowed, not owned by the graph.
 * Bytes are borrowed only during this call. A non-V2 profile returns handled
 * false with an empty graph, so the caller uses the unchanged legacy loader. */
BcStatus bc_domain_graph_load_current_v2_scenario(BcStore *, BcSchemaRegistry *, const char *,
                                                  yyjson_val *project, const BcRecordRef *,
                                                  const BcJson *document, BcStringView stored_bytes,
                                                  bool *handled, BcDomainGraph *, BcError *);
BcStatus bc_domain_graph_add(BcDomainGraph *, const char *, const char *, yyjson_val *, bool, bool,
                             BcError *);
const BcDomainEntry *bc_domain_graph_find(const BcDomainGraph *, const char *, const char *, const char *);
BcStatus bc_domain_graph_publish(BcDomainGraph *, const BcRecordRef *, BcError *);
BcStatus bc_domain_payload_add(BcDomainGraph *, const char *, yyjson_val *, BcError *);
#endif
