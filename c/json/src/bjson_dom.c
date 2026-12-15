/*
 * bjson_dom.c - Monotonic arena, diagnostics, and 8-kind Boost.JSON DOM
 */

#include "bjson_internal.h"

/* -------------------------------------------------------------------------
 * Default Allocator (`booster_alloc_t` compatible)
 * ------------------------------------------------------------------------- */
static void *bj_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)ctx;
    if (bytes == 0) bytes = 1u;
    if (align <= 16u) {
        return malloc(bytes);
    }
    if ((align & (align - 1u)) != 0) {
        size_t p = 16u;
        while (p < align) p <<= 1u;
        align = p;
    }
    void *raw = malloc(bytes + align + sizeof(void *));
    if (!raw) return NULL;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

static void bj_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)ctx;
    if (!ptr) return;
    if (align <= 16u) {
        free(ptr);
    } else {
        free(((void **)ptr)[-1]);
    }
}

static bjson_alloc_t g_bjson_default_alloc = { bj_default_alloc_fn, bj_default_free_fn, NULL };

BJSON_API bjson_alloc_t *bjson_default_alloc(void) {
    return &g_bjson_default_alloc;
}

/* -------------------------------------------------------------------------
 * Built-in Monotonic Arena (`boost::json::monotonic_resource`)
 * ------------------------------------------------------------------------- */
struct bjson_arena_chunk {
    struct bjson_arena_chunk *next;
    size_t                    total_bytes;
};

