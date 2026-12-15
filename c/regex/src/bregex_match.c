/*
 * bregex_match.c - Non-recursive explicit-stack backtracking VM & match/search API
 *
 * Mirrors Boost.Regex:
 *   - boost/regex/v5/perl_matcher_non_recursive.hpp (explicit saved_state stack)
 *   - POSIX leftmost-longest matcher mode
 *   - Partial match tracking (BREGEX_MATCH_PARTIAL)
 *   - Complexity & stack-exhaustion protection (BREGEX_ERR_COMPLEXITY / BREGEX_ERR_STACK)
 */

#include "bregex_internal.h"

#define BREGEX_PRIV_MAX_STACK_FRAMES  524288u
#define BREGEX_PRIV_DEFAULT_BASE_OPS  200000u
#define BREGEX_PRIV_DEFAULT_MAX_OPS   10000000u

typedef enum br_frame_type {
    BR_FRAME_NOP = 0,
    BR_FRAME_CHOICE,
    BR_FRAME_BARRIER,
    BR_FRAME_UNDO_OPEN,
    BR_FRAME_UNDO_CAPTURE,
    BR_FRAME_UNDO_REP,
    BR_FRAME_UNDO_KEEP
} br_frame_type_t;

typedef struct br_rep_slot {
    uint32_t    count;
    const char *iter_start;
} br_rep_slot_t;

typedef struct br_frame {
    br_frame_type_t type;
    union {
        struct {
            uint32_t    state;
            const char *pos;
            uint32_t    clear_gmin;
            uint32_t    clear_gmax;
            bool        is_alt; /* True for '|' branch, false for quantifier choice */
        } choice;
        struct {
            int32_t     mark_kind;       /* BREGEX_PRIV_MARK_ATOMIC / POS_LA / NEG_LA / POS_LB / NEG_LB */
            uint32_t    startmark_state; /* State index of opening STARTMARK                   */
            uint32_t    after_state;     /* State after matching ENDMARK                       */
            const char *origin_pos;      /* Cursor position when lookaround was entered        */
        } barrier;
        struct {
            uint32_t    gid;
            const char *old_open;
        } undo_open;
        struct {
            uint32_t           gid;
            bregex_sub_match_t old_sub;
        } undo_cap;
        struct {
            uint32_t      rep_id;
            br_rep_slot_t old_slot;
        } undo_rep;
        struct {
            const char *old_match_start;
        } undo_keep;
    } u;
} br_frame_t;

typedef struct br_vm {
    const bregex_t     *re;
    const char         *base;
    const char         *search_first;
    const char         *last;
    bregex_match_flag_t flags;
    bool                require_full;

    size_t              num_subs;     /* 1 + mark_count */
    bregex_sub_match_t *captures;     /* [0..mark_count] */
    const char        **open_ptrs;    /* [0..mark_count] */
    br_rep_slot_t      *reps;         /* [0..num_reps-1] */

    /* For POSIX leftmost-longest mode */
    bregex_sub_match_t *best_captures;
    bool                has_best;
    const char         *best_end;

    /* Explicit saved_state stack */
    br_frame_t         *stack;
    size_t              sp;
    size_t              stack_cap;

    /* Partial match tracking (BREGEX_MATCH_PARTIAL) */
    bool                track_partial;
    bool                found_partial;
    const char         *partial_start;

    /* Backtracking control verbs (*COMMIT), (*SKIP) */
    bool                verb_commit_abort;
    const char         *verb_skip_to;

    /* Complexity tracking */
    size_t              steps;
    size_t              max_steps;
    bregex_error_t      runtime_err;
} br_vm_t;

static bool br_vm_push(br_vm_t *vm, br_frame_t f) {
    if (vm->sp == vm->stack_cap) {
        if (vm->stack_cap >= BREGEX_PRIV_MAX_STACK_FRAMES) {
            vm->runtime_err = BREGEX_ERR_STACK;
            return false;
        }
        size_t new_cap = vm->stack_cap ? vm->stack_cap * 2u : 128u;
        if (new_cap > BREGEX_PRIV_MAX_STACK_FRAMES) new_cap = BREGEX_PRIV_MAX_STACK_FRAMES;
        br_frame_t *ns = (br_frame_t *)realloc(vm->stack, new_cap * sizeof(br_frame_t));
        if (!ns) {
            vm->runtime_err = BREGEX_ERR_SPACE;
            return false;
        }
        vm->stack = ns;
        vm->stack_cap = new_cap;
    }
    vm->stack[vm->sp++] = f;
    return true;
}

static bool br_push_choice_ex(br_vm_t *vm, uint32_t state, const char *pos, bool is_alt, uint32_t gmin, uint32_t gmax) {
    br_frame_t f;
    f.type = BR_FRAME_CHOICE;
    f.u.choice.state = state;
    f.u.choice.pos = pos;
    f.u.choice.clear_gmin = gmin;
    f.u.choice.clear_gmax = gmax;
    f.u.choice.is_alt = is_alt;
    return br_vm_push(vm, f);
}

static bool br_push_choice(br_vm_t *vm, uint32_t state, const char *pos, bool is_alt) {
    return br_push_choice_ex(vm, state, pos, is_alt, 0, 0);
}

