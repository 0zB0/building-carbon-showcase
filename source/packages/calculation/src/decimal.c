#include "bc/decimal.h"
#include <limits.h>
#include <string.h>

#define DECIMAL_INPUT_LIMIT 1024u
#define DECIMAL_OUTPUT_LIMIT 8192u

bool bc_decimal_is_canonical(const char *s, size_t n) {
    if (!s || !n || n > DECIMAL_INPUT_LIMIT)
        return false;
    size_t i = 0;
    if (s[i] == '-') {
        if (++i == n)
            return false;
    }
    if (s[i] == '0')
        ++i;
    else {
        if (s[i] < '1' || s[i] > '9')
            return false;
        do {
            ++i;
        } while (i < n && s[i] >= '0' && s[i] <= '9');
    }
    if (i < n && s[i] == '.') {
        size_t start = ++i;
        while (i < n && s[i] >= '0' && s[i] <= '9')
            ++i;
        if (i == start || s[i - 1] == '0')
            return false;
    }
    return i == n && !(n == 2 && s[0] == '-' && s[1] == '0');
}
mpd_context_t bc_decimal_context(void) {
    mpd_context_t c;
    mpd_defaultcontext(&c);
    c.prec = 28;
    c.round = MPD_ROUND_HALF_EVEN;
    c.emax = 999999;
    c.emin = -999999;
    c.clamp = 0;
    c.traps = 0;
    c.newtrap = 0;
    c.status = 0;
    return c;
}
bool bc_decimal_status_allowed(uint32_t f, BcDecimalPolicy policy) {
    uint32_t allowed = MPD_Rounded | MPD_Inexact;
    if (policy == BC_DECIMAL_BASE_V1)
        allowed |= MPD_Underflow | MPD_Subnormal | MPD_Clamped;
    else if (policy != BC_DECIMAL_STRICT_V1)
        return false;
    return (f & ~allowed) == 0;
}
static BcStatus parse_number(BcStringView input, mpd_t **out, BcError *error) {
    *out = NULL;
    if (!input.data || !input.len || input.len > DECIMAL_INPUT_LIMIT)
        return bc_error(error, BC_RESOURCE_LIMIT, "DECIMAL_INPUT_LIMIT", "",
                        "Decimal input exceeds the lexical limit");
    char buffer[DECIMAL_INPUT_LIMIT + 1];
    memcpy(buffer, input.data, input.len);
    buffer[input.len] = '\0';
    if (memchr(buffer, 0, input.len))
        return bc_error(error, BC_INVALID_INPUT, "DECIMAL_SYNTAX", "", "Embedded null is not a decimal");
    mpd_t *v = mpd_qnew();
    if (!v)
        return bc_error(error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Decimal allocation failed");
    uint32_t flags = 0;
    mpd_qset_string_exact(v, buffer, &flags);
    if (flags || !mpd_isfinite(v)) {
        mpd_del(v);
        return bc_error(error, (flags & MPD_Malloc_error) ? BC_OUT_OF_MEMORY : BC_INVALID_INPUT,
                        "DECIMAL_SYNTAX", "", "Finite exact decimal required");
    }
    *out = v;
    return BC_OK;
}
static BcStatus format_number(BcAllocator *a, const mpd_t *v, BcString *out, BcError *e) {
    if (!v || !mpd_isfinite(v))
        return bc_error(e, BC_INVALID_INPUT, "NONFINITE_RESULT", "", "Result is not finite");
    if (v->exp > (mpd_ssize_t)DECIMAL_OUTPUT_LIMIT || v->exp < -(mpd_ssize_t)DECIMAL_OUTPUT_LIMIT ||
        v->digits > (mpd_ssize_t)DECIMAL_OUTPUT_LIMIT)
        return bc_error(e, BC_RESOURCE_LIMIT, "DECIMAL_OUTPUT_LIMIT", "",
                        "Plain decimal result exceeds the output limit");
    mpd_context_t ctx = bc_decimal_context();
    uint32_t flags = 0;
    char *raw = mpd_qformat(v, "f", &ctx, &flags);
    if (!raw)
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Decimal formatting failed");
    size_t n = strlen(raw);
    if (n > DECIMAL_OUTPUT_LIMIT) {
        mpd_free(raw);
        return bc_error(e, BC_RESOURCE_LIMIT, "DECIMAL_OUTPUT_LIMIT", "",
                        "Decimal result exceeds the output limit");
    }
    if (mpd_iszero(v)) {
        raw[0] = '0';
        raw[1] = '\0';
        n = 1;
    } else if (strchr(raw, '.')) {
        while (n && raw[n - 1] == '0')
            --n;
        if (n && raw[n - 1] == '.')
            --n;
        raw[n] = '\0';
    }
    char *data = bc_alloc(a, n + 1);
    if (!data) {
        mpd_free(raw);
        return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Output allocation failed");
    }
    memcpy(data, raw, n + 1);
    mpd_free(raw);
    *out = (BcString){data, n, a};
    return BC_OK;
}
BcStatus bc_decimal_normalize_number(BcAllocator *a, BcStringView raw, BcString *out, BcError *e) {
    if (!out)
        return bc_error(e, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Decimal output is required");
    *out = (BcString){0};
    mpd_t *v = NULL;
    BcStatus status = parse_number(raw, &v, e);
    if (status != BC_OK)
        return status;
    status = format_number(a, v, out, e);
    mpd_del(v);
    return status;
}
BcStatus bc_decimal_compare_numbers(BcStringView left, BcStringView right, int *comparison, BcError *e) {
    if (!comparison)
        return bc_error(e, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Comparison output is required");
    mpd_t *a = NULL, *b = NULL;
    BcStatus status = parse_number(left, &a, e);
    if (status == BC_OK)
        status = parse_number(right, &b, e);
    if (status == BC_OK) {
        uint32_t flags = 0;
        int result = mpd_qcmp(a, b, &flags);
        if (flags)
            status = bc_error(e, BC_INVALID_INPUT, "DECIMAL_COMPARE_FAILED", "", "Number comparison failed");
        else
            *comparison = result;
    }
    if (a) {
        mpd_del(a);
    }
    if (b) {
        mpd_del(b);
    }
    return status;
}
BcStatus bc_decimal_calculate(BcAllocator *a, BcDecimalOperation operation, BcDecimalPolicy policy,
                              BcStringView left, BcStringView right, BcString *out, uint32_t *flags,
                              BcError *e) {
    if (!out || !flags)
        return bc_error(e, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Decimal outputs are required");
    *out = (BcString){0};
    *flags = 0;
    if (policy != BC_DECIMAL_BASE_V1 && policy != BC_DECIMAL_STRICT_V1)
        return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "DECIMAL_POLICY_UNKNOWN", "", "Unknown decimal policy");
    if (!bc_decimal_is_canonical(left.data, left.len) || !bc_decimal_is_canonical(right.data, right.len))
        return bc_error(e, BC_INVALID_INPUT, "DECIMAL_SYNTAX", "", "Canonical decimal strings required");
    mpd_t *x = NULL, *y = NULL, *r = NULL;
    BcStatus status = parse_number(left, &x, e);
    if (status == BC_OK)
        status = parse_number(right, &y, e);
    if (status == BC_OK) {
        r = mpd_qnew();
        if (!r)
            status = bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Decimal allocation failed");
    }
    if (status == BC_OK) {
        mpd_context_t ctx = bc_decimal_context();
        switch (operation) {
        case BC_DECIMAL_ADD:
            mpd_qadd(r, x, y, &ctx, flags);
            break;
        case BC_DECIMAL_SUBTRACT:
            mpd_qsub(r, x, y, &ctx, flags);
            break;
        case BC_DECIMAL_MULTIPLY:
            mpd_qmul(r, x, y, &ctx, flags);
            break;
        case BC_DECIMAL_DIVIDE:
            mpd_qdiv(r, x, y, &ctx, flags);
            break;
        default:
            status = bc_error(e, BC_CAPABILITY_UNAVAILABLE, "DECIMAL_OPERATION_UNKNOWN", "",
                              "Unknown decimal operation");
        }
        if (status == BC_OK && !bc_decimal_status_allowed(*flags, policy))
            status = bc_error(e, (*flags & MPD_Malloc_error) ? BC_OUT_OF_MEMORY : BC_INVALID_INPUT,
                              "DECIMAL_STATUS_BLOCKED", "", "Decimal operation produced a blocked status");
        if (status == BC_OK)
            status = format_number(a, r, out, e);
    }
    if (x) {
        mpd_del(x);
    }
    if (y) {
        mpd_del(y);
    }
    if (r) {
        mpd_del(r);
    }
    return status;
}
