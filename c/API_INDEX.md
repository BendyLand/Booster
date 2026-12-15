# Booster C11 API Index & Agent Cheat-Sheet (40 Modules)

Compact reference for using any of the 40 pure ISO C11 Boost ports under `c/` or via the flat `c/dist/include/` distribution.

## 1. Inclusion & Linkage Patterns

### Pattern A: Flat `c/dist/include/booster.h` Umbrella Header
```c
#define BOOSTER_ENABLE_CONTAINER
#define BOOSTER_ENABLE_UNORDERED
#define BOOSTER_ENABLE_JSON
#define BOOSTER_ENABLE_CHARCONV
#define BOOSTER_HEADER_ONLY      /* Or #define BOOSTER_IMPLEMENTATION in one .c TU */
#include "booster.h"             /* Compile with: -Ic/dist/include */
```
*(Use `#define BOOSTER_ENABLE_ALL` to enable all 40 libraries at once.)*

### Pattern B: Standalone Individual Single Headers (`c/dist/include/<pfx>.h` or `c/<mod>/single_header/<pfx>.h`)
- **Single-TU static linkage**: `#define <PFX>_HEADER_ONLY` before `#include "<pfx>.h"`.
- **Multi-TU `stb`-style**: `#define <PFX>_IMPLEMENTATION` in **one** `.c` file before `#include "<pfx>.h"`; plain `#include "<pfx>.h"` everywhere else.
- **Shared library**: `#include "<pfx>.h"` (`-Ic/<mod>/include`) and link `-Lc/<mod>/build -l<pfx>`.

### Pattern C: Zero-Dependency Cross-Module PMR Arena (`booster_alloc_t`)
24 modules share the identical guarded `booster_alloc_t` callback ABI (`alloc_fn(bytes, align, ctx)`, `free_fn(ptr, bytes, align, ctx)`, `ctx`) with zero sibling `#include` dependencies. Pass `NULL` to any `booster_alloc_t *` parameter for default `malloc`/`free`, or plug `bcont`'s stack/arena allocators directly into sibling modules:
```c
unsigned char buf[65536];
bcont_monotonic_t arena;
bcont_monotonic_init(&arena, buf, sizeof(buf), bcont_default_alloc());
booster_alloc_t *pmr = bcont_monotonic_alloc(&arena); /* Plug into bjson, bunord, bgraph, bmp, etc. */
```

---

## 2. Master Module Matrix (40 Libraries)