static bool br_push_undo_cap(br_vm_t *vm, uint32_t gid) {
    br_frame_t f;
    f.type = BR_FRAME_UNDO_CAPTURE;
    f.u.undo_cap.gid = gid;
    f.u.undo_cap.old_sub = vm->captures[gid];
    return br_vm_push(vm, f);
}

static bool br_push_undo_open(br_vm_t *vm, uint32_t gid) {
    br_frame_t f;
    f.type = BR_FRAME_UNDO_OPEN;
    f.u.undo_open.gid = gid;
    f.u.undo_open.old_open = vm->open_ptrs[gid];
    return br_vm_push(vm, f);
}

static bool br_push_undo_rep(br_vm_t *vm, uint32_t rep_id) {
    br_frame_t f;
    f.type = BR_FRAME_UNDO_REP;
    f.u.undo_rep.rep_id = rep_id;
    f.u.undo_rep.old_slot = vm->reps[rep_id];
    return br_vm_push(vm, f);
}

/* Unwind stack until next active CHOICE or negative-lookaround BARRIER.
 * Returns true if execution should resume at (*out_state, *out_pos), false if exhausted. */
static bool br_vm_backtrack(br_vm_t *vm, uint32_t *out_state, const char **out_pos, const char **io_match_start) {
    while (vm->sp > 0) {
        br_frame_t f = vm->stack[--vm->sp];
        switch (f.type) {
            case BR_FRAME_NOP:
                break;
            case BR_FRAME_UNDO_OPEN:
                vm->open_ptrs[f.u.undo_open.gid] = f.u.undo_open.old_open;
                break;
            case BR_FRAME_UNDO_CAPTURE:
                vm->captures[f.u.undo_cap.gid] = f.u.undo_cap.old_sub;
                break;
            case BR_FRAME_UNDO_REP:
                vm->reps[f.u.undo_rep.rep_id] = f.u.undo_rep.old_slot;
                break;
            case BR_FRAME_UNDO_KEEP:
                *io_match_start = f.u.undo_keep.old_match_start;
                break;
            case BR_FRAME_CHOICE:
                *out_state = f.u.choice.state;
                *out_pos = f.u.choice.pos;
                if (f.u.choice.clear_gmin > 0) {
                    for (uint32_t g = f.u.choice.clear_gmin; g <= f.u.choice.clear_gmax; ++g) {
                        if (vm->captures[g].matched) {
                            if (!br_push_undo_cap(vm, g)) return false;
                            vm->captures[g].matched = false;
                        }
                    }
                }
                return true;
            case BR_FRAME_BARRIER:
                if (f.u.barrier.mark_kind == BREGEX_PRIV_MARK_NEG_LOOKAHEAD ||
                    f.u.barrier.mark_kind == BREGEX_PRIV_MARK_NEG_LOOKBEHIND) {
                    /* Inner negative lookaround failed to match => negative assertion SUCCEEDS! */
                    *out_state = f.u.barrier.after_state;
                    *out_pos = f.u.barrier.origin_pos;
                    return true;
                }
                /* Positive lookaround or atomic barrier simply unwinds past barrier */
                break;
        }
    }
    return false;
}

/* Helper to resolve currently matched sub_match for a named group (supports duplicate names) */
static const bregex_sub_match_t *br_find_matched_named(const br_vm_t *vm, uint32_t name_idx) {
    const bregex_t *re = vm->re;
    const char *nm = re->named_groups[name_idx].name;
    size_t nlen = re->named_groups[name_idx].name_len;
    for (size_t i = 0; i < re->num_named; ++i) {
        if (re->named_groups[i].name_len == nlen &&
            memcmp(re->named_groups[i].name, nm, nlen) == 0) {
            uint32_t gid = re->named_groups[i].group_id;
            if (gid < vm->num_subs && vm->captures[gid].matched) {
                return &vm->captures[gid];
            }
        }
    }
    return NULL;
}

/* Boundary helpers respecting BREGEX_MATCH_PREV_AVAIL and NOT_BOL/EOL/BOW/EOW */
static bool br_at_bol(const br_vm_t *vm, const char *cur, uint32_t mods) {
    bool single_line = ((mods & BREGEX_PRIV_MOD_NO_M) != 0) || ((vm->flags & BREGEX_MATCH_SINGLE_LINE) != 0);
    if (cur == vm->base && !(vm->flags & BREGEX_MATCH_PREV_AVAIL)) {
        return (vm->flags & BREGEX_MATCH_NOT_BOL) == 0;
    }
    if (single_line) return false;
    if (cur > vm->base) {
        return cur[-1] == '\n';
    }
    /* cur == vm->base with BREGEX_MATCH_PREV_AVAIL: cur[-1] is valid */
    return cur[-1] == '\n';
}

