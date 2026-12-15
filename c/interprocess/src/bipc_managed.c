/*
 * bipc_managed.c - Managed shared memory & managed mapped files
 *
 * Mirrors Boost.Interprocess:
 *   - boost/interprocess/managed_shared_memory.hpp
 *   - boost/interprocess/managed_mapped_file.hpp
 *   - Best-fit offset-based coalescing segment allocator + named object directory
 */

#include "bipc_internal.h"

#define BIPC_PRIV_SEG_MAGIC   0x4249504353454731ULL /* "BIPCSEG1" */
#define BIPC_PRIV_BLK_MAGIC   0x424C4B21u           /* "BLK!"     */
#define BIPC_PRIV_ALIGN       16u
#define BIPC_PRIV_MIN_SEG_SZ  4096u

static inline size_t bi_align16(size_t n) {
    return (n + (BIPC_PRIV_ALIGN - 1u)) & ~(size_t)(BIPC_PRIV_ALIGN - 1u);
}

typedef struct bi_seg_hdr {
    uint64_t     magic;
    uint32_t     init_state;
    uint32_t     reserved;
    size_t       total_size;
    size_t       first_block_off;
    size_t       last_block_off;
    size_t       named_head_off;
    size_t       num_named;
    size_t       active_allocs;
    bipc_mutex_t lock;
} bi_seg_hdr_t;

typedef struct bi_blk_hdr {
    size_t   total_bytes;
    size_t   prev_off;
    uint32_t is_free;
    uint32_t magic;
    size_t   pad_align;
} bi_blk_hdr_t;

typedef struct bi_named_rec {
    size_t next_off;
    size_t name_off;
    size_t data_off;
    size_t elem_size;
    size_t count;
} bi_named_rec_t;

#define BIPC_PRIV_SEG_HDR_SIZE bi_align16(sizeof(bi_seg_hdr_t))
#define BIPC_PRIV_BLK_HDR_SIZE bi_align16(sizeof(bi_blk_hdr_t))
#define BIPC_PRIV_MIN_SPLIT    (BIPC_PRIV_BLK_HDR_SIZE + BIPC_PRIV_ALIGN)

static inline bi_seg_hdr_t *bi_seg_hdr(const bipc_managed_segment_t *seg) {
    if (!seg || !seg->region.user_addr) return NULL;
    return (bi_seg_hdr_t *)seg->region.user_addr;
}

static inline void *bi_off_to_ptr(bi_seg_hdr_t *hdr, size_t off) {
    return (off == 0) ? NULL : (void *)((char *)hdr + off);
}

static inline bi_blk_hdr_t *bi_blk_at(bi_seg_hdr_t *hdr, size_t off) {
    return (bi_blk_hdr_t *)((char *)hdr + off);
}

/* -------------------------------------------------------------------------
 * Internal Offset-Based Best-Fit Coalescing Heap (caller holds hdr->lock)
 * ------------------------------------------------------------------------- */
static size_t bi_raw_alloc_locked(bi_seg_hdr_t *hdr, size_t payload_bytes) {
    if (payload_bytes == 0) payload_bytes = 1u;
    size_t aligned_payload = bi_align16(payload_bytes);
    if (aligned_payload > SIZE_MAX - BIPC_PRIV_BLK_HDR_SIZE) return 0;
    size_t need = BIPC_PRIV_BLK_HDR_SIZE + aligned_payload;

    size_t best_off = 0;
    size_t best_sz  = SIZE_MAX;

    size_t off = hdr->first_block_off;
    while (off >= hdr->first_block_off && off + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
        bi_blk_hdr_t *blk = bi_blk_at(hdr, off);
        if (blk->magic != BIPC_PRIV_BLK_MAGIC || blk->total_bytes < BIPC_PRIV_BLK_HDR_SIZE) {
            return 0; /* Corrupted heap */
        }
        if (blk->is_free && blk->total_bytes >= need) {
            if (blk->total_bytes < best_sz) {
                best_sz = blk->total_bytes;
                best_off = off;
                if (best_sz == need) break; /* Exact fit! */
            }
        }
        off += blk->total_bytes;
    }

    if (best_off == 0) return 0;

    bi_blk_hdr_t *chosen = bi_blk_at(hdr, best_off);
    if (chosen->total_bytes >= need + BIPC_PRIV_MIN_SPLIT) {
        size_t rem_off = best_off + need;
        size_t rem_sz  = chosen->total_bytes - need;

        bi_blk_hdr_t *rem = bi_blk_at(hdr, rem_off);
        rem->total_bytes = rem_sz;
        rem->prev_off    = best_off;
        rem->is_free     = 1u;
        rem->magic       = BIPC_PRIV_BLK_MAGIC;
        rem->pad_align   = 0;

        chosen->total_bytes = need;

        size_t after_off = rem_off + rem_sz;
        if (after_off + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
            bi_blk_at(hdr, after_off)->prev_off = rem_off;
        } else {
            hdr->last_block_off = rem_off;
        }
    }

    chosen->is_free = 0;
    return best_off + BIPC_PRIV_BLK_HDR_SIZE;
}