| Module | Prefix | Header | Umbrella Flag | Impl / Header-Only Macro | PMR Alloc | Sys Link Flags |
|---|---|---|---|---|---|---|
| `algorithm` | `balgo` | `balgo.h` | `BOOSTER_ENABLE_ALGORITHM` | `BALGO_IMPLEMENTATION` / `_HEADER_ONLY` | No | *(none)* |
| `asio` | `basio` | `basio.h` | `BOOSTER_ENABLE_ASIO` | `BASIO_IMPLEMENTATION` / `_HEADER_ONLY` | `basio_alloc_t` | `-pthread` |
| `beast` | `bbeast` | `bbeast.h` | `BOOSTER_ENABLE_BEAST` | `BBEAST_IMPLEMENTATION` / `_HEADER_ONLY` | `bbeast_alloc_t` | *(none)* |
| `bloom` | `bbloom` | `bbloom.h` | `BOOSTER_ENABLE_BLOOM` | `BBLOOM_IMPLEMENTATION` / `_HEADER_ONLY` | `bbloom_alloc_t` | `-lm` |
| `charconv` | `bcharconv` | `bcharconv.h` | `BOOSTER_ENABLE_CHARCONV` | `BCHARCONV_IMPLEMENTATION` / `_HEADER_ONLY` | No | `-lm` |
| `circular_buffer` | `bcbuf` | `bcbuf.h` | `BOOSTER_ENABLE_CIRCULAR_BUFFER` | `BCBUF_IMPLEMENTATION` / `_HEADER_ONLY` | `bcbuf_alloc_t` | *(none)* |
| `container` | `bcont` | `bcont.h` | `BOOSTER_ENABLE_CONTAINER` | `BCONT_IMPLEMENTATION` / `_HEADER_ONLY` | `bcont_alloc_t` | *(none)* |
| `context` | `bctx` | `bctx.h` | `BOOSTER_ENABLE_CONTEXT` | `BCTX_IMPLEMENTATION` / `_HEADER_ONLY` | `bctx_alloc_t` | *(none)* |
| `crc` | `bcrc` | `bcrc.h` | `BOOSTER_ENABLE_CRC` | `BCRC_IMPLEMENTATION` / `_HEADER_ONLY` | No | *(none)* |
| `date_time` | `bdt` | `bdt.h` | `BOOSTER_ENABLE_DATE_TIME` | `BDT_IMPLEMENTATION` / `_HEADER_ONLY` | No | *(none)* |
| `dll` | `bdll` | `bdll.h` | `BOOSTER_ENABLE_DLL` | `BDLL_IMPLEMENTATION` / `_HEADER_ONLY` | No | `-ldl` |
| `dynamic_bitset` | `bdbitset` | `bdbitset.h` | `BOOSTER_ENABLE_DYNAMIC_BITSET` | `BDBITSET_IMPLEMENTATION` / `_HEADER_ONLY` | `bdbitset_alloc_t` | `-lm` |
| `endian` | `bendian` | `bendian.h` | `BOOSTER_ENABLE_ENDIAN` | `BENDIAN_IMPLEMENTATION` / `_HEADER_ONLY` | No | *(none)* |
| `fiber` | `bfiber` | `bfiber.h` | `BOOSTER_ENABLE_FIBER` | `BFIBER_IMPLEMENTATION` / `_HEADER_ONLY` | `bfiber_alloc_t` | *(none)* |
| `filesystem` | `bfs` | `bfs.h` | `BOOSTER_ENABLE_FILESYSTEM` | `BFS_IMPLEMENTATION` / `_HEADER_ONLY` | No | *(none)* |
| `geometry` | `bgeom` | `bgeom.h` | `BOOSTER_ENABLE_GEOMETRY` | `BGEOM_IMPLEMENTATION` / `_HEADER_ONLY` | `bgeom_alloc_t` | `-lm` |
| `graph` | `bgraph` | `bgraph.h` | `BOOSTER_ENABLE_GRAPH` | `BGRAPH_IMPLEMENTATION` / `_HEADER_ONLY` | `bgraph_alloc_t` | `-lm` |
| `hash2` | `bhash2` | `bhash2.h` | `BOOSTER_ENABLE_HASH2` | `BHASH2_IMPLEMENTATION` / `_HEADER_ONLY` | No | *(none)* |
| `heap` | `bheap` | `bheap.h` | `BOOSTER_ENABLE_HEAP` | `BHEAP_IMPLEMENTATION` / `_HEADER_ONLY` | `bheap_alloc_t` | *(none)* |
| `icl` | `bicl` | `bicl.h` | `BOOSTER_ENABLE_ICL` | `BICL_IMPLEMENTATION` / `_HEADER_ONLY` | `bicl_alloc_t` | *(none)* |
| `int128` | `bi128` | `bi128.h` | `BOOSTER_ENABLE_INT128` | `BI128_IMPLEMENTATION` / `_HEADER_ONLY` | No | `-lm` |
| `interprocess` | `bipc` | `bipc.h` | `BOOSTER_ENABLE_INTERPROCESS` | `BIPC_IMPLEMENTATION` / `_HEADER_ONLY` | No | `-pthread -lrt` |
| `intrusive` | `bintr` | `bintr.h` | `BOOSTER_ENABLE_INTRUSIVE` | `BINTR_IMPLEMENTATION` / `_HEADER_ONLY` | `bintr_alloc_t` | *(none)* |
| `json` | `bjson` | `bjson.h` | `BOOSTER_ENABLE_JSON` | `BJSON_IMPLEMENTATION` / `_HEADER_ONLY` | `bjson_alloc_t` | `-lm` |
| `lockfree` | `blf` | `blf.h` | `BOOSTER_ENABLE_LOCKFREE` | `BLF_IMPLEMENTATION` / `_HEADER_ONLY` | `blf_alloc_t` | `-pthread` |
| `log` | `blog` | `blog.h` | `BOOSTER_ENABLE_LOG` | `BLOG_IMPLEMENTATION` / `_HEADER_ONLY` | `blog_alloc_t` | `-pthread` |
| `mqtt5` | `bmqtt5` | `bmqtt5.h` | `BOOSTER_ENABLE_MQTT5` | `BMQTT5_IMPLEMENTATION` / `_HEADER_ONLY` | `bmqtt5_alloc_t` | *(none)* |
| `multiprecision` | `bmp` | `bmp.h` | `BOOSTER_ENABLE_MULTIPRECISION` | `BMP_IMPLEMENTATION` / `_HEADER_ONLY` | `bmp_alloc_t` | `-lm` |
| `process` | `bproc` | `bproc.h` | `BOOSTER_ENABLE_PROCESS` | `BPROC_IMPLEMENTATION` / `_HEADER_ONLY` | No | *(none)* |
| `program_options` | `bpo` | `bpo.h` | `BOOSTER_ENABLE_PROGRAM_OPTIONS` | `BPO_IMPLEMENTATION` / `_HEADER_ONLY` | `bpo_alloc_t` | *(none)* |
| `qvm` | `bqvm` | `bqvm.h` | `BOOSTER_ENABLE_QVM` | `BQVM_IMPLEMENTATION` / `_HEADER_ONLY` | No | `-lm` |
| `random` | `brand` | `brand.h` | `BOOSTER_ENABLE_RANDOM` | `BRAND_IMPLEMENTATION` / `_HEADER_ONLY` | No | `-lm` |
| `redis` | `bredis` | `bredis.h` | `BOOSTER_ENABLE_REDIS` | `BREDIS_IMPLEMENTATION` / `_HEADER_ONLY` | `bredis_alloc_t` | *(none)* |
| `regex` | `bregex` | `bregex.h` | `BOOSTER_ENABLE_REGEX` | `BREGEX_IMPLEMENTATION` / `_HEADER_ONLY` | No | *(none)* |
| `sort` | `bsort` | `bsort.h` | `BOOSTER_ENABLE_SORT` | `BSORT_IMPLEMENTATION` / `_HEADER_ONLY` | `bsort_alloc_t` | `-pthread` |
| `stacktrace` | `bstack` | `bstack.h` | `BOOSTER_ENABLE_STACKTRACE` | `BSTACK_IMPLEMENTATION` / `_HEADER_ONLY` | No | `-ldl -rdynamic` |
| `test` | `btest` | `btest.h` | `BOOSTER_ENABLE_TEST` | `BTEST_IMPLEMENTATION` / `_HEADER_ONLY` | `btest_alloc_t` | `-lm` |
| `unordered` | `bunord` | `bunord.h` | `BOOSTER_ENABLE_UNORDERED` | `BUNORD_IMPLEMENTATION` / `_HEADER_ONLY` | `bunord_alloc_t` | `-pthread` |
| `url` | `burl` | `burl.h` | `BOOSTER_ENABLE_URL` | `BURL_IMPLEMENTATION` / `_HEADER_ONLY` | `burl_alloc_t` | *(none)* |
| `uuid` | `buuid` | `buuid.h` | `BOOSTER_ENABLE_UUID` | `BUUID_IMPLEMENTATION` / `_HEADER_ONLY` | No | *(none)* |

