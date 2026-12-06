#ifndef BC_SCENARIO_COMMAND_INDEX_H
#define BC_SCENARIO_COMMAND_INDEX_H
static uint64_t command_hash(const char *value) {
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const unsigned char *p = (const unsigned char *)value; *p; ++p) {
        hash ^= *p;
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}
static uint64_t edge_hash(size_t from, size_t to, const char *rule) {
    return command_hash(rule) ^ ((uint64_t)from * UINT64_C(0x9e3779b185ebca87)) ^
           ((uint64_t)to * UINT64_C(0xc2b2ae3d27d4eb4f));
}
static bool graph_slots(CommandGraph *g, bool edges) {
    Command *c = g->command;
    size_t n = edges ? g->edge_count : g->count;
    size_t old = edges ? g->edge_slot_capacity : g->node_slot_capacity;
    if (n + 1 < old / 2)
        return true;
    size_t capacity = old ? old * 2 : 32, bytes = 0;
    if (capacity < old || !bc_size_multiply(capacity, sizeof(size_t), &bytes)) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Graph hash index size overflow");
        return false;
    }
    size_t *slots = bc_alloc(c->c.a, bytes);
    if (!slots) {
        soom(&c->c);
        return false;
    }
    memset(slots, 0, bytes);
    for (size_t i = 0; i < n; ++i) {
        uint64_t hash = edges ? edge_hash(g->edges[i].from, g->edges[i].to, g->edges[i].rule)
                              : command_hash(ss(sf(g->nodes[i].record, "id")));
        size_t slot = (size_t)hash & (capacity - 1);
        while (slots[slot])
            slot = (slot + 1) & (capacity - 1);
        slots[slot] = i + 1;
    }
    if (edges) {
        bc_free(c->c.a, g->edge_slots);
        g->edge_slots = slots;
        g->edge_slot_capacity = capacity;
    } else {
        bc_free(c->c.a, g->node_slots);
        g->node_slots = slots;
        g->node_slot_capacity = capacity;
    }
    return true;
}
static bool graph_adjacency(CommandGraph *g) {
    Command *c = g->command;
    if (c->c.status != BC_OK)
        return false;
    if (g->offsets && g->indexed_nodes == g->count && g->indexed_edges == g->edge_count)
        return true;
    size_t node_bytes = 0, edge_bytes = 0;
    if (g->count == SIZE_MAX || !bc_size_multiply(g->count + 1, sizeof(size_t), &node_bytes) ||
        !bc_size_multiply(g->edge_count, sizeof(size_t), &edge_bytes)) {
        (void)serr(&c->c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Graph adjacency size overflow");
        return false;
    }
    bc_free(c->c.a, g->offsets);
    bc_free(c->c.a, g->destinations);
    g->offsets = bc_alloc(c->c.a, node_bytes);
    g->destinations = bc_alloc(c->c.a, edge_bytes ? edge_bytes : 1);
    size_t *next = bc_alloc(c->c.a, node_bytes);
    if (!g->offsets || !g->destinations || !next) {
        bc_free(c->c.a, next);
        soom(&c->c);
        return false;
    }
    memset(g->offsets, 0, node_bytes);
    for (size_t i = 0; i < g->edge_count; ++i)
        ++g->offsets[g->edges[i].from + 1];
    for (size_t i = 1; i <= g->count; ++i)
        g->offsets[i] += g->offsets[i - 1];
    memcpy(next, g->offsets, node_bytes);
    for (size_t i = 0; i < g->edge_count; ++i)
        g->destinations[next[g->edges[i].from]++] = g->edges[i].to;
    bc_free(c->c.a, next);
    g->indexed_nodes = g->count;
    g->indexed_edges = g->edge_count;
    return true;
}
#endif
