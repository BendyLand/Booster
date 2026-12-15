/*
 * bicl_interval.c - Default allocator, error strings, and discrete interval algebra
 */

#include "bicl_internal.h"

static void *bicl_stdlib_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)align;
    (void)ctx;
    if (bytes == 0u) bytes = 1u;
    return malloc(bytes);
}

static void bicl_stdlib_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    free(ptr);
}

static bicl_alloc_t bicl_g_default_alloc = {
    bicl_stdlib_alloc_fn,
    bicl_stdlib_free_fn,
    NULL
};

BICL_API bicl_alloc_t *bicl_default_alloc(void) {
    return &bicl_g_default_alloc;
}

BICL_API const char *bicl_err_str(bicl_err_t err) {
    switch (err) {
        case BICL_OK:               return "ok";
        case BICL_ERR_INVALID_ARG:  return "invalid argument";
        case BICL_ERR_OOM:          return "out of memory";
        case BICL_ERR_OUT_OF_RANGE: return "index out of range";
        default:                    return "unknown error";
    }
}

BICL_API bicl_interval_t bicl_ival_empty(void) {
    bicl_interval_t iv = { 0, 0 };
    return iv;
}

BICL_API bicl_interval_t bicl_ival_right_open(int64_t lower, int64_t upper) {
    if (lower >= upper) {
        return bicl_ival_empty();
    }
    bicl_interval_t iv = { lower, upper };
    return iv;
}

BICL_API bicl_interval_t bicl_ival_closed(int64_t lower, int64_t upper) {
    if (lower > upper || upper == INT64_MAX) {
        if (lower > upper) {
            return bicl_ival_empty();
        }
        return bicl_ival_right_open(lower, INT64_MAX);
    }
    return bicl_ival_right_open(lower, upper + 1);
}

BICL_API bicl_interval_t bicl_ival_left_open(int64_t lower, int64_t upper) {
    if (lower >= upper || lower == INT64_MAX) {
        return bicl_ival_empty();
    }
    int64_t hi = (upper == INT64_MAX) ? INT64_MAX : (upper + 1);
    return bicl_ival_right_open(lower + 1, hi);
}

BICL_API bicl_interval_t bicl_ival_open(int64_t lower, int64_t upper) {
    if (lower >= upper || lower == INT64_MAX) {
        return bicl_ival_empty();
    }
    return bicl_ival_right_open(lower + 1, upper);
}

BICL_API bool bicl_ival_is_empty(bicl_interval_t iv) {
    return iv.lower >= iv.upper;
}

BICL_API bool bicl_ival_equal(bicl_interval_t a, bicl_interval_t b) {
    bool ea = bicl_ival_is_empty(a);
    bool eb = bicl_ival_is_empty(b);
    if (ea && eb) return true;
    if (ea != eb) return false;
    return a.lower == b.lower && a.upper == b.upper;
}

BICL_API bool bicl_ival_contains_point(bicl_interval_t iv, int64_t x) {
    return (iv.lower < iv.upper) && (x >= iv.lower) && (x < iv.upper);
}

BICL_API bool bicl_ival_contains(bicl_interval_t outer, bicl_interval_t inner) {
    if (bicl_ival_is_empty(inner)) return true;
    if (bicl_ival_is_empty(outer)) return false;
    return (outer.lower <= inner.lower) && (inner.upper <= outer.upper);
}

BICL_API bool bicl_ival_intersects(bicl_interval_t a, bicl_interval_t b) {
    if (bicl_ival_is_empty(a) || bicl_ival_is_empty(b)) return false;
    return (a.lower < b.upper) && (b.lower < a.upper);
}

BICL_API bool bicl_ival_touches(bicl_interval_t a, bicl_interval_t b) {
    if (bicl_ival_is_empty(a) || bicl_ival_is_empty(b)) return false;
    return (a.upper == b.lower) || (b.upper == a.lower);
}

BICL_API bicl_interval_t bicl_ival_intersect(bicl_interval_t a, bicl_interval_t b) {
    if (bicl_ival_is_empty(a) || bicl_ival_is_empty(b)) {
        return bicl_ival_empty();
    }
    int64_t lo = bicl_max_i64(a.lower, b.lower);
    int64_t hi = bicl_min_i64(a.upper, b.upper);
    return bicl_ival_right_open(lo, hi);
}

BICL_API bicl_interval_t bicl_ival_hull(bicl_interval_t a, bicl_interval_t b) {
    if (bicl_ival_is_empty(a)) return bicl_ival_is_empty(b) ? bicl_ival_empty() : b;
    if (bicl_ival_is_empty(b)) return a;
    int64_t lo = bicl_min_i64(a.lower, b.lower);
    int64_t hi = bicl_max_i64(a.upper, b.upper);
    return bicl_ival_right_open(lo, hi);
}

BICL_API uint64_t bicl_ival_length(bicl_interval_t iv) {
    if (iv.lower >= iv.upper) return 0u;
    return (uint64_t)iv.upper - (uint64_t)iv.lower;
}
