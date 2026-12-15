/*
 * bjson_serialize_ptr.c - Non-recursive streaming serializer & RFC 6901 JSON Pointer
 */

#include "bjson_internal.h"

/* =========================================================================
 * 1. Compact & Pretty Streaming Serializer (`bjson_serializer_t`)
 * ========================================================================= */
static bool bj_ser_push_frame(bjson_serializer_t *ser, const bjson_value_t *v) {
    if (ser->depth == ser->stack_cap) {
        size_t ncap = (ser->stack_cap == 0) ? 16u : (ser->stack_cap * 2u);
        bjson_ser_frame_t *ns = (bjson_ser_frame_t *)bj_alloc(
            ser->alloc, ncap * sizeof(bjson_ser_frame_t), BJSON_DEFAULT_ALIGN);
        if (!ns) {
            ser->failed = true;
            bjson_priv_set_error(&ser->err, BJSON_ERR_OOM, 0, 0, 0, "out of memory in serializer");
            return false;
        }
        if (ser->depth > 0) memcpy(ns, ser->stack, ser->depth * sizeof(bjson_ser_frame_t));
        if (ser->stack) {
            bj_free(ser->alloc, ser->stack, ser->stack_cap * sizeof(bjson_ser_frame_t), BJSON_DEFAULT_ALIGN);
        }
        ser->stack     = ns;
        ser->stack_cap = ncap;
    }
    ser->stack[ser->depth].val   = v;
    ser->stack[ser->depth].index = 0;
    ser->stack[ser->depth].stage = 0;
    ser->depth++;
    return true;
}

static void bj_ser_queue_token(bjson_serializer_t *ser, const char *s, size_t len) {
    memcpy(ser->token_buf, s, len);
    ser->token_len = len;
    ser->token_pos = 0;
}

static void bj_ser_begin_string(bjson_serializer_t *ser, const char *ptr, size_t len) {
    bj_ser_queue_token(ser, "\"", 1u);
    ser->in_string = true;
    ser->str_ptr   = ptr ? ptr : "";
    ser->str_len   = len;
    ser->str_pos   = 0;
}

BJSON_API bool bjson_serializer_init(
    bjson_serializer_t     *ser,
    const bjson_value_t    *root,
    const bjson_ser_opts_t *opts,
    bjson_alloc_t          *alloc)
{
    if (!ser) return false;
    memset(ser, 0, sizeof(*ser));
    ser->alloc = bj_resolve_alloc(alloc);
    if (opts) {
        ser->opts = *opts;
    }
    if (ser->opts.indent_width == 0) ser->opts.indent_width = 2u;
    if (ser->opts.indent_char == '\0') ser->opts.indent_char = ' ';

    if (root) {
        return bjson_serializer_reset(ser, root);
    }
    ser->finished = true;
    return true;
}

BJSON_API bool bjson_serializer_reset(bjson_serializer_t *ser, const bjson_value_t *root) {
    if (!ser || !root) return false;
    ser->depth          = 0;
    ser->token_len      = 0;
    ser->token_pos      = 0;
    ser->pending_indent = 0;
    ser->str_ptr        = NULL;
    ser->str_len        = 0;
    ser->str_pos        = 0;
    ser->in_string      = false;
    ser->finished       = false;
    ser->failed         = false;
    bjson_error_clear(&ser->err);
    return bj_ser_push_frame(ser, root);
}

BJSON_API void bjson_serializer_destroy(bjson_serializer_t *ser) {
    if (!ser) return;
    if (ser->stack) {
        bj_free(ser->alloc, ser->stack, ser->stack_cap * sizeof(bjson_ser_frame_t), BJSON_DEFAULT_ALIGN);
    }
    memset(ser, 0, sizeof(*ser));
}

BJSON_API bool bjson_serializer_done(const bjson_serializer_t *ser) {
    return ser && ser->finished;
}