static void *bj_arena_alloc_cb(size_t bytes, size_t align, void *ctx) {
    bjson_arena_t *ar = (bjson_arena_t *)ctx;
    if (bytes == 0) bytes = 1u;
    if (align < BJSON_DEFAULT_ALIGN) align = BJSON_DEFAULT_ALIGN;
    if ((align & (align - 1u)) != 0) {
        size_t p = BJSON_DEFAULT_ALIGN;
        while (p < align) p <<= 1u;
        align = p;
    }

    if (ar->cur_buf) {
        uintptr_t base = (uintptr_t)(ar->cur_buf + ar->cur_off);
        uintptr_t aligned = (base + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
        size_t pad = (size_t)(aligned - base);
        if (pad <= ar->cur_cap - ar->cur_off && bytes <= ar->cur_cap - ar->cur_off - pad) {
            ar->cur_off += pad + bytes;
            return (void *)aligned;
        }
    }

    /* Allocate new geometric chunk from upstream */
    size_t hdr_size = (sizeof(bjson_arena_chunk_t) + align - 1u) & ~(align - 1u);
    size_t payload = ar->next_chunk_size;
    if (payload < bytes + align) payload = bytes + align;
    size_t total = hdr_size + payload;

    bjson_arena_chunk_t *ch = (bjson_arena_chunk_t *)bj_alloc(ar->upstream, total, align);
    if (!ch) return NULL;
    ch->next = ar->chunks;
    ch->total_bytes = total;
    ar->chunks = ch;

    ar->cur_buf = (unsigned char *)ch + hdr_size;
    ar->cur_cap = payload;
    uintptr_t base = (uintptr_t)ar->cur_buf;
    uintptr_t aligned = (base + (uintptr_t)(align - 1u)) & ~(uintptr_t)(align - 1u);
    size_t pad = (size_t)(aligned - base);
    ar->cur_off = pad + bytes;

    if (ar->next_chunk_size < (1u << 20)) {
        ar->next_chunk_size *= 2u;
    }
    return (void *)aligned;
}

static void bj_arena_free_cb(void *ptr, size_t bytes, size_t align, void *ctx) {
    /* Monotonic resource: individual frees are O(1) no-ops! */
    (void)ptr;
    (void)bytes;
    (void)align;
    (void)ctx;
}

BJSON_API void bjson_arena_init(
    bjson_arena_t *arena,
    void          *initial_buf,
    size_t         initial_cap,
    bjson_alloc_t *upstream)
{
    if (!arena) return;
    arena->initial_buf     = (unsigned char *)initial_buf;
    arena->initial_cap     = initial_buf ? initial_cap : 0;
    arena->cur_buf         = arena->initial_buf;
    arena->cur_cap         = arena->initial_cap;
    arena->cur_off         = 0;
    arena->next_chunk_size = (arena->initial_cap >= 1024u) ? (arena->initial_cap * 2u) : 4096u;
    arena->chunks          = NULL;
    arena->upstream        = bj_resolve_alloc(upstream);
    arena->as_alloc.alloc_fn = bj_arena_alloc_cb;
    arena->as_alloc.free_fn  = bj_arena_free_cb;
    arena->as_alloc.ctx      = arena;
}

BJSON_API void bjson_arena_reset(bjson_arena_t *arena) {
    if (!arena) return;
    bjson_arena_chunk_t *ch = arena->chunks;
    while (ch) {
        bjson_arena_chunk_t *next = ch->next;
        bj_free(arena->upstream, ch, ch->total_bytes, BJSON_DEFAULT_ALIGN);
        ch = next;
    }
    arena->chunks          = NULL;
    arena->cur_buf         = arena->initial_buf;
    arena->cur_cap         = arena->initial_cap;
    arena->cur_off         = 0;
    arena->next_chunk_size = (arena->initial_cap >= 1024u) ? (arena->initial_cap * 2u) : 4096u;
}

BJSON_API void bjson_arena_destroy(bjson_arena_t *arena) {
    bjson_arena_reset(arena);
}

BJSON_API bjson_alloc_t *bjson_arena_alloc(bjson_arena_t *arena) {
    return arena ? &arena->as_alloc : bjson_default_alloc();
}

/* -------------------------------------------------------------------------
 * Diagnostics
 * ------------------------------------------------------------------------- */
BJSON_API void bjson_error_clear(bjson_error_t *err) {
    if (!err) return;
    err->code       = BJSON_ERR_NONE;
    err->offset     = 0;
    err->line       = 0;
    err->column     = 0;
    err->message[0] = '\0';
}

BJSON_API const char *bjson_err_code_str(bjson_err_code_t code) {
    switch (code) {
        case BJSON_ERR_NONE:               return "none";
        case BJSON_ERR_OOM:                return "out of memory";
        case BJSON_ERR_INVALID_ARG:        return "invalid argument";
        case BJSON_ERR_SYNTAX:             return "JSON syntax error";
        case BJSON_ERR_UNEXPECTED_EOF:     return "unexpected end of JSON input";
        case BJSON_ERR_TRAILING_DATA:      return "trailing data after root JSON value";
        case BJSON_ERR_MAX_DEPTH:          return "maximum nesting depth exceeded";
        case BJSON_ERR_INVALID_UTF8:       return "invalid UTF-8 byte sequence";
        case BJSON_ERR_INVALID_ESCAPE:     return "invalid string escape sequence";
        case BJSON_ERR_NUMBER_OVERFLOW:    return "numeric literal overflow";
        case BJSON_ERR_INVALID_NUMBER:     return "malformed numeric literal";
        case BJSON_ERR_NONFINITE_NUMBER:   return "NaN or Infinity is not valid RFC 8259 JSON";
        case BJSON_ERR_INVALID_POINTER:    return "invalid RFC 6901 JSON Pointer syntax";
        case BJSON_ERR_NOT_FOUND:          return "target not found";
        case BJSON_ERR_TYPE_MISMATCH:      return "JSON type mismatch";
        case BJSON_ERR_INDEX_OUT_OF_RANGE: return "array index out of range";
        case BJSON_ERR_IO:                 return "I/O error";
        default:                           return "error";
    }
}

BJSON_INTERNAL void bjson_priv_set_error(
    bjson_error_t   *err,
    bjson_err_code_t code,
    size_t           offset,
    size_t           line,
    size_t           col,
    const char      *fmt,
    ...)
{
    if (!err) return;
    err->code   = code;
    err->offset = offset;
    err->line   = line;
    err->column = col;
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        (void)vsnprintf(err->message, sizeof(err->message), fmt, ap);
        va_end(ap);
    } else {
        err->message[0] = '\0';
    }
}

/* -------------------------------------------------------------------------
 * SSO String (`bjson_string_t`)
 * ------------------------------------------------------------------------- */
BJSON_INTERNAL bool bjson_priv_str_init_n(bjson_alloc_t *a, bjson_string_t *s, const char *src, size_t len) {
    s->len = len;
    if (len <= BJSON_SSO_CAP) {
        s->cap = 0;
        if (len > 0 && src) memcpy(s->data.sso, src, len);
        s->data.sso[len] = '\0';
        return true;
    }
    size_t alloc_bytes = len + 1u;
    char *p = (char *)bj_alloc(a, alloc_bytes, 1u);
    if (!p) {
        s->len = 0;
        s->cap = 0;
        s->data.sso[0] = '\0';
        return false;
    }
    if (src) memcpy(p, src, len);
    p[len] = '\0';
    s->cap = alloc_bytes;
    s->data.ptr = p;
    return true;
}