static bool bi_raw_free_locked(bi_seg_hdr_t *hdr, size_t payload_off) {
    if (payload_off < hdr->first_block_off + BIPC_PRIV_BLK_HDR_SIZE ||
        payload_off > hdr->total_size) {
        return false;
    }
    size_t blk_off = payload_off - BIPC_PRIV_BLK_HDR_SIZE;
    bi_blk_hdr_t *blk = bi_blk_at(hdr, blk_off);
    if (blk->magic != BIPC_PRIV_BLK_MAGIC || blk->is_free) {
        return false;
    }
    blk->is_free = 1u;

    /* Coalesce with physical right neighbor if free */
    size_t right_off = blk_off + blk->total_bytes;
    if (right_off + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
        bi_blk_hdr_t *right = bi_blk_at(hdr, right_off);
        if (right->magic == BIPC_PRIV_BLK_MAGIC && right->is_free) {
            right->magic = 0;
            blk->total_bytes += right->total_bytes;
            size_t after_right = blk_off + blk->total_bytes;
            if (after_right + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
                bi_blk_at(hdr, after_right)->prev_off = blk_off;
            } else {
                hdr->last_block_off = blk_off;
            }
        }
    }

    /* Coalesce with physical left neighbor if free */
    if (blk_off != hdr->first_block_off) {
        size_t left_off = blk->prev_off;
        bi_blk_hdr_t *left = bi_blk_at(hdr, left_off);
        if (left->magic == BIPC_PRIV_BLK_MAGIC && left->is_free) {
            blk->magic = 0;
            left->total_bytes += blk->total_bytes;
            size_t after_blk = left_off + left->total_bytes;
            if (after_blk + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
                bi_blk_at(hdr, after_blk)->prev_off = left_off;
            } else {
                hdr->last_block_off = left_off;
            }
        }
    }
    return true;
}

static bool bi_init_fresh_segment(bi_seg_hdr_t *hdr, size_t total_size, int *out_err) {
    memset(hdr, 0, BIPC_PRIV_SEG_HDR_SIZE);
    hdr->magic = BIPC_PRIV_SEG_MAGIC;
    hdr->total_size = total_size;
    hdr->first_block_off = BIPC_PRIV_SEG_HDR_SIZE;
    hdr->last_block_off  = BIPC_PRIV_SEG_HDR_SIZE;
    hdr->named_head_off  = 0;
    hdr->num_named       = 0;
    hdr->active_allocs   = 0;

    if (!bipc_mutex_init(&hdr->lock, out_err)) {
        bi_atomic_store_u32(&hdr->init_state, BIPC_PRIV_INIT_FAILED);
        return false;
    }

    bi_blk_hdr_t *first = bi_blk_at(hdr, hdr->first_block_off);
    first->total_bytes = total_size - BIPC_PRIV_SEG_HDR_SIZE;
    first->prev_off    = 0;
    first->is_free     = 1u;
    first->magic       = BIPC_PRIV_BLK_MAGIC;
    first->pad_align   = 0;

    bi_atomic_store_u32(&hdr->init_state, BIPC_PRIV_INIT_DONE);
    return true;
}

