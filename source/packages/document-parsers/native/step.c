#include "step.h"
#include <string.h>

static bool space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}
static bool skip(DpStepView b, size_t *i) {
    while (*i < b.length) {
        if (space(b.data[*i])) {
            ++*i;
            continue;
        }
        if (*i + 1 < b.length && b.data[*i] == '/' && b.data[*i + 1] == '*') {
            *i += 2;
            while (*i + 1 < b.length && !(b.data[*i] == '*' && b.data[*i + 1] == '/'))
                ++*i;
            if (*i + 1 >= b.length)
                return false;
            *i += 2;
            continue;
        }
        break;
    }
    return true;
}
static bool quoted(DpStepView b, size_t *i) {
    char quote = b.data[*i];
    ++*i;
    while (*i < b.length) {
        if (b.data[*i] == quote) {
            ++*i;
            if (*i < b.length && b.data[*i] == quote) {
                ++*i;
                continue;
            }
            return true;
        }
        ++*i;
    }
    return false;
}
bool ds_identity(DpStepView b, uint32_t *id, DpStepView *type) {
    size_t i = 0;
    if (!skip(b, &i) || i >= b.length || b.data[i++] != '#')
        return false;
    uint32_t n = 0;
    size_t digits = 0;
    while (i < b.length && b.data[i] >= '0' && b.data[i] <= '9') {
        uint32_t digit = (uint32_t)(b.data[i] - '0');
        if (n > (UINT32_MAX - digit) / 10)
            return false;
        n = n * 10 + digit;
        i++;
        digits++;
    }
    if (!digits || !n || !skip(b, &i) || i >= b.length || b.data[i++] != '=' || !skip(b, &i))
        return false;
    size_t start = i;
    while (i < b.length &&
           ((b.data[i] >= 'A' && b.data[i] <= 'Z') || (b.data[i] >= 'a' && b.data[i] <= 'z') ||
            (b.data[i] >= '0' && b.data[i] <= '9') || b.data[i] == '_'))
        i++;
    if (i == start || !skip(b, &i) || i >= b.length || b.data[i] != '(')
        return false;
    size_t end = i;
    while (end > start && space(b.data[end - 1]))
        end--;
    /* Type names never contain comments; reject an ambiguous header. */
    for (size_t j = start; j < end; j++)
        if (space(b.data[j]) || b.data[j] == '/')
            return false;
    *id = n;
    *type = (DpStepView){b.data + start, end - start};
    return true;
}
bool ds_record_end(DpStepView b, size_t start, size_t *end) {
    if (start >= b.length || b.data[start] != '#')
        return false;
    size_t i = start, depth = 0;
    bool opened = false;
    while (i < b.length) {
        if (!skip(b, &i) || i >= b.length)
            return false;
        char c = b.data[i];
        if (c == '\'' || c == '"') {
            if (!quoted(b, &i))
                return false;
            continue;
        }
        if (c == '(') {
            if (++depth > 64)
                return false;
            opened = true;
        }
        if (c == ')') {
            if (!depth)
                return false;
            depth--;
            if (!depth) {
                i++;
                if (!skip(b, &i) || i >= b.length || b.data[i] != ';')
                    return false;
                *end = i + 1;
                return opened;
            }
        }
        if (c == ';')
            return false;
        i++;
    }
    return false;
}
bool ds_argument(DpStepView b, size_t wanted, DpStepView *value) {
    uint32_t id;
    DpStepView type;
    if (!ds_identity(b, &id, &type))
        return false;
    size_t i = (size_t)(type.data - b.data) + type.length;
    if (!skip(b, &i) || i >= b.length || b.data[i++] != '(')
        return false;
    size_t start = i, index = 0, depth = 1;
    while (i < b.length) {
        if (b.data[i] == '\'' || b.data[i] == '"') {
            if (!quoted(b, &i))
                return false;
            continue;
        }
        if (i + 1 < b.length && b.data[i] == '/' && b.data[i + 1] == '*') {
            if (!skip(b, &i))
                return false;
            continue;
        }
        char c = b.data[i];
        if (c == '(') {
            if (++depth > 64)
                return false;
        }
        if (c == ')') {
            if (!depth)
                return false;
            depth--;
        }
        if ((c == ',' && depth == 1) || (c == ')' && depth == 0)) {
            if (index == wanted) {
                size_t end = i;
                while (start < end && space(b.data[start]))
                    start++;
                while (end > start && space(b.data[end - 1]))
                    end--;
                *value = (DpStepView){b.data + start, end - start};
                return end > start;
            }
            index++;
            start = i + 1;
            if (!depth)
                return false;
        }
        i++;
    }
    return false;
}