BJSON_INTERNAL void bjson_priv_str_destroy(bjson_alloc_t *a, bjson_string_t *s) {
    if (s->cap > 0 && s->data.ptr) {
        bj_free(a, s->data.ptr, s->cap, 1u);
    }
    s->len = 0;
    s->cap = 0;
    s->data.sso[0] = '\0';
}

BJSON_API const char *bjson_str_cstr(const bjson_string_t *s) {
    if (!s) return "";
    return (s->cap == 0) ? s->data.sso : s->data.ptr;
}

/* -------------------------------------------------------------------------
 * Value Lifecycle, Equality, Copy, & Numeric Conversions
 * ------------------------------------------------------------------------- */
static void bj_value_clear_payload(bjson_value_t *v) {
    bjson_alloc_t *a = bj_resolve_alloc(v->alloc);
    if (v->kind == BJSON_KIND_STRING) {
        bjson_priv_str_destroy(a, &v->as.str);
    } else if (v->kind == BJSON_KIND_ARRAY) {
        for (size_t i = 0; i < v->as.arr.size; ++i) {
            bjson_value_destroy(&v->as.arr.items[i]);
        }
        if (v->as.arr.items) {
            bj_free(a, v->as.arr.items, v->as.arr.cap * sizeof(bjson_value_t), BJSON_DEFAULT_ALIGN);
        }
        v->as.arr.items = NULL;
        v->as.arr.size  = 0;
        v->as.arr.cap   = 0;
    } else if (v->kind == BJSON_KIND_OBJECT) {
        for (size_t i = 0; i < v->as.obj.size; ++i) {
            bjson_priv_str_destroy(a, &v->as.obj.entries[i].key);
            bjson_value_destroy(&v->as.obj.entries[i].val);
        }
        if (v->as.obj.entries) {
            bj_free(a, v->as.obj.entries, v->as.obj.cap * sizeof(bjson_kv_t), BJSON_DEFAULT_ALIGN);
        }
        if (v->as.obj.buckets) {
            bj_free(a, v->as.obj.buckets, v->as.obj.bucket_cap * sizeof(size_t), BJSON_DEFAULT_ALIGN);
        }
        v->as.obj.entries    = NULL;
        v->as.obj.size       = 0;
        v->as.obj.cap        = 0;
        v->as.obj.buckets    = NULL;
        v->as.obj.bucket_cap = 0;
    }
    v->kind = BJSON_KIND_NULL;
}

BJSON_API void bjson_value_init(bjson_value_t *v, bjson_alloc_t *alloc) {
    if (!v) return;
    memset(v, 0, sizeof(*v));
    v->kind  = BJSON_KIND_NULL;
    v->alloc = bj_resolve_alloc(alloc);
}

BJSON_API void bjson_value_destroy(bjson_value_t *v) {
    if (!v) return;
    bj_value_clear_payload(v);
}

BJSON_API void bjson_set_null(bjson_value_t *v) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind = BJSON_KIND_NULL;
}

BJSON_API void bjson_set_bool(bjson_value_t *v, bool b) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind = BJSON_KIND_BOOL;
    v->as.b = b;
}

BJSON_API void bjson_set_int64(bjson_value_t *v, int64_t i) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind   = BJSON_KIND_INT64;
    v->as.i64 = i;
}

BJSON_API void bjson_set_uint64(bjson_value_t *v, uint64_t u) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind   = BJSON_KIND_UINT64;
    v->as.u64 = u;
}

BJSON_API void bjson_set_double(bjson_value_t *v, double d) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind   = BJSON_KIND_DOUBLE;
    v->as.f64 = d;
}

BJSON_API bool bjson_set_string_n(bjson_value_t *v, const char *s, size_t len) {
    if (!v || (len > 0 && !s)) return false;
    v->alloc = bj_resolve_alloc(v->alloc);
    bjson_string_t tmp;
    if (!bjson_priv_str_init_n(v->alloc, &tmp, s, len)) return false;
    bj_value_clear_payload(v);
    v->kind   = BJSON_KIND_STRING;
    v->as.str = tmp;
    return true;
}

BJSON_API bool bjson_set_string(bjson_value_t *v, const char *s) {
    return bjson_set_string_n(v, s ? s : "", s ? strlen(s) : 0);
}