static void bi_extend_segment_locked(bi_seg_hdr_t *hdr, size_t new_total_size) {
    size_t old_total = hdr->total_size;
    size_t extra = new_total_size - old_total;
    if (extra < BIPC_PRIV_MIN_SPLIT) return;

    bi_blk_hdr_t *last = bi_blk_at(hdr, hdr->last_block_off);
    hdr->total_size = new_total_size;
    if (last->is_free) {
        last->total_bytes += extra;
    } else {
        size_t new_blk_off = old_total;
        bi_blk_hdr_t *nb = bi_blk_at(hdr, new_blk_off);
        nb->total_bytes = extra;
        nb->prev_off    = hdr->last_block_off;
        nb->is_free     = 1u;
        nb->magic       = BIPC_PRIV_BLK_MAGIC;
        nb->pad_align   = 0;
        hdr->last_block_off = new_blk_off;
    }
}

/* -------------------------------------------------------------------------
 * Managed SHM & Managed Mapped File Open / Close / Grow
 * ------------------------------------------------------------------------- */
BIPC_API bool bipc_managed_shm_open(
    bipc_managed_segment_t *seg,
    bipc_open_mode_t        mode,
    const char             *name,
    size_t                  size,
    int                    *out_err)
{
    if (!seg || !name) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    memset(seg, 0, sizeof(*seg));
    bipc_shm_init(&seg->shm);
    bipc_file_mapping_init(&seg->file);
    bipc_mapped_region_init(&seg->region);
    seg->is_file_backed = false;

    size_t aligned_sz = bi_align16(size < BIPC_PRIV_MIN_SEG_SZ ? BIPC_PRIV_MIN_SEG_SZ : size);
    bool created = false;
    if (!bipc_priv_open_or_create_shm_block(&seg->shm, &seg->region, mode, "/", name,
                                     aligned_sz, &created, out_err)) {
        return false;
    }

    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (created) {
        if (!bi_init_fresh_segment(hdr, aligned_sz, out_err)) {
            (void)bipc_shm_remove(name);
            bipc_managed_close(seg);
            return false;
        }
        return true;
    }

    if (!bipc_priv_wait_for_init(&hdr->init_state, out_err) || hdr->magic != BIPC_PRIV_SEG_MAGIC) {
        if (out_err && *out_err == 0) *out_err = EINVAL;
        bipc_managed_close(seg);
        return false;
    }
    return true;
}

BIPC_API bool bipc_managed_file_open(
    bipc_managed_segment_t *seg,
    bipc_open_mode_t        mode,
    const char             *file_path,
    size_t                  size,
    int                    *out_err)
{
    if (!seg || !file_path) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    memset(seg, 0, sizeof(*seg));
    bipc_shm_init(&seg->shm);
    bipc_file_mapping_init(&seg->file);
    bipc_mapped_region_init(&seg->region);
    seg->is_file_backed = true;

    size_t aligned_sz = bi_align16(size < BIPC_PRIV_MIN_SEG_SZ ? BIPC_PRIV_MIN_SEG_SZ : size);
    bool created = false;
    int fd = -1;

    if (mode == BIPC_CREATE_ONLY || mode == BIPC_OPEN_OR_CREATE) {
        fd = open(file_path, O_RDWR | O_CREAT | O_EXCL, 0666);
        if (fd >= 0) {
            created = true;
            if (ftruncate(fd, (off_t)aligned_sz) != 0) {
                int e = errno;
                close(fd);
                (void)unlink(file_path);
                bi_set_err(out_err, e);
                return false;
            }
        } else if (mode == BIPC_CREATE_ONLY || errno != EEXIST) {
            bi_set_err(out_err, errno);
            return false;
        }
    }

    if (fd < 0) {
        fd = open(file_path, O_RDWR);
        if (fd < 0) {
            bi_set_err(out_err, errno);
            return false;
        }
        struct stat sb;
        for (int tries = 0; tries < 5000; ++tries) {
            if (fstat(fd, &sb) == 0 && sb.st_size > 0) break;
            bi_sleep_us(200);
        }
    }

    int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags >= 0) (void)fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);

    seg->file.fd = fd;
    seg->file.mode = BIPC_READ_WRITE;
    size_t plen = strlen(file_path);
    seg->file.file_path = (char *)malloc(plen + 1u);
    if (!seg->file.file_path) {
        if (created) (void)unlink(file_path);
        bipc_managed_close(seg);
        bi_set_err(out_err, ENOMEM);
        return false;
    }
    memcpy(seg->file.file_path, file_path, plen + 1u);

    if (!bipc_mapped_region_from_file(&seg->region, &seg->file, BIPC_READ_WRITE, 0, created ? aligned_sz : 0, out_err)) {
        if (created) (void)unlink(file_path);
        bipc_managed_close(seg);
        return false;
    }

    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (created) {
        if (!bi_init_fresh_segment(hdr, aligned_sz, out_err)) {
            (void)unlink(file_path);
            bipc_managed_close(seg);
            return false;
        }
        return true;
    }

    if (!bipc_priv_wait_for_init(&hdr->init_state, out_err) || hdr->magic != BIPC_PRIV_SEG_MAGIC) {
        if (out_err && *out_err == 0) *out_err = EINVAL;
        bipc_managed_close(seg);
        return false;
    }
    return true;
}

