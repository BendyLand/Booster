/*
 * bredis_parser.c - Complete RESP3 & RESP2 Streaming State-Machine Parser
 */

#include "bredis_internal.h"

/* -------------------------------------------------------------------------
 * Default Allocator (`malloc` / `free` backed `booster_alloc_t`)
 * ------------------------------------------------------------------------- */
static void *bredis_default_alloc_fn(size_t bytes, size_t align, void *ctx) {
    (void)align;
    (void)ctx;
    return malloc(bytes == 0u ? 1u : bytes);
}

static void bredis_default_free_fn(void *ptr, size_t bytes, size_t align, void *ctx) {
    (void)bytes;
    (void)align;
    (void)ctx;
    free(ptr);
}

static bredis_alloc_t bredis_g_default_alloc = {
    bredis_default_alloc_fn,
    bredis_default_free_fn,
    NULL
};

BREDIS_API bredis_alloc_t *bredis_default_alloc(void) {
    return &bredis_g_default_alloc;
}

/* -------------------------------------------------------------------------
 * Status & Type String Helpers
 * ------------------------------------------------------------------------- */
BREDIS_API const char *bredis_parse_status_str(bredis_parse_status_t status) {
    switch (status) {
        case BREDIS_PARSE_OK:              return "OK";
        case BREDIS_PARSE_NEED_MORE:       return "Need more input bytes";
        case BREDIS_PARSE_ERR_INVALID_ARG: return "Invalid argument";
        case BREDIS_PARSE_ERR_OOM:         return "Out of memory";
        case BREDIS_PARSE_ERR_PROTOCOL:    return "RESP protocol syntax error";
        case BREDIS_PARSE_ERR_NUMBER:      return "Invalid RESP numeric/boolean literal";
        case BREDIS_PARSE_ERR_OVERFLOW:    return "Numeric or length overflow";
        case BREDIS_PARSE_ERR_DEPTH_LIMIT: return "Maximum nesting depth exceeded";
        case BREDIS_PARSE_ERR_SIZE_LIMIT:  return "Maximum frame/bulk size exceeded";
        case BREDIS_PARSE_ERR_IO:          return "POSIX descriptor I/O error";
        default:                           return "Unknown error";
    }
}

BREDIS_API const char *bredis_type_str(bredis_type_t type) {
    switch (type) {
        case BREDIS_TYPE_NULL:            return "null";
        case BREDIS_TYPE_SIMPLE_STRING:   return "simple_string";
        case BREDIS_TYPE_SIMPLE_ERROR:    return "simple_error";
        case BREDIS_TYPE_INTEGER:         return "integer";
        case BREDIS_TYPE_DOUBLE:          return "double";
        case BREDIS_TYPE_BOOLEAN:         return "boolean";
        case BREDIS_TYPE_BLOB_STRING:     return "blob_string";
        case BREDIS_TYPE_BLOB_ERROR:      return "blob_error";
        case BREDIS_TYPE_VERBATIM_STRING: return "verbatim_string";
        case BREDIS_TYPE_BIG_NUMBER:      return "big_number";
        case BREDIS_TYPE_ARRAY:           return "array";
        case BREDIS_TYPE_SET:             return "set";
        case BREDIS_TYPE_PUSH:            return "push";
        case BREDIS_TYPE_MAP:             return "map";
        case BREDIS_TYPE_ATTRIBUTE:       return "attribute";
        default:                          return "unknown";
    }
}

/* -------------------------------------------------------------------------
 * RESP3 AST / DOM Node Lifecycle & Inspection Helpers
 * ------------------------------------------------------------------------- */
BREDIS_INTERNAL void bredis_node_destroy_contents(bredis_node_t *node, bredis_alloc_t *a) {
    if (!node) return;
    bredis_alloc_t *al = bredis_resolve_alloc(a ? a : node->alloc);
    if (node->str) {
        bredis_mem_free(al, node->str, node->str_cap);
        node->str     = NULL;
        node->len     = 0u;
        node->str_cap = 0u;
    }
    if (node->elements) {
        for (size_t i = 0u; i < node->element_count; ++i) {
            bredis_node_destroy_contents(&node->elements[i], al);
        }
        bredis_mem_free(al, node->elements, node->element_cap * sizeof(bredis_node_t));
        node->elements      = NULL;
        node->element_count = 0u;
        node->element_cap   = 0u;
        node->pair_count    = 0u;
    }
    if (node->attributes) {
        bredis_node_free(node->attributes);
        node->attributes = NULL;
    }
}

BREDIS_API void bredis_node_free(bredis_node_t *node) {
    if (!node) return;
    bredis_alloc_t *al = bredis_resolve_alloc(node->alloc);
    bredis_node_destroy_contents(node, al);
    bredis_mem_free(al, node, sizeof(bredis_node_t));
}

BREDIS_API bool bredis_node_is_error(const bredis_node_t *node) {
    if (!node) return false;
    return node->type == BREDIS_TYPE_SIMPLE_ERROR ||
           node->type == BREDIS_TYPE_BLOB_ERROR;
}

BREDIS_API bool bredis_node_is_string(const bredis_node_t *node) {
    if (!node) return false;
    return node->type == BREDIS_TYPE_SIMPLE_STRING ||
           node->type == BREDIS_TYPE_BLOB_STRING ||
           node->type == BREDIS_TYPE_VERBATIM_STRING;
}