BJSON_API void bjson_set_array(bjson_value_t *v, size_t initial_cap) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind = BJSON_KIND_ARRAY;
    memset(&v->as.arr, 0, sizeof(v->as.arr));
    if (initial_cap > 0) {
        (void)bjson_arr_reserve(v, initial_cap);
    }
}

BJSON_API void bjson_set_object(bjson_value_t *v, size_t initial_cap) {
    if (!v) return;
    v->alloc = bj_resolve_alloc(v->alloc);
    bj_value_clear_payload(v);
    v->kind = BJSON_KIND_OBJECT;
    memset(&v->as.obj, 0, sizeof(v->as.obj));
    if (initial_cap > 0) {
        (void)bjson_obj_reserve(v, initial_cap);
    }
}

BJSON_API bool bjson_value_copy(bjson_value_t *dst, const bjson_value_t *src, bjson_alloc_t *alloc) {
    if (!dst || !src) return false;
    bjson_alloc_t *a = bj_resolve_alloc(alloc ? alloc : src->alloc);
    bjson_value_init(dst, a);

    switch (src->kind) {
        case BJSON_KIND_NULL:
            return true;
        case BJSON_KIND_BOOL:
            bjson_set_bool(dst, src->as.b);
            return true;
        case BJSON_KIND_INT64:
            bjson_set_int64(dst, src->as.i64);
            return true;
        case BJSON_KIND_UINT64:
            bjson_set_uint64(dst, src->as.u64);
            return true;
        case BJSON_KIND_DOUBLE:
            bjson_set_double(dst, src->as.f64);
            return true;
        case BJSON_KIND_STRING:
            return bjson_set_string_n(dst, bjson_str_cstr(&src->as.str), src->as.str.len);
        case BJSON_KIND_ARRAY: {
            bjson_set_array(dst, src->as.arr.size);
            if (src->as.arr.size > 0 && dst->as.arr.cap < src->as.arr.size) return false;
            for (size_t i = 0; i < src->as.arr.size; ++i) {
                bjson_value_t *el = bjson_arr_push_new(dst);
                if (!el || !bjson_value_copy(el, &src->as.arr.items[i], a)) {
                    bjson_value_destroy(dst);
                    return false;
                }
            }
            return true;
        }
        case BJSON_KIND_OBJECT: {
            bjson_set_object(dst, src->as.obj.size);
            if (src->as.obj.size > 0 && dst->as.obj.cap < src->as.obj.size) return false;
            for (size_t i = 0; i < src->as.obj.size; ++i) {
                const bjson_kv_t *kv = &src->as.obj.entries[i];
                bjson_value_t *slot = bjson_obj_set_slot_n(dst, bjson_str_cstr(&kv->key), kv->key.len);
                if (!slot || !bjson_value_copy(slot, &kv->val, a)) {
                    bjson_value_destroy(dst);
                    return false;
                }
            }
            return true;
        }
    }
    return false;
}

BJSON_API bool bjson_value_equal(const bjson_value_t *a, const bjson_value_t *b) {
    if (a == b) return true;
    if (!a || !b) return false;

    /* Exact Boost.JSON cross-integer equality: int64(x) == uint64(x) when non-negative */
    if (a->kind == BJSON_KIND_INT64 && b->kind == BJSON_KIND_UINT64) {
        return a->as.i64 >= 0 && (uint64_t)a->as.i64 == b->as.u64;
    }
    if (a->kind == BJSON_KIND_UINT64 && b->kind == BJSON_KIND_INT64) {
        return b->as.i64 >= 0 && a->as.u64 == (uint64_t)b->as.i64;
    }
    if (a->kind != b->kind) return false;

    switch (a->kind) {
        case BJSON_KIND_NULL:
            return true;
        case BJSON_KIND_BOOL:
            return a->as.b == b->as.b;
        case BJSON_KIND_INT64:
            return a->as.i64 == b->as.i64;
        case BJSON_KIND_UINT64:
            return a->as.u64 == b->as.u64;
        case BJSON_KIND_DOUBLE:
            return a->as.f64 == b->as.f64;
        case BJSON_KIND_STRING:
            return a->as.str.len == b->as.str.len &&
                   (a->as.str.len == 0 ||
                    memcmp(bjson_str_cstr(&a->as.str), bjson_str_cstr(&b->as.str), a->as.str.len) == 0);
        case BJSON_KIND_ARRAY:
            if (a->as.arr.size != b->as.arr.size) return false;
            for (size_t i = 0; i < a->as.arr.size; ++i) {
                if (!bjson_value_equal(&a->as.arr.items[i], &b->as.arr.items[i])) return false;
            }
            return true;
        case BJSON_KIND_OBJECT:
            if (a->as.obj.size != b->as.obj.size) return false;
            for (size_t i = 0; i < a->as.obj.size; ++i) {
                const bjson_kv_t *kv = &a->as.obj.entries[i];
                const bjson_value_t *bv = bjson_obj_get_n(b, bjson_str_cstr(&kv->key), kv->key.len);
                if (!bv || !bjson_value_equal(&kv->val, bv)) return false;
            }
            return true;
    }
    return false;
}