static bool bj_ser_step_ast(bjson_serializer_t *ser) {
    if (ser->depth == 0) {
        ser->finished = true;
        return true;
    }

    bjson_ser_frame_t *fr = &ser->stack[ser->depth - 1u];
    const bjson_value_t *v = fr->val;
    const bool pretty = ser->opts.pretty;
    const size_t ind_w = ser->opts.indent_width;

    if (!v || v->kind == BJSON_KIND_NULL) {
        ser->depth--;
        bj_ser_queue_token(ser, "null", 4u);
        return true;
    }

    switch (v->kind) {
        case BJSON_KIND_NULL:
            ser->depth--;
            bj_ser_queue_token(ser, "null", 4u);
            return true;

        case BJSON_KIND_BOOL:
            ser->depth--;
            if (v->as.b) bj_ser_queue_token(ser, "true", 4u);
            else         bj_ser_queue_token(ser, "false", 5u);
            return true;

        case BJSON_KIND_INT64: {
            ser->depth--;
            int n = snprintf(ser->token_buf, sizeof(ser->token_buf), "%lld", (long long)v->as.i64);
            ser->token_len = (n > 0) ? (size_t)n : 0;
            ser->token_pos = 0;
            return true;
        }

        case BJSON_KIND_UINT64: {
            ser->depth--;
            int n = snprintf(ser->token_buf, sizeof(ser->token_buf), "%llu", (unsigned long long)v->as.u64);
            ser->token_len = (n > 0) ? (size_t)n : 0;
            ser->token_pos = 0;
            return true;
        }

        case BJSON_KIND_DOUBLE: {
            ser->depth--;
            if (!isfinite(v->as.f64)) {
                ser->failed = true;
                bjson_priv_set_error(&ser->err, BJSON_ERR_NONFINITE_NUMBER, 0, 0, 0,
                             "cannot serialize NaN or Infinity in RFC 8259 JSON");
                return false;
            }
            double val = (v->as.f64 == 0.0) ? 0.0 : v->as.f64;
            int n = snprintf(ser->token_buf, sizeof(ser->token_buf) - 4u, "%.17g", val);
            size_t len = (n > 0) ? (size_t)n : 0;
            bool has_dot_or_exp = false;
            for (size_t i = 0; i < len; ++i) {
                char c = ser->token_buf[i];
                if (c == '.' || c == 'e' || c == 'E') {
                    has_dot_or_exp = true;
                    break;
                }
            }
            if (!has_dot_or_exp) {
                ser->token_buf[len++] = '.';
                ser->token_buf[len++] = '0';
                ser->token_buf[len]   = '\0';
            }
            ser->token_len = len;
            ser->token_pos = 0;
            return true;
        }

        case BJSON_KIND_STRING:
            ser->depth--;
            bj_ser_begin_string(ser, bjson_str_cstr(&v->as.str), v->as.str.len);
            return true;

        case BJSON_KIND_ARRAY: {
            const bjson_array_t *arr = &v->as.arr;
            if (fr->stage == 0) {
                if (arr->size == 0) {
                    ser->depth--;
                    bj_ser_queue_token(ser, "[]", 2u);
                    return true;
                }
                fr->stage = 1u;
                fr->index = 0;
                if (pretty) {
                    bj_ser_queue_token(ser, "[\n", 2u);
                    ser->pending_indent = ser->depth * ind_w;
                } else {
                    bj_ser_queue_token(ser, "[", 1u);
                }
                return true;
            }
            if (fr->stage == 1u) {
                fr->stage = 2u;
                return bj_ser_push_frame(ser, &arr->items[fr->index]);
            }
            if (fr->stage == 2u) {
                fr->index++;
                if (fr->index < arr->size) {
                    fr->stage = 1u;
                    if (pretty) {
                        bj_ser_queue_token(ser, ",\n", 2u);
                        ser->pending_indent = ser->depth * ind_w;
                    } else {
                        bj_ser_queue_token(ser, ",", 1u);
                    }
                    return true;
                }
                if (!pretty) {
                    ser->depth--;
                    bj_ser_queue_token(ser, "]", 1u);
                    return true;
                }
                fr->stage = 3u;
                bj_ser_queue_token(ser, "\n", 1u);
                ser->pending_indent = (ser->depth - 1u) * ind_w;
                return true;
            }
            /* stage 3: closing ']' after pretty newline + indent */
            ser->depth--;
            bj_ser_queue_token(ser, "]", 1u);
            return true;
        }

        case BJSON_KIND_OBJECT: {
            const bjson_object_t *obj = &v->as.obj;
            if (fr->stage == 0) {
                if (obj->size == 0) {
                    ser->depth--;
                    bj_ser_queue_token(ser, "{}", 2u);
                    return true;
                }
                fr->stage = 1u;
                fr->index = 0;
                if (pretty) {
                    bj_ser_queue_token(ser, "{\n", 2u);
                    ser->pending_indent = ser->depth * ind_w;
                } else {
                    bj_ser_queue_token(ser, "{", 1u);
                }
                return true;
            }
            if (fr->stage == 1u) {
                fr->stage = 2u;
                const bjson_string_t *k = &obj->entries[fr->index].key;
                bj_ser_begin_string(ser, bjson_str_cstr(k), k->len);
                return true;
            }
            if (fr->stage == 2u) {
                fr->stage = 3u;
                if (pretty) bj_ser_queue_token(ser, ": ", 2u);
                else        bj_ser_queue_token(ser, ":", 1u);
                return bj_ser_push_frame(ser, &obj->entries[fr->index].val);
            }
            if (fr->stage == 3u) {
                fr->index++;
                if (fr->index < obj->size) {
                    fr->stage = 1u;
                    if (pretty) {
                        bj_ser_queue_token(ser, ",\n", 2u);
                        ser->pending_indent = ser->depth * ind_w;
                    } else {
                        bj_ser_queue_token(ser, ",", 1u);
                    }
                    return true;
                }
                if (!pretty) {
                    ser->depth--;
                    bj_ser_queue_token(ser, "}", 1u);
                    return true;
                }
                fr->stage = 4u;
                bj_ser_queue_token(ser, "\n", 1u);
                ser->pending_indent = (ser->depth - 1u) * ind_w;
                return true;
            }
            /* stage 4: closing '}' after pretty newline + indent */
            ser->depth--;
            bj_ser_queue_token(ser, "}", 1u);
            return true;
        }
    }
    return false;
}