BREDIS_API bool bredis_node_str_eq(const bredis_node_t *node, const char *cstr) {
    if (!node || !cstr || !node->str) return false;
    size_t clen = strlen(cstr);
    return node->len == clen && memcmp(node->str, cstr, clen) == 0;
}

BREDIS_API const bredis_node_t *bredis_node_map_get_n(
    const bredis_node_t *map_or_attr,
    const char          *key,
    size_t               key_len) {
    if (!map_or_attr || !key) return NULL;
    if (map_or_attr->type != BREDIS_TYPE_MAP &&
        map_or_attr->type != BREDIS_TYPE_ATTRIBUTE) {
        return NULL;
    }
    for (size_t i = 0u; i + 1u < map_or_attr->element_count; i += 2u) {
        const bredis_node_t *k = &map_or_attr->elements[i];
        if (k->str && k->len == key_len && memcmp(k->str, key, key_len) == 0) {
            return &map_or_attr->elements[i + 1u];
        }
    }
    return NULL;
}

BREDIS_API const bredis_node_t *bredis_node_map_get(
    const bredis_node_t *map_or_attr,
    const char          *key) {
    if (!key) return NULL;
    return bredis_node_map_get_n(map_or_attr, key, strlen(key));
}

BREDIS_API const bredis_node_t *bredis_node_attr_get(
    const bredis_node_t *node,
    const char          *key) {
    if (!node || !node->attributes || !key) return NULL;
    return bredis_node_map_get(node->attributes, key);
}

/* -------------------------------------------------------------------------
 * Strict Numeric & Literal Parsers
 * ------------------------------------------------------------------------- */
static bredis_parse_status_t bredis_parse_i64(
    const char *s,
    size_t      len,
    int64_t    *out_val) {
    if (len == 0u) return BREDIS_PARSE_ERR_NUMBER;
    size_t idx = 0u;
    bool neg = false;
    if (s[0] == '-') {
        neg = true;
        idx = 1u;
    } else if (s[0] == '+') {
        idx = 1u;
    }
    if (idx >= len) return BREDIS_PARSE_ERR_NUMBER;

    uint64_t limit = neg ? ((uint64_t)INT64_MAX + 1ULL) : (uint64_t)INT64_MAX;
    uint64_t acc = 0ULL;
    for (; idx < len; ++idx) {
        char c = s[idx];
        if (c < '0' || c > '9') return BREDIS_PARSE_ERR_NUMBER;
        uint64_t d = (uint64_t)(c - '0');
        if (acc > (limit - d) / 10ULL) return BREDIS_PARSE_ERR_OVERFLOW;
        acc = acc * 10ULL + d;
    }
    if (neg) {
        if (acc == (uint64_t)INT64_MAX + 1ULL) {
            *out_val = INT64_MIN;
        } else {
            *out_val = -(int64_t)acc;
        }
    } else {
        *out_val = (int64_t)acc;
    }
    return BREDIS_PARSE_OK;
}

static bredis_parse_status_t bredis_parse_size_nonneg(
    const char *s,
    size_t      len,
    size_t     *out_val) {
    if (len == 0u) return BREDIS_PARSE_ERR_NUMBER;
    size_t acc = 0u;
    for (size_t i = 0u; i < len; ++i) {
        char c = s[i];
        if (c < '0' || c > '9') return BREDIS_PARSE_ERR_NUMBER;
        size_t d = (size_t)(c - '0');
        if (acc > (SIZE_MAX - d) / 10u) return BREDIS_PARSE_ERR_OVERFLOW;
        acc = acc * 10u + d;
    }
    *out_val = acc;
    return BREDIS_PARSE_OK;
}

static bool bredis_ascii_ieq(const char *a, size_t len, const char *lit) {
    if (strlen(lit) != len) return false;
    for (size_t i = 0u; i < len; ++i) {
        char ca = a[i];
        char cb = lit[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + ('a' - 'A'));
        if (ca != cb) return false;
    }
    return true;
}

static bredis_parse_status_t bredis_parse_double_strict(
    const char *s,
    size_t      len,
    double     *out_val) {
    if (len == 0u || len > 128u) return BREDIS_PARSE_ERR_NUMBER;
    if (bredis_ascii_ieq(s, len, "inf") || bredis_ascii_ieq(s, len, "+inf")) {
        *out_val = (double)INFINITY;
        return BREDIS_PARSE_OK;
    }
    if (bredis_ascii_ieq(s, len, "-inf")) {
        *out_val = -(double)INFINITY;
        return BREDIS_PARSE_OK;
    }
    if (bredis_ascii_ieq(s, len, "nan") ||
        bredis_ascii_ieq(s, len, "+nan") ||
        bredis_ascii_ieq(s, len, "-nan")) {
        *out_val = (double)NAN;
        return BREDIS_PARSE_OK;
    }

    /* Validate strict decimal / scientific notation (no spaces, no hex floats) */
    size_t i = 0u;
    if (s[i] == '+' || s[i] == '-') i++;
    size_t int_digits = 0u;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        int_digits++;
        i++;
    }
    size_t frac_digits = 0u;
    if (i < len && s[i] == '.') {
        i++;
        while (i < len && s[i] >= '0' && s[i] <= '9') {
            frac_digits++;
            i++;
        }
    }
    if (int_digits == 0u && frac_digits == 0u) return BREDIS_PARSE_ERR_NUMBER;
    if (i < len && (s[i] == 'e' || s[i] == 'E')) {
        i++;
        if (i < len && (s[i] == '+' || s[i] == '-')) i++;
        size_t exp_digits = 0u;
        while (i < len && s[i] >= '0' && s[i] <= '9') {
            exp_digits++;
            i++;
        }
        if (exp_digits == 0u) return BREDIS_PARSE_ERR_NUMBER;
    }
    if (i != len) return BREDIS_PARSE_ERR_NUMBER;

    char tmp[132];
    memcpy(tmp, s, len);
    tmp[len] = '\0';
    char *endp = NULL;
    double v = strtod(tmp, &endp);
    if (!endp || (size_t)(endp - tmp) != len) return BREDIS_PARSE_ERR_NUMBER;
    *out_val = v;
    return BREDIS_PARSE_OK;
}

