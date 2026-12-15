/*
 * bmqtt5_session.c - MQTT v5.0 Topic Filter Matcher, Packet-ID Pool & Aliases
 */

#include "bmqtt5_internal.h"

#if defined(__unix__) || defined(__APPLE__)
#  include <fcntl.h>
#  include <sys/socket.h>
#  include <unistd.h>
#endif

/* =========================================================================
 * 1. OASIS MQTT v5.0 Section 4.7 Topic & Filter Validation + Matcher
 * ========================================================================= */
BMQTT5_API bool bmqtt5_topic_is_valid_pub_n(const char *topic, size_t len) {
    if (!topic || len == 0u || len > 65535u) return false;
    if (!bmqtt5_utf8_is_valid(topic, len)) return false;
    for (size_t i = 0u; i < len; ++i) {
        if (topic[i] == '+' || topic[i] == '#') return false;
    }
    return true;
}

BMQTT5_API bool bmqtt5_topic_is_valid_pub(const char *topic) {
    if (!topic) return false;
    return bmqtt5_topic_is_valid_pub_n(topic, strlen(topic));
}

static bool bmqtt5_unwrap_shared_filter(
    const char  *filter,
    size_t       len,
    const char **out_inner,
    size_t      *out_inner_len) {
    /* Optional MQTT 5.0 Section 4.8.2 `$share/{ShareName}/{filter}` prefix */
    if (len >= 7u && memcmp(filter, "$share/", 7u) == 0) {
        size_t pos = 7u;
        size_t sname_start = pos;
        while (pos < len && filter[pos] != '/') {
            if (filter[pos] == '+' || filter[pos] == '#') return false;
            pos++;
        }
        if (pos == sname_start || pos >= len) return false; /* Empty ShareName or missing `/` */
        pos++; /* Skip `/` after ShareName */
        if (pos >= len) return false; /* Empty inner filter */
        *out_inner     = filter + pos;
        *out_inner_len = len - pos;
        return true;
    }
    *out_inner     = filter;
    *out_inner_len = len;
    return true;
}

BMQTT5_API bool bmqtt5_topic_is_valid_filter_n(const char *filter, size_t len) {
    if (!filter || len == 0u || len > 65535u) return false;
    if (!bmqtt5_utf8_is_valid(filter, len)) return false;

    const char *f = NULL;
    size_t flen = 0u;
    if (!bmqtt5_unwrap_shared_filter(filter, len, &f, &flen)) {
        return false;
    }

    for (size_t i = 0u; i < flen; ++i) {
        char c = f[i];
        if (c == '+') {
            if (i > 0u && f[i - 1u] != '/') return false;
            if (i + 1u < flen && f[i + 1u] != '/') return false;
        } else if (c == '#') {
            if (i > 0u && f[i - 1u] != '/') return false;
            if (i + 1u != flen) return false;
        }
    }
    return true;
}

BMQTT5_API bool bmqtt5_topic_is_valid_filter(const char *filter) {
    if (!filter) return false;
    return bmqtt5_topic_is_valid_filter_n(filter, strlen(filter));
}

BMQTT5_API bool bmqtt5_topic_matches_n(
    const char *filter,
    size_t      filter_len,
    const char *topic,
    size_t      topic_len) {
    if (!bmqtt5_topic_is_valid_filter_n(filter, filter_len) ||
        !bmqtt5_topic_is_valid_pub_n(topic, topic_len)) {
        return false;
    }

    const char *f = NULL;
    size_t flen = 0u;
    if (!bmqtt5_unwrap_shared_filter(filter, filter_len, &f, &flen)) {
        return false;
    }

    /*
     * MQTT 5.0 Section 4.7.2: Filters starting with a wildcard (`#` or `+`)
     * MUST NOT match Topic Names beginning with a leading `$` (e.g. `$SYS/...`).
     */
    if (topic[0] == '$' && (f[0] == '+' || f[0] == '#')) {
        return false;
    }

    size_t fi = 0u;
    size_t ti = 0u;
    for (;;) {
        size_t fend = fi;
        while (fend < flen && f[fend] != '/') fend++;
        size_t flvl_len = fend - fi;

        if (flvl_len == 1u && f[fi] == '#') {
            return true;
        }

        size_t tend = ti;
        while (tend < topic_len && topic[tend] != '/') tend++;
        size_t tlvl_len = tend - ti;

        if (!(flvl_len == 1u && f[fi] == '+')) {
            if (flvl_len != tlvl_len ||
                (flvl_len > 0u && memcmp(f + fi, topic + ti, flvl_len) != 0)) {
                return false;
            }
        }

        bool f_has_slash = (fend < flen);
        bool t_has_slash = (tend < topic_len);

        if (!f_has_slash && !t_has_slash) {
            return true;
        }
        if (!t_has_slash && f_has_slash) {
            return (flen - fend == 2u && f[fend] == '/' && f[fend + 1u] == '#');
        }
        if (t_has_slash && !f_has_slash) {
            return false;
        }

        fi = fend + 1u;
        ti = tend + 1u;
    }
}