BJSON_API bool bjson_serializer_read(
    bjson_serializer_t *ser,
    char               *out_buf,
    size_t              out_cap,
    size_t             *out_written,
    bjson_error_t      *err)
{
    if (out_written) *out_written = 0;
    bjson_error_clear(err);
    if (!ser || (out_cap > 0 && !out_buf)) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_serializer_read");
        return false;
    }
    if (ser->failed) {
        if (err) *err = ser->err;
        return false;
    }
    if (out_cap == 0 || ser->finished) {
        return true;
    }

    size_t pos = 0;
    while (pos < out_cap) {
        /* 1. Drain pending `token_buf` */
        if (ser->token_pos < ser->token_len) {
            size_t avail = ser->token_len - ser->token_pos;
            size_t room  = out_cap - pos;
            size_t n     = (avail < room) ? avail : room;
            memcpy(out_buf + pos, ser->token_buf + ser->token_pos, n);
            pos            += n;
            ser->token_pos += n;
            continue;
        }

        /* 2. Drain pending indentation spaces */
        if (ser->pending_indent > 0) {
            size_t room = out_cap - pos;
            size_t n    = (ser->pending_indent < room) ? ser->pending_indent : room;
            memset(out_buf + pos, ser->opts.indent_char, n);
            pos                 += n;
            ser->pending_indent -= n;
            continue;
        }

        /* 3. Drain active string body with RFC 8259 escaping */
        if (ser->in_string) {
            if (ser->str_pos >= ser->str_len) {
                ser->in_string = false;
                bj_ser_queue_token(ser, "\"", 1u);
                continue;
            }
            uint8_t uc = (uint8_t)ser->str_ptr[ser->str_pos++];
            if (uc >= 0x20u && uc != '"' && uc != '\\') {
                out_buf[pos++] = (char)uc;
                continue;
            }
            switch (uc) {
                case '"':  bj_ser_queue_token(ser, "\\\"", 2u); break;
                case '\\': bj_ser_queue_token(ser, "\\\\", 2u); break;
                case '\b': bj_ser_queue_token(ser, "\\b",  2u); break;
                case '\f': bj_ser_queue_token(ser, "\\f",  2u); break;
                case '\n': bj_ser_queue_token(ser, "\\n",  2u); break;
                case '\r': bj_ser_queue_token(ser, "\\r",  2u); break;
                case '\t': bj_ser_queue_token(ser, "\\t",  2u); break;
                default: {
                    static const char k_hex[16] = {
                        '0','1','2','3','4','5','6','7','8','9','a','b','c','d','e','f'
                    };
                    char esc[6] = { '\\', 'u', '0', '0', k_hex[(uc >> 4u) & 0xFu], k_hex[uc & 0xFu] };
                    bj_ser_queue_token(ser, esc, 6u);
                    break;
                }
            }
            continue;
        }

        /* 4. Advance AST frame */
        if (!bj_ser_step_ast(ser)) {
            if (err) *err = ser->err;
            if (out_written) *out_written = pos;
            return false;
        }
        if (ser->finished) break;
    }

    if (out_written) *out_written = pos;
    return true;
}