---

## 3. Per-Module Types & Entry-Point Functions

### Containers, Bitsets, Heaps & Intervals
- **`container` (`bcont.h`)**: `bcont_monotonic_t`, `bcont_pool_t`, `bcont_vec_t`, `bcont_small_vec_t`, `bcont_static_vec_t`, `bcont_devector_t`, `bcont_stable_vec_t`, `bcont_string_t`, `bcont_deque_t`, `bcont_list_t`, `bcont_slist_t`, `bcont_flat_map_t`, `bcont_tree_map_t`.
  - *Entry points*: `bcont_monotonic_init`, `bcont_monotonic_alloc`, `bcont_pool_init`, `bcont_vec_init`, `bcont_vec_push_back`, `bcont_string_from`, `bcont_flat_map_insert`, `bcont_tree_map_insert`.
- **`unordered` (`bunord.h`)**: `bunord_flat_map_t`, `bunord_node_map_t`, `bunord_cflat_map_t`.
  - *Entry points*: `bunord_flat_map_init`, `bunord_flat_map_insert_or_assign`, `bunord_flat_map_get`, `bunord_node_map_init`, `bunord_cflat_map_init`, `bunord_cflat_map_visit`, `bunord_hash_bytes`, `bunord_hash_combine`.
- **`intrusive` (`bintr.h`)**: `bintr_list_t` (`bintr_list_hook_t`), `bintr_slist_t`, `bintr_rbtree_t` (`bintr_rb_hook_t`), `bintr_avltree_t`, `bintr_hashtable_t`.
  - *Entry points*: `bintr_list_init`, `bintr_list_push_back`, `bintr_rbtree_init`, `bintr_rbtree_insert_unique`, `bintr_rbtree_find`, `bintr_avltree_insert_unique`, `bintr_hashtable_init`, `bintr_hashtable_insert_unique`.
