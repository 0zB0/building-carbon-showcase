#include "internal.h"

static int text_order(yyjson_val *a, yyjson_val *b) {
    BcStringView x = bc_json_string(a), y = bc_json_string(b);
    size_t n = x.len < y.len ? x.len : y.len;
    int order = n ? memcmp(x.data, y.data, n) : 0;
    return order ? order : (x.len > y.len) - (x.len < y.len);
}
static int atom_order(const void *a, const void *b) {
    const CpAtom *x = a, *y = b;
    int n = text_order(x->registry_id, y->registry_id);
    return n ? n : text_order(x->id, y->id);
}
static size_t atom_position(Cp *c, yyjson_val *registry, yyjson_val *id) {
    if (!cp_step(c))
        return CP_ATOMS;
    CpAtom key = {registry, id};
    size_t lo = 0, hi = c->atom_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (atom_order(&c->atoms[mid], &key) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < c->atom_count && !atom_order(&c->atoms[lo], &key) ? lo : CP_ATOMS;
}
static CpBits module_bits(Cp *c, CpSide *s, yyjson_val *id) {
    yyjson_val *v = cp_lookup(c, &s->modules, id);
    CpBits out = {0};
    if (!v) {
        if (c->status == BC_OK)
            (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_MODULE_UNKNOWN", "covered_module_ids",
                          "Source contribution references an absent registered module");
        return out;
    }
    BcStringView key = bc_json_string(id);
    size_t lo = 0, hi = s->modules.count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int order = text_order(cp_field(s->modules.entries[mid].value, "module_id"), id);
        if (order < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    (void)key;
    if (lo < s->modules.count)
        return s->module_bits[lo].bits;
    return out;
}
BcStatus cp_prepare_modules(Cp *c) {
    for (unsigned side = 0; side < 2 && c->status == BC_OK; ++side) {
        CpSide *s = &c->side[side];
        yyjson_val *rid = cp_field(s->registry, "id");
        yyjson_arr_iter modules = yyjson_arr_iter_with(cp_field(s->registry, "modules"));
        yyjson_val *m;
        while ((m = yyjson_arr_iter_next(&modules)) && cp_step(c)) {
            yyjson_arr_iter atoms = yyjson_arr_iter_with(cp_field(m, "atomic_module_ids"));
            yyjson_val *id;
            while ((id = yyjson_arr_iter_next(&atoms)) && cp_step(c)) {
                bool found = false;
                for (size_t i = 0; i < c->atom_count; ++i)
                    found |= cp_equal(c->atoms[i].registry_id, rid) && cp_equal(c->atoms[i].id, id);
                if (!found) {
                    if (c->atom_count == CP_ATOMS)
                        return cp_fail(
                            c, BC_CAPABILITY_UNAVAILABLE, "COMPARISON_ATOM_LIMIT", "modules",
                            "Comparison supports at most 256 exact registered atomic module identities");
                    c->atoms[c->atom_count++] = (CpAtom){rid, id};
                }
            }
        }
    }
    qsort(c->atoms, c->atom_count, sizeof(*c->atoms), atom_order);
    for (unsigned side = 0; side < 2 && c->status == BC_OK; ++side) {
        CpSide *s = &c->side[side];
        size_t bytes = 0;
        if (!bc_size_multiply(s->modules.count, sizeof(CpModule), &bytes))
            return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_SIZE_OVERFLOW", "",
                           "Comparison module table size overflow");
        s->module_bits = bc_alloc(c->a, bytes ? bytes : 1);
        if (!s->module_bits)
            return cp_oom(c);
        memset(s->module_bits, 0, bytes);
        for (size_t i = 0; i < s->modules.count && cp_step(c); ++i) {
            CpModule *m = &s->module_bits[i];
            m->record = s->modules.entries[i].value;
            yyjson_arr_iter atoms = yyjson_arr_iter_with(cp_field(m->record, "atomic_module_ids"));
            yyjson_val *id;
            while ((id = yyjson_arr_iter_next(&atoms)) && c->status == BC_OK) {
                size_t bit = atom_position(c, cp_field(s->registry, "id"), id);
                if (bit >= CP_ATOMS)
                    return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_MODULE_UNKNOWN", "atomic_module_ids",
                                   "Registered atomic module identity cannot be resolved");
                cp_bits_add(&m->bits, bit);
            }
        }
        yyjson_arr_iter refs = yyjson_arr_iter_with(cp_field(s->report, "module_refs"));
        yyjson_val *ref;
        while ((ref = yyjson_arr_iter_next(&refs)) && c->status == BC_OK) {
            CpBits bits = module_bits(c, s, cp_field(ref, "module_id"));
            cp_bits_or(&s->report_atoms, bits);
        }
    }
    return c->status;
}
static int line_order(const void *a, const void *b) {
    const CpLine *x = a, *y = b;
    if (x->side != y->side)
        return x->side < y->side ? -1 : 1;
    return strcmp(cp_text(cp_field(x->line, "stable_line_key")),
                  cp_text(cp_field(y->line, "stable_line_key")));
}
static int group_order(const void *a, const void *b) {
    const CpLine *x = *(CpLine *const *)a, *y = *(CpLine *const *)b;
    int n = strcmp(x->group_key, y->group_key);
    return n ? n : line_order(x, y);
}
BcStatus cp_prepare_lines(Cp *c) {
    size_t count = 0, bytes = 0;
    for (unsigned side = 0; side < 2; ++side) {
        yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(c->side[side].snapshot, "lines"));
        yyjson_val *line;
        while ((line = yyjson_arr_iter_next(&it)) && cp_step(c))
            if (cp_equal(cp_field(line, "report_set_id"), cp_field(c->request, "report_set_id")))
                ++count;
    }
    if (c->status != BC_OK)
        return c->status;
    if (!bc_size_multiply(count, sizeof(CpLine), &bytes))
        return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_SIZE_OVERFLOW", "",
                       "Comparison line table size overflow");
    c->lines = bc_alloc(c->a, bytes ? bytes : 1);
    if (!c->lines)
        return cp_oom(c);
    memset(c->lines, 0, bytes);
    for (unsigned side = 0; side < 2 && c->status == BC_OK; ++side) {
        CpSide *s = &c->side[side];
        yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(s->snapshot, "lines"));
        yyjson_val *line;
        while ((line = yyjson_arr_iter_next(&it)) && cp_step(c))
            if (cp_equal(cp_field(line, "report_set_id"), cp_field(c->request, "report_set_id"))) {
                CpLine *row = &c->lines[c->line_count++];
                row->side = side;
                row->line = line;
                row->flow = cp_lookup(c, &s->flows, cp_field(line, "physical_flow_id"));
                row->event = cp_lookup(c, &s->events, cp_field(line, "event_id"));
                row->factor = cp_lookup(c, &s->factors, cp_field(line, "factor_observation_id"));
                if (cp_field(line, "material_use_id"))
                    row->use = cp_lookup(c, &s->materials, cp_field(line, "material_use_id"));
                if (!row->flow || !row->event || !row->factor) {
                    if (c->status == BC_OK)
                        (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_LINE_SOURCE_MISSING", "lines",
                                      "Frozen numeric line cannot resolve its exact flow, event or factor");
                    break;
                }
                yyjson_arr_iter covered = yyjson_arr_iter_with(cp_field(line, "covered_module_ids"));
                yyjson_val *id;
                while ((id = yyjson_arr_iter_next(&covered)) && c->status == BC_OK) {
                    CpBits bits = module_bits(c, s, id);
                    cp_bits_or(&row->atoms, bits);
                }
                if (cp_bits_empty(row->atoms)) {
                    (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_EMPTY_MODULE_COVERAGE", "lines",
                                  "Numeric contribution has no registered atomic coverage");
                    break;
                }
                yyjson_mut_val *key = cp_array(c);
                (void)cp_append(c, key, cp_string(c, "building-carbon:comparison-physical-group:v1"));
                (void)cp_append(c, key, cp_copy(c, cp_field(line, "scope_id")));
                (void)cp_append(c, key, cp_copy(c, cp_field(row->flow, "purpose")));
                (void)cp_append(c, key, cp_copy(c, cp_field(row->event, "event_type")));
                (void)cp_append(c, key, cp_copy(c, cp_field(row->event, "time_years")));
                (void)cp_append(c, key, cp_copy(c, cp_field(row->event, "affected_fraction")));
                (void)cp_append(c, key, cp_copy(c, cp_field(row->factor, "method")));
                (void)cp_append(c, key, cp_copy(c, cp_field(row->factor, "indicator_id")));
                (void)cp_append(c, key, cp_copy(c, cp_field(c->request, "report_set_id")));
                (void)cp_hash_mutable(c, key, NULL, row->group_key);
                if (side == 0)
                    ++c->diagnostics.baseline_lines;
                else
                    ++c->diagnostics.alternative_lines;
            }
    }
    qsort(c->lines, c->line_count, sizeof(*c->lines), line_order);
    return c->status;
}
static yyjson_mut_val *refs(Cp *c, CpBits bits) {
    yyjson_mut_val *a = cp_array(c);
    for (size_t i = 0; i < c->atom_count && c->status == BC_OK; ++i)
        if (cp_bits_has(bits, i)) {
            yyjson_mut_val *v = cp_object(c);
            (void)cp_value(c, v, "registry_revision_id", c->atoms[i].registry_id);
            (void)cp_value(c, v, "module_id", c->atoms[i].id);
            (void)cp_append(c, a, v);
        }
    return a;
}
static size_t root_of(size_t parents[CP_ATOMS], size_t bit) {
    while (parents[bit] != bit) {
        parents[bit] = parents[parents[bit]];
        bit = parents[bit];
    }
    return bit;
}
static void unite(size_t parents[CP_ATOMS], size_t a, size_t b) {
    a = root_of(parents, a);
    b = root_of(parents, b);
    if (a > b)
        parents[a] = b;
    else
        parents[b] = a;
}
static size_t first_bit(CpBits bits) {
    for (size_t i = 0; i < CP_ATOMS; ++i)
        if (cp_bits_has(bits, i))
            return i;
    return CP_ATOMS;
}
static void omitted(Cp *c, unsigned side, yyjson_val *scope) {
    if (c->status != BC_OK)
        return;
    if (c->omitted_count[side] >= c->omitted_capacity[side]) {
        (void)cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_OMISSION_LIMIT", "",
                      "Comparison omission collection exceeds its finite capacity");
        return;
    }
    c->omitted_ids[side][c->omitted_count[side]++] = scope;
}
typedef struct {
    CpBits atoms[2];
    BcString sum[2];
    size_t counts[2];
    bool assumed;
} Component;
static void group(Cp *c, CpLine **lines, size_t count) {
    yyjson_val *flow[2] = {NULL, NULL};
    bool complex = false;
    for (size_t i = 0; i < count && cp_step(c); ++i) {
        unsigned side = lines[i]->side;
        yyjson_val *id = cp_field(lines[i]->flow, "id");
        if (flow[side])
            complex |= !cp_equal(flow[side], id);
        else
            flow[side] = id;
    }
    if (complex)
        (void)cp_condition(c, "comparison.process_identity", "unknown",
                           "Several distinct flows share one physical scope, purpose and event; their "
                           "known sum is conditional because no finer cross-snapshot process binding "
                           "is defined by this base comparison contract.");
    size_t parents[CP_ATOMS];
    for (size_t i = 0; i < CP_ATOMS; ++i)
        parents[i] = i;
    for (size_t i = 0; i < count && cp_step(c); ++i) {
        size_t first = first_bit(lines[i]->atoms);
        for (size_t bit = first + 1; bit < c->atom_count; ++bit)
            if (cp_bits_has(lines[i]->atoms, bit))
                unite(parents, first, bit);
    }
    Component components[CP_ATOMS] = {0};
    for (size_t i = 0; i < count && cp_step(c); ++i) {
        CpLine *line = lines[i];
        size_t root = root_of(parents, first_bit(line->atoms));
        Component *p = &components[root];
        cp_bits_or(&p->atoms[line->side], line->atoms);
        ++p->counts[line->side];
        p->assumed |= cp_is(cp_field(cp_field(line->factor, "status"), "representativeness"), "proxy");
        (void)cp_sum(c, &p->sum[line->side], cp_field(line->line, "result_kgco2e"));
    }
    (void)cp_material_conditions(c, lines, count);
    for (size_t bit = 0; bit < c->atom_count && c->status == BC_OK; ++bit) {
        Component *p = &components[bit];
        if (!p->counts[0] && !p->counts[1])
            continue;
        bool matched = p->counts[0] && p->counts[1] && cp_bits_equal(p->atoms[0], p->atoms[1]);
        if (matched) {
            ++c->diagnostics.matched_components;
            c->conditional |= p->assumed;
        } else
            ++c->diagnostics.unmatched_components;
        CpBits all = p->atoms[0];
        cp_bits_or(&all, p->atoms[1]);
        yyjson_val *scope = cp_field(lines[0]->line, "scope_id");
        yyjson_mut_val *keys[2] = {cp_array(c), cp_array(c)};
        for (size_t i = 0; i < count && cp_step(c); ++i)
            if (root_of(parents, first_bit(lines[i]->atoms)) == bit) {
                CpLine *line = lines[i];
                line->matched = matched;
                (void)cp_append(c, keys[line->side], cp_copy(c, cp_field(line->line, "stable_line_key")));
                if (!matched)
                    omitted(c, line->side, scope);
            }
        const char *status = matched         ? "matched"
                             : !p->counts[1] ? "baseline_only"
                             : !p->counts[0] ? "alternative_only"
                                             : "unresolved";
        const char *reason =
            matched ? "Whole physical/event/module contributions align; aggregate values remain indivisible."
                    : "Whole registered module coverage differs; an aggregate is not split into invented "
                      "numeric contributions.";
        yyjson_mut_val *a = cp_object(c);
        (void)cp_value(c, a, "baseline_scope_id", scope);
        (void)cp_value(c, a, "alternative_scope_id", scope);
        (void)cp_put(c, a, "module_refs", refs(c, all));
        (void)cp_word(c, a, "status", status);
        (void)cp_word(c, a, "reason", reason);
        (void)cp_append(c, c->alignment, a);
        if (cp_row(c)) {
            yyjson_mut_val *v = cp_object(c);
            (void)cp_word(c, v, "physical_group_key", lines[0]->group_key);
            (void)cp_value(c, v, "scope_id", scope);
            (void)cp_value(c, v, "event_type", cp_field(lines[0]->event, "event_type"));
            (void)cp_value(c, v, "event_time_years", cp_field(lines[0]->event, "time_years"));
            (void)cp_value(c, v, "flow_purpose", cp_field(lines[0]->flow, "purpose"));
            (void)cp_put(c, v, "module_refs", refs(c, all));
            (void)cp_word(c, v, "alignment", status);
            (void)cp_boolean(c, v, "included_in_matched_total", matched);
            (void)cp_put(c, v, "baseline_line_keys", keys[0]);
            (void)cp_put(c, v, "alternative_line_keys", keys[1]);
            (void)cp_put(c, v, "baseline_known_kgco2e",
                         p->sum[0].data ? cp_string(c, p->sum[0].data) : cp_copy(c, NULL));
            (void)cp_put(c, v, "alternative_known_kgco2e",
                         p->sum[1].data ? cp_string(c, p->sum[1].data) : cp_copy(c, NULL));
            const char *state = !p->counts[0]                            ? "added"
                                : !p->counts[1]                          ? "removed"
                                : !matched                               ? "unknown"
                                : strcmp(p->sum[0].data, p->sum[1].data) ? "changed"
                                                                         : "unchanged";
            (void)cp_word(c, v, "state", state);
            (void)cp_word(c, v, "reason", reason);
            (void)cp_append(c, c->components, v);
        }
    }
    for (size_t bit = 0; bit < CP_ATOMS; ++bit) {
        bc_string_free(&components[bit].sum[0]);
        bc_string_free(&components[bit].sum[1]);
    }
}
static int pointer_text_order(const void *a, const void *b) {
    return text_order(*(yyjson_val *const *)a, *(yyjson_val *const *)b);
}
BcStatus cp_align(Cp *c) {
    for (unsigned side = 0; side < 2; ++side) {
        size_t count = c->line_count +
                       yyjson_arr_size(cp_field(cp_field(c->side[side].bundle, "assessment_scope"),
                                                "included_scope_ids")) +
                       1,
               bytes = 0;
        if (!bc_size_multiply(count, sizeof(yyjson_val *), &bytes))
            return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_SIZE_OVERFLOW", "",
                           "Comparison omission table overflow");
        c->omitted_ids[side] = bc_alloc(c->a, bytes);
        if (!c->omitted_ids[side])
            return cp_oom(c);
        c->omitted_capacity[side] = count;
    }
    size_t bytes = 0;
    if (!bc_size_multiply(c->line_count, sizeof(CpLine *), &bytes))
        return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_SIZE_OVERFLOW", "",
                       "Comparison alignment table overflow");
    CpLine **ordered = bc_alloc(c->a, bytes ? bytes : 1);
    if (!ordered)
        return cp_oom(c);
    for (size_t i = 0; i < c->line_count; ++i)
        ordered[i] = &c->lines[i];
    qsort(ordered, c->line_count, sizeof(*ordered), group_order);
    for (size_t first = 0; first < c->line_count && cp_step(c);) {
        size_t end = first + 1;
        while (end < c->line_count && !strcmp(ordered[first]->group_key, ordered[end]->group_key))
            ++end;
        group(c, ordered + first, end - first);
        first = end;
    }
    bc_free(c->a, ordered);
    if (c->status == BC_OK && !c->diagnostics.matched_components) {
        (void)cp_condition(c, "comparison.known_scope", "unknown",
                           "The requested report has no whole known contribution aligned on both sides; "
                           "missing values remain unknown.");
    }
    if (c->status == BC_OK && !yyjson_mut_arr_size(c->alignment)) {
        yyjson_val *scope[2] = {
            yyjson_arr_get(cp_field(cp_field(c->side[0].bundle, "assessment_scope"), "included_scope_ids"),
                           0),
            yyjson_arr_get(cp_field(cp_field(c->side[1].bundle, "assessment_scope"), "included_scope_ids"),
                           0)};
        if (!scope[0] || !scope[1])
            return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_EMPTY_SCOPE", "coverage_alignment",
                           "A comparison requires at least one real physical scope on each side");
        yyjson_mut_val *v = cp_object(c);
        (void)cp_value(c, v, "baseline_scope_id", scope[0]);
        (void)cp_value(c, v, "alternative_scope_id", scope[1]);
        CpBits bits = c->side[0].report_atoms;
        cp_bits_or(&bits, c->side[1].report_atoms);
        (void)cp_put(c, v, "module_refs", refs(c, bits));
        (void)cp_word(c, v, "status", "unresolved");
        (void)cp_word(
            c, v, "reason",
            "No known numeric contribution establishes an aligned result; absent values are not zero.");
        (void)cp_append(c, c->alignment, v);
    }
    for (unsigned side = 0; side < 2 && c->status == BC_OK; ++side) {
        qsort(c->omitted_ids[side], c->omitted_count[side], sizeof(yyjson_val *), pointer_text_order);
        for (size_t i = 0; i < c->omitted_count[side] && cp_step(c); ++i)
            if (!i || !cp_equal(c->omitted_ids[side][i - 1], c->omitted_ids[side][i]))
                (void)cp_append(c, c->omitted[side], cp_copy(c, c->omitted_ids[side][i]));
    }
    if (c->status == BC_OK && cp_is(cp_field(c->request, "delta_mode"), "full_scope") &&
        (c->diagnostics.unmatched_components || !c->diagnostics.matched_components ||
         !cp_is(cp_field(cp_field(c->side[0].snapshot, "coverage"), "completeness"), "complete") ||
         !cp_is(cp_field(cp_field(c->side[1].snapshot, "coverage"), "completeness"), "complete") ||
         !yyjson_get_bool(cp_field(c->side[0].total, "complete")) ||
         !yyjson_get_bool(cp_field(c->side[1].total, "complete"))))
        return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_FULL_SCOPE_UNALIGNED", "delta_mode",
                       "Full scope requires complete aligned requested reports; use an explicit matched or "
                       "conditional cut for partial inputs");
    return c->status;
}
static bool same_numeric_line(CpLine *a, CpLine *b) {
    return cp_equal(cp_field(a->line, "activity"), cp_field(b->line, "activity")) &&
           cp_equal(cp_field(a->line, "result_kgco2e"), cp_field(b->line, "result_kgco2e")) &&
           cp_equal(cp_field(a->line, "conversion_steps"), cp_field(b->line, "conversion_steps"));
}
BcStatus cp_line_diff(Cp *c) {
    size_t split = 0;
    while (split < c->line_count && c->lines[split].side == 0)
        ++split;
    size_t a = 0, b = split;
    while ((a < split || b < c->line_count) && cp_row(c)) {
        CpLine *left = a < split ? &c->lines[a] : NULL, *right = b < c->line_count ? &c->lines[b] : NULL;
        int order = !left    ? 1
                    : !right ? -1
                             : strcmp(cp_text(cp_field(left->line, "stable_line_key")),
                                      cp_text(cp_field(right->line, "stable_line_key")));
        if (order < 0)
            right = NULL;
        else if (order > 0)
            left = NULL;
        yyjson_mut_val *v = cp_object(c);
        CpLine *one = left ? left : right;
        (void)cp_value(c, v, "stable_line_key", cp_field(one->line, "stable_line_key"));
        (void)cp_word(c, v, "physical_group_key", one->group_key);
        (void)cp_word(c, v, "state",
                      !left                            ? "added"
                      : !right                         ? "removed"
                      : same_numeric_line(left, right) ? "unchanged"
                                                       : "changed");
        (void)cp_boolean(c, v, "included_in_matched_total", one->matched);
        (void)cp_value(c, v, "baseline_line", left ? left->line : NULL);
        (void)cp_value(c, v, "alternative_line", right ? right->line : NULL);
        (void)cp_append(c, c->line_changes, v);
        if (left)
            ++a;
        if (right)
            ++b;
    }
    return c->status;
}
typedef struct {
    yyjson_val *cell, *scope_id, *registry_id, *atomic_id;
    unsigned side;
} Cell;
static int cell_order(const void *a, const void *b) {
    const Cell *x = a, *y = b;
    int n = text_order(x->scope_id, y->scope_id);
    if (!n)
        n = text_order(x->registry_id, y->registry_id);
    if (!n)
        n = text_order(x->atomic_id, y->atomic_id);
    return n ? n : (x->side > y->side) - (x->side < y->side);
}
static bool same_cell(const Cell *a, const Cell *b) {
    return cp_equal(a->scope_id, b->scope_id) && cp_equal(a->registry_id, b->registry_id) &&
           cp_equal(a->atomic_id, b->atomic_id);
}
static bool known_cell(yyjson_val *v) {
    yyjson_val *s = cp_field(v, "state");
    return cp_is(s, "calculated_specific") || cp_is(s, "calculated_generic") || cp_is(s, "assumed");
}
BcStatus cp_unknown_coverage(Cp *c) {
    size_t count = 0, expected = 0, bytes = 0;
    for (unsigned i = 0; i < 2 && c->status == BC_OK; ++i) {
        CpSide *s = &c->side[i];
        size_t atoms = 0, side_expected = 0;
        for (size_t bit = 0; bit < c->atom_count; ++bit)
            atoms += cp_bits_has(s->report_atoms, bit) ? 1u : 0u;
        if (!bc_size_multiply(
                atoms,
                yyjson_arr_size(cp_field(cp_field(s->bundle, "assessment_scope"), "included_scope_ids")),
                &side_expected) ||
            side_expected > c->limits.max_records - expected)
            return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_RECORD_LIMIT", "coverage",
                           "Expected atomic scope coverage exceeds its finite record limit");
        expected += side_expected;
        yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(cp_field(s->snapshot, "coverage"), "cells"));
        yyjson_val *cell;
        while ((cell = yyjson_arr_iter_next(&it)) && c->status == BC_OK) {
            CpBits bits = module_bits(c, s, cp_field(cp_field(cell, "module"), "module_id"));
            for (size_t bit = 0; bit < c->atom_count; ++bit)
                if (cp_bits_has(bits, bit) && cp_bits_has(s->report_atoms, bit)) {
                    if (count >= c->limits.max_records)
                        return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_RECORD_LIMIT", "coverage",
                                       "Atomic coverage alignment exceeds its finite source limit");
                    ++count;
                }
        }
    }
    if (c->status != BC_OK)
        return c->status;
    size_t capacity = count > c->limits.max_records - expected ? c->limits.max_records : count + expected;
    if (count > c->limits.max_records || !bc_size_multiply(capacity, sizeof(Cell), &bytes))
        return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_RECORD_LIMIT", "coverage",
                       "Coverage alignment exceeds its finite source record limit");
    Cell *cells = bc_alloc(c->a, bytes ? bytes : 1);
    if (!cells)
        return cp_oom(c);
    size_t used = 0;
    for (unsigned i = 0; i < 2 && c->status == BC_OK; ++i) {
        CpSide *s = &c->side[i];
        yyjson_val *rid = cp_field(s->registry, "id");
        yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(cp_field(s->snapshot, "coverage"), "cells"));
        yyjson_val *cell;
        while ((cell = yyjson_arr_iter_next(&it)) && c->status == BC_OK) {
            CpBits bits = module_bits(c, s, cp_field(cp_field(cell, "module"), "module_id"));
            for (size_t bit = 0; bit < c->atom_count; ++bit)
                if (cp_bits_has(bits, bit) && cp_bits_has(s->report_atoms, bit))
                    cells[used++] = (Cell){cell, cp_field(cell, "scope_id"), rid, c->atoms[bit].id, i};
        }
    }
    qsort(cells, used, sizeof(*cells), cell_order);
    size_t actual = used;
    for (unsigned side = 0; side < 2 && c->status == BC_OK; ++side) {
        CpSide *s = &c->side[side];
        yyjson_arr_iter scopes =
            yyjson_arr_iter_with(cp_field(cp_field(s->bundle, "assessment_scope"), "included_scope_ids"));
        yyjson_val *scope;
        while ((scope = yyjson_arr_iter_next(&scopes)) && cp_step(c))
            for (size_t bit = 0; bit < c->atom_count && c->status == BC_OK; ++bit)
                if (cp_bits_has(s->report_atoms, bit)) {
                    Cell key = {NULL, scope, cp_field(s->registry, "id"), c->atoms[bit].id, side};
                    size_t lo = 0, hi = actual;
                    while (lo < hi) {
                        size_t mid = lo + (hi - lo) / 2;
                        if (cell_order(&cells[mid], &key) < 0)
                            lo = mid + 1;
                        else
                            hi = mid;
                    }
                    if (lo == actual || cell_order(&cells[lo], &key)) {
                        if (used == capacity) {
                            (void)cp_fail(
                                c, BC_RESOURCE_LIMIT, "COMPARISON_RECORD_LIMIT", "coverage",
                                "Actual and missing atomic scope coverage exceeds its finite limit");
                            break;
                        }
                        cells[used++] = key;
                    }
                }
    }
    qsort(cells, used, sizeof(*cells), cell_order);
    for (size_t first = 0; first < used && cp_step(c);) {
        size_t end = first + 1;
        while (end < used && same_cell(&cells[first], &cells[end]))
            ++end;
        yyjson_val *side[2] = {NULL, NULL};
        for (size_t i = first; i < end; ++i)
            side[cells[i].side] = cells[i].cell;
        if (!known_cell(side[0]) || !known_cell(side[1]))
            if (cp_row(c)) {
                yyjson_mut_val *v = cp_object(c);
                (void)cp_value(c, v, "scope_id", cells[first].scope_id);
                (void)cp_value(c, v, "registry_revision_id", cells[first].registry_id);
                (void)cp_value(c, v, "module_id", cells[first].atomic_id);
                (void)cp_word(c, v, "state", "unknown");
                (void)cp_value(c, v, "baseline_cell", side[0]);
                (void)cp_value(c, v, "alternative_cell", side[1]);
                (void)cp_word(c, v, "reason",
                              "Missing, blocked or excluded coverage is explicit and contributes no invented "
                              "numeric zero or cancellation.");
                (void)cp_append(c, c->unknown, v);
                ++c->diagnostics.unknown_coverage_rows;
            }
        first = end;
    }
    bc_free(c->a, cells);
    return c->status;
}