BJSON_API char *bjson_serialize(
    const bjson_value_t    *root,
    const bjson_ser_opts_t *opts,
    bjson_alloc_t          *alloc,
    size_t                 *out_len,
    bjson_error_t          *err)
{
    if (out_len) *out_len = 0;
    bjson_error_clear(err);
    if (!root) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null root value");
        return NULL;
    }

    bjson_alloc_t *a = bj_resolve_alloc(alloc);
    bjson_serializer_t ser;
    if (!bjson_serializer_init(&ser, root, opts, bjson_default_alloc())) {
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return NULL;
    }

    size_t cap = 256u;
    size_t len = 0;
    char *buf = (char *)bj_alloc(a, cap, 1u);
    if (!buf) {
        bjson_serializer_destroy(&ser);
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return NULL;
    }

    while (!bjson_serializer_done(&ser)) {
        if (len + 64u >= cap) {
            size_t ncap = cap * 2u;
            char *nb = (char *)bj_alloc(a, ncap, 1u);
            if (!nb) {
                bj_free(a, buf, cap, 1u);
                bjson_serializer_destroy(&ser);
                bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
                return NULL;
            }
            memcpy(nb, buf, len);
            bj_free(a, buf, cap, 1u);
            buf = nb;
            cap = ncap;
        }
        size_t got = 0;
        if (!bjson_serializer_read(&ser, buf + len, cap - len - 1u, &got, err)) {
            bj_free(a, buf, cap, 1u);
            bjson_serializer_destroy(&ser);
            return NULL;
        }
        len += got;
    }

    bjson_serializer_destroy(&ser);

    /* Shrink/copy to exact `len + 1` so caller freeing `len + 1` bytes matches exact allocation size */
    char *exact = (char *)bj_alloc(a, len + 1u, 1u);
    if (!exact) {
        bj_free(a, buf, cap, 1u);
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return NULL;
    }
    if (len > 0) memcpy(exact, buf, len);
    exact[len] = '\0';
    bj_free(a, buf, cap, 1u);
    if (out_len) *out_len = len;
    return exact;
}

BJSON_API bool bjson_serialize_fp(
    const bjson_value_t    *root,
    const bjson_ser_opts_t *opts,
    FILE                   *fp,
    bjson_error_t          *err)
{
    bjson_error_clear(err);
    if (!root || !fp) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "invalid arguments to bjson_serialize_fp");
        return false;
    }
    bjson_serializer_t ser;
    if (!bjson_serializer_init(&ser, root, opts, bjson_default_alloc())) {
        bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
        return false;
    }

    char chunk[4096];
    bool ok = true;
    while (!bjson_serializer_done(&ser)) {
        size_t got = 0;
        if (!bjson_serializer_read(&ser, chunk, sizeof(chunk), &got, err)) {
            ok = false;
            break;
        }
        if (got > 0 && fwrite(chunk, 1u, got, fp) != got) {
            bjson_priv_set_error(err, BJSON_ERR_IO, 0, 0, 0, "fwrite failed during JSON serialization");
            ok = false;
            break;
        }
    }
    bjson_serializer_destroy(&ser);
    return ok;
}

/* =========================================================================
 * 2. RFC 6901 JSON Pointer (`"/a/b/0"`)
 * ========================================================================= */