BMQTT5_API bool bmqtt5_topic_matches(const char *filter, const char *topic) {
    if (!filter || !topic) return false;
    return bmqtt5_topic_matches_n(filter, strlen(filter), topic, strlen(topic));
}

/* =========================================================================
 * 2. Compact Packet-ID Allocator (`1..65535` Bitmap + Ring Cursor)
 * ========================================================================= */
BMQTT5_API void bmqtt5_pid_pool_init(bmqtt5_pid_pool_t *pool, uint16_t receive_maximum) {
    bmqtt5_pid_pool_reset(pool, receive_maximum);
}

BMQTT5_API void bmqtt5_pid_pool_reset(bmqtt5_pid_pool_t *pool, uint16_t receive_maximum) {
    if (!pool) return;
    memset(pool, 0, sizeof(*pool));
    pool->bits[0]     = 1ULL; /* Permanently mark Packet ID 0 as unavailable */
    pool->cursor      = 1u;
    pool->in_use      = 0u;
    pool->receive_max = (receive_maximum == 0u) ? 65535u : receive_maximum;
}

BMQTT5_API uint16_t bmqtt5_pid_acquire(bmqtt5_pid_pool_t *pool) {
    if (!pool) return 0u;
    if (pool->in_use >= pool->receive_max || pool->in_use >= 65535u) {
        return 0u;
    }

    /* Fast word scan starting from `pool->cursor` across 1024 64-bit words */
    uint32_t start_word = (uint32_t)(pool->cursor >> 6);
    uint32_t start_bit  = (uint32_t)(pool->cursor & 63u);

    for (uint32_t step = 0u; step <= 1024u; ++step) {
        uint32_t widx = (start_word + step) & 1023u;
        uint64_t used = pool->bits[widx];
        if (used == UINT64_MAX) continue;

        uint32_t bstart = (step == 0u) ? start_bit : 0u;
        for (uint32_t b = bstart; b < 64u; ++b) {
            uint64_t mask = 1ULL << b;
            if ((used & mask) == 0ULL) {
                uint16_t pid = (uint16_t)((widx << 6) | b);
                if (pid == 0u) continue;
                pool->bits[widx] |= mask;
                pool->in_use++;
                pool->cursor = (pid == 65535u) ? 1u : (uint16_t)(pid + 1u);
                return pid;
            }
        }
    }
    return 0u;
}

BMQTT5_API bool bmqtt5_pid_release(bmqtt5_pid_pool_t *pool, uint16_t packet_id) {
    if (!pool || packet_id == 0u) return false;
    uint32_t widx = (uint32_t)(packet_id >> 6);
    uint64_t mask = 1ULL << (packet_id & 63u);
    if ((pool->bits[widx] & mask) == 0ULL) {
        return false;
    }
    pool->bits[widx] &= ~mask;
    pool->in_use--;
    return true;
}

BMQTT5_API bool bmqtt5_pid_is_in_use(const bmqtt5_pid_pool_t *pool, uint16_t packet_id) {
    if (!pool || packet_id == 0u) return false;
    uint32_t widx = (uint32_t)(packet_id >> 6);
    uint64_t mask = 1ULL << (packet_id & 63u);
    return (pool->bits[widx] & mask) != 0ULL;
}

BMQTT5_API uint16_t bmqtt5_pid_in_use_count(const bmqtt5_pid_pool_t *pool) {
    return pool ? pool->in_use : 0u;
}

/* =========================================================================
 * 3. MQTT v5.0 Topic Alias Session Table (`bmqtt5_alias_table_t`)
 * ========================================================================= */
BMQTT5_API bool bmqtt5_alias_table_init(
    bmqtt5_alias_table_t *tbl,
    uint16_t              max_alias,
    bmqtt5_alloc_t       *alloc) {
    if (!tbl) return false;
    memset(tbl, 0, sizeof(*tbl));
    tbl->alloc     = bmqtt5_resolve_alloc(alloc);
    tbl->max_alias = max_alias;
    if (max_alias > 0u) {
        tbl->slots = (bmqtt5_alias_slot_t *)bmqtt5_mem_alloc(
            tbl->alloc, (size_t)max_alias * sizeof(bmqtt5_alias_slot_t));
        if (!tbl->slots) {
            tbl->max_alias = 0u;
            return false;
        }
        memset(tbl->slots, 0, (size_t)max_alias * sizeof(bmqtt5_alias_slot_t));
    }
    return true;
}