static bool bredis_validate_bignum(const char *s, size_t len) {
    if (len == 0u) return false;
    size_t i = 0u;
    if (s[0] == '+' || s[0] == '-') i++;
    if (i >= len) return false;
    for (; i < len; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
    }
    return true;
}

/* -------------------------------------------------------------------------
 * Incremental Parser State Machine Internals
 * ------------------------------------------------------------------------- */
enum {
    BREDIS_PSTATE_TYPE = 0,
    BREDIS_PSTATE_LINE,
    BREDIS_PSTATE_LINE_LF,
    BREDIS_PSTATE_LEN_LINE,
    BREDIS_PSTATE_LEN_LINE_LF,
    BREDIS_PSTATE_BULK_DATA,
    BREDIS_PSTATE_BULK_CR,
    BREDIS_PSTATE_BULK_LF,
    BREDIS_PSTATE_STR_CHUNK_SEMI,
    BREDIS_PSTATE_STR_CHUNK_LEN,
    BREDIS_PSTATE_STR_CHUNK_LEN_LF,
    BREDIS_PSTATE_STR_CHUNK_DATA,
    BREDIS_PSTATE_STR_CHUNK_CR,
    BREDIS_PSTATE_STR_CHUNK_LF,
    BREDIS_PSTATE_DOT_CR,
    BREDIS_PSTATE_DOT_LF,
    BREDIS_PSTATE_ERROR
};

static void bredis_frame_cleanup(bredis_parse_frame_t *f, bredis_alloc_t *a) {
    if (f->elements) {
        for (size_t i = 0u; i < f->element_count; ++i) {
            bredis_node_destroy_contents(&f->elements[i], a);
        }
        bredis_mem_free(a, f->elements, f->element_cap * sizeof(bredis_node_t));
        f->elements      = NULL;
        f->element_count = 0u;
        f->element_cap   = 0u;
    }
    if (f->self_attr) {
        bredis_node_free(f->self_attr);
        f->self_attr = NULL;
    }
    if (f->elem_pending_attr) {
        bredis_node_free(f->elem_pending_attr);
        f->elem_pending_attr = NULL;
    }
}

BREDIS_API void bredis_parser_init(
    bredis_parser_t            *p,
    const bredis_parser_opts_t *opts,
    bredis_alloc_t             *alloc) {
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->alloc = bredis_resolve_alloc(alloc);
    if (opts) {
        p->opts = *opts;
    }
    if (p->opts.max_depth == 0u)          p->opts.max_depth          = BREDIS_DEF_MAX_DEPTH;
    if (p->opts.max_bulk_bytes == 0u)     p->opts.max_bulk_bytes     = BREDIS_DEF_MAX_BULK_BYTES;
    if (p->opts.max_line_bytes == 0u)     p->opts.max_line_bytes     = BREDIS_DEF_MAX_LINE_BYTES;
    if (p->opts.max_array_elements == 0u) p->opts.max_array_elements = BREDIS_DEF_MAX_ARRAY_ELEMENTS;
    p->state      = BREDIS_PSTATE_TYPE;
    p->sticky_err = BREDIS_PARSE_OK;
}

BREDIS_API void bredis_parser_reset(bredis_parser_t *p) {
    if (!p) return;
    bredis_alloc_t *a = bredis_resolve_alloc(p->alloc);
    while (p->stack_len > 0u) {
        p->stack_len--;
        bredis_frame_cleanup(&p->stack[p->stack_len], a);
    }
    if (p->top_pending_attr) {
        bredis_node_free(p->top_pending_attr);
        p->top_pending_attr = NULL;
    }
    if (p->bulk_buf) {
        bredis_mem_free(a, p->bulk_buf, p->bulk_cap);
        p->bulk_buf = NULL;
        p->bulk_cap = 0u;
    }
    p->bulk_len       = 0u;
    p->bulk_expected  = 0u;
    p->bulk_read      = 0u;
    p->chunk_expected = 0u;
    p->chunk_read     = 0u;
    p->line_len       = 0u;
    p->cur_prefix     = '\0';
    p->state          = BREDIS_PSTATE_TYPE;
    p->sticky_err     = BREDIS_PARSE_OK;
}

BREDIS_API void bredis_parser_destroy(bredis_parser_t *p) {
    if (!p) return;
    bredis_alloc_t *a = bredis_resolve_alloc(p->alloc);
    bredis_parser_reset(p);
    if (p->line_buf) {
        bredis_mem_free(a, p->line_buf, p->line_cap);
        p->line_buf = NULL;
        p->line_cap = 0u;
    }
    if (p->stack) {
        bredis_mem_free(a, p->stack, p->stack_cap * sizeof(bredis_parse_frame_t));
        p->stack     = NULL;
        p->stack_cap = 0u;
    }
}