/* Unescape one RFC 6901 reference token (`~1` -> `/`, `~0` -> `~`) */
static bool bj_unescape_pointer_token(
    bjson_alloc_t *alloc,
    const char    *raw,
    size_t         raw_len,
    char          *stack_buf,
    size_t         stack_cap,
    char         **out_ptr,
    size_t        *out_len,
    size_t        *out_heap_cap,
    bjson_error_t *err)
{
    *out_heap_cap = 0;
    char *dst = stack_buf;
    if (raw_len + 1u > stack_cap) {
        dst = (char *)bj_alloc(alloc, raw_len + 1u, 1u);
        if (!dst) {
            bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
            return false;
        }
        *out_heap_cap = raw_len + 1u;
    }

    size_t w = 0;
    for (size_t i = 0; i < raw_len; ++i) {
        if (raw[i] == '~') {
            if (i + 1u >= raw_len || (raw[i + 1u] != '0' && raw[i + 1u] != '1')) {
                if (*out_heap_cap > 0) bj_free(alloc, dst, *out_heap_cap, 1u);
                bjson_priv_set_error(err, BJSON_ERR_INVALID_POINTER, i, 0, 0,
                             "invalid '~' escape in RFC 6901 JSON Pointer (must be ~0 or ~1)");
                return false;
            }
            dst[w++] = (raw[i + 1u] == '1') ? '/' : '~';
            i++;
        } else {
            dst[w++] = raw[i];
        }
    }
    dst[w] = '\0';
    *out_ptr = dst;
    *out_len = w;
    return true;
}

/* Strict RFC 6901 array index parser: `"0"` or `[1-9][0-9]*` (rejects leading zeros like `"01"`) */
static bool bj_parse_array_index(const char *tok, size_t len, size_t *out_idx) {
    if (len == 0) return false;
    if (len == 1u && tok[0] == '0') {
        *out_idx = 0;
        return true;
    }
    if (tok[0] < '1' || tok[0] > '9') return false;
    size_t acc = 0;
    for (size_t i = 0; i < len; ++i) {
        if (tok[i] < '0' || tok[i] > '9') return false;
        size_t d = (size_t)(tok[i] - '0');
        if (acc > (SIZE_MAX - d) / 10u) return false;
        acc = acc * 10u + d;
    }
    *out_idx = acc;
    return true;
}

BJSON_API const bjson_value_t *bjson_find_pointer(
    const bjson_value_t *root,
    const char          *pointer,
    bjson_error_t       *err)
{
    bjson_error_clear(err);
    if (!root || !pointer) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null root or JSON Pointer");
        return NULL;
    }
    if (pointer[0] == '\0') {
        return root;
    }
    if (pointer[0] != '/') {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_POINTER, 0, 0, 0,
                     "non-empty RFC 6901 JSON Pointer must begin with '/'");
        return NULL;
    }

    const bjson_value_t *cur = root;
    const char *p = pointer + 1;
    bjson_alloc_t *a = bjson_default_alloc();

    for (;;) {
        const char *slash = strchr(p, '/');
        size_t raw_len = slash ? (size_t)(slash - p) : strlen(p);

        char sbuf[128];
        char *tok = NULL;
        size_t tok_len = 0;
        size_t heap_cap = 0;
        if (!bj_unescape_pointer_token(a, p, raw_len, sbuf, sizeof(sbuf), &tok, &tok_len, &heap_cap, err)) {
            return NULL;
        }

        if (cur->kind == BJSON_KIND_OBJECT) {
            const bjson_value_t *next = bjson_obj_get_n(cur, tok, tok_len);
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);
            if (!next) {
                bjson_priv_set_error(err, BJSON_ERR_NOT_FOUND, 0, 0, 0, "object key not found at JSON Pointer");
                return NULL;
            }
            cur = next;
        } else if (cur->kind == BJSON_KIND_ARRAY) {
            size_t idx = 0;
            bool valid_idx = bj_parse_array_index(tok, tok_len, &idx);
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);
            if (!valid_idx) {
                bjson_priv_set_error(err, BJSON_ERR_INVALID_POINTER, 0, 0, 0,
                             "invalid RFC 6901 array index token");
                return NULL;
            }
            if (idx >= cur->as.arr.size) {
                bjson_priv_set_error(err, BJSON_ERR_INDEX_OUT_OF_RANGE, 0, 0, 0,
                             "array index %zu out of range (size %zu)", idx, cur->as.arr.size);
                return NULL;
            }
            cur = &cur->as.arr.items[idx];
        } else {
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);
            bjson_priv_set_error(err, BJSON_ERR_TYPE_MISMATCH, 0, 0, 0,
                         "cannot traverse scalar value with JSON Pointer");
            return NULL;
        }

        if (!slash) return cur;
        p = slash + 1;
    }
}