BMQTT5_API void bmqtt5_alias_table_clear(bmqtt5_alias_table_t *tbl) {
    if (!tbl || !tbl->slots) return;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(tbl->alloc);
    for (uint16_t i = 0u; i < tbl->max_alias; ++i) {
        if (tbl->slots[i].topic) {
            bmqtt5_mem_free(a, tbl->slots[i].topic, tbl->slots[i].topic_len + 1u);
            tbl->slots[i].topic     = NULL;
            tbl->slots[i].topic_len = 0u;
        }
    }
}

BMQTT5_API void bmqtt5_alias_table_destroy(bmqtt5_alias_table_t *tbl) {
    if (!tbl) return;
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(tbl->alloc);
    bmqtt5_alias_table_clear(tbl);
    if (tbl->slots) {
        bmqtt5_mem_free(a, tbl->slots, (size_t)tbl->max_alias * sizeof(bmqtt5_alias_slot_t));
    }
    memset(tbl, 0, sizeof(*tbl));
}

BMQTT5_API bmqtt5_err_t bmqtt5_alias_set(
    bmqtt5_alias_table_t *tbl,
    uint16_t              alias,
    const char           *topic,
    size_t                topic_len) {
    if (!tbl || !topic) return BMQTT5_ERR_INVALID_ARG;
    if (alias == 0u || alias > tbl->max_alias) return BMQTT5_ERR_PROTOCOL_ERROR;
    if (!bmqtt5_topic_is_valid_pub_n(topic, topic_len)) return BMQTT5_ERR_INVALID_TOPIC;

    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(tbl->alloc);
    char *tcopy = NULL;
    size_t tlen = 0u;
    if (!bmqtt5_dup_str(a, topic, topic_len, &tcopy, &tlen)) return BMQTT5_ERR_OOM;

    bmqtt5_alias_slot_t *slot = &tbl->slots[alias - 1u];
    if (slot->topic) {
        bmqtt5_mem_free(a, slot->topic, slot->topic_len + 1u);
    }
    slot->topic     = tcopy;
    slot->topic_len = tlen;
    return BMQTT5_OK;
}

BMQTT5_API const char *bmqtt5_alias_get(
    const bmqtt5_alias_table_t *tbl,
    uint16_t                    alias,
    size_t                     *out_len) {
    if (out_len) *out_len = 0u;
    if (!tbl || !tbl->slots || alias == 0u || alias > tbl->max_alias) return NULL;
    const bmqtt5_alias_slot_t *slot = &tbl->slots[alias - 1u];
    if (!slot->topic) return NULL;
    if (out_len) *out_len = slot->topic_len;
    return slot->topic;
}

BMQTT5_API bmqtt5_err_t bmqtt5_alias_resolve_rx(
    bmqtt5_alias_table_t *tbl,
    bmqtt5_publish_pkt_t *pub) {
    if (!tbl || !pub) return BMQTT5_ERR_INVALID_ARG;
    if (!pub->props.has_topic_alias) {
        return (pub->topic_len > 0u) ? BMQTT5_OK : BMQTT5_ERR_PROTOCOL_ERROR;
    }

    uint16_t alias = pub->props.topic_alias;
    if (alias == 0u || alias > tbl->max_alias) {
        return BMQTT5_ERR_PROTOCOL_ERROR;
    }

    if (pub->topic_len > 0u) {
        return bmqtt5_alias_set(tbl, alias, pub->topic, pub->topic_len);
    }

    size_t resolved_len = 0u;
    const char *resolved = bmqtt5_alias_get(tbl, alias, &resolved_len);
    if (!resolved) {
        return BMQTT5_ERR_PROTOCOL_ERROR;
    }
    bmqtt5_alloc_t *a = bmqtt5_resolve_alloc(pub->alloc);
    char *copy = NULL;
    size_t clen = 0u;
    if (!bmqtt5_dup_str(a, resolved, resolved_len, &copy, &clen)) return BMQTT5_ERR_OOM;
    if (pub->topic) {
        bmqtt5_mem_free(a, pub->topic, pub->topic_len + 1u);
    }
    pub->topic     = copy;
    pub->topic_len = clen;
    return BMQTT5_OK;
}

/* =========================================================================
 * 4. Optional POSIX Non-Blocking Loopback `socketpair` Helper
 * ========================================================================= */
#if defined(__unix__) || defined(__APPLE__)
static bool bmqtt5_set_nonblock_fd(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

BMQTT5_API bool bmqtt5_socketpair_nonblock(int out_fds[2]) {
    if (!out_fds) return false;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, out_fds) != 0) {
        return false;
    }
    if (!bmqtt5_set_nonblock_fd(out_fds[0]) || !bmqtt5_set_nonblock_fd(out_fds[1])) {
        close(out_fds[0]);
        close(out_fds[1]);
        return false;
    }
    return true;
}
#endif
