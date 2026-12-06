#ifndef BC_SCENARIO_GRAPH_H
#define BC_SCENARIO_GRAPH_H
typedef struct {
    size_t from, to;
    yyjson_val *value;
} ScGraphEdge;
typedef struct {
    ScIndexEntry *nodes;
    ScGraphEdge *edges;
    size_t node_count, edge_count;
} ScGraph;
static inline void sc_graph_free(BcAllocator *a, ScGraph *graph) {
    bc_free(a, graph->nodes);
    bc_free(a, graph->edges);
    *graph = (ScGraph){0};
}
static inline size_t sc_graph_node(ScGraph *g, yyjson_val *id) {
    size_t i = sc_index_lower(g->nodes, g->node_count, "node", bc_json_string(id));
    return i < g->node_count && seq(sf(g->nodes[i].value, "node_id"), id) ? g->nodes[i].position
                                                                          : g->node_count;
}
static inline bool sc_graph_prepare(Sc *c, yyjson_val *nodes, yyjson_val *edges, ScRecordIndex *closure,
                                    ScGraph *out) {
    *out = (ScGraph){0};
    if (c->status != BC_OK)
        return false;
    size_t n = yyjson_arr_size(nodes), m = yyjson_arr_size(edges), bytes = 0;
    if (!n) {
        if (m)
            (void)serr(c, BC_INVALID_INPUT, "DEPENDENCY_NODE_MISSING", "dependency_edges",
                       "Graph edge has no declared endpoint");
        return c->status == BC_OK;
    }
    if (!bc_size_multiply(n, sizeof(ScIndexEntry), &bytes)) {
        (void)serr(c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Graph node index overflow");
        return false;
    }
    out->nodes = bc_alloc(c->a, bytes);
    if (!out->nodes) {
        soom(c);
        return false;
    }
    out->node_count = n;
    yyjson_arr_iter node_it = yyjson_arr_iter_with(nodes);
    for (size_t i = 0; i < n; ++i) {
        yyjson_val *v = yyjson_arr_iter_next(&node_it);
        out->nodes[i] = (ScIndexEntry){
            .definition = "node", .value = v, .key = bc_json_string(sf(v, "node_id")), .position = i};
    }
    qsort(out->nodes, n, sizeof(*out->nodes), sc_entry_compare);
    ScFieldIndex *records = closure ? sc_field_index(c, closure, "*", "id") : NULL;
    for (size_t i = 0; i < n && step(c); ++i) {
        if (i && !sc_view_compare(out->nodes[i - 1].key, out->nodes[i].key)) {
            (void)serr(c, BC_INVALID_INPUT, "DUPLICATE_DEPENDENCY_NODE", "dependency_nodes",
                       "Graph node identities must be unique");
            break;
        }
        if (!closure)
            continue;
        yyjson_val *pin = sf(out->nodes[i].value, "revision"), *id = sf(pin, "id");
        bool found = false;
        for (size_t j = sc_field_first(records, id); sc_field_matches(records, j, id) && step(c); ++j)
            found |= spin(pin, records->entries[j].value);
        if (!found)
            (void)serr(c, BC_INVALID_INPUT, "DEPENDENCY_PIN_MISSING", "dependency_nodes",
                       "Graph node pin does not resolve to the selected source closure");
    }
    if (!bc_size_multiply(m, sizeof(ScGraphEdge), &bytes)) {
        (void)serr(c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Graph edge index overflow");
        return false;
    }
    if (c->status != BC_OK)
        return false;
    out->edges = bc_alloc(c->a, bytes ? bytes : 1);
    if (!out->edges) {
        soom(c);
        return false;
    }
    out->edge_count = m;
    yyjson_arr_iter edge_it = yyjson_arr_iter_with(edges);
    for (size_t i = 0; i < m && step(c); ++i) {
        yyjson_val *edge = yyjson_arr_iter_next(&edge_it);
        size_t from = sc_graph_node(out, sf(edge, "from_node_id")),
               to = sc_graph_node(out, sf(edge, "to_node_id"));
        out->edges[i] = (ScGraphEdge){from, to, edge};
        if (from == n || to == n)
            (void)serr(c, BC_INVALID_INPUT, "DEPENDENCY_NODE_MISSING", "dependency_edges",
                       "Graph edge endpoint is absent");
    }
    size_t node_bytes = 0, edge_bytes = 0;
    if (!bc_size_multiply(n + 1, sizeof(size_t), &node_bytes) ||
        !bc_size_multiply(m, sizeof(size_t), &edge_bytes)) {
        (void)serr(c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Graph traversal overflow");
        return false;
    }
    if (c->status != BC_OK)
        return false;
    size_t *offsets = bc_alloc(c->a, node_bytes), *incoming = bc_alloc(c->a, node_bytes),
           *queue = bc_alloc(c->a, node_bytes), *next = bc_alloc(c->a, node_bytes),
           *dest = bc_alloc(c->a, edge_bytes ? edge_bytes : 1);
    if (!offsets || !incoming || !queue || !next || !dest)
        soom(c);
    if (c->status == BC_OK) {
        memset(offsets, 0, node_bytes);
        memset(incoming, 0, node_bytes);
        for (size_t i = 0; i < m; ++i) {
            ++offsets[out->edges[i].from + 1];
            ++incoming[out->edges[i].to];
        }
        for (size_t i = 1; i <= n; ++i)
            offsets[i] += offsets[i - 1];
        memcpy(next, offsets, node_bytes);
        for (size_t i = 0; i < m; ++i)
            dest[next[out->edges[i].from]++] = out->edges[i].to;
        size_t head = 0, tail = 0;
        for (size_t i = 0; i < n; ++i)
            if (!incoming[i])
                queue[tail++] = i;
        while (head < tail && step(c)) {
            size_t from = queue[head++];
            for (size_t i = offsets[from]; i < offsets[from + 1] && step(c); ++i)
                if (incoming[dest[i]] && !--incoming[dest[i]])
                    queue[tail++] = dest[i];
        }
        if (head != n)
            (void)serr(c, BC_INVALID_INPUT, "DEPENDENCY_CYCLE", "dependency_edges",
                       "Scenario dependency graph contains a cycle");
    }
    bc_free(c->a, offsets);
    bc_free(c->a, incoming);
    bc_free(c->a, queue);
    bc_free(c->a, next);
    bc_free(c->a, dest);
    return c->status == BC_OK;
}
#endif