/* Typed Getters & Lossless `value_to<number>` Conversions */
BJSON_API bool bjson_get_bool(const bjson_value_t *v, bool fallback) {
    return (v && v->kind == BJSON_KIND_BOOL) ? v->as.b : fallback;
}

BJSON_API bool bjson_try_to_int64(const bjson_value_t *v, int64_t *out) {
    if (!v || !out) return false;
    if (v->kind == BJSON_KIND_INT64) { *out = v->as.i64; return true; }
    if (v->kind == BJSON_KIND_UINT64 && v->as.u64 <= (uint64_t)INT64_MAX) {
        *out = (int64_t)v->as.u64;
        return true;
    }
    if (v->kind == BJSON_KIND_DOUBLE && isfinite(v->as.f64) &&
        v->as.f64 >= -9223372036854775808.0 && v->as.f64 < 9223372036854775808.0 &&
        floor(v->as.f64) == v->as.f64)
    {
        *out = (int64_t)v->as.f64;
        return true;
    }
    return false;
}

BJSON_API bool bjson_try_to_uint64(const bjson_value_t *v, uint64_t *out) {
    if (!v || !out) return false;
    if (v->kind == BJSON_KIND_UINT64) { *out = v->as.u64; return true; }
    if (v->kind == BJSON_KIND_INT64 && v->as.i64 >= 0) {
        *out = (uint64_t)v->as.i64;
        return true;
    }
    if (v->kind == BJSON_KIND_DOUBLE && isfinite(v->as.f64) &&
        v->as.f64 >= 0.0 && v->as.f64 < 18446744073709551616.0 &&
        floor(v->as.f64) == v->as.f64)
    {
        *out = (uint64_t)v->as.f64;
        return true;
    }
    return false;
}

BJSON_API bool bjson_try_to_double(const bjson_value_t *v, double *out) {
    if (!v || !out) return false;
    if (v->kind == BJSON_KIND_DOUBLE) { *out = v->as.f64; return true; }
    if (v->kind == BJSON_KIND_INT64)  { *out = (double)v->as.i64; return true; }
    if (v->kind == BJSON_KIND_UINT64) { *out = (double)v->as.u64; return true; }
    return false;
}

BJSON_API int64_t bjson_get_int64(const bjson_value_t *v, int64_t fallback) {
    int64_t out = 0;
    return bjson_try_to_int64(v, &out) ? out : fallback;
}

BJSON_API uint64_t bjson_get_uint64(const bjson_value_t *v, uint64_t fallback) {
    uint64_t out = 0;
    return bjson_try_to_uint64(v, &out) ? out : fallback;
}

BJSON_API double bjson_get_double(const bjson_value_t *v, double fallback) {
    double out = 0.0;
    return bjson_try_to_double(v, &out) ? out : fallback;
}

BJSON_API const char *bjson_get_string(const bjson_value_t *v, size_t *out_len) {
    if (!v || v->kind != BJSON_KIND_STRING) {
        if (out_len) *out_len = 0;
        return NULL;
    }
    if (out_len) *out_len = v->as.str.len;
    return bjson_str_cstr(&v->as.str);
}

/* -------------------------------------------------------------------------
 * Array Operations
 * ------------------------------------------------------------------------- */
BJSON_API size_t bjson_arr_size(const bjson_value_t *arr) {
    return (arr && arr->kind == BJSON_KIND_ARRAY) ? arr->as.arr.size : 0;
}