static void bredis_node_init_val(bredis_node_t *n, bredis_type_t type, bredis_alloc_t *a) {
    memset(n, 0, sizeof(*n));
    n->type  = type;
    n->alloc = a;
}

static bool bredis_node_set_copy_str(
    bredis_node_t  *n,
    const char     *src,
    size_t          len,
    bredis_alloc_t *a) {
    char * copy = (char *)bredis_mem_alloc(a, len + 1u);
    if (!copy) return false;
    if (len > 0u) {
        memcpy(copy, src, len);
    }
    copy[len]  = '\0';
    n->str     = copy;
    n->len     = len;
    n->str_cap = len + 1u;
    return true;
}

static bredis_node_t *bredis_take_pending_attr(bredis_parser_t *p) {
    bredis_node_t **slot = (p->stack_len > 0u)
        ? &p->stack[p->stack_len - 1u].elem_pending_attr
        : &p->top_pending_attr;
    bredis_node_t *attr = *slot;
    *slot = NULL;
    return attr;
}

static bredis_type_t bredis_agg_prefix_to_type(char prefix, bool *out_is_kv) {
    *out_is_kv = false;
    switch (prefix) {
        case '*': return BREDIS_TYPE_ARRAY;
        case '~': return BREDIS_TYPE_SET;
        case '>': return BREDIS_TYPE_PUSH;
        case '%': *out_is_kv = true; return BREDIS_TYPE_MAP;
        case '|': *out_is_kv = true; return BREDIS_TYPE_ATTRIBUTE;
        default:  return BREDIS_TYPE_NULL;
    }
}

static bredis_parse_status_t bredis_push_agg_frame(
    bredis_parser_t *p,
    bredis_type_t    type,
    bool             is_streamed,
    bool             is_kv_pairs,
    size_t           expected_children,
    bredis_node_t   *self_attr) {
    if (p->stack_len >= p->opts.max_depth) {
        if (self_attr) bredis_node_free(self_attr);
        return BREDIS_PARSE_ERR_DEPTH_LIMIT;
    }
    if (p->stack_len == p->stack_cap) {
        size_t new_cap = (p->stack_cap == 0u) ? 8u : (p->stack_cap * 2u);
        if (new_cap > p->opts.max_depth) new_cap = p->opts.max_depth;
        bredis_parse_frame_t *ns = (bredis_parse_frame_t *)bredis_mem_alloc(
            p->alloc, new_cap * sizeof(bredis_parse_frame_t));
        if (!ns) {
            if (self_attr) bredis_node_free(self_attr);
            return BREDIS_PARSE_ERR_OOM;
        }
        if (p->stack && p->stack_len > 0u) {
            memcpy(ns, p->stack, p->stack_len * sizeof(bredis_parse_frame_t));
        }
        if (p->stack) {
            bredis_mem_free(p->alloc, p->stack, p->stack_cap * sizeof(bredis_parse_frame_t));
        }
        p->stack     = ns;
        p->stack_cap = new_cap;
    }

    bredis_parse_frame_t *f = &p->stack[p->stack_len];
    memset(f, 0, sizeof(*f));
    f->type              = type;
    f->is_streamed       = is_streamed;
    f->is_kv_pairs       = is_kv_pairs;
    f->expected_children = expected_children;
    f->self_attr         = self_attr;

    if (!is_streamed && expected_children > 0u) {
        size_t init_cap = expected_children < 32u ? expected_children : 32u;
        f->elements = (bredis_node_t *)bredis_mem_alloc(
            p->alloc, init_cap * sizeof(bredis_node_t));
        if (!f->elements) {
            if (f->self_attr) bredis_node_free(f->self_attr);
            f->self_attr = NULL;
            return BREDIS_PARSE_ERR_OOM;
        }
        f->element_cap = init_cap;
    }

    p->stack_len++;
    return BREDIS_PARSE_OK;
}

static bool bredis_frame_append_child(
    bredis_alloc_t       *a,
    bredis_parse_frame_t *f,
    const bredis_node_t  *child) {
    if (f->element_count == f->element_cap) {
        size_t new_cap = (f->element_cap == 0u) ? 8u : (f->element_cap * 2u);
        if (!f->is_streamed && new_cap > f->expected_children) {
            new_cap = f->expected_children;
        }
        if (new_cap <= f->element_count) {
            new_cap = f->element_count + 1u;
        }
        bredis_node_t *ne = (bredis_node_t *)bredis_mem_alloc(
            a, new_cap * sizeof(bredis_node_t));
        if (!ne) return false;
        if (f->elements && f->element_count > 0u) {
            memcpy(ne, f->elements, f->element_count * sizeof(bredis_node_t));
        }
        if (f->elements) {
            bredis_mem_free(a, f->elements, f->element_cap * sizeof(bredis_node_t));
        }
        f->elements    = ne;
        f->element_cap = new_cap;
    }
    f->elements[f->element_count++] = *child;
    return true;
}

static void bredis_frame_to_node(
    bredis_parse_frame_t *f,
    bredis_alloc_t       *a,
    bredis_node_t        *out) {
    bredis_node_init_val(out, f->type, a);
    out->is_streamed   = f->is_streamed;
    out->elements      = f->elements;
    out->element_count = f->element_count;
    out->element_cap   = f->element_cap;
    out->pair_count    = f->is_kv_pairs ? (f->element_count / 2u) : 0u;
    out->attributes    = f->self_attr;
    f->elements        = NULL;
    f->element_count   = 0u;
    f->element_cap     = 0u;
    f->self_attr       = NULL;
}