static bool br_at_eol(const br_vm_t *vm, const char *cur, uint32_t mods) {
    bool single_line = ((mods & BREGEX_PRIV_MOD_NO_M) != 0) || ((vm->flags & BREGEX_MATCH_SINGLE_LINE) != 0);
    if (cur == vm->last) {
        return (vm->flags & BREGEX_MATCH_NOT_EOL) == 0;
    }
    if (single_line) return false;
    if (*cur == '\n') return true;
    if (*cur == '\r' && (cur + 1 < vm->last) && cur[1] == '\n' && vm->re->grammar == BREGEX_PERL) {
        /* Note: In Boost/Perl multiline $, '$' matches before '\n'; keep exact '\n' check */
        return false;
    }
    return false;
}

static void br_word_context(const br_vm_t *vm, const char *cur, bool *out_prev_word, bool *out_curr_word) {
    bool prev_w = false;
    bool curr_w = false;

    if (cur > vm->base || (cur == vm->base && (vm->flags & BREGEX_MATCH_PREV_AVAIL))) {
        prev_w = br_is_word_char((unsigned char)cur[-1]);
    }
    if (cur < vm->last) {
        curr_w = br_is_word_char((unsigned char)*cur);
    }

    if (cur == vm->search_first && !(vm->flags & BREGEX_MATCH_PREV_AVAIL) && cur == vm->base) {
        if ((vm->flags & BREGEX_MATCH_NOT_BOW) && curr_w) {
            /* Suppress beginning-of-word at start */
            prev_w = true;
        }
    }
    if (cur == vm->last && (vm->flags & BREGEX_MATCH_NOT_EOW) && prev_w) {
        /* Suppress end-of-word at end */
        curr_w = true;
    }
    *out_prev_word = prev_w;
    *out_curr_word = curr_w;
}

static void br_record_partial(br_vm_t *vm, const char *attempt_start, const char *cur) {
    if (!vm->track_partial) return;
    /* In Boost.Regex, partial match requires reaching end of input (cur == last)
     * and either consuming >= 1 char, or empty buffer in regex_match. */
    if (cur == vm->last && (cur > attempt_start || (vm->require_full && attempt_start == vm->last))) {
        if (!vm->found_partial) {
            vm->found_partial = true;
            vm->partial_start = attempt_start;
        }
    }
}