BJSON_API bool bjson_arr_reserve(bjson_value_t *arr, size_t min_cap) {
    if (!arr || arr->kind != BJSON_KIND_ARRAY) return false;
    if (min_cap <= arr->as.arr.cap) return true;
    bjson_alloc_t *a = bj_resolve_alloc(arr->alloc);
    size_t ncap = (arr->as.arr.cap == 0) ? 4u : arr->as.arr.cap;
    while (ncap < min_cap) ncap *= 2u;

    bjson_value_t *ni = (bjson_value_t *)bj_alloc(a, ncap * sizeof(bjson_value_t), BJSON_DEFAULT_ALIGN);
    if (!ni) return false;
    if (arr->as.arr.size > 0) {
        memcpy(ni, arr->as.arr.items, arr->as.arr.size * sizeof(bjson_value_t));
    }
    if (arr->as.arr.items) {
        bj_free(a, arr->as.arr.items, arr->as.arr.cap * sizeof(bjson_value_t), BJSON_DEFAULT_ALIGN);
    }
    arr->as.arr.items = ni;
    arr->as.arr.cap   = ncap;
    return true;
}

BJSON_API bjson_value_t *bjson_arr_get_mut(bjson_value_t *arr, size_t idx) {
    if (!arr || arr->kind != BJSON_KIND_ARRAY || idx >= arr->as.arr.size) return NULL;
    return &arr->as.arr.items[idx];
}

BJSON_API const bjson_value_t *bjson_arr_get(const bjson_value_t *arr, size_t idx) {
    if (!arr || arr->kind != BJSON_KIND_ARRAY || idx >= arr->as.arr.size) return NULL;
    return &arr->as.arr.items[idx];
}

BJSON_API bjson_value_t *bjson_arr_push_new(bjson_value_t *arr) {
    if (!arr || arr->kind != BJSON_KIND_ARRAY) return NULL;
    if (arr->as.arr.size == arr->as.arr.cap) {
        if (!bjson_arr_reserve(arr, arr->as.arr.size + 1u)) return NULL;
    }
    bjson_value_t *slot = &arr->as.arr.items[arr->as.arr.size++];
    bjson_value_init(slot, arr->alloc);
    return slot;
}

BJSON_API bool bjson_arr_push_null(bjson_value_t *arr) {
    return bjson_arr_push_new(arr) != NULL;
}

BJSON_API bool bjson_arr_push_bool(bjson_value_t *arr, bool b) {
    bjson_value_t *s = bjson_arr_push_new(arr);
    if (!s) return false;
    bjson_set_bool(s, b);
    return true;
}

BJSON_API bool bjson_arr_push_int64(bjson_value_t *arr, int64_t i) {
    bjson_value_t *s = bjson_arr_push_new(arr);
    if (!s) return false;
    bjson_set_int64(s, i);
    return true;
}

BJSON_API bool bjson_arr_push_uint64(bjson_value_t *arr, uint64_t u) {
    bjson_value_t *s = bjson_arr_push_new(arr);
    if (!s) return false;
    bjson_set_uint64(s, u);
    return true;
}

BJSON_API bool bjson_arr_push_double(bjson_value_t *arr, double d) {
    bjson_value_t *s = bjson_arr_push_new(arr);
    if (!s) return false;
    bjson_set_double(s, d);
    return true;
}

BJSON_API bool bjson_arr_push_str(bjson_value_t *arr, const char *str) {
    bjson_value_t *s = bjson_arr_push_new(arr);
    if (!s) return false;
    if (!bjson_set_string(s, str)) {
        arr->as.arr.size--;
        return false;
    }
    return true;
}

BJSON_API bool bjson_arr_erase(bjson_value_t *arr, size_t idx) {
    if (!arr || arr->kind != BJSON_KIND_ARRAY || idx >= arr->as.arr.size) return false;
    bjson_value_destroy(&arr->as.arr.items[idx]);
    size_t tail = arr->as.arr.size - idx - 1u;
    if (tail > 0) {
        memmove(&arr->as.arr.items[idx], &arr->as.arr.items[idx + 1u], tail * sizeof(bjson_value_t));
    }
    arr->as.arr.size--;
    return true;
}

/* -------------------------------------------------------------------------
 * Object Operations (Insertion-Order Array + Open-Addressed Hash Index)
 * ------------------------------------------------------------------------- */