- **`circular_buffer` (`bcbuf.h`)**: `bcbuf_ring_t` (typed overwriting ring), `bcbuf_vring_t` (double-`mmap` virtual mirrored byte ring).
  - *Entry points*: `bcbuf_ring_init`, `bcbuf_ring_push_back`, `bcbuf_ring_pop_front`, `bcbuf_ring_linearize`, `bcbuf_ring_rotate`, `bcbuf_vring_init`, `bcbuf_vring_write_ptr`, `bcbuf_vring_commit_write`, `bcbuf_vring_read_ptr`, `bcbuf_vring_consume_read`.
- **`heap` (`bheap.h`)**: `bheap_pairing_t` (`bheap_pair_handle_t`), `bheap_dary_t` (`bheap_dary_handle_t`).
  - *Entry points*: `bheap_pairing_init`, `bheap_pairing_push`, `bheap_pairing_pop`, `bheap_pairing_decrease_key`, `bheap_pairing_update`, `bheap_pairing_merge`, `bheap_dary_init`, `bheap_dary_push`, `bheap_dary_update`, `bheap_dary_erase`.
- **`dynamic_bitset` (`bdbitset.h`)**: `bdbitset_t`.
  - *Entry points*: `bdbitset_init`, `bdbitset_init_from_u64`, `bdbitset_init_from_string`, `bdbitset_resize`, `bdbitset_set`, `bdbitset_test`, `bdbitset_count`, `bdbitset_and_assign`, `bdbitset_shift_left_assign`, `bdbitset_find_first`, `bdbitset_find_next`.
- **`bloom` (`bbloom.h`)**: `bbloom_filter_t`.
  - *Entry points*: `bbloom_init_fpr`, `bbloom_init_blocks`, `bbloom_insert`, `bbloom_may_contain`, `bbloom_insert_batch`, `bbloom_merge_union`, `bbloom_intersect`, `bbloom_estimated_count`, `bbloom_serialize`, `bbloom_deserialize`.
- **`icl` (`bicl.h`)**: `bicl_interval_t`, `bicl_interval_set_t`, `bicl_separate_interval_set_t`, `bicl_split_interval_set_t`, `bicl_interval_map_t`.
  - *Entry points*: `bicl_ival_right_open`, `bicl_ival_closed`, `bicl_iset_init`, `bicl_iset_add`, `bicl_iset_subtract`, `bicl_iset_find_overlapping`, `bicl_sep_set_add`, `bicl_split_set_add`, `bicl_imap_init`, `bicl_imap_add`, `bicl_imap_query_point`.