/*
 * Iteratively delivers `cur` into the enclosing aggregate stack (or produces
 * `*out_root` when a non-attribute top-level node finishes).
 */
static bredis_parse_status_t bredis_parser_emit_node(
    bredis_parser_t *p,
    bredis_node_t    cur,
    bredis_node_t  **out_root) {
    bredis_alloc_t *a = p->alloc;

    for (;;) {
        if (p->stack_len == 0u) {
            if (cur.type == BREDIS_TYPE_ATTRIBUTE) {
                bredis_node_t *attr_box = (bredis_node_t *)bredis_mem_alloc(
                    a, sizeof(bredis_node_t));
                if (!attr_box) {
                    bredis_node_destroy_contents(&cur, a);
                    return BREDIS_PARSE_ERR_OOM;
                }
                *attr_box = cur;
                if (p->top_pending_attr) {
                    bredis_node_free(p->top_pending_attr);
                }
                p->top_pending_attr = attr_box;
                p->state = BREDIS_PSTATE_TYPE;
                return BREDIS_PARSE_OK;
            }
            if (!cur.attributes && p->top_pending_attr) {
                cur.attributes      = p->top_pending_attr;
                p->top_pending_attr = NULL;
            }
            bredis_node_t *root = (bredis_node_t *)bredis_mem_alloc(
                a, sizeof(bredis_node_t));
            if (!root) {
                bredis_node_destroy_contents(&cur, a);
                return BREDIS_PARSE_ERR_OOM;
            }
            *root     = cur;
            *out_root = root;
            p->state  = BREDIS_PSTATE_TYPE;
            return BREDIS_PARSE_OK;
        }

        bredis_parse_frame_t *top = &p->stack[p->stack_len - 1u];
        if (cur.type == BREDIS_TYPE_ATTRIBUTE) {
            bredis_node_t *attr_box = (bredis_node_t *)bredis_mem_alloc(
                a, sizeof(bredis_node_t));
            if (!attr_box) {
                bredis_node_destroy_contents(&cur, a);
                return BREDIS_PARSE_ERR_OOM;
            }
            *attr_box = cur;
            if (top->elem_pending_attr) {
                bredis_node_free(top->elem_pending_attr);
            }
            top->elem_pending_attr = attr_box;
            p->state = BREDIS_PSTATE_TYPE;
            return BREDIS_PARSE_OK;
        }

        if (!cur.attributes && top->elem_pending_attr) {
            cur.attributes         = top->elem_pending_attr;
            top->elem_pending_attr = NULL;
        }
        if (top->is_streamed && top->element_count >= p->opts.max_array_elements * 2u) {
            bredis_node_destroy_contents(&cur, a);
            return BREDIS_PARSE_ERR_SIZE_LIMIT;
        }
        if (!bredis_frame_append_child(a, top, &cur)) {
            bredis_node_destroy_contents(&cur, a);
            return BREDIS_PARSE_ERR_OOM;
        }

        if (!top->is_streamed && top->element_count == top->expected_children) {
            bredis_node_t parent_node;
            bredis_frame_to_node(top, a, &parent_node);
            p->stack_len--;
            cur = parent_node;
            continue;
        }

        p->state = BREDIS_PSTATE_TYPE;
        return BREDIS_PARSE_OK;
    }
}

static bredis_parse_status_t bredis_fail(
    bredis_parser_t      *p,
    bredis_parse_status_t st) {
    p->sticky_err = st;
    p->state      = BREDIS_PSTATE_ERROR;
    return st;
}