BIPC_API void bipc_managed_close(bipc_managed_segment_t *seg) {
    if (!seg) return;
    bipc_mapped_region_unmap(&seg->region);
    bipc_shm_close(&seg->shm);
    bipc_file_mapping_close(&seg->file);
}

BIPC_API bool bipc_managed_shm_grow(const char *name, size_t extra_bytes, int *out_err) {
    if (!name || extra_bytes == 0) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    size_t add = bi_align16(extra_bytes < BIPC_PRIV_MIN_SPLIT ? BIPC_PRIV_MIN_SPLIT : extra_bytes);
    bipc_shm_t shm;
    if (!bipc_shm_open(&shm, BIPC_OPEN_ONLY, name, BIPC_READ_WRITE, out_err)) {
        return false;
    }
    size_t old_sz = 0;
    if (!bipc_shm_get_size(&shm, &old_sz, out_err) ||
        !bipc_shm_truncate(&shm, old_sz + add, out_err)) {
        bipc_shm_close(&shm);
        return false;
    }
    bipc_mapped_region_t reg;
    if (!bipc_mapped_region_from_shm(&reg, &shm, BIPC_READ_WRITE, 0, old_sz + add, out_err)) {
        bipc_shm_close(&shm);
        return false;
    }
    bi_seg_hdr_t *hdr = (bi_seg_hdr_t *)bipc_mapped_region_addr(&reg);
    if (hdr->magic == BIPC_PRIV_SEG_MAGIC && bipc_mutex_lock(&hdr->lock, out_err)) {
        bi_extend_segment_locked(hdr, old_sz + add);
        (void)bipc_mutex_unlock(&hdr->lock, NULL);
    }
    bipc_mapped_region_unmap(&reg);
    bipc_shm_close(&shm);
    bi_set_err(out_err, 0);
    return true;
}

BIPC_API bool bipc_managed_file_grow(const char *file_path, size_t extra_bytes, int *out_err) {
    if (!file_path || extra_bytes == 0) {
        bi_set_err(out_err, EINVAL);
        return false;
    }
    size_t add = bi_align16(extra_bytes < BIPC_PRIV_MIN_SPLIT ? BIPC_PRIV_MIN_SPLIT : extra_bytes);
    int fd = open(file_path, O_RDWR);
    if (fd < 0) {
        bi_set_err(out_err, errno);
        return false;
    }
    struct stat sb;
    if (fstat(fd, &sb) != 0 || ftruncate(fd, sb.st_size + (off_t)add) != 0) {
        int e = errno;
        close(fd);
        bi_set_err(out_err, e);
        return false;
    }
    close(fd);

    bipc_managed_segment_t seg;
    if (!bipc_managed_file_open(&seg, BIPC_OPEN_ONLY, file_path, 0, out_err)) {
        return false;
    }
    bi_seg_hdr_t *hdr = bi_seg_hdr(&seg);
    if (bipc_mutex_lock(&hdr->lock, out_err)) {
        bi_extend_segment_locked(hdr, (size_t)sb.st_size + add);
        (void)bipc_mutex_unlock(&hdr->lock, NULL);
    }
    bipc_managed_close(&seg);
    bi_set_err(out_err, 0);
    return true;
}