- **`graph` (`bgraph.h`)**: `bgraph_adj_t`, `bgraph_csr_t`, `bgraph_view_t`.
  - *Entry points*: `bgraph_adj_init`, `bgraph_adj_add_edge`, `bgraph_csr_from_adj`, `bgraph_bfs`, `bgraph_dfs`, `bgraph_toposort`, `bgraph_tarjan_scc`, `bgraph_dijkstra`, `bgraph_bellman_ford`, `bgraph_astar`, `bgraph_kruskal_mst`, `bgraph_prim_mst`.

### Concurrency, Coroutines, OS & IPC
- **`lockfree` (`blf.h`)**: `blf_spsc_t`, `blf_mpmc_t`, `blf_stack_t`, `blf_p2ring_t`, `blf_cbuf_t`.
  - *Entry points*: `blf_spsc_init`, `blf_spsc_push`, `blf_spsc_pop`, `blf_mpmc_init`, `blf_mpmc_push`, `blf_mpmc_pop`, `blf_stack_init`, `blf_stack_push`, `blf_stack_pop`.
- **`context` (`bctx.h`)**: `bctx_t`, `bctx_transfer_t`, `bctx_stack_t`, `bctx_fiber_t`, `bctx_coro_t`.
  - *Entry points*: `bctx_make`, `bctx_jump`, `bctx_ontop`, `bctx_stack_alloc`, `bctx_fiber_init`, `bctx_fiber_resume`, `bctx_coro_create`, `bctx_coro_resume`, `bctx_coro_yield`.
- **`fiber` (`bfiber.h`)**: `bfiber_sched_t`, `bfiber_mutex_t`, `bfiber_cond_t`, `bfiber_barrier_t`, `bfiber_channel_t`.
  - *Entry points*: `bfiber_sched_init`, `bfiber_spawn`, `bfiber_run`, `bfiber_yield`, `bfiber_sleep_ms`, `bfiber_join`, `bfiber_mutex_lock`, `bfiber_cond_wait`, `bfiber_channel_push`, `bfiber_channel_pop`.
- **`asio` (`basio.h`)**: `basio_ctx_t`, `basio_timer_t`, `basio_socket_t`, `basio_acceptor_t`, `basio_udp_t`, `basio_signal_set_t`, `basio_thread_pool_t`, `basio_channel_t`.
  - *Entry points*: `basio_ctx_create`, `basio_ctx_post`, `basio_ctx_run`, `basio_timer_expires_after`, `basio_timer_async_wait`, `basio_acceptor_async_accept`, `basio_async_read_exact`, `basio_async_write_all`, `basio_pool_create`, `basio_channel_create`.
- **`filesystem` (`bfs.h`)**: `bfs_path_t`, `bfs_file_status_t`, `bfs_dir_iter_t`, `bfs_rec_dir_iter_t`.
  - *Entry points*: `bfs_path_from`, `bfs_path_append`, `bfs_path_lexically_normal`, `bfs_path_lexically_relative`, `bfs_exists`, `bfs_weakly_canonical`, `bfs_create_directories`, `bfs_copy`, `bfs_remove_all`, `bfs_rec_dir_iter_open`.
- **`process` (`bproc.h`)**: `bproc_child_t`, `bproc_config_t`, `bproc_pipe_t`, `bproc_env_t`, `bproc_group_t`.
  - *Entry points*: `bproc_search_path`, `bproc_config_init`, `bproc_launch`, `bproc_wait`, `bproc_wait_for`, `bproc_terminate`, `bproc_spawn`, `bproc_capture`, `bproc_pipeline`.
- **`interprocess` (`bipc.h`)**: `bipc_shm_t`, `bipc_mapped_region_t`, `bipc_offset_ptr_t`, `bipc_mutex_t`, `bipc_named_mutex_t`, `bipc_managed_segment_t`, `bipc_mq_t`.
  - *Entry points*: `bipc_shm_open`, `bipc_mapped_region_from_shm`, `bipc_managed_shm_open`, `bipc_managed_find_or_construct`, `bipc_mq_open`, `bipc_mq_send`, `bipc_mq_receive`.