BREDIS_API bredis_parse_status_t bredis_parser_feed(
    bredis_parser_t *p,
    const void      *data,
    size_t           len,
    size_t          *out_consumed,
    bredis_node_t  **out_node) {
    if (out_consumed) *out_consumed = 0u;
    if (out_node)     *out_node     = NULL;
    if (!p || !out_consumed || !out_node || (!data && len > 0u)) {
        return BREDIS_PARSE_ERR_INVALID_ARG;
    }
    if (p->state == BREDIS_PSTATE_ERROR) {
        return p->sticky_err != BREDIS_PARSE_OK ? p->sticky_err : BREDIS_PARSE_ERR_PROTOCOL;
    }

    const char     *bytes = (const char *)data;
    size_t          pos   = 0u;
    bredis_alloc_t *a     = p->alloc;

    while (pos < len) {
        switch (p->state) {
            case BREDIS_PSTATE_TYPE: {
                char ch = bytes[pos++];
                p->cur_prefix = ch;
                p->line_len   = 0u;
                switch (ch) {
                    case '+':
                    case '-':
                    case ':':
                    case '_':
                    case ',':
                    case '#':
                    case '(':
                        p->state = BREDIS_PSTATE_LINE;
                        break;
                    case '$':
                    case '!':
                    case '=':
                    case '*':
                    case '~':
                    case '>':
                    case '%':
                    case '|':
                        p->state = BREDIS_PSTATE_LEN_LINE;
                        break;
                    case '.': {
                        if (p->stack_len == 0u) {
                            *out_consumed = pos - 1u;
                            return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                        }
                        bredis_parse_frame_t *top = &p->stack[p->stack_len - 1u];
                        if (!top->is_streamed || top->elem_pending_attr != NULL) {
                            *out_consumed = pos - 1u;
                            return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                        }
                        if (top->is_kv_pairs && (top->element_count % 2u) != 0u) {
                            *out_consumed = pos - 1u;
                            return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                        }
                        p->state = BREDIS_PSTATE_DOT_CR;
                        break;
                    }
                    default:
                        *out_consumed = pos - 1u;
                        return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                break;
            }

            case BREDIS_PSTATE_DOT_CR: {
                char ch = bytes[pos];
                if (ch != '\r') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                p->state = BREDIS_PSTATE_DOT_LF;
                break;
            }

            case BREDIS_PSTATE_DOT_LF: {
                char ch = bytes[pos];
                if (ch != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                bredis_parse_frame_t *top = &p->stack[p->stack_len - 1u];
                bredis_node_t done_agg;
                bredis_frame_to_node(top, a, &done_agg);
                p->stack_len--;

                bredis_node_t *root = NULL;
                bredis_parse_status_t st = bredis_parser_emit_node(p, done_agg, &root);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }
                if (root) {
                    *out_consumed = pos;
                    *out_node     = root;
                    return BREDIS_PARSE_OK;
                }
                break;
            }

            case BREDIS_PSTATE_LINE:
            case BREDIS_PSTATE_LEN_LINE:
            case BREDIS_PSTATE_STR_CHUNK_LEN: {
                char ch = bytes[pos];
                if (ch == '\r') {
                    pos++;
                    if (p->state == BREDIS_PSTATE_LINE) {
                        p->state = BREDIS_PSTATE_LINE_LF;
                    } else if (p->state == BREDIS_PSTATE_LEN_LINE) {
                        p->state = BREDIS_PSTATE_LEN_LINE_LF;
                    } else {
                        p->state = BREDIS_PSTATE_STR_CHUNK_LEN_LF;
                    }
                    break;
                }
                if (ch == '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                if (p->line_len >= p->opts.max_line_bytes) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_SIZE_LIMIT);
                }
                if (!bredis_buf_reserve(a, &p->line_buf, p->line_len, &p->line_cap, p->line_len + 1u)) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_OOM);
                }
                p->line_buf[p->line_len++] = ch;
                pos++;
                break;
            }

            case BREDIS_PSTATE_LINE_LF: {
                if (bytes[pos] != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;

                bredis_node_t node;
                bredis_parse_status_t st = BREDIS_PARSE_OK;
                const char *lb = p->line_buf ? p->line_buf : "";
                size_t      ll = p->line_len;

                switch (p->cur_prefix) {
                    case '+':
                        bredis_node_init_val(&node, BREDIS_TYPE_SIMPLE_STRING, a);
                        if (!bredis_node_set_copy_str(&node, lb, ll, a)) st = BREDIS_PARSE_ERR_OOM;
                        break;
                    case '-':
                        bredis_node_init_val(&node, BREDIS_TYPE_SIMPLE_ERROR, a);
                        if (!bredis_node_set_copy_str(&node, lb, ll, a)) st = BREDIS_PARSE_ERR_OOM;
                        break;
                    case ':': {
                        int64_t iv = 0;
                        st = bredis_parse_i64(lb, ll, &iv);
                        if (st == BREDIS_PARSE_OK) {
                            bredis_node_init_val(&node, BREDIS_TYPE_INTEGER, a);
                            node.i64 = iv;
                        }
                        break;
                    }
                    case '_':
                        if (ll != 0u) {
                            st = BREDIS_PARSE_ERR_PROTOCOL;
                        } else {
                            bredis_node_init_val(&node, BREDIS_TYPE_NULL, a);
                        }
                        break;
                    case '#':
                        if (ll != 1u || (lb[0] != 't' && lb[0] != 'f')) {
                            st = BREDIS_PARSE_ERR_NUMBER;
                        } else {
                            bredis_node_init_val(&node, BREDIS_TYPE_BOOLEAN, a);
                            node.boolean = (lb[0] == 't');
                        }
                        break;
                    case ',': {
                        double dv = 0.0;
                        st = bredis_parse_double_strict(lb, ll, &dv);
                        if (st == BREDIS_PARSE_OK) {
                            bredis_node_init_val(&node, BREDIS_TYPE_DOUBLE, a);
                            node.dbl = dv;
                        }
                        break;
                    }
                    case '(':
                        if (!bredis_validate_bignum(lb, ll)) {
                            st = BREDIS_PARSE_ERR_NUMBER;
                        } else {
                            bredis_node_init_val(&node, BREDIS_TYPE_BIG_NUMBER, a);
                            if (!bredis_node_set_copy_str(&node, lb, ll, a)) st = BREDIS_PARSE_ERR_OOM;
                        }
                        break;
                    default:
                        st = BREDIS_PARSE_ERR_PROTOCOL;
                        break;
                }

                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }

                node.attributes = bredis_take_pending_attr(p);
                bredis_node_t *root = NULL;
                st = bredis_parser_emit_node(p, node, &root);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }
                if (root) {
                    *out_consumed = pos;
                    *out_node     = root;
                    return BREDIS_PARSE_OK;
                }
                break;
            }

            case BREDIS_PSTATE_LEN_LINE_LF: {
                if (bytes[pos] != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;

                const char *lb = p->line_buf ? p->line_buf : "";
                size_t      ll = p->line_len;
                char        pf = p->cur_prefix;

                /* 1. Streamed string (`$?\r\n`) or streamed aggregate (`*?\r\n`, etc.) */
                if (ll == 1u && lb[0] == '?') {
                    if (pf == '$') {
                        p->bulk_len       = 0u;
                        p->chunk_expected = 0u;
                        p->chunk_read     = 0u;
                        p->state          = BREDIS_PSTATE_STR_CHUNK_SEMI;
                        break;
                    }
                    if (pf == '*' || pf == '~' || pf == '>' || pf == '%' || pf == '|') {
                        bool is_kv = false;
                        bredis_type_t atype = bredis_agg_prefix_to_type(pf, &is_kv);
                        bredis_node_t *sattr = (pf == '|') ? NULL : bredis_take_pending_attr(p);
                        bredis_parse_status_t st = bredis_push_agg_frame(
                            p, atype, true, is_kv, 0u, sattr);
                        if (st != BREDIS_PARSE_OK) {
                            *out_consumed = pos;
                            return bredis_fail(p, st);
                        }
                        p->state = BREDIS_PSTATE_TYPE;
                        break;
                    }
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }

                /* 2. RESP2 legacy Null (`$-1\r\n` or `*-1\r\n`) */
                if (ll == 2u && lb[0] == '-' && lb[1] == '1') {
                    if (pf != '$' && pf != '*') {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                    }
                    bredis_node_t nnode;
                    bredis_node_init_val(&nnode, BREDIS_TYPE_NULL, a);
                    nnode.is_resp2_null = true;
                    nnode.attributes    = bredis_take_pending_attr(p);
                    bredis_node_t *root = NULL;
                    bredis_parse_status_t st = bredis_parser_emit_node(p, nnode, &root);
                    if (st != BREDIS_PARSE_OK) {
                        *out_consumed = pos;
                        return bredis_fail(p, st);
                    }
                    if (root) {
                        *out_consumed = pos;
                        *out_node     = root;
                        return BREDIS_PARSE_OK;
                    }
                    break;
                }

                /* 3. Non-negative integer length `N` */
                size_t count = 0u;
                bredis_parse_status_t st = bredis_parse_size_nonneg(lb, ll, &count);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }

                if (pf == '$' || pf == '!' || pf == '=') {
                    if (count > p->opts.max_bulk_bytes) {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_SIZE_LIMIT);
                    }
                    if (pf == '=' && count < 4u) {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                    }
                    char *bb = (char *)bredis_mem_alloc(a, count + 1u);
                    if (!bb) {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_OOM);
                    }
                    if (p->bulk_buf) {
                        bredis_mem_free(a, p->bulk_buf, p->bulk_cap);
                    }
                    p->bulk_buf      = bb;
                    p->bulk_cap      = count + 1u;
                    p->bulk_len      = count;
                    p->bulk_expected = count;
                    p->bulk_read     = 0u;
                    p->state         = (count == 0u) ? BREDIS_PSTATE_BULK_CR : BREDIS_PSTATE_BULK_DATA;
                    break;
                }

                /* Aggregate (`*`, `~`, `>`, `%`, `|`) */
                if (count > p->opts.max_array_elements) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_SIZE_LIMIT);
                }
                bool is_kv = false;
                bredis_type_t atype = bredis_agg_prefix_to_type(pf, &is_kv);
                if (is_kv && count > (SIZE_MAX / 2u)) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_OVERFLOW);
                }
                size_t total_children = is_kv ? (count * 2u) : count;

                if (total_children == 0u) {
                    bredis_node_t empty_agg;
                    bredis_node_init_val(&empty_agg, atype, a);
                    if (atype != BREDIS_TYPE_ATTRIBUTE) {
                        empty_agg.attributes = bredis_take_pending_attr(p);
                    }
                    bredis_node_t *root = NULL;
                    st = bredis_parser_emit_node(p, empty_agg, &root);
                    if (st != BREDIS_PARSE_OK) {
                        *out_consumed = pos;
                        return bredis_fail(p, st);
                    }
                    if (root) {
                        *out_consumed = pos;
                        *out_node     = root;
                        return BREDIS_PARSE_OK;
                    }
                    break;
                }

                bredis_node_t *sattr = (atype == BREDIS_TYPE_ATTRIBUTE)
                    ? NULL
                    : bredis_take_pending_attr(p);
                st = bredis_push_agg_frame(p, atype, false, is_kv, total_children, sattr);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }
                p->state = BREDIS_PSTATE_TYPE;
                break;
            }

            case BREDIS_PSTATE_BULK_DATA: {
                size_t rem   = p->bulk_expected - p->bulk_read;
                size_t avail = len - pos;
                size_t take  = (rem < avail) ? rem : avail;
                memcpy(p->bulk_buf + p->bulk_read, bytes + pos, take);
                p->bulk_read += take;
                pos          += take;
                if (p->bulk_read == p->bulk_expected) {
                    p->state = BREDIS_PSTATE_BULK_CR;
                }
                break;
            }

            case BREDIS_PSTATE_BULK_CR: {
                if (bytes[pos] != '\r') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                p->state = BREDIS_PSTATE_BULK_LF;
                break;
            }

            case BREDIS_PSTATE_BULK_LF: {
                if (bytes[pos] != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;

                bredis_node_t bnode;
                if (p->cur_prefix == '=') {
                    if (p->bulk_len < 4u || p->bulk_buf[3] != ':') {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                    }
                    bredis_node_init_val(&bnode, BREDIS_TYPE_VERBATIM_STRING, a);
                    bnode.encoding[0] = p->bulk_buf[0];
                    bnode.encoding[1] = p->bulk_buf[1];
                    bnode.encoding[2] = p->bulk_buf[2];
                    bnode.encoding[3] = '\0';
                    size_t body_len = p->bulk_len - 4u;
                    if (body_len > 0u) {
                        memmove(p->bulk_buf, p->bulk_buf + 4u, body_len);
                    }
                    p->bulk_buf[body_len] = '\0';
                    bnode.str     = p->bulk_buf;
                    bnode.len     = body_len;
                    bnode.str_cap = p->bulk_cap;
                } else {
                    bredis_type_t btype = (p->cur_prefix == '!')
                        ? BREDIS_TYPE_BLOB_ERROR
                        : BREDIS_TYPE_BLOB_STRING;
                    bredis_node_init_val(&bnode, btype, a);
                    p->bulk_buf[p->bulk_len] = '\0';
                    bnode.str     = p->bulk_buf;
                    bnode.len     = p->bulk_len;
                    bnode.str_cap = p->bulk_cap;
                }

                p->bulk_buf      = NULL;
                p->bulk_cap      = 0u;
                p->bulk_len      = 0u;
                p->bulk_expected = 0u;
                p->bulk_read     = 0u;

                bnode.attributes = bredis_take_pending_attr(p);
                bredis_node_t *root = NULL;
                bredis_parse_status_t st = bredis_parser_emit_node(p, bnode, &root);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }
                if (root) {
                    *out_consumed = pos;
                    *out_node     = root;
                    return BREDIS_PARSE_OK;
                }
                break;
            }

            case BREDIS_PSTATE_STR_CHUNK_SEMI: {
                if (bytes[pos] != ';') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                p->line_len = 0u;
                p->state    = BREDIS_PSTATE_STR_CHUNK_LEN;
                break;
            }

            case BREDIS_PSTATE_STR_CHUNK_LEN_LF: {
                if (bytes[pos] != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;

                const char *lb = p->line_buf ? p->line_buf : "";
                size_t chunk_len = 0u;
                bredis_parse_status_t st = bredis_parse_size_nonneg(lb, p->line_len, &chunk_len);
                if (st != BREDIS_PARSE_OK) {
                    *out_consumed = pos;
                    return bredis_fail(p, st);
                }

                if (chunk_len == 0u) {
                    /* `;0\r\n` terminates RESP3 streamed string */
                    if (!bredis_buf_reserve(a, &p->bulk_buf, p->bulk_len, &p->bulk_cap, p->bulk_len + 1u)) {
                        *out_consumed = pos;
                        return bredis_fail(p, BREDIS_PARSE_ERR_OOM);
                    }
                    p->bulk_buf[p->bulk_len] = '\0';

                    bredis_node_t snode;
                    bredis_node_init_val(&snode, BREDIS_TYPE_BLOB_STRING, a);
                    snode.is_streamed = true;
                    snode.str         = p->bulk_buf;
                    snode.len         = p->bulk_len;
                    snode.str_cap     = p->bulk_cap;
                    snode.attributes  = bredis_take_pending_attr(p);

                    p->bulk_buf = NULL;
                    p->bulk_cap = 0u;
                    p->bulk_len = 0u;

                    bredis_node_t *root = NULL;
                    st = bredis_parser_emit_node(p, snode, &root);
                    if (st != BREDIS_PARSE_OK) {
                        *out_consumed = pos;
                        return bredis_fail(p, st);
                    }
                    if (root) {
                        *out_consumed = pos;
                        *out_node     = root;
                        return BREDIS_PARSE_OK;
                    }
                    break;
                }

                if (chunk_len > p->opts.max_bulk_bytes ||
                    p->bulk_len > p->opts.max_bulk_bytes - chunk_len) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_SIZE_LIMIT);
                }
                if (!bredis_buf_reserve(
                        a, &p->bulk_buf, p->bulk_len, &p->bulk_cap, p->bulk_len + chunk_len + 1u)) {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_OOM);
                }
                p->chunk_expected = chunk_len;
                p->chunk_read     = 0u;
                p->state          = BREDIS_PSTATE_STR_CHUNK_DATA;
                break;
            }

            case BREDIS_PSTATE_STR_CHUNK_DATA: {
                size_t rem   = p->chunk_expected - p->chunk_read;
                size_t avail = len - pos;
                size_t take  = (rem < avail) ? rem : avail;
                memcpy(p->bulk_buf + p->bulk_len, bytes + pos, take);
                p->bulk_len   += take;
                p->chunk_read += take;
                pos           += take;
                if (p->chunk_read == p->chunk_expected) {
                    p->state = BREDIS_PSTATE_STR_CHUNK_CR;
                }
                break;
            }

            case BREDIS_PSTATE_STR_CHUNK_CR: {
                if (bytes[pos] != '\r') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                p->state = BREDIS_PSTATE_STR_CHUNK_LF;
                break;
            }

            case BREDIS_PSTATE_STR_CHUNK_LF: {
                if (bytes[pos] != '\n') {
                    *out_consumed = pos;
                    return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
                }
                pos++;
                p->state = BREDIS_PSTATE_STR_CHUNK_SEMI;
                break;
            }

            default:
                *out_consumed = pos;
                return bredis_fail(p, BREDIS_PARSE_ERR_PROTOCOL);
        }
    }

    *out_consumed = pos;
    return BREDIS_PARSE_NEED_MORE;
}