/* -------------------------------------------------------------------------
 * Segment Introspection, Raw Alloc/Dealloc & Named Object Directory
 * ------------------------------------------------------------------------- */
BIPC_API void *bipc_managed_base(const bipc_managed_segment_t *seg) {
    return seg ? seg->region.user_addr : NULL;
}

BIPC_API size_t bipc_managed_get_size(const bipc_managed_segment_t *seg) {
    const bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    return hdr ? hdr->total_size : 0;
}

BIPC_API size_t bipc_managed_get_free_memory(bipc_managed_segment_t *seg) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !bipc_mutex_lock(&hdr->lock, NULL)) return 0;

    size_t free_bytes = 0;
    size_t off = hdr->first_block_off;
    while (off + BIPC_PRIV_BLK_HDR_SIZE <= hdr->total_size) {
        bi_blk_hdr_t *blk = bi_blk_at(hdr, off);
        if (blk->magic != BIPC_PRIV_BLK_MAGIC) break;
        if (blk->is_free && blk->total_bytes > BIPC_PRIV_BLK_HDR_SIZE) {
            free_bytes += (blk->total_bytes - BIPC_PRIV_BLK_HDR_SIZE);
        }
        off += blk->total_bytes;
    }
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return free_bytes;
}

BIPC_API bool bipc_managed_all_memory_deallocated(bipc_managed_segment_t *seg) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !bipc_mutex_lock(&hdr->lock, NULL)) return false;
    bool all_free = (hdr->active_allocs == 0 && hdr->num_named == 0);
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return all_free;
}

BIPC_API bool bipc_managed_check_sanity(bipc_managed_segment_t *seg) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || hdr->magic != BIPC_PRIV_SEG_MAGIC) return false;
    if (!bipc_mutex_lock(&hdr->lock, NULL)) return false;

    bool sane = true;
    size_t off = hdr->first_block_off;
    size_t prev = 0;
    size_t last_seen = 0;

    while (off < hdr->total_size) {
        if (off + BIPC_PRIV_BLK_HDR_SIZE > hdr->total_size) { sane = false; break; }
        bi_blk_hdr_t *blk = bi_blk_at(hdr, off);
        if (blk->magic != BIPC_PRIV_BLK_MAGIC || blk->total_bytes < BIPC_PRIV_BLK_HDR_SIZE) { sane = false; break; }
        if (off != hdr->first_block_off && blk->prev_off != prev) { sane = false; break; }
        last_seen = off;
        prev = off;
        off += blk->total_bytes;
    }
    if (off != hdr->total_size || last_seen != hdr->last_block_off) {
        sane = false;
    }

    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return sane;
}

BIPC_API size_t bipc_managed_num_named_objects(bipc_managed_segment_t *seg) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !bipc_mutex_lock(&hdr->lock, NULL)) return 0;
    size_t n = hdr->num_named;
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return n;
}

BIPC_API void *bipc_managed_allocate(bipc_managed_segment_t *seg, size_t nbytes, int *out_err) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr) {
        bi_set_err(out_err, EINVAL);
        return NULL;
    }
    if (!bipc_mutex_lock(&hdr->lock, out_err)) {
        return NULL;
    }
    size_t off = bi_raw_alloc_locked(hdr, nbytes);
    if (off != 0) hdr->active_allocs++;
    (void)bipc_mutex_unlock(&hdr->lock, NULL);

    if (off == 0) {
        bi_set_err(out_err, ENOMEM);
        return NULL;
    }
    bi_set_err(out_err, 0);
    return bi_off_to_ptr(hdr, off);
}

BIPC_API void bipc_managed_deallocate(bipc_managed_segment_t *seg, void *ptr) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !ptr) return;
    uintptr_t base = (uintptr_t)hdr;
    uintptr_t pval = (uintptr_t)ptr;
    if (pval <= base || pval >= base + hdr->total_size) return;

    if (!bipc_mutex_lock(&hdr->lock, NULL)) return;
    if (bi_raw_free_locked(hdr, (size_t)(pval - base)) && hdr->active_allocs > 0) {
        hdr->active_allocs--;
    }
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
}