- **`dll` (`bdll.h`)**: `bdll_shared_lib_t`, `bdll_alias_desc_t`, `BDLL_EXPORT_ALIAS`, `BDLL_LOAD_FN`.
  - *Entry points*: `bdll_init`, `bdll_load`, `bdll_load_self`, `bdll_unload`, `bdll_get_symbol`, `bdll_get_function`, `bdll_get_aliased_function`, `bdll_program_location`, `bdll_symbol_location`, `bdll_this_line_location`.
- **`stacktrace` (`bstack.h`)**: `bstack_trace_t`, `bstack_frame_info_t`.
  - *Entry points*: `bstack_capture`, `bstack_resolve_frame`, `bstack_to_string`, `bstack_safe_dump_to_fd`, `bstack_safe_dump_to_file`, `bstack_read_safe_dump`.
- **`log` (`blog.h`)**: `blog_logger_t`, `blog_record_t`, `blog_attr_t`, `blog_sink_t`, `blog_mem_sink_t`.
  - *Entry points*: `blog_logger_create`, `blog_logger_enable_async`, `blog_logger_flush`, `blog_emitf`, `blog_emitf_attrs`, `blog_tls_push_attr`, `blog_tls_push_scope`, `blog_tls_ring_enable`, `blog_tls_ring_flush`, `blog_sink_add_console`, `blog_sink_add_rotating_file`, `blog_sink_add_mem`.
- **`test` (`btest.h`)**: `btest_runner_t`, `btest_ctx_t`, `btest_gen_t`, `btest_prop_config_t`, `btest_bench_result_t`.
  - *Entry points*: `btest_runner_init`, `btest_add_case`, `btest_add_case_with_fixture`, `btest_add_data_case`, `btest_run`, `btest_run_cli`, `btest_diff_strings`, `btest_diff_bytes`, `btest_prop_run`, `btest_bench_run`, `btest_report_junit_xml`, `btest_report_json`.

### Wire Protocols, Text, Serialization & CLI
- **`beast` (`bbeast.h`)**: `bbeast_http_msg_t`, `bbeast_http_parser_t`, `bbeast_ws_decoder_t`.
  - *Entry points*: `bbeast_http_parser_init`, `bbeast_http_parser_consume`, `bbeast_http_serialize`, `bbeast_ws_accept_key`, `bbeast_ws_encode_frame`, `bbeast_ws_decode`.
- **`url` (`burl.h`)**: `burl_view_t`, `burl_params_iter_t`, `burl_segments_iter_t`.
  - *Entry points*: `burl_parse_uri`, `burl_parse_uri_reference`, `burl_params_iter_init`, `burl_params_iter_next`, `burl_pct_encode`, `burl_pct_decode`, `burl_resolve`, `burl_normalize`.
- **`redis` (`bredis.h`)**: `bredis_parser_t`, `bredis_node_t`, `bredis_request_t`, `bredis_conn_state_t`.
  - *Entry points*: `bredis_parser_init`, `bredis_parser_feed`, `bredis_node_free`, `bredis_req_init`, `bredis_req_hello3`, `bredis_req_push_strs`, `bredis_conn_init`, `bredis_conn_enqueue_request`, `bredis_conn_rx_feed`.
- **`mqtt5` (`bmqtt5.h`)**: `bmqtt5_props_t`, `bmqtt5_connect_pkt_t`, `bmqtt5_publish_pkt_t`, `bmqtt5_frame_view_t`, `bmqtt5_pid_pool_t`, `bmqtt5_alias_table_t`.
  - *Entry points*: `bmqtt5_varint_encode`, `bmqtt5_varint_decode`, `bmqtt5_encode_connect`, `bmqtt5_decode_connect`, `bmqtt5_encode_publish`, `bmqtt5_decode_publish`, `bmqtt5_frame_next`, `bmqtt5_topic_matches`.
- **`json` (`bjson.h`)**: `bjson_arena_t`, `bjson_value_t`, `bjson_stream_parser_t`, `bjson_serializer_t`.
  - *Entry points*: `bjson_parse`, `bjson_parse_n`, `bjson_stream_parser_init`, `bjson_stream_parser_write`, `bjson_obj_get`, `bjson_arr_push_new`, `bjson_serialize`, `bjson_find_pointer`.
