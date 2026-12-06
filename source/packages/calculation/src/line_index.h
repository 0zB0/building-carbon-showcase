#ifndef BC_CALCULATION_LINE_INDEX_H
#define BC_CALCULATION_LINE_INDEX_H
static int line_group(const SelectedLine *a, const SelectedLine *b, bool material) {
    yyjson_val *av[] = {field(material ? a->use : a->flow, "id"), field(a->flow, "purpose"),
                        field(a->event, "id"), field(a->selection, "scope_id"),
                        field(a->report, "report_set_id"), field(a->factor, "indicator_id"),
                        field(field(a->factor, "method"), "method_revision_id")};
    yyjson_val *bv[] = {field(material ? b->use : b->flow, "id"), field(b->flow, "purpose"),
                        field(b->event, "id"), field(b->selection, "scope_id"),
                        field(b->report, "report_set_id"), field(b->factor, "indicator_id"),
                        field(field(b->factor, "method"), "method_revision_id")};
    for (size_t i = 0; i < sizeof(av) / sizeof(*av); ++i) {
        int order = view_compare(bc_json_string(av[i]), bc_json_string(bv[i]));
        if (order)
            return order;
    }
    return 0;
}
static int flow_group_order(const void *left, const void *right) {
    return line_group(*(SelectedLine *const *)left, *(SelectedLine *const *)right, false);
}
static int material_group_order(const void *left, const void *right) {
    return line_group(*(SelectedLine *const *)left, *(SelectedLine *const *)right, true);
}
static BcStatus validate_line_overlap(Calculation *c, SelectedLine *lines, size_t count) {
    size_t bytes = 0;
    if (!bc_size_multiply(count, sizeof(SelectedLine *), &bytes))
        return fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "", "Line index size overflow");
    SelectedLine **ordered = bc_alloc(c->allocator, bytes ? bytes : 1);
    CalcIndex *modules = index_for(c, field(c->registry, "modules"), "module_id");
    size_t module_bytes = 0;
    if (!modules || !bc_size_multiply(modules->count, sizeof(size_t) * 2, &module_bytes)) {
        bc_free(c->allocator, ordered);
        return c->status != BC_OK ? c->status : fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "", "Module index size overflow");
    }
    size_t *seen = bc_alloc(c->allocator, module_bytes ? module_bytes : 1);
    if (!ordered || !seen) {
        bc_free(c->allocator, ordered);
        bc_free(c->allocator, seen);
        return oom(c);
    }
    size_t *owner = seen + modules->count;
    for (size_t pass = 0; pass < 2 && c->status == BC_OK; ++pass) {
        size_t n = 0;
        for (size_t i = 0; i < count; ++i)
            if (!pass || (lines[i].use &&
                (text_is(field(lines[i].flow, "purpose"), "installed_product") ||
                 text_is(field(lines[i].flow, "purpose"), "replacement_product"))))
                ordered[n++] = &lines[i];
        qsort(ordered, n, sizeof(*ordered), pass ? material_group_order : flow_group_order);
        memset(seen, 0, module_bytes);
        size_t group = 0;
        for (size_t i = 0; i < n && c->status == BC_OK; ++i) {
            if (!reference_step(c))
                break;
            if (!i || line_group(ordered[i - 1], ordered[i], pass != 0))
                ++group;
            yyjson_val *ids = field(ordered[i]->factor, "covered_module_ids");
            for (size_t j = 0; j < yyjson_arr_size(ids) && c->status == BC_OK; ++j) {
                yyjson_val *atoms = field(module(c, at(c, ids, j)), "atomic_module_ids");
                for (size_t k = 0; k < yyjson_arr_size(atoms) && c->status == BC_OK; ++k) {
                    if (!reference_step(c))
                        break;
                    size_t position = index_lower(modules, bc_json_string(at(c, atoms, k)));
                    if (position >= modules->count)
                        continue; /* Earlier registry validation reports missing atoms. */
                    if (seen[position] == group && owner[position] != i + 1) {
                        (void)fail(c, BC_INVALID_INPUT, "FACTOR_OVERLAP", "factor_selections",
                                   "Selected factors cover the same physical effect more than once");
                        break;
                    }
                    seen[position] = group;
                    owner[position] = i + 1;
                }
            }
        }
    }
    bc_free(c->allocator, ordered);
    bc_free(c->allocator, seen);
    return c->status;
}
static int scope_line_order(const void *left, const void *right) {
    const SelectedLine *a = *(SelectedLine *const *)left, *b = *(SelectedLine *const *)right;
    int order = view_compare(bc_json_string(field(a->flow, "scope_id")), bc_json_string(field(b->flow, "scope_id")));
    return order ? order : strcmp(a->stable_key, b->stable_key);
}
static BcStatus prepare_scope_lines(Calculation *c, SelectedLine *lines, size_t count) {
    size_t bytes = 0;
    if (!bc_size_multiply(count, sizeof(SelectedLine *), &bytes))
        return fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "", "Scope index size overflow");
    c->scope_lines = bc_alloc(c->allocator, bytes ? bytes : 1);
    if (!c->scope_lines)
        return oom(c);
    c->scope_line_count = count;
    for (size_t i = 0; i < count; ++i)
        c->scope_lines[i] = &lines[i];
    qsort(c->scope_lines, count, sizeof(*c->scope_lines), scope_line_order);
    return BC_OK;
}
#endif