static bi_named_rec_t *bi_find_named_locked(bi_seg_hdr_t *hdr, const char *name, size_t *out_rec_off, size_t *out_prev_off) {
    size_t prev = 0;
    size_t cur  = hdr->named_head_off;
    while (cur != 0) {
        bi_named_rec_t *rec = (bi_named_rec_t *)bi_off_to_ptr(hdr, cur);
        const char *rname = (const char *)bi_off_to_ptr(hdr, rec->name_off);
        if (rname && strcmp(rname, name) == 0) {
            if (out_rec_off)  *out_rec_off = cur;
            if (out_prev_off) *out_prev_off = prev;
            return rec;
        }
        prev = cur;
        cur = rec->next_off;
    }
    return NULL;
}

static void *bi_construct_impl(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                  elem_size,
    size_t                  count,
    const void             *optional_init_elem,
    bool                    allow_find_existing,
    bool                   *out_created,
    int                    *out_err)
{
    if (out_created) *out_created = false;
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || elem_size == 0 || count == 0 || elem_size > SIZE_MAX / count) {
        bi_set_err(out_err, EINVAL);
        return NULL;
    }

    if (!bipc_mutex_lock(&hdr->lock, out_err)) {
        return NULL;
    }

    if (name != NULL) {
        bi_named_rec_t *existing = bi_find_named_locked(hdr, name, NULL, NULL);
        if (existing) {
            void *res = NULL;
            if (allow_find_existing) {
                res = bi_off_to_ptr(hdr, existing->data_off);
                bi_set_err(out_err, 0);
            } else {
                bi_set_err(out_err, EEXIST);
            }
            (void)bipc_mutex_unlock(&hdr->lock, NULL);
            return res;
        }
    }

    size_t total_payload = elem_size * count;
    size_t data_off = bi_raw_alloc_locked(hdr, total_payload);
    if (data_off == 0) {
        (void)bipc_mutex_unlock(&hdr->lock, NULL);
        bi_set_err(out_err, ENOMEM);
        return NULL;
    }

    if (name != NULL) {
        size_t nlen = strlen(name) + 1u;
        size_t name_off = bi_raw_alloc_locked(hdr, nlen);
        size_t rec_off  = name_off ? bi_raw_alloc_locked(hdr, sizeof(bi_named_rec_t)) : 0;
        if (name_off == 0 || rec_off == 0) {
            if (name_off) (void)bi_raw_free_locked(hdr, name_off);
            (void)bi_raw_free_locked(hdr, data_off);
            (void)bipc_mutex_unlock(&hdr->lock, NULL);
            bi_set_err(out_err, ENOMEM);
            return NULL;
        }
        memcpy(bi_off_to_ptr(hdr, name_off), name, nlen);
        bi_named_rec_t *rec = (bi_named_rec_t *)bi_off_to_ptr(hdr, rec_off);
        rec->next_off  = hdr->named_head_off;
        rec->name_off  = name_off;
        rec->data_off  = data_off;
        rec->elem_size = elem_size;
        rec->count     = count;
        hdr->named_head_off = rec_off;
        hdr->num_named++;
    } else {
        hdr->active_allocs++;
    }

    char *dst = (char *)bi_off_to_ptr(hdr, data_off);
    if (optional_init_elem) {
        for (size_t i = 0; i < count; ++i) {
            memcpy(dst + i * elem_size, optional_init_elem, elem_size);
        }
    } else {
        memset(dst, 0, total_payload);
    }

    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    if (out_created) *out_created = true;
    bi_set_err(out_err, 0);
    return dst;
}

BIPC_API void *bipc_managed_construct(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                  elem_size,
    size_t                  count,
    const void             *optional_init_elem,
    int                    *out_err)
{
    return bi_construct_impl(seg, name, elem_size, count, optional_init_elem, false, NULL, out_err);
}

BIPC_API void *bipc_managed_find_or_construct(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                  elem_size,
    size_t                  count,
    const void             *optional_init_elem,
    bool                   *out_created,
    int                    *out_err)
{
    return bi_construct_impl(seg, name, elem_size, count, optional_init_elem, true, out_created, out_err);
}