BJSON_API bjson_value_t *bjson_find_pointer_mut(
    bjson_value_t *root,
    const char    *pointer,
    bjson_error_t *err)
{
    return (bjson_value_t *)(uintptr_t)bjson_find_pointer(root, pointer, err);
}

BJSON_API bjson_value_t *bjson_set_pointer(
    bjson_value_t *root,
    const char    *pointer,
    bjson_error_t *err)
{
    bjson_error_clear(err);
    if (!root || !pointer) {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_ARG, 0, 0, 0, "null root or JSON Pointer");
        return NULL;
    }
    if (pointer[0] == '\0') {
        return root;
    }
    if (pointer[0] != '/') {
        bjson_priv_set_error(err, BJSON_ERR_INVALID_POINTER, 0, 0, 0,
                     "non-empty RFC 6901 JSON Pointer must begin with '/'");
        return NULL;
    }

    bjson_value_t *cur = root;
    const char *p = pointer + 1;
    bjson_alloc_t *a = bjson_default_alloc();

    for (;;) {
        const char *slash = strchr(p, '/');
        size_t raw_len = slash ? (size_t)(slash - p) : strlen(p);

        char sbuf[128];
        char *tok = NULL;
        size_t tok_len = 0;
        size_t heap_cap = 0;
        if (!bj_unescape_pointer_token(a, p, raw_len, sbuf, sizeof(sbuf), &tok, &tok_len, &heap_cap, err)) {
            return NULL;
        }

        /* Auto-vivify `null` intermediate/root container based on token syntax */
        if (cur->kind == BJSON_KIND_NULL) {
            size_t dummy_idx = 0;
            bool is_arr_tok = (tok_len == 1u && tok[0] == '-') || bj_parse_array_index(tok, tok_len, &dummy_idx);
            if (is_arr_tok) bjson_set_array(cur, 0);
            else            bjson_set_object(cur, 0);
        }

        if (cur->kind == BJSON_KIND_OBJECT) {
            bjson_value_t *next = bjson_obj_set_slot_n(cur, tok, tok_len);
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);
            if (!next) {
                bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
                return NULL;
            }
            cur = next;
        } else if (cur->kind == BJSON_KIND_ARRAY) {
            bool is_append = (tok_len == 1u && tok[0] == '-');
            size_t idx = 0;
            bool valid_idx = !is_append && bj_parse_array_index(tok, tok_len, &idx);
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);

            if (is_append || (valid_idx && idx == cur->as.arr.size)) {
                bjson_value_t *next = bjson_arr_push_new(cur);
                if (!next) {
                    bjson_priv_set_error(err, BJSON_ERR_OOM, 0, 0, 0, "out of memory");
                    return NULL;
                }
                cur = next;
            } else if (valid_idx && idx < cur->as.arr.size) {
                cur = &cur->as.arr.items[idx];
            } else if (!valid_idx) {
                bjson_priv_set_error(err, BJSON_ERR_INVALID_POINTER, 0, 0, 0,
                             "invalid RFC 6901 array index token");
                return NULL;
            } else {
                bjson_priv_set_error(err, BJSON_ERR_INDEX_OUT_OF_RANGE, 0, 0, 0,
                             "array index %zu out of range (size %zu)", idx, cur->as.arr.size);
                return NULL;
            }
        } else {
            if (heap_cap > 0) bj_free(a, tok, heap_cap, 1u);
            bjson_priv_set_error(err, BJSON_ERR_TYPE_MISMATCH, 0, 0, 0,
                         "cannot traverse scalar value with JSON Pointer");
            return NULL;
        }

        if (!slash) return cur;
        p = slash + 1;
    }
}