static bool bj_obj_rebuild_index(bjson_alloc_t *a, bjson_object_t *o, size_t min_entries) {
    size_t target = (min_entries < BJSON_OBJ_HASH_THRESHOLD) ? 0 : min_entries;
    if (target == 0) {
        if (o->buckets) {
            bj_free(a, o->buckets, o->bucket_cap * sizeof(size_t), BJSON_DEFAULT_ALIGN);
            o->buckets = NULL;
            o->bucket_cap = 0;
        }
        return true;
    }

    size_t bcap = 16u;
    while (bcap < target * 2u) bcap *= 2u;

    if (bcap != o->bucket_cap || !o->buckets) {
        size_t *nb = (size_t *)bj_alloc(a, bcap * sizeof(size_t), BJSON_DEFAULT_ALIGN);
        if (!nb) return false;
        if (o->buckets) {
            bj_free(a, o->buckets, o->bucket_cap * sizeof(size_t), BJSON_DEFAULT_ALIGN);
        }
        o->buckets    = nb;
        o->bucket_cap = bcap;
    }

    for (size_t i = 0; i < o->bucket_cap; ++i) {
        o->buckets[i] = BJSON_BUCKET_EMPTY;
    }

    size_t mask = o->bucket_cap - 1u;
    for (size_t i = 0; i < o->size; ++i) {
        const bjson_string_t *k = &o->entries[i].key;
        uint64_t h = bj_hash_str(bjson_str_cstr(k), k->len);
        size_t slot = (size_t)h & mask;
        while (o->buckets[slot] != BJSON_BUCKET_EMPTY) {
            slot = (slot + 1u) & mask;
        }
        o->buckets[slot] = i;
    }
    return true;
}

static size_t bj_obj_find_index(const bjson_object_t *o, const char *key, size_t key_len) {
    if (o->size == 0) return SIZE_MAX;
    if (o->buckets && o->bucket_cap > 0) {
        size_t mask = o->bucket_cap - 1u;
        uint64_t h = bj_hash_str(key, key_len);
        size_t slot = (size_t)h & mask;
        for (;;) {
            size_t idx = o->buckets[slot];
            if (idx == BJSON_BUCKET_EMPTY) return SIZE_MAX;
            const bjson_string_t *ek = &o->entries[idx].key;
            if (ek->len == key_len && (key_len == 0 || memcmp(bjson_str_cstr(ek), key, key_len) == 0)) {
                return idx;
            }
            slot = (slot + 1u) & mask;
        }
    }
    for (size_t i = 0; i < o->size; ++i) {
        const bjson_string_t *ek = &o->entries[i].key;
        if (ek->len == key_len && (key_len == 0 || memcmp(bjson_str_cstr(ek), key, key_len) == 0)) {
            return i;
        }
    }
    return SIZE_MAX;
}

BJSON_API size_t bjson_obj_size(const bjson_value_t *obj) {
    return (obj && obj->kind == BJSON_KIND_OBJECT) ? obj->as.obj.size : 0;
}

BJSON_API const bjson_kv_t *bjson_obj_at(const bjson_value_t *obj, size_t idx) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT || idx >= obj->as.obj.size) return NULL;
    return &obj->as.obj.entries[idx];
}

BJSON_API bool bjson_obj_reserve(bjson_value_t *obj, size_t min_cap) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT) return false;
    bjson_object_t *o = &obj->as.obj;
    bjson_alloc_t *a = bj_resolve_alloc(obj->alloc);
    if (min_cap > o->cap) {
        size_t ncap = (o->cap == 0) ? 4u : o->cap;
        while (ncap < min_cap) ncap *= 2u;
        bjson_kv_t *ne = (bjson_kv_t *)bj_alloc(a, ncap * sizeof(bjson_kv_t), BJSON_DEFAULT_ALIGN);
        if (!ne) return false;
        if (o->size > 0) memcpy(ne, o->entries, o->size * sizeof(bjson_kv_t));
        if (o->entries) bj_free(a, o->entries, o->cap * sizeof(bjson_kv_t), BJSON_DEFAULT_ALIGN);
        o->entries = ne;
        o->cap     = ncap;
    }
    if (min_cap >= BJSON_OBJ_HASH_THRESHOLD && o->bucket_cap < min_cap * 2u) {
        return bj_obj_rebuild_index(a, o, min_cap);
    }
    return true;
}

BJSON_API bjson_value_t *bjson_obj_get_mut_n(bjson_value_t *obj, const char *key, size_t key_len) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT || (!key && key_len > 0)) return NULL;
    size_t idx = bj_obj_find_index(&obj->as.obj, key ? key : "", key_len);
    return (idx == SIZE_MAX) ? NULL : &obj->as.obj.entries[idx].val;
}

BJSON_API bjson_value_t *bjson_obj_get_mut(bjson_value_t *obj, const char *key) {
    return key ? bjson_obj_get_mut_n(obj, key, strlen(key)) : NULL;
}