/* Run VM starting at `attempt_start`. Returns true if matched. */
static bool br_vm_run_at(br_vm_t *vm, const char *attempt_start) {
    const bregex_t *re = vm->re;

    /* Reset captures, open_ptrs, reps, and VM stack */
    for (size_t i = 0; i < vm->num_subs; ++i) {
        vm->captures[i].first = attempt_start;
        vm->captures[i].second = attempt_start;
        vm->captures[i].matched = false;
        vm->open_ptrs[i] = NULL;
    }
    for (size_t i = 0; i < re->num_reps; ++i) {
        vm->reps[i].count = 0;
        vm->reps[i].iter_start = NULL;
    }
    vm->sp = 0;
    vm->has_best = false;
    vm->best_end = NULL;

    bool want_longest = re->is_posix && !(vm->flags & BREGEX_MATCH_ANY) && !vm->require_full;
    const char *match_start = attempt_start;
    const char *cur = attempt_start;
    uint32_t pc = re->start_state;

    for (;;) {
        if (++vm->steps > vm->max_steps) {
            vm->runtime_err = BREGEX_ERR_COMPLEXITY;
            return false;
        }

        const bregex_state_t *s = &re->states[pc];
        bool failed = false;

        switch (s->type) {
            case BR_STATE_MATCH: {
                if (vm->require_full && cur != vm->last) {
                    failed = true;
                    break;
                }
                if ((vm->flags & BREGEX_MATCH_NOT_NULL) && cur == match_start) {
                    failed = true;
                    break;
                }
                vm->captures[0].first = match_start;
                vm->captures[0].second = cur;
                vm->captures[0].matched = true;

                if (!want_longest) {
                    return true;
                }

                /* POSIX leftmost-longest: keep strictly longer match */
                if (!vm->has_best || cur > vm->best_end) {
                    vm->has_best = true;
                    vm->best_end = cur;
                    memcpy(vm->best_captures, vm->captures, vm->num_subs * sizeof(bregex_sub_match_t));
                    if (cur == vm->last) {
                        return true;
                    }
                }
                failed = true; /* Backtrack to search for an even longer match */
                break;
            }

            case BR_STATE_JUMP:
                pc = s->next;
                continue;

            case BR_STATE_LITERAL: {
                const char *lit = re->lit_pool + s->u.lit.offset;
                uint32_t len = s->u.lit.length;
                bool icase = (s->mods & BREGEX_PRIV_MOD_ICASE) != 0;
                size_t avail = (size_t)(vm->last - cur);

                if (avail < (size_t)len) {
                    /* Check if remaining input is a valid prefix for partial matching */
                    if (vm->track_partial && avail > 0) {
                        bool prefix_ok = true;
                        for (size_t k = 0; k < avail; ++k) {
                            unsigned char a = (unsigned char)cur[k];
                            unsigned char b = (unsigned char)lit[k];
                            if (icase ? (br_ascii_tolower(a) != br_ascii_tolower(b)) : (a != b)) {
                                prefix_ok = false;
                                break;
                            }
                        }
                        if (prefix_ok) br_record_partial(vm, attempt_start, vm->last);
                    } else if (vm->track_partial && avail == 0) {
                        br_record_partial(vm, attempt_start, cur);
                    }
                    failed = true;
                    break;
                }

                if (!icase) {
                    if (memcmp(cur, lit, len) != 0) {
                        failed = true;
                        break;
                    }
                } else {
                    bool ok = true;
                    for (uint32_t k = 0; k < len; ++k) {
                        if (br_ascii_tolower((unsigned char)cur[k]) !=
                            br_ascii_tolower((unsigned char)lit[k])) {
                            ok = false;
                            break;
                        }
                    }
                    if (!ok) {
                        failed = true;
                        break;
                    }
                }
                cur += len;
                pc = s->next;
                continue;
            }

            case BR_STATE_WILD: {
                if (cur >= vm->last) {
                    br_record_partial(vm, attempt_start, cur);
                    failed = true;
                    break;
                }
                unsigned char c = (unsigned char)*cur;
                bool allow_nl = ((s->mods & BREGEX_PRIV_MOD_S) != 0) &&
                                !(vm->flags & BREGEX_MATCH_NOT_DOT_NEWLINE);
                if (c == '\n' && !allow_nl) {
                    failed = true;
                    break;
                }
                if (c == '\0' && (vm->flags & BREGEX_MATCH_NOT_DOT_NULL)) {
                    failed = true;
                    break;
                }
                cur++;
                pc = s->next;
                continue;
            }

            case BR_STATE_SET: {
                if (cur >= vm->last) {
                    br_record_partial(vm, attempt_start, cur);
                    failed = true;
                    break;
                }
                unsigned char c = (unsigned char)*cur;
                if (!br_test_bit(re->sets[s->u.set.set_idx], c)) {
                    failed = true;
                    break;
                }
                cur++;
                pc = s->next;
                continue;
            }

            case BR_STATE_ALT: {
                if (!br_push_choice(vm, s->u.alt.alt, cur, true)) return false;
                pc = s->next;
                continue;
            }

            case BR_STATE_STARTMARK: {
                int32_t gid = s->u.mark.group_id;
                if (gid > 0) {
                    if (!br_push_undo_open(vm, (uint32_t)gid)) return false;
                    vm->open_ptrs[gid] = cur;
                    pc = s->next;
                    continue;
                }
                if (gid == BREGEX_PRIV_MARK_NONCAP) {
                    pc = s->next;
                    continue;
                }
                /* Lookaround or atomic barrier */
                br_frame_t bf;
                bf.type = BR_FRAME_BARRIER;
                bf.u.barrier.mark_kind = gid;
                bf.u.barrier.startmark_state = pc;
                bf.u.barrier.after_state = re->states[s->u.mark.end_state].next;
                bf.u.barrier.origin_pos = cur;
                if (!br_vm_push(vm, bf)) return false;
                pc = s->next;
                continue;
            }

            case BR_STATE_ENDMARK: {
                int32_t gid = s->u.mark.group_id;
                if (gid > 0) {
                    if (!br_push_undo_cap(vm, (uint32_t)gid)) return false;
                    vm->captures[gid].first = vm->open_ptrs[gid] ? vm->open_ptrs[gid] : cur;
                    vm->captures[gid].second = cur;
                    vm->captures[gid].matched = true;
                    pc = s->next;
                    continue;
                }
                if (gid == BREGEX_PRIV_MARK_NONCAP) {
                    pc = s->next;
                    continue;
                }

                /* Find matching opening barrier on the stack */
                uint32_t open_sm = s->u.mark.end_state;
                ptrdiff_t b_idx = -1;
                for (ptrdiff_t k = (ptrdiff_t)vm->sp - 1; k >= 0; --k) {
                    if (vm->stack[k].type == BR_FRAME_BARRIER &&
                        vm->stack[k].u.barrier.startmark_state == open_sm) {
                        b_idx = k;
                        break;
                    }
                }
                if (b_idx < 0) {
                    pc = s->next;
                    continue;
                }

                const char *origin_pos = vm->stack[b_idx].u.barrier.origin_pos;
                if (gid == BREGEX_PRIV_MARK_POS_LOOKBEHIND || gid == BREGEX_PRIV_MARK_NEG_LOOKBEHIND) {
                    /* Lookbehind branch must finish right at origin_pos */
                    if (cur != origin_pos) {
                        failed = true;
                        break;
                    }
                }

                if (gid == BREGEX_PRIV_MARK_ATOMIC || gid == BREGEX_PRIV_MARK_POS_LOOKAHEAD || gid == BREGEX_PRIV_MARK_POS_LOOKBEHIND) {
                    /* Commit all choices inside atomic/lookahead/lookbehind while preserving UNDO_* */
                    for (size_t k = (size_t)b_idx; k < vm->sp; ++k) {
                        if (vm->stack[k].type == BR_FRAME_CHOICE ||
                            vm->stack[k].type == BR_FRAME_BARRIER) {
                            vm->stack[k].type = BR_FRAME_NOP;
                        }
                    }
                    if (gid == BREGEX_PRIV_MARK_POS_LOOKAHEAD || gid == BREGEX_PRIV_MARK_POS_LOOKBEHIND) {
                        cur = origin_pos;
                    }
                    pc = s->next;
                    continue;
                }

                /* Negative lookahead / lookbehind reached ENDMARK => inner pattern matched => FAIL! */
                while ((ptrdiff_t)vm->sp > b_idx) {
                    br_frame_t uf = vm->stack[--vm->sp];
                    if (uf.type == BR_FRAME_UNDO_OPEN) {
                        vm->open_ptrs[uf.u.undo_open.gid] = uf.u.undo_open.old_open;
                    } else if (uf.type == BR_FRAME_UNDO_CAPTURE) {
                        vm->captures[uf.u.undo_cap.gid] = uf.u.undo_cap.old_sub;
                    } else if (uf.type == BR_FRAME_UNDO_REP) {
                        vm->reps[uf.u.undo_rep.rep_id] = uf.u.undo_rep.old_slot;
                    } else if (uf.type == BR_FRAME_UNDO_KEEP) {
                        match_start = uf.u.undo_keep.old_match_start;
                    }
                }
                /* Note: b_idx itself was popped (vm->sp == b_idx), so normal backtrack continues BEFORE lookaround */
                failed = true;
                break;
            }

            case BR_STATE_REP: {
                uint32_t rid = s->u.rep.rep_id;
                if (!br_push_undo_rep(vm, rid)) return false;

                if (s->u.rep.min == 0) {
                    if (s->u.rep.greedy) {
                        /* Greedy: try body first, fallback to exit_state */
                        if (!br_push_choice(vm, s->u.rep.exit_state, cur, false)) return false;
                        /* Reset inner captures for iteration 1 */
                        if (s->u.rep.group_min > 0) {
                            for (uint32_t g = s->u.rep.group_min; g <= s->u.rep.group_max; ++g) {
                                if (vm->captures[g].matched) {
                                    if (!br_push_undo_cap(vm, g)) return false;
                                    vm->captures[g].matched = false;
                                }
                            }
                        }
                        vm->reps[rid].count = 0;
                        vm->reps[rid].iter_start = cur;
                        pc = s->u.rep.body_start;
                        continue;
                    } else {
                        /* Lazy: try exit_state first, fallback to 1st iteration */
                        /* Push choice to enter body with count=0, iter_start=cur:
                         * Wait: if exit_state backtracks to body_start, vm->reps[rid] must have count=0, iter_start=cur!
                         * Set vm->reps[rid] = {0, cur} BEFORE pushing choice so backtracking restores {0, cur}! */
                        vm->reps[rid].count = 0;
                        vm->reps[rid].iter_start = cur;
                        if (!br_push_choice_ex(vm, s->u.rep.body_start, cur, false,
                                               s->u.rep.group_min, s->u.rep.group_max)) return false;
                        pc = s->u.rep.exit_state;
                        continue;
                    }
                } else {
                    /* Must execute at least min >= 1 iterations */
                    if (s->u.rep.group_min > 0) {
                        for (uint32_t g = s->u.rep.group_min; g <= s->u.rep.group_max; ++g) {
                            if (vm->captures[g].matched) {
                                if (!br_push_undo_cap(vm, g)) return false;
                                vm->captures[g].matched = false;
                            }
                        }
                    }
                    vm->reps[rid].count = 0;
                    vm->reps[rid].iter_start = cur;
                    pc = s->u.rep.body_start;
                    continue;
                }
            }

            case BR_STATE_REP_LOOP: {
                const bregex_state_t *rs = &re->states[s->u.rep_loop.rep_state];
                uint32_t rid = rs->u.rep.rep_id;
                if (!br_push_undo_rep(vm, rid)) return false;

                uint32_t new_count = vm->reps[rid].count + 1u;
                const char *prev_iter_start = vm->reps[rid].iter_start;

                if (new_count < rs->u.rep.min) {
                    /* Mandatory next iteration */
                    if (rs->u.rep.group_min > 0) {
                        for (uint32_t g = rs->u.rep.group_min; g <= rs->u.rep.group_max; ++g) {
                            if (vm->captures[g].matched) {
                                if (!br_push_undo_cap(vm, g)) return false;
                                vm->captures[g].matched = false;
                            }
                        }
                    }
                    vm->reps[rid].count = new_count;
                    vm->reps[rid].iter_start = cur;
                    pc = rs->u.rep.body_start;
                    continue;
                }

                /* new_count >= min: check max and zero-length progress guard */
                if (new_count >= rs->u.rep.max || cur == prev_iter_start) {
                    vm->reps[rid].count = new_count;
                    pc = rs->u.rep.exit_state;
                    continue;
                }

                /* Optional next iteration (min <= new_count < max and cur > prev_iter_start) */
                vm->reps[rid].count = new_count;
                vm->reps[rid].iter_start = cur;

                if (rs->u.rep.greedy) {
                    if (!br_push_choice(vm, rs->u.rep.exit_state, cur, false)) return false;
                    if (rs->u.rep.group_min > 0) {
                        for (uint32_t g = rs->u.rep.group_min; g <= rs->u.rep.group_max; ++g) {
                            if (vm->captures[g].matched) {
                                if (!br_push_undo_cap(vm, g)) return false;
                                vm->captures[g].matched = false;
                            }
                        }
                    }
                    pc = rs->u.rep.body_start;
                    continue;
                } else {
                    if (!br_push_choice_ex(vm, rs->u.rep.body_start, cur, false,
                                           rs->u.rep.group_min, rs->u.rep.group_max)) return false;
                    pc = rs->u.rep.exit_state;
                    continue;
                }
            }

            case BR_STATE_BACKREF:
            case BR_STATE_BACKREF_NAMED: {
                const bregex_sub_match_t *sub = NULL;
                if (s->type == BR_STATE_BACKREF) {
                    uint32_t gid = s->u.backref.group_id;
                    if (gid < vm->num_subs && vm->captures[gid].matched) {
                        sub = &vm->captures[gid];
                    }
                } else {
                    sub = br_find_matched_named(vm, s->u.backref_named.name_idx);
                }
                if (!sub || !sub->matched) {
                    failed = true;
                    break;
                }

                size_t blen = (size_t)(sub->second - sub->first);
                size_t avail = (size_t)(vm->last - cur);
                bool icase = (s->mods & BREGEX_PRIV_MOD_ICASE) != 0;

                if (avail < blen) {
                    if (vm->track_partial && blen > 0) {
                        bool prefix_ok = true;
                        for (size_t k = 0; k < avail; ++k) {
                            unsigned char a = (unsigned char)cur[k];
                            unsigned char b = (unsigned char)sub->first[k];
                            if (icase ? (br_ascii_tolower(a) != br_ascii_tolower(b)) : (a != b)) {
                                prefix_ok = false;
                                break;
                            }
                        }
                        if (prefix_ok) br_record_partial(vm, attempt_start, vm->last);
                    }
                    failed = true;
                    break;
                }

                if (blen > 0) {
                    if (!icase) {
                        if (memcmp(cur, sub->first, blen) != 0) {
                            failed = true;
                            break;
                        }
                    } else {
                        bool ok = true;
                        for (size_t k = 0; k < blen; ++k) {
                            if (br_ascii_tolower((unsigned char)cur[k]) !=
                                br_ascii_tolower((unsigned char)sub->first[k])) {
                                ok = false;
                                break;
                            }
                        }
                        if (!ok) {
                            failed = true;
                            break;
                        }
                    }
                }
                cur += blen;
                pc = s->next;
                continue;
            }

            case BR_STATE_COND_GROUP: {
                uint32_t gid = s->u.cond.group_id;
                bool matched = (gid < vm->num_subs && vm->captures[gid].matched);
                pc = matched ? s->next : s->u.cond.no_state;
                continue;
            }

            case BR_STATE_COND_NAMED: {
                const bregex_sub_match_t *sub = br_find_matched_named(vm, s->u.cond_named.name_idx);
                pc = (sub && sub->matched) ? s->next : s->u.cond_named.no_state;
                continue;
            }

            case BR_STATE_START_LINE: {
                if (!br_at_bol(vm, cur, s->mods)) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_END_LINE: {
                if (!br_at_eol(vm, cur, s->mods)) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_BUFFER_START: {
                bool at_buf_start = (cur == vm->base) &&
                                    !(vm->flags & BREGEX_MATCH_PREV_AVAIL) &&
                                    !(vm->flags & BREGEX_MATCH_NOT_BOL);
                if (!at_buf_start) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_BUFFER_END: {
                if (cur != vm->last || (vm->flags & BREGEX_MATCH_NOT_EOL)) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_SOFT_BUFFER_END: {
                if (vm->flags & BREGEX_MATCH_NOT_EOL) {
                    failed = true;
                    break;
                }
                bool ok = (cur == vm->last) || (cur + 1 == vm->last && *cur == '\n');
                if (!ok) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_WORD_BOUNDARY:
            case BR_STATE_WITHIN_WORD: {
                bool pw = false, cw = false;
                br_word_context(vm, cur, &pw, &cw);
                bool is_boundary = (pw != cw);
                if (s->type == BR_STATE_WORD_BOUNDARY ? !is_boundary : is_boundary) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_WORD_START: {
                bool pw = false, cw = false;
                br_word_context(vm, cur, &pw, &cw);
                if (!(!pw && cw)) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_WORD_END: {
                bool pw = false, cw = false;
                br_word_context(vm, cur, &pw, &cw);
                if (!(pw && !cw)) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_RESTART_CONTINUE: {
                /* \G matches only at search_first (the start of the current search call) */
                if (cur != vm->search_first) {
                    failed = true;
                    break;
                }
                pc = s->next;
                continue;
            }

            case BR_STATE_KEEP: {
                /* \K resets $0 match_start to current cursor position */
                br_frame_t kf;
                kf.type = BR_FRAME_UNDO_KEEP;
                kf.u.undo_keep.old_match_start = match_start;
                if (!br_vm_push(vm, kf)) return false;
                match_start = cur;
                pc = s->next;
                continue;
            }

            case BR_STATE_BACKSTEP: {
                uint32_t count = s->u.backstep.count;
                if ((size_t)(cur - vm->base) < (size_t)count) {
                    failed = true;
                    break;
                }
                cur -= count;
                pc = s->next;
                continue;
            }

            case BR_STATE_VERB: {
                switch (s->u.verb.verb) {
                    case BR_VERB_FAIL:
                        failed = true;
                        break;
                    case BR_VERB_ACCEPT:
                        if (vm->require_full && cur != vm->last) {
                            failed = true;
                            break;
                        }
                        if ((vm->flags & BREGEX_MATCH_NOT_NULL) && cur == match_start) {
                            failed = true;
                            break;
                        }
                        vm->captures[0].first = match_start;
                        vm->captures[0].second = cur;
                        vm->captures[0].matched = true;
                        return true;
                    case BR_VERB_PRUNE:
                        for (size_t k = 0; k < vm->sp; ++k) {
                            if (vm->stack[k].type == BR_FRAME_CHOICE) {
                                vm->stack[k].type = BR_FRAME_NOP;
                            }
                        }
                        pc = s->next;
                        continue;
                    case BR_VERB_SKIP:
                        for (size_t k = 0; k < vm->sp; ++k) {
                            if (vm->stack[k].type == BR_FRAME_CHOICE) {
                                vm->stack[k].type = BR_FRAME_NOP;
                            }
                        }
                        vm->verb_skip_to = cur;
                        pc = s->next;
                        continue;
                    case BR_VERB_COMMIT:
                        for (size_t k = 0; k < vm->sp; ++k) {
                            if (vm->stack[k].type == BR_FRAME_CHOICE) {
                                vm->stack[k].type = BR_FRAME_NOP;
                            }
                        }
                        vm->verb_commit_abort = true;
                        pc = s->next;
                        continue;
                    case BR_VERB_THEN:
                        for (ptrdiff_t k = (ptrdiff_t)vm->sp - 1; k >= 0; --k) {
                            if (vm->stack[k].type == BR_FRAME_CHOICE) {
                                if (vm->stack[k].u.choice.is_alt) break;
                                vm->stack[k].type = BR_FRAME_NOP;
                            }
                        }
                        pc = s->next;
                        continue;
                }
                break;
            }
        }

        if (failed) {
            if (!br_vm_backtrack(vm, &pc, &cur, &match_start)) {
                if (want_longest && vm->has_best) {
                    memcpy(vm->captures, vm->best_captures, vm->num_subs * sizeof(bregex_sub_match_t));
                    return true;
                }
                return false;
            }
        }
    }
}

/* -------------------------------------------------------------------------
 * Core Execution Entry Point
 * ------------------------------------------------------------------------- */
BREGEX_INTERNAL bool bregex_results_prepare(
    bregex_match_results_t *m,
    size_t                  num_subs,
    const char             *base)
{
    if (!m) return true;
    if (num_subs > m->capacity) {
        bregex_sub_match_t *ns = (bregex_sub_match_t *)realloc(
            m->subs, num_subs * sizeof(bregex_sub_match_t));
        if (!ns) {
            m->last_error = BREGEX_ERR_SPACE;
            return false;
        }
        m->subs = ns;
        m->capacity = num_subs;
    }
    m->size = 0;
    m->base = base;
    m->ready = false;
    m->is_partial = false;
    m->last_error = BREGEX_OK;
    return true;
}

BREGEX_INTERNAL bool bregex_exec_internal(
    const bregex_t         *re,
    const char             *base,
    const char             *search_first,
    const char             *search_last,
    bool                    require_full_match,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    if (!re || !base || !search_first || !search_last || search_first > search_last || base > search_first) {
        if (out_results) out_results->last_error = BREGEX_ERR_BAD_PATTERN;
        return false;
    }

    size_t num_subs = 1u + re->mark_count;
    if (out_results && !bregex_results_prepare(out_results, num_subs, base)) {
        return false;
    }

    br_vm_t vm;
    memset(&vm, 0, sizeof(vm));
    vm.re = re;
    vm.base = base;
    vm.search_first = search_first;
    vm.last = search_last;
    vm.flags = flags;
    vm.require_full = require_full_match;
    vm.num_subs = num_subs;
    vm.track_partial = (flags & BREGEX_MATCH_PARTIAL) != 0;

    size_t input_len = (size_t)(search_last - search_first);
    if (re->max_states > 0) {
        vm.max_steps = re->max_states;
    } else {
        size_t est = BREGEX_PRIV_DEFAULT_BASE_OPS + input_len * 64u;
        if (input_len < 4096u) {
            est += input_len * input_len * 4u;
        } else {
            est = BREGEX_PRIV_DEFAULT_MAX_OPS;
        }
        if (est > BREGEX_PRIV_DEFAULT_MAX_OPS) est = BREGEX_PRIV_DEFAULT_MAX_OPS;
        vm.max_steps = est;
    }

    vm.captures = (bregex_sub_match_t *)calloc(num_subs, sizeof(bregex_sub_match_t));
    vm.open_ptrs = (const char **)calloc(num_subs, sizeof(const char *));
    if (re->is_posix) {
        vm.best_captures = (bregex_sub_match_t *)calloc(num_subs, sizeof(bregex_sub_match_t));
    }
    if (re->num_reps > 0) {
        vm.reps = (br_rep_slot_t *)calloc(re->num_reps, sizeof(br_rep_slot_t));
    }

    if (!vm.captures || !vm.open_ptrs ||
        (re->is_posix && !vm.best_captures) ||
        (re->num_reps > 0 && !vm.reps)) {
        free(vm.captures);
        free(vm.open_ptrs);
        free(vm.best_captures);
        free(vm.reps);
        if (out_results) out_results->last_error = BREGEX_ERR_SPACE;
        return false;
    }

    bool matched = false;
    bool only_at_start = require_full_match || ((flags & BREGEX_MATCH_CONTINUOUS) != 0);
    if (re->anchored_start) {
        /* Pattern begins with \A or single-line ^: can only match at base (when !prev_avail) */
        if (search_first > base || (flags & BREGEX_MATCH_PREV_AVAIL) || (flags & BREGEX_MATCH_NOT_BOL)) {
            only_at_start = true; /* Will fail cleanly at search_first */
        } else {
            only_at_start = true;
        }
    }

    const char *pos = search_first;
    while (pos <= search_last) {
        /* Fast startmap skip when not tracking partial matches */
        if (!only_at_start && re->has_startmap && !vm.track_partial) {
            while (pos < search_last && !br_test_bit(re->startmap, (unsigned char)*pos)) {
                pos++;
            }
            if (pos == search_last && !re->can_be_null) {
                break;
            }
        }

        vm.verb_commit_abort = false;
        vm.verb_skip_to = NULL;

        if (br_vm_run_at(&vm, pos)) {
            matched = true;
            break;
        }

        if (vm.runtime_err != BREGEX_OK) {
            break;
        }
        if (only_at_start || vm.verb_commit_abort) {
            break;
        }
        if (vm.verb_skip_to != NULL && vm.verb_skip_to > pos) {
            pos = vm.verb_skip_to;
            continue;
        }
        if (pos == search_last) {
            break;
        }
        pos++;
    }

    if (vm.runtime_err != BREGEX_OK) {
        if (out_results) out_results->last_error = vm.runtime_err;
        matched = false;
    } else if (matched) {
        if (out_results) {
            memcpy(out_results->subs, vm.captures, num_subs * sizeof(bregex_sub_match_t));
            out_results->size = num_subs;
            out_results->prefix.first = search_first;
            out_results->prefix.second = vm.captures[0].first;
            out_results->prefix.matched = (out_results->prefix.first != out_results->prefix.second);
            out_results->suffix.first = vm.captures[0].second;
            out_results->suffix.second = search_last;
            out_results->suffix.matched = (out_results->suffix.first != out_results->suffix.second);
            out_results->ready = true;
            out_results->is_partial = false;
        }
    } else if (vm.track_partial && vm.found_partial) {
        /* Boost.Regex partial match contract: returns true, subs[0].matched == false,
         * subs[0] = [partial_start, search_last), is_partial == true. */
        matched = true;
        if (out_results) {
            for (size_t i = 0; i < num_subs; ++i) {
                out_results->subs[i].first = search_last;
                out_results->subs[i].second = search_last;
                out_results->subs[i].matched = false;
            }
            out_results->subs[0].first = vm.partial_start;
            out_results->subs[0].second = search_last;
            out_results->subs[0].matched = false;
            out_results->size = num_subs;
            out_results->prefix.first = search_first;
            out_results->prefix.second = vm.partial_start;
            out_results->prefix.matched = (search_first != vm.partial_start);
            out_results->suffix.first = search_last;
            out_results->suffix.second = search_last;
            out_results->suffix.matched = false;
            out_results->ready = true;
            out_results->is_partial = true;
        }
    } else {
        if (out_results) {
            out_results->size = 0;
            out_results->ready = true;
            out_results->is_partial = false;
        }
    }

    free(vm.stack);
    free(vm.captures);
    free(vm.open_ptrs);
    free(vm.best_captures);
    free(vm.reps);
    return matched;
}

/* -------------------------------------------------------------------------
 * Public Match & Search Functions
 * ------------------------------------------------------------------------- */
BREGEX_API bool bregex_match_n(
    const bregex_t         *re,
    const char             *str,
    size_t                  len,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    if (!str) return false;
    return bregex_exec_internal(re, str, str, str + len, true, out_results, flags);
}

BREGEX_API bool bregex_match(
    const bregex_t         *re,
    const char             *str,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    if (!str) return false;
    return bregex_match_n(re, str, strlen(str), out_results, flags);
}

BREGEX_API bool bregex_search_range(
    const bregex_t         *re,
    const char             *base,
    const char             *first,
    const char             *last,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    return bregex_exec_internal(re, base, first, last, false, out_results, flags);
}

BREGEX_API bool bregex_search_n(
    const bregex_t         *re,
    const char             *str,
    size_t                  len,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    if (!str) return false;
    return bregex_exec_internal(re, str, str, str + len, false, out_results, flags);
}

BREGEX_API bool bregex_search(
    const bregex_t         *re,
    const char             *str,
    bregex_match_results_t *out_results,
    bregex_match_flag_t     flags)
{
    if (!str) return false;
    return bregex_search_n(re, str, strlen(str), out_results, flags);
}
