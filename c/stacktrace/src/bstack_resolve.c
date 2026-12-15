/*
 * bstack_resolve.c - Frame symbol/module lookup via dladdr and text formatting
 */

#include "bstack_internal.h"

static void bstack_copy_trunc(char *dst, size_t dst_cap, const char *src) {
    if (!dst || dst_cap == 0u) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t len = strlen(src);
    if (len >= dst_cap) {
        len = dst_cap - 1u;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

BSTACK_API bstack_err_t bstack_resolve_frame(const void *addr, bstack_frame_info_t *out) {
    if (!out) {
        return BSTACK_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    out->address = addr;
    if (!addr) {
        return BSTACK_ERR_INVALID_ARG;
    }

    Dl_info info;
    memset(&info, 0, sizeof(info));
    if (dladdr(addr, &info) == 0) {
        return BSTACK_ERR_UNRESOLVED;
    }

    out->module_base = info.dli_fbase;
    if (info.dli_fname != NULL && info.dli_fname[0] != '\0') {
        bstack_copy_trunc(out->module_path, sizeof(out->module_path), info.dli_fname);
        out->has_module = true;
    }

    out->symbol_base = info.dli_saddr;
    if (info.dli_sname != NULL && info.dli_sname[0] != '\0') {
        bstack_copy_trunc(out->symbol_name, sizeof(out->symbol_name), info.dli_sname);
        out->has_symbol = true;
        if (info.dli_saddr != NULL) {
            out->offset_from_symbol =
                (ptrdiff_t)((const uint8_t *)addr - (const uint8_t *)info.dli_saddr);
        }
    }

    return (out->has_module || out->has_symbol) ? BSTACK_OK : BSTACK_ERR_UNRESOLVED;
}

BSTACK_API bstack_err_t bstack_frame_to_string(const void *addr,
                                               size_t      index,
                                               char       *buf,
                                               size_t      buf_size,
                                               size_t     *out_written) {
    if (!buf || buf_size == 0u) {
        return BSTACK_ERR_INVALID_ARG;
    }

    bstack_frame_info_t info;
    (void)bstack_resolve_frame(addr, &info);

    uintptr_t uaddr = (uintptr_t)addr;
    int       n     = 0;

    if (info.has_symbol && info.has_module) {
        unsigned long long off = (info.offset_from_symbol >= 0)
                                     ? (unsigned long long)info.offset_from_symbol
                                     : 0ULL;
        n = snprintf(buf,
                     buf_size,
                     "#%zu 0x%" PRIxPTR " in %s+0x%llx at %s",
                     index,
                     uaddr,
                     info.symbol_name,
                     off,
                     info.module_path);
    } else if (info.has_module) {
        n = snprintf(buf,
                     buf_size,
                     "#%zu 0x%" PRIxPTR " in <unknown> at %s",
                     index,
                     uaddr,
                     info.module_path);
    } else {
        n = snprintf(buf, buf_size, "#%zu 0x%" PRIxPTR " in <unknown>", index, uaddr);
    }

    if (n < 0) {
        buf[0] = '\0';
        if (out_written) *out_written = 0u;
        return BSTACK_ERR_IO;
    }
    if ((size_t)n >= buf_size) {
        if (out_written) *out_written = buf_size - 1u;
        return BSTACK_ERR_BUFFER_TOO_SMALL;
    }
    if (out_written) {
        *out_written = (size_t)n;
    }
    return BSTACK_OK;
}

BSTACK_API bstack_err_t bstack_to_string(const bstack_trace_t *tr,
                                         char                 *buf,
                                         size_t                buf_size) {
    if (!tr || !buf || buf_size == 0u) {
        return BSTACK_ERR_INVALID_ARG;
    }
    buf[0] = '\0';
    if (tr->count == 0u) {
        return BSTACK_OK;
    }

    size_t pos   = 0u;
    size_t limit = (tr->count <= BSTACK_MAX_FRAMES) ? tr->count : BSTACK_MAX_FRAMES;

    for (size_t i = 0u; i < limit; ++i) {
        size_t      rem     = buf_size - pos;
        size_t      written = 0u;
        bstack_err_t err    = bstack_frame_to_string(tr->frames[i], i, buf + pos, rem, &written);
        pos += written;
        if (err != BSTACK_OK) {
            return err;
        }
        if (pos + 1u >= buf_size) {
            buf[buf_size - 1u] = '\0';
            return BSTACK_ERR_BUFFER_TOO_SMALL;
        }
        buf[pos++] = '\n';
        buf[pos]   = '\0';
    }
    return BSTACK_OK;
}