BJSON_API const bjson_value_t *bjson_obj_get_n(const bjson_value_t *obj, const char *key, size_t key_len) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT || (!key && key_len > 0)) return NULL;
    size_t idx = bj_obj_find_index(&obj->as.obj, key ? key : "", key_len);
    return (idx == SIZE_MAX) ? NULL : &obj->as.obj.entries[idx].val;
}

BJSON_API const bjson_value_t *bjson_obj_get(const bjson_value_t *obj, const char *key) {
    return key ? bjson_obj_get_n(obj, key, strlen(key)) : NULL;
}

BJSON_API bool bjson_obj_contains(const bjson_value_t *obj, const char *key) {
    return bjson_obj_get(obj, key) != NULL;
}

BJSON_API bjson_value_t *bjson_obj_set_slot_n(bjson_value_t *obj, const char *key, size_t key_len) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT || (!key && key_len > 0)) return NULL;
    bjson_object_t *o = &obj->as.obj;
    bjson_alloc_t *a = bj_resolve_alloc(obj->alloc);

    size_t existing = bj_obj_find_index(o, key ? key : "", key_len);
    if (existing != SIZE_MAX) {
        return &o->entries[existing].val;
    }

    if (o->size == o->cap) {
        if (!bjson_obj_reserve(obj, o->size + 1u)) return NULL;
    }

    size_t new_idx = o->size;
    if (!bjson_priv_str_init_n(a, &o->entries[new_idx].key, key ? key : "", key_len)) {
        return NULL;
    }
    bjson_value_init(&o->entries[new_idx].val, a);
    o->size++;

    /* Insert into hash index or upgrade once reaching threshold */
    if (o->size >= BJSON_OBJ_HASH_THRESHOLD) {
        if (!o->buckets || o->size * 2u > o->bucket_cap) {
            if (!bj_obj_rebuild_index(a, o, o->size)) {
                /* Lookup still works via linear fallback if index OOMs, or fail cleanly */
                o->size--;
                bjson_priv_str_destroy(a, &o->entries[new_idx].key);
                return NULL;
            }
        } else {
            size_t mask = o->bucket_cap - 1u;
            uint64_t h = bj_hash_str(key ? key : "", key_len);
            size_t slot = (size_t)h & mask;
            while (o->buckets[slot] != BJSON_BUCKET_EMPTY) {
                slot = (slot + 1u) & mask;
            }
            o->buckets[slot] = new_idx;
        }
    }

    return &o->entries[new_idx].val;
}

BJSON_API bjson_value_t *bjson_obj_set_slot(bjson_value_t *obj, const char *key) {
    return key ? bjson_obj_set_slot_n(obj, key, strlen(key)) : NULL;
}

BJSON_API bool bjson_obj_set_null(bjson_value_t *obj, const char *key) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    bjson_set_null(s);
    return true;
}

BJSON_API bool bjson_obj_set_bool(bjson_value_t *obj, const char *key, bool b) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    bjson_set_bool(s, b);
    return true;
}

BJSON_API bool bjson_obj_set_int64(bjson_value_t *obj, const char *key, int64_t i) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    bjson_set_int64(s, i);
    return true;
}

BJSON_API bool bjson_obj_set_uint64(bjson_value_t *obj, const char *key, uint64_t u) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    bjson_set_uint64(s, u);
    return true;
}

BJSON_API bool bjson_obj_set_double(bjson_value_t *obj, const char *key, double d) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    bjson_set_double(s, d);
    return true;
}

BJSON_API bool bjson_obj_set_str(bjson_value_t *obj, const char *key, const char *str) {
    bjson_value_t *s = bjson_obj_set_slot(obj, key);
    if (!s) return false;
    return bjson_set_string(s, str);
}

BJSON_API bool bjson_obj_erase(bjson_value_t *obj, const char *key) {
    if (!obj || obj->kind != BJSON_KIND_OBJECT || !key) return false;
    bjson_object_t *o = &obj->as.obj;
    bjson_alloc_t *a = bj_resolve_alloc(obj->alloc);
    size_t idx = bj_obj_find_index(o, key, strlen(key));
    if (idx == SIZE_MAX) return false;

    bjson_priv_str_destroy(a, &o->entries[idx].key);
    bjson_value_destroy(&o->entries[idx].val);
    size_t tail = o->size - idx - 1u;
    if (tail > 0) {
        memmove(&o->entries[idx], &o->entries[idx + 1u], tail * sizeof(bjson_kv_t));
    }
    o->size--;
    if (o->buckets) {
        (void)bj_obj_rebuild_index(a, o, o->size);
    }
    return true;
}