- **`charconv` (`bcharconv.h`)**: `bcharconv_to_chars_result_t`, `bcharconv_from_chars_result_t`, `BCHARCONV_TO_CHARS_INT`, `BCHARCONV_FROM_CHARS_INT`.
  - *Entry points*: `bcharconv_to_chars_i64`, `bcharconv_to_chars_u64`, `bcharconv_from_chars_i64`, `bcharconv_from_chars_u64`, `bcharconv_to_chars_f64`, `bcharconv_from_chars_f64`, `bcharconv_to_chars_f32`, `bcharconv_from_chars_f32`.
- **`regex` (`bregex.h`)**: `bregex_t`, `bregex_match_results_t`, `bregex_iterator_t`, `bregex_posix_regex_t`.
  - *Entry points*: `bregex_compile`, `bregex_free`, `bregex_match`, `bregex_search`, `bregex_replace`, `bregex_iter_init`, `bregex_iter_next`, `bregex_regcomp`, `bregex_regexec`.
- **`program_options` (`bpo.h`)**: `bpo_desc_t`, `bpo_pos_t`, `bpo_vm_t`.
  - *Entry points*: `bpo_desc_init`, `bpo_desc_add_specs`, `bpo_desc_format_help`, `bpo_vm_init`, `bpo_parse_cmdline`, `bpo_parse_config_file`, `bpo_parse_env`, `bpo_notify`, `bpo_vm_get_str`, `bpo_vm_get_i64`.
- **`algorithm` (`balgo.h`)**: `balgo_bm_t`, `balgo_bmh_t`, `balgo_kmp_t`, `balgo_sv_t`.
  - *Entry points*: `balgo_bm_create`, `balgo_bm_search`, `balgo_kmp_search`, `balgo_all_of`, `balgo_is_sorted`, `balgo_clamp_i64`, `balgo_hex`, `balgo_unhex`, `balgo_str_trim`, `balgo_str_split_any_of`, `balgo_str_replace_all_copy`.
- **`sort` (`bsort.h`)**: `bsort_str_view_t`, `bsort_err_t`.
  - *Entry points*: `bsort_pdqsort`, `bsort_pdqsort_i64`, `bsort_pdqsort_f64`, `bsort_spreadsort_i64`, `bsort_spreadsort_u64`, `bsort_spreadsort_f64`, `bsort_spreadsort_cstr`, `bsort_spreadsort_by_u64`, `bsort_spinsort`, `bsort_block_indirect_sort`, `bsort_parallel_stable_sort`.

### Hashing, Checksums, Crypto, Time, Random, Endian, UUID & Math
- **`hash2` (`bhash2.h`)**: `bhash2_hasher_t`, `bhash2_fnv1a64_t`, `bhash2_xxh64_t`, `bhash2_siphash_t`, `bhash2_sha256_t`, `bhash2_sha512_t`, `bhash2_hmac_sha256_t`, `bhash2_hmac_sha512_t`.
  - *Entry points*: `bhash2_xxh64_oneshot`, `bhash2_siphash24_oneshot`, `bhash2_sha256_oneshot`, `bhash2_sha512_oneshot`, `bhash2_hmac_sha256_oneshot`, `bhash2_hasher_update`, `bhash2_append_u64`, `bhash2_append_str`.
- **`crc` (`bcrc.h`)**: `bcrc_spec_t`, `bcrc_table_t`.
  - *Entry points*: `bcrc32`, `bcrc32_update`, `bcrc32_combine`, `bcrc32c`, `bcrc32c_update`, `bcrc32c_combine`, `bcrc64_xz`, `bcrc64_xz_combine`, `bcrc64_ecma`, `bcrc_generic_compute`.
