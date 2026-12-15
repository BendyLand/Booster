# Booster

Pure ISO C11 ports of selected [Boost C++ Libraries](https://www.boost.org/), focused on preserving Boost's core algorithms, architecture, and feature parity while eliminating C++ template bloat and build complexity.

## Goals

- **Architectural & Feature Parity**: Study the underlying approach of each target Boost library and recreate as much of its functionality as practical using strictly standard C11.
- **Simple Dual Distribution**: Every ported library under `c/<library>/` ships in two straightforward forms:
  1. **Single-Header-Only** (`single_header/<name>.h`) — drop-in header supporting `#define <PREFIX>_HEADER_ONLY` (single TU) or `#define <PREFIX>_IMPLEMENTATION` (`stb`-style multi-TU).
  2. **Single Linkable Shared Library** (`build/lib<name>.so` + `include/<name>.h`) — one clean `.so` artifact with hidden internal symbols and zero extra object/archive clutter.
- **Zero External Dependencies & Full Unity Compatibility**: Standard C11 libc (+ POSIX/Linux for OS/IPC modules) only (`-std=c11 -Wall -Wextra -Wpedantic -Werror`), zero sibling `#include` dependencies, shared `booster_alloc_t` PMR allocator callback ABI across modules, and clean single-TU co-inclusion across all 40 single headers (`make -C c unity-test`).

## Repository Layout

```text
booster/
├── boost_refs/         # Read-only Boost upstream tree kept strictly for reference
└── c/                  # Pure C11 library implementations + 40-library unity harness
    ├── algorithm/      # Boost.Algorithm + Boost.StringAlgorithms (balgo)
    ├── asio/           # Boost.Asio epoll/poll reactor, timers, sockets, pool & channel (basio)
    ├── beast/          # Boost.Beast Sans-I/O HTTP/1.1, chunked TE & WebSocket codec (bbeast)
    ├── bloom/          # Boost.Bloom 64-byte cache-line-blocked probabilistic Bloom filters (bbloom)
    ├── charconv/       # Boost.Charconv zero-alloc locale-free integer & IEEE-754 float codec (bcharconv)
    ├── circular_buffer/# Boost.Circular_Buffer overwriting ring + double-mmap virtual ring (bcbuf)
    ├── container/      # Boost.Container vectors, deque, lists, flat/RB maps & pmr (bcont)
    ├── context/        # Boost.Context symmetric fcontext, guard-page stacks & coroutines (bctx)
    ├── crc/            # Boost.CRC Sliced-by-8 CRC32/CRC32C/CRC64, combine & Rocksoft engine (bcrc)
    ├── date_time/      # Boost.Date_Time thread-safe civil calendar, durations & ISO-8601 (bdt)
    ├── dll/            # Boost.DLL shared library loader, symbol aliases & path location (bdll)
    ├── dynamic_bitset/ # Boost.Dynamic_Bitset word-packed runtime bitsets, popcount & ctz scan (bdbitset)
    ├── endian/         # Boost.Endian unaligned 16/24/32/64-bit BE/LE load/store & wire buffers (bendian)
    ├── fiber/          # Boost.Fiber cooperative M:1 fiber scheduler, mutex, cond, barrier & channel (bfiber)
    ├── filesystem/     # Boost.Filesystem path engine, ops & iterators (bfs)
    ├── geometry/       # Boost.Geometry 2D primitives, hull, polygon booleans & spatial R-tree (bgeom)
    ├── graph/          # Boost.Graph adjacency list, CSR, BFS/DFS/SCC, paths & MST (bgraph)
    ├── hash2/          # Boost.Hash2 streaming FNV-1a, xxHash, SipHash, SHA-2, HMAC & hash_append (bhash2)
    ├── heap/           # Boost.Heap mutable Pairing & D-ary priority queues with node handles (bheap)
    ├── icl/            # Boost.ICL joining/separate/split interval sets & aggregate interval_map (bicl)
    ├── int128/         # Boost.Int128 portable pure-C11 signed/unsigned 128-bit integer math (bi128)
    ├── interprocess/   # Boost.Interprocess SHM, sync, managed heap & message_queue (bipc)
    ├── intrusive/      # Boost.Intrusive zero-alloc list, slist, rbtree, avltree & hashtable (bintr)
    ├── json/           # Boost.JSON arena DOM, pull/push stream_parser, serializer & Pointer (bjson)
    ├── lockfree/       # Boost.Lockfree C11 wait-free spsc, mpmc, stack & circular_buffer (blf)
    ├── log/            # Boost.Log structured leveled logs, TLS ring, async worker & rotating sinks (blog)
    ├── mqtt5/          # Boost.MQTT5 Sans-I/O MQTT v5.0 packet codec, properties & topic matcher (bmqtt5)
    ├── multiprecision/ # Boost.Multiprecision arbitrary-precision Karatsuba/Knuth-D bigint (bmp)
    ├── process/        # Boost.Process launcher, stdio pipes, groups & pipelines (bproc)
    ├── program_options/# Boost.Program_options CLI, .ini config, env & --help (bpo)
    ├── qvm/            # Boost.QVM fixed-size 2D/3D/4D vectors, matrices & quaternions (bqvm)
    ├── random/         # Boost.Random xoshiro256**, pcg32, distributions & reservoir sampling (brand)
    ├── redis/          # Boost.Redis Sans-I/O RESP3 streaming AST parser & pipeline multiplexer (bredis)
    ├── regex/          # Boost.Regex state-machine compiler & non-recursive VM (bregex)
    ├── sort/           # Boost.Sort hybrid radix spreadsort, branchless pdqsort & parallel sorts (bsort)
    ├── stacktrace/     # Boost.Stacktrace zero-alloc unwind capture, dladdr & crash safe_dump (bstack)
    ├── test/           # Boost.Test suites, siglongjmp isolation, diffs, shrinking fuzz & bench (btest)
    ├── unordered/      # Boost.Unordered 16-way flat/node/concurrent maps & hash (bunord)
    ├── url/            # Boost.URL zero-alloc RFC 3986 URI view, pct-codec & resolver (burl)
    ├── uuid/           # Boost.UUID 128-bit UUIDv4, UUIDv5 (SHA-1) & monotonic UUIDv7 (buuid)
    ├── API_INDEX.md    # Compact agent-ready cheat-sheet of prefixes, macros, allocators & APIs
    ├── Makefile        # Parallel 40-module root build, test, dist & -O3/-Wshadow unity runner
    ├── dist/include/   # Flat export of all 40 single headers + opt-in booster.h umbrella header
    ├── tests/unity_all.c # 40-header single-TU (-O3 -Wshadow), umbrella & 40-.so link torture test
    └── tools/export_dist.py # Exporter populating c/dist/include/ and generating booster.h
```

> **Note:** `boost_refs/` is strictly read-only reference material and is ignored by Git. All C implementations live under `c/`.

## Implemented Libraries (40 Modules)

| Library | Path | Shared Library | Single Header | Description |
|---|---|---|---|---|
| **Algorithm** (`balgo`) | [`c/algorithm`](c/algorithm/README.md) | `c/algorithm/build/libbalgo.so` | `c/algorithm/single_header/balgo.h` | Pattern searchers (Boyer-Moore, Boyer-Moore-Horspool, KMP), C++11/14/17 sequence/partition/gather/permutation/scan/reduction algorithms, `clamp`, monoid `power`, `hex`/`unhex`, and Boost string algorithms. |
| **Asio** (`basio`) | [`c/asio`](c/asio/README.md) | `c/asio/build/libbasio.so` | `c/asio/single_header/basio.h` | `epoll` + `poll` reactor `io_context`, min-heap nanosecond `steady_timer`, non-blocking TCP/UDP/Unix-domain sockets with composed `async_read_exact`/`async_write_all`, `signalfd` `signal_set`, fixed work-stealing `thread_pool`, and bounded sync/async `channel`. |
| **Beast** (`bbeast`) | [`c/beast`](c/beast/README.md) | `c/beast/build/libbbeast.so` | `c/beast/single_header/bbeast.h` | Sans-I/O state-machine HTTP/1.1 request/response parser & serializer, RFC 7230 chunked transfer encoding + trailers, and RFC 6455 WebSocket SHA-1/Base64 upgrade handshake + 7/16/64-bit masked/fragmented frame encoder & decoder. |
| **Bloom** (`bbloom`) | [`c/bloom`](c/bloom/README.md) | `c/bloom/build/libbbloom.so` | `c/bloom/single_header/bbloom.h` | 64-byte (512-bit) cache-line-blocked probabilistic Bloom filter with optimal FPR parameter solver, single/batch probing, union/intersection, Swamidass-Baldi cardinality estimation, and binary serialization. |
| **Charconv** (`bcharconv`) | [`c/charconv`](c/charconv/README.md) | `c/charconv/build/libbcharconv.so` | `c/charconv/single_header/bcharconv.h` | Zero-allocation, locale-independent `to_chars` / `from_chars` for 8/16/32/64-bit signed & unsigned integers (bases 2..36) and IEEE-754 `float`/`double` (128-bit Schubfach shortest round-trip + Eisel-Lemire & exact HPD fallback). |
| **Circular Buffer** (`bcbuf`) | [`c/circular_buffer`](c/circular_buffer/README.md) | `c/circular_buffer/build/libbcbuf.so` | `c/circular_buffer/single_header/bcbuf.h` | Generic fixed-capacity overwriting `circular_buffer` (`linearize`, `rotate`, `array_one`/`array_two`, `set_capacity`) plus double-`mmap` virtual-memory mirrored byte ring (`bcbuf_vring_t`) for zero-copy wrap-around slices. |
| **Container** (`bcont`) | [`c/container`](c/container/README.md) | `c/container/build/libbcont.so` | `c/container/single_header/bcont.h` | `vector`, SBO `small_vector`, zero-heap `static_vector`, `devector`, pointer-stable `stable_vector`, SSO `string`, segmented `deque`, `list`, `slist`, `flat_map`/`flat_set`, Red-Black `map`/`set`, and `pmr` monotonic/pool allocators. |
| **Context** (`bctx`) | [`c/context`](c/context/README.md) | `c/context/build/libbctx.so` | `c/context/single_header/bctx.h` | Fast x86-64 System V ABI symmetric `fcontext` switching (`make`, `jump`, `ontop`), heap & `PROT_NONE` guard-page protected stack allocators, `fiber` continuations, and structured generators/coroutines. |
| **CRC** (`bcrc`) | [`c/crc`](c/crc/README.md) | `c/crc/build/libbcrc.so` | `c/crc/single_header/bcrc.h` | Hardware-independent Sliced-by-8 CRC32 (IEEE 802.3), CRC32C (Castagnoli), and CRC64 (XZ & ECMA-182), O(log N) GF(2) `combine`, and generic 1..64-bit parametric Rocksoft CRC engine. |
| **Date_Time** (`bdt`) | [`c/date_time`](c/date_time/README.md) | `c/date_time/build/libbdt.so` | `c/date_time/single_header/bdt.h` | Thread-safe proleptic Gregorian civil calendar math, leap-year/weekday/ISO-week/nth-weekday arithmetic, nanosecond durations, explicit-offset timestamps, and strict ISO-8601 / RFC 3339 codec with zero `localtime` global state. |
| **DLL** (`bdll`) | [`c/dll`](c/dll/README.md) | `c/dll/build/libbdll.so` | `c/dll/single_header/bdll.h` | Dynamic shared library loader (`dlopen`/`dlsym` with decorated library name resolution and pedantic-safe function pointer loading), hidden-visibility `BDLL_EXPORT_ALIAS` plugin aliases, and `/proc/self/exe` + `dladdr` binary/symbol location queries. |
| **Dynamic Bitset** (`bdbitset`) | [`c/dynamic_bitset`](c/dynamic_bitset/README.md) | `c/dynamic_bitset/build/libbdbitset.so` | `c/dynamic_bitset/single_header/bdbitset.h` | Word-packed `uint64_t` runtime bitset with `resize`/`push_back`/`append_block`, bitwise set algebra, arbitrary cross-word shifts, subset/intersection predicates, hardware `popcount`, and `ctz`-accelerated `find_first`/`find_next`. |
| **Endian** (`bendian`) | [`c/endian`](c/endian/README.md) | `c/endian/build/libbendian.so` | `c/endian/single_header/bendian.h` | Unaligned 16/24/32/64-bit signed & unsigned + IEEE-754 float/double big-endian and little-endian load/store helpers, byte reversal, conditional native conversions, and 1-byte-aligned wire header buffer structs. |
| **Fiber** (`bfiber`) | [`c/fiber`](c/fiber/README.md) | `c/fiber/build/libbfiber.so` | `c/fiber/single_header/bfiber.h` | Standalone cooperative user-space `M:1` fiber scheduler with O(log N) timer heap (`yield`, `sleep_ns`/`sleep_ms`, `join`) and non-OS-blocking `bfiber_mutex_t`, `bfiber_cond_t`, `bfiber_barrier_t`, and bounded MPMC `bfiber_channel_t`. |
| **Filesystem** (`bfs`) | [`c/filesystem`](c/filesystem/README.md) | `c/filesystem/build/libbfs.so` | `c/filesystem/single_header/bfs.h` | Lexical v4 path manipulation & normalization (`lexically_normal`, `lexically_relative`), non-throwing filesystem operations (`weakly_canonical`, `unique_path`, recursive `copy`, `remove_all`, `equivalent`, `space`, permissions, links), and explicit-stack `directory_iterator` / `recursive_directory_iterator` with cycle protection. |
| **Geometry** (`bgeom`) | [`c/geometry`](c/geometry/README.md) | `c/geometry/build/libbgeom.so` | `c/geometry/single_header/bgeom.h` | 2D points/segments/boxes/polygons, distance/area/centroid/point-in-polygon/segment-intersection predicates, Monotone-Chain convex hull, general 2D polygon boolean operations (`intersection`, `union`, `difference`), and quadratic-split spatial R-tree (AABB range & branch-and-bound KNN). |
| **Graph** (`bgraph`) | [`c/graph`](c/graph/README.md) | `c/graph/build/libbgraph.so` | `c/graph/single_header/bgraph.h` | Mutable `adjacency_list` (with bundled properties) + frozen CSR graph with non-recursive BFS, DFS, cycle detection, topological sort, Tarjan's SCC, Dijkstra, Bellman-Ford, A*, and Kruskal/Prim MST. |
| **Hash2** (`bhash2`) | [`c/hash2`](c/hash2/README.md) | `c/hash2/build/libbhash2.so` | `c/hash2/single_header/bhash2.h` | Unified streaming `update`/`result` hash framework across FNV-1a (32/64), xxHash (`XXH32`/`XXH64`), SipHash (`2-4` & `1-3`), SHA-2 (`SHA-256`/`SHA-512`), HMAC (`HMAC-SHA256`/`512`), and endian-deterministic `hash_append`. |
| **Heap** (`bheap`) | [`c/heap`](c/heap/README.md) | `c/heap/build/libbheap.so` | `c/heap/single_header/bheap.h` | Mutable Pairing Heap ($O(1)$ `push`, `merge`, and `decrease_key`) and configurable-arity D-ary Heap ($d \ge 2$) returning stable node handles for `decrease_key`, `increase_key`, `update`, and `erase`. |
| **ICL** (`bicl`) | [`c/icl`](c/icl/README.md) | `c/icl/build/libbicl.so` | `c/icl/single_header/bicl.h` | Interval Container Library supporting coalescing `interval_set`, boundary-preserving `separate_interval_set` and `split_interval_set`, and aggregate-on-overlap `interval_map` with automatic identity absorption. |
| **Int128** (`bi128`) | [`c/int128`](c/int128/README.md) | `c/int128/build/libbi128.so` | `c/int128/single_header/bi128.h` | 100% portable pure-C11 signed (`bi128_t`) and unsigned (`bu128_t`) 128-bit arithmetic (zero `__int128` extensions), checked overflow ops, `divmod`, bit scans (`clz`/`ctz`/`popcount`), IEEE-754 conversions, and base 2..36 string codec. |
| **Interprocess** (`bipc`) | [`c/interprocess`](c/interprocess/README.md) | `c/interprocess/build/libbipc.so` | `c/interprocess/single_header/bipc.h` | Shared memory, file mappings, `mapped_region` (unaligned & COW), `offset_ptr`, anonymous & named process-shared mutexes/condvars/semaphores/rwlocks, `file_lock`, offset-based best-fit `managed_shared_memory` / `managed_mapped_file`, and priority `message_queue`. |
| **Intrusive** (`bintr`) | [`c/intrusive`](c/intrusive/README.md) | `c/intrusive/build/libbintr.so` | `c/intrusive/single_header/bintr.h` | 100% zero-allocation `offsetof`-hooked `list`, cached-tail `slist`, Red-Black `rbtree`, height-balanced `avltree`, and cached-hash caller-bucket `hashtable`. |
| **JSON** (`bjson`) | [`c/json`](c/json/README.md) | `c/json/build/libbjson.so` | `c/json/single_header/bjson.h` | Monotonic arena-backed 8-kind DOM (`object`, `array`, SSO `string`, `int64`, `uint64`, `double`, `bool`, `null`), byte-chunked pull & push `stream_parser`, compact/pretty pull-buffer `serializer`, and RFC 6901 JSON Pointer (`"/a/b/0"`). |
| **Lockfree** (`blf`) | [`c/lockfree`](c/lockfree/README.md) | `c/lockfree/build/libblf.so` | `c/lockfree/single_header/blf.h` | C11 `<stdatomic.h>` wait-free `spsc_queue`, lock-free Vyukov bounded `mpmc` queue, ABA-safe lock-free MPMC `stack`, overwriting power-of-two ring, and `Boost.Circular_Buffer` (`linearize`, `rotate`, `set_capacity`). |
| **Log** (`blog`) | [`c/log`](c/log/README.md) | `c/log/build/libblog.so` | `c/log/single_header/blog.h` | Structured leveled logging (`TRACE`..`FATAL`) with atomic severity gates, typed KV attributes + `_Thread_local` scoped attributes & flight-recorder trace ring, MPSC async worker queue, Text & JSONL formatters, and console/memory/rotating-file sinks. |
| **MQTT5** (`bmqtt5`) | [`c/mqtt5`](c/mqtt5/README.md) | `c/mqtt5/build/libbmqtt5.so` | `c/mqtt5/single_header/bmqtt5.h` | Sans-I/O OASIS MQTT v5.0 wire codec for all 15 control packets, variable-byte integers, full MQTT 5.0 Properties, incremental stream framing, `$SYS`/`+`/`#`/`$share` topic filter matcher, Packet-ID pool, and Topic Alias table. |
| **Multiprecision** (`bmp`) | [`c/multiprecision`](c/multiprecision/README.md) | `c/multiprecision/build/libbmp.so` | `c/multiprecision/single_header/bmp.h` | Arbitrary-precision signed integer (`cpp_int`) with schoolbook + Karatsuba multiplication, Knuth Algorithm D base-$2^{32}$ multi-limb `divmod`, `powm` modular exponentiation, `gcd`/`lcm`, two's-complement bitwise ops, and base 2..36 I/O. |
| **Process** (`bproc`) | [`c/process`](c/process/README.md) | `c/process/build/libbproc.so` | `c/process/single_header/bproc.h` | Subprocess management with `FD_CLOEXEC` synchronous exec-error propagation, `search_path`, mutable environment blocks, pipes & stdio redirection (`null`, files, `2>&1`), `wait_for`, `interrupt`/`request_exit`/`terminate`, POSIX process groups, zombie-free `spawn`, `poll()`-multiplexed `capture`, and multi-stage pipelines. |
| **Program Options** (`bpo`) | [`c/program_options`](c/program_options/README.md) | `c/program_options/build/libbpo.so` | `c/program_options/single_header/bpo.h` | Declarative option tables, grouped `options_description`, short/long/bundled/repeatable/multitoken/implicit/negatable flags, positional args, subcommands, column-aligned word-wrapped `--help`, `.ini`/`KEY=VALUE` config parser, env bindings, and layered `variables_map` + `notify()`. |
| **QVM** (`bqvm`) | [`c/qvm`](c/qvm/README.md) | `c/qvm/build/libbqvm.so` | `c/qvm/single_header/bqvm.h` | Fixed-size 2D/3D/4D vectors, row-major 2x2/3x3/4x4 matrices (analytical cofactor inverse, TRS transforms, `look_at`, `perspective`, `ortho`), and unit/general quaternions (Hamilton product, Shepperd `from_mat3`, Euler ZYX, `nlerp`, `slerp`). |
| **Random** (`brand`) | [`c/random`](c/random/README.md) | `c/random/build/libbrand.so` | `c/random/single_header/brand.h` | Explicit-state `xoshiro256**` (with `jump`/`long_jump`), `pcg32` (with O(log N) `advance`), and `splitmix64` PRNGs, unbiased uniform integer/real & Marsaglia Polar normal distributions, Fisher-Yates `shuffle`, and Algorithm L reservoir sampling. |
| **Redis** (`bredis`) | [`c/redis`](c/redis/README.md) | `c/redis/build/libbredis.so` | `c/redis/single_header/bredis.h` | Sans-I/O incremental RESP3 & RESP2 streaming AST parser (maps, sets, attributes, verbatim strings, big numbers, blob errors, chunked streams, `>` push frames), pipelined command builder, and session multiplexer. |
| **Regex** (`bregex`) | [`c/regex`](c/regex/README.md) | `c/regex/build/libbregex.so` | `c/regex/single_header/bregex.h` | Arena-compiled regex state machine with 256-bit startmap, non-recursive explicit-stack backtracking VM, POSIX leftmost-longest mode, streaming partial matches, Perl/Boost/Sed replacement formatting, iterators, and POSIX `regcomp`/`regexec` compatibility. |
| **Sort** (`bsort`) | [`c/sort`](c/sort/README.md) | `c/sort/build/libbsort.so` | `c/sort/single_header/bsort.h` | Hybrid MSB radix + comparison `spreadsort` (integers, sign-projected IEEE-754 floats, and American-Flag strings), branchless BlockOffsets `pdqsort`, adaptive stable `spinsort`, and multi-threaded `block_indirect_sort` + `parallel_stable_sort`. |
| **Stacktrace** (`bstack`) | [`c/stacktrace`](c/stacktrace/README.md) | `c/stacktrace/build/libbstack.so` | `c/stacktrace/single_header/bstack.h` | Zero-allocation `_Unwind_Backtrace` stack capture, `dladdr` symbol/module/offset frame resolution, human-readable trace formatting, and async-signal-safe `safe_dump_to_fd` / `safe_dump_to_file` crash handlers. |
| **Test** (`btest`) | [`c/test`](c/test/README.md) | `c/test/build/libbtest.so` | `c/test/single_header/btest.h` | Explicit-context test suites, fixtures & parameterized cases, `sigaltstack`/`sigaction`/`siglongjmp` crash isolation, unified line & hex diffs, shrinking property/fuzz runner, `CLOCK_MONOTONIC` micro-benchmarker, and HRF/JUnit XML/JSON reporters. |
| **Unordered** (`bunord`) | [`c/unordered`](c/unordered/README.md) | `c/unordered/build/libbunord.so` | `c/unordered/single_header/bunord.h` | 16-way SSE2/SWAR open-addressing `unordered_flat_map`/`set`, pointer-stable `unordered_node_map`/`set`, sharded rwlock `concurrent_flat_map`/`set` with visitation API, and `Boost.Container_Hash` (`hash_bytes`, `hash_combine`, `hash_range`, scalar/string hashes). |
| **URL** (`burl`) | [`c/url`](c/url/README.md) | `c/url/build/libburl.so` | `c/url/single_header/burl.h` | Zero-allocation RFC 3986 URI / URI-reference / origin-form view parser (IPv4/IPv6/IPvFuture/userinfo), lazy query-parameter & path-segment iterators, percent-encoding/decoding, RFC 3986 Section 5.2 reference resolution, and normalization. |
| **UUID** (`buuid`) | [`c/uuid`](c/uuid/README.md) | `c/uuid/build/libbuuid.so` | `c/uuid/single_header/buuid.h` | 128-bit RFC 4122 / RFC 9562 UUIDv4 (random), UUIDv5 (one-shot & streaming SHA-1 namespace), and monotonic time-ordered UUIDv7, plus canonical/braced/hex/URN string and 16-byte binary conversion. |

## Building, Packaging & Testing

Each library under `c/` is self-contained and follows the same commands:

```bash
cd c/<library>
make          # Builds build/lib<name>.so and updates single_header/<name>.h
make test     # Runs the test suite against both the shared library and single header
make clean    # Removes build/
```

CMake is also supported in each library directory (`cmake -B build_cmake && cmake --build build_cmake`).

### Root Parallel Build, Flat `c/dist/` Distribution & Unity Check

From the repository root, [`c/Makefile`](c/Makefile) builds and tests all 40 modules in parallel, populates `c/dist/include/` (all 40 single headers in one flat folder alongside an opt-in `booster.h` umbrella header), and runs the `-std=c11 -O3 -Wall -Wextra -Wpedantic -Wshadow -Werror` 40-way collision torture test:

```bash
make -C c all         # Parallel build of all 40 modules + exports c/dist/include/
make -C c dist        # Exports all 40 single headers + booster.h to c/dist/include/
make -C c unity-test  # 40-way -O3 -Wshadow unity build (*_IMPLEMENTATION, *_HEADER_ONLY, booster.h & 40 .so link)
make -C c test        # Runs all 40 module test suites in parallel + unity-test
```

See [`c/API_INDEX.md`](c/API_INDEX.md) for a compact cheat-sheet of every module's prefix, `BOOSTER_ENABLE_*` / `*_IMPLEMENTATION` macros, `booster_alloc_t` PMR support, and main entry-point functions.