BIPC_API void *bipc_managed_find(
    bipc_managed_segment_t *seg,
    const char             *name,
    size_t                 *out_elem_size,
    size_t                 *out_count)
{
    if (out_elem_size) *out_elem_size = 0;
    if (out_count) *out_count = 0;
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !name) return NULL;

    if (!bipc_mutex_lock(&hdr->lock, NULL)) return NULL;
    bi_named_rec_t *rec = bi_find_named_locked(hdr, name, NULL, NULL);
    void *ptr = NULL;
    if (rec) {
        ptr = bi_off_to_ptr(hdr, rec->data_off);
        if (out_elem_size) *out_elem_size = rec->elem_size;
        if (out_count) *out_count = rec->count;
    }
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return ptr;
}

BIPC_API bool bipc_managed_destroy(bipc_managed_segment_t *seg, const char *name) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !name) return false;
    if (!bipc_mutex_lock(&hdr->lock, NULL)) return false;

    size_t rec_off = 0, prev_off = 0;
    bi_named_rec_t *rec = bi_find_named_locked(hdr, name, &rec_off, &prev_off);
    if (!rec) {
        (void)bipc_mutex_unlock(&hdr->lock, NULL);
        return false;
    }

    if (prev_off == 0) {
        hdr->named_head_off = rec->next_off;
    } else {
        bi_named_rec_t *prev = (bi_named_rec_t *)bi_off_to_ptr(hdr, prev_off);
        prev->next_off = rec->next_off;
    }

    size_t name_off = rec->name_off;
    size_t data_off = rec->data_off;
    (void)bi_raw_free_locked(hdr, name_off);
    (void)bi_raw_free_locked(hdr, data_off);
    (void)bi_raw_free_locked(hdr, rec_off);
    hdr->num_named--;

    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return true;
}

BIPC_API bool bipc_managed_destroy_ptr(bipc_managed_segment_t *seg, void *ptr) {
    bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !ptr) return false;
    uintptr_t base = (uintptr_t)hdr;
    uintptr_t pval = (uintptr_t)ptr;
    if (pval <= base || pval >= base + hdr->total_size) return false;
    size_t target_off = (size_t)(pval - base);

    if (!bipc_mutex_lock(&hdr->lock, NULL)) return false;

    /* Check if ptr belongs to a named object first */
    size_t prev = 0;
    size_t cur  = hdr->named_head_off;
    while (cur != 0) {
        bi_named_rec_t *rec = (bi_named_rec_t *)bi_off_to_ptr(hdr, cur);
        if (rec->data_off == target_off) {
            if (prev == 0) hdr->named_head_off = rec->next_off;
            else ((bi_named_rec_t *)bi_off_to_ptr(hdr, prev))->next_off = rec->next_off;
            (void)bi_raw_free_locked(hdr, rec->name_off);
            (void)bi_raw_free_locked(hdr, rec->data_off);
            (void)bi_raw_free_locked(hdr, cur);
            hdr->num_named--;
            (void)bipc_mutex_unlock(&hdr->lock, NULL);
            return true;
        }
        prev = cur;
        cur = rec->next_off;
    }

    /* Otherwise free as anonymous / raw allocation */
    bool ok = bi_raw_free_locked(hdr, target_off);
    if (ok && hdr->active_allocs > 0) hdr->active_allocs--;
    (void)bipc_mutex_unlock(&hdr->lock, NULL);
    return ok;
}

BIPC_API size_t bipc_managed_ptr_to_handle(const bipc_managed_segment_t *seg, const void *ptr) {
    const bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || !ptr) return 0;
    uintptr_t base = (uintptr_t)hdr;
    uintptr_t pval = (uintptr_t)ptr;
    if (pval < base || pval >= base + hdr->total_size) return 0;
    return (size_t)(pval - base);
}

BIPC_API void *bipc_managed_handle_to_ptr(const bipc_managed_segment_t *seg, size_t handle) {
    const bi_seg_hdr_t *hdr = bi_seg_hdr(seg);
    if (!hdr || handle == 0 || handle >= hdr->total_size) return NULL;
    return (void *)((const char *)hdr + handle);
}