- **`uuid` (`buuid.h`)**: `buuid_t`, `buuid_v5_ctx_t`, `buuid_v7_state_t`.
  - *Entry points*: `buuid_v4_gen`, `buuid_v5_gen_str`, `buuid_v7_gen`, `buuid_v7_state_next`, `buuid_v7_timestamp_ms`, `buuid_to_string`, `buuid_parse`, `buuid_cmp`, `buuid_hash`.
- **`endian` (`bendian.h`)**: `bendian_be_u{16,24,32,64}_buf_t`, `bendian_le_u{16,24,32,64}_buf_t`.
  - *Entry points*: `bendian_load_be_u16`/`u24`/`u32`/`u64`, `bendian_store_be_u16`/`u24`/`u32`/`u64`, `bendian_load_le_u16`/`u24`/`u32`/`u64`, `bendian_store_le_u16`/`u24`/`u32`/`u64`, `bendian_reverse_u32`, `bendian_reverse_u64`.
- **`date_time` (`bdt.h`)**: `bdt_date_t`, `bdt_duration_t`, `bdt_instant_t`, `bdt_datetime_t`.
  - *Entry points*: `bdt_days_from_civil`, `bdt_civil_from_days`, `bdt_is_leap_year`, `bdt_nth_weekday_of_month`, `bdt_date_add_months`, `bdt_instant_now_utc`, `bdt_parse_datetime_iso`, `bdt_format_datetime_iso`, `bdt_parse_duration_iso`.
- **`random` (`brand.h`)**: `brand_xoshiro256ss_t`, `brand_pcg32_t`, `brand_splitmix64_t`, `brand_rng_t`, `brand_normal_t`, `brand_reservoir_t`.
  - *Entry points*: `brand_xoshiro256ss_seed`, `brand_xoshiro256ss_next`, `brand_xoshiro256ss_jump`, `brand_pcg32_seed`, `brand_pcg32_advance`, `brand_uniform_u64_bound`, `brand_uniform_f64_01`, `brand_normal_sample`, `brand_shuffle`, `brand_reservoir_init`, `brand_reservoir_push`.
- **`qvm` (`bqvm.h`)**: `bqvm_vec2_t`, `bqvm_vec3_t`, `bqvm_vec4_t`, `bqvm_mat2_t`, `bqvm_mat3_t`, `bqvm_mat4_t`, `bqvm_quat_t`.
  - *Entry points*: `bqvm_vec3_dot`, `bqvm_vec3_cross`, `bqvm_vec3_normalize`, `bqvm_mat4_mul`, `bqvm_mat4_inverse`, `bqvm_mat4_trs`, `bqvm_mat4_look_at`, `bqvm_mat4_perspective`, `bqvm_quat_from_axis_angle`, `bqvm_quat_slerp`.
- **`geometry` (`bgeom.h`)**: `bgeom_point_t`, `bgeom_segment_t`, `bgeom_box_t`, `bgeom_poly_t`, `bgeom_multi_poly_t`, `bgeom_rtree_t`.
  - *Entry points*: `bgeom_segment_intersects`, `bgeom_poly_area`, `bgeom_poly_centroid`, `bgeom_poly_contains_point`, `bgeom_convex_hull`, `bgeom_poly_boolean`, `bgeom_rtree_init`, `bgeom_rtree_insert`, `bgeom_rtree_query_intersects`, `bgeom_rtree_query_nearest`.
- **`int128` (`bi128.h`)**: `bu128_t`, `bi128_t`.
  - *Entry points*: `bu128_from_u64`, `bu128_add`, `bu128_sub`, `bu128_mul`, `bu128_divmod`, `bi128_from_i64`, `bi128_divmod`, `bu128_add_overflow`, `bu128_mul_overflow`, `bu128_to_string`, `bu128_from_string`.
- **`multiprecision` (`bmp.h`)**: `bmp_int_t`.
  - *Entry points*: `bmp_init_i64`, `bmp_init_str`, `bmp_destroy`, `bmp_add`, `bmp_sub`, `bmp_mul`, `bmp_divmod`, `bmp_pow_u32`, `bmp_powm`, `bmp_gcd`, `bmp_lcm`, `bmp_to_string`.
