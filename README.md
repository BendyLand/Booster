# Booster

Pure ISO C11 ports of selected [Boost C++ Libraries](https://www.boost.org/), focused on preserving Boost's core algorithms, architecture, and feature parity while eliminating C++ template bloat and build complexity.

## Goals

- **Architectural & Feature Parity**: Study the underlying approach of each target Boost library and recreate as much of its functionality as practical using strictly standard C11.
- **Simple Dual Distribution**: Every ported library under `c/<library>/` ships in two straightforward forms:
  1. **Single-Header-Only** (`single_header/<name>.h`) — drop-in header supporting `#define <PREFIX>_HEADER_ONLY` (single TU) or `#define <PREFIX>_IMPLEMENTATION` (`stb`-style multi-TU).
  2. **Single Linkable Shared Library** (`build/lib<name>.so` + `include/<name>.h`) — one clean `.so` artifact with hidden internal symbols and zero extra object/archive clutter.
- **Zero External Dependencies**: Standard C11 libc only (`-std=c11 -Wall -Wextra -Wpedantic -Werror`).

## Repository Layout

```text
booster/
├── boost_refs/      # Read-only Boost upstream tree kept strictly for reference
└── c/               # Pure C library implementations
    ├── algorithm/   # Boost.Algorithm + Boost.StringAlgorithms (balgo)
    ├── asio/        # Boost.Asio epoll/poll reactor, timers, sockets, pool & channel (basio)
    ├── beast/       # Boost.Beast Sans-I/O HTTP/1.1, chunked TE & WebSocket codec (bbeast)
    ├── container/   # Boost.Container vectors, deque, lists, flat/RB maps & pmr (bcont)
    ├── crc/         # Boost.CRC Sliced-by-8 CRC32/CRC32C/CRC64, combine & Rocksoft engine (bcrc)
    ├── date_time/   # Boost.Date_Time thread-safe civil calendar, durations & ISO-8601 (bdt)
    ├── endian/      # Boost.Endian unaligned 16/24/32/64-bit BE/LE load/store & wire buffers (bendian)
    ├── filesystem/  # Boost.Filesystem path engine, ops & iterators (bfs)
    ├── graph/       # Boost.Graph adjacency list, CSR, BFS/DFS/SCC, paths & MST (bgraph)
    ├── interprocess/# Boost.Interprocess SHM, sync, managed heap & message_queue (bipc)
    ├── intrusive/   # Boost.Intrusive zero-alloc list, slist, rbtree, avltree & hashtable (bintr)
    ├── json/        # Boost.JSON arena DOM, pull/push stream_parser, serializer & Pointer (bjson)
    ├── lockfree/    # Boost.Lockfree C11 wait-free spsc, mpmc, stack & circular_buffer (blf)
    ├── process/     # Boost.Process launcher, stdio pipes, groups & pipelines (bproc)
    ├── program_options/ # Boost.Program_options CLI, .ini config, env & --help (bpo)
    ├── random/      # Boost.Random xoshiro256**, pcg32, distributions & reservoir sampling (brand)
    ├── regex/       # Boost.Regex state-machine compiler & non-recursive VM (bregex)
    ├── unordered/   # Boost.Unordered 16-way flat/node/concurrent maps & hash (bunord)
    ├── url/         # Boost.URL zero-alloc RFC 3986 URI view, pct-codec & resolver (burl)
    └── uuid/        # Boost.UUID 128-bit UUIDv4, UUIDv5 (SHA-1) & monotonic UUIDv7 (buuid)
```

> **Note:** `boost_refs/` is strictly read-only reference material and is ignored by Git. All C implementations live under `c/`.

## Implemented Libraries

| Library | Path | Shared Library | Single Header | Description |
|---|---|---|---|---|
| **Regex** (`bregex`) | [`c/regex`](c/regex/README.md) | `c/regex/build/libbregex.so` | `c/regex/single_header/bregex.h` | Arena-compiled regex state machine with 256-bit startmap, non-recursive explicit-stack backtracking VM, POSIX leftmost-longest mode, streaming partial matches, Perl/Boost/Sed replacement formatting, iterators, and POSIX `regcomp`/`regexec` compatibility. |
| **Algorithm** (`balgo`) | [`c/algorithm`](c/algorithm/README.md) | `c/algorithm/build/libbalgo.so` | `c/algorithm/single_header/balgo.h` | Pattern searchers (Boyer-Moore, Boyer-Moore-Horspool, KMP), C++11/14/17 sequence/partition/gather/permutation/scan/reduction algorithms, `clamp`, monoid `power`, `hex`/`unhex`, and Boost string algorithms. |
| **Asio** (`basio`) | [`c/asio`](c/asio/README.md) | `c/asio/build/libbasio.so` | `c/asio/single_header/basio.h` | `epoll` + `poll` reactor `io_context`, min-heap nanosecond `steady_timer`, non-blocking TCP/UDP/Unix-domain sockets with composed `async_read_exact`/`async_write_all`, `signalfd` `signal_set`, fixed work-stealing `thread_pool`, and bounded sync/async `channel`. |
| **Beast** (`bbeast`) | [`c/beast`](c/beast/README.md) | `c/beast/build/libbbeast.so` | `c/beast/single_header/bbeast.h` | Sans-I/O state-machine HTTP/1.1 request/response parser & serializer, RFC 7230 chunked transfer encoding + trailers, and RFC 6455 WebSocket SHA-1/Base64 upgrade handshake + 7/16/64-bit masked/fragmented frame encoder & decoder. |
| **Container** (`bcont`) | [`c/container`](c/container/README.md) | `c/container/build/libbcont.so` | `c/container/single_header/bcont.h` | `vector`, SBO `small_vector`, zero-heap `static_vector`, `devector`, pointer-stable `stable_vector`, SSO `string`, segmented `deque`, `list`, `slist`, `flat_map`/`flat_set`, Red-Black `map`/`set`, and `pmr` monotonic/pool allocators. |
| **CRC** (`bcrc`) | [`c/crc`](c/crc/README.md) | `c/crc/build/libbcrc.so` | `c/crc/single_header/bcrc.h` | Hardware-independent Sliced-by-8 CRC32 (IEEE 802.3), CRC32C (Castagnoli), and CRC64 (XZ & ECMA-182), O(log N) GF(2) `combine`, and generic 1..64-bit parametric Rocksoft CRC engine. |
| **Date_Time** (`bdt`) | [`c/date_time`](c/date_time/README.md) | `c/date_time/build/libbdt.so` | `c/date_time/single_header/bdt.h` | Thread-safe proleptic Gregorian civil calendar math, leap-year/weekday/ISO-week/nth-weekday arithmetic, nanosecond durations, explicit-offset timestamps, and strict ISO-8601 / RFC 3339 codec with zero `localtime` global state. |
| **Endian** (`bendian`) | [`c/endian`](c/endian/README.md) | `c/endian/build/libbendian.so` | `c/endian/single_header/bendian.h` | Unaligned 16/24/32/64-bit signed & unsigned + IEEE-754 float/double big-endian and little-endian load/store helpers, byte reversal, conditional native conversions, and 1-byte-aligned wire header buffer structs. |
| **Filesystem** (`bfs`) | [`c/filesystem`](c/filesystem/README.md) | `c/filesystem/build/libbfs.so` | `c/filesystem/single_header/bfs.h` | Lexical v4 path manipulation & normalization (`lexically_normal`, `lexically_relative`), non-throwing filesystem operations (`weakly_canonical`, `unique_path`, recursive `copy`, `remove_all`, `equivalent`, `space`, permissions, links), and explicit-stack `directory_iterator` / `recursive_directory_iterator` with cycle protection. |
| **Graph** (`bgraph`) | [`c/graph`](c/graph/README.md) | `c/graph/build/libbgraph.so` | `c/graph/single_header/bgraph.h` | Mutable `adjacency_list` (with bundled properties) + frozen CSR graph with non-recursive BFS, DFS, cycle detection, topological sort, Tarjan's SCC, Dijkstra, Bellman-Ford, A*, and Kruskal/Prim MST. |
| **Interprocess** (`bipc`) | [`c/interprocess`](c/interprocess/README.md) | `c/interprocess/build/libbipc.so` | `c/interprocess/single_header/bipc.h` | Shared memory, file mappings, `mapped_region` (unaligned & COW), `offset_ptr`, anonymous & named process-shared mutexes/condvars/semaphores/rwlocks, `file_lock`, offset-based best-fit `managed_shared_memory` / `managed_mapped_file`, and priority `message_queue`. |
| **Intrusive** (`bintr`) | [`c/intrusive`](c/intrusive/README.md) | `c/intrusive/build/libbintr.so` | `c/intrusive/single_header/bintr.h` | 100% zero-allocation `offsetof`-hooked `list`, cached-tail `slist`, Red-Black `rbtree`, height-balanced `avltree`, and cached-hash caller-bucket `hashtable`. |
| **JSON** (`bjson`) | [`c/json`](c/json/README.md) | `c/json/build/libbjson.so` | `c/json/single_header/bjson.h` | Monotonic arena-backed 8-kind DOM (`object`, `array`, SSO `string`, `int64`, `uint64`, `double`, `bool`, `null`), byte-chunked pull & push `stream_parser`, compact/pretty pull-buffer `serializer`, and RFC 6901 JSON Pointer (`"/a/b/0"`). |
| **Lockfree** (`blf`) | [`c/lockfree`](c/lockfree/README.md) | `c/lockfree/build/libblf.so` | `c/lockfree/single_header/blf.h` | C11 `<stdatomic.h>` wait-free `spsc_queue`, lock-free Vyukov bounded `mpmc` queue, ABA-safe lock-free MPMC `stack`, overwriting power-of-two ring, and `Boost.Circular_Buffer` (`linearize`, `rotate`, `set_capacity`). |
| **Process** (`bproc`) | [`c/process`](c/process/README.md) | `c/process/build/libbproc.so` | `c/process/single_header/bproc.h` | Subprocess management with `FD_CLOEXEC` synchronous exec-error propagation, `search_path`, mutable environment blocks, pipes & stdio redirection (`null`, files, `2>&1`), `wait_for`, `interrupt`/`request_exit`/`terminate`, POSIX process groups, zombie-free `spawn`, `poll()`-multiplexed `capture`, and multi-stage pipelines. |
| **Program Options** (`bpo`) | [`c/program_options`](c/program_options/README.md) | `c/program_options/build/libbpo.so` | `c/program_options/single_header/bpo.h` | Declarative option tables, grouped `options_description`, short/long/bundled/repeatable/multitoken/implicit/negatable flags, positional args, subcommands, column-aligned word-wrapped `--help`, `.ini`/`KEY=VALUE` config parser, env bindings, and layered `variables_map` + `notify()`. |
| **Random** (`brand`) | [`c/random`](c/random/README.md) | `c/random/build/libbrand.so` | `c/random/single_header/brand.h` | Explicit-state `xoshiro256**` (with `jump`/`long_jump`), `pcg32` (with O(log N) `advance`), and `splitmix64` PRNGs, unbiased uniform integer/real & Marsaglia Polar normal distributions, Fisher-Yates `shuffle`, and Algorithm L reservoir sampling. |
| **Unordered** (`bunord`) | [`c/unordered`](c/unordered/README.md) | `c/unordered/build/libbunord.so` | `c/unordered/single_header/bunord.h` | 16-way SSE2/SWAR open-addressing `unordered_flat_map`/`set`, pointer-stable `unordered_node_map`/`set`, sharded rwlock `concurrent_flat_map`/`set` with visitation API, and `Boost.Container_Hash` (`hash_bytes`, `hash_combine`, `hash_range`, scalar/string hashes). |
| **URL** (`burl`) | [`c/url`](c/url/README.md) | `c/url/build/libburl.so` | `c/url/single_header/burl.h` | Zero-allocation RFC 3986 URI / URI-reference / origin-form view parser (IPv4/IPv6/IPvFuture/userinfo), lazy query-parameter & path-segment iterators, percent-encoding/decoding, RFC 3986 Section 5.2 reference resolution, and normalization. |
| **UUID** (`buuid`) | [`c/uuid`](c/uuid/README.md) | `c/uuid/build/libbuuid.so` | `c/uuid/single_header/buuid.h` | 128-bit RFC 4122 / RFC 9562 UUIDv4 (random), UUIDv5 (one-shot & streaming SHA-1 namespace), and monotonic time-ordered UUIDv7, plus canonical/braced/hex/URN string and 16-byte binary conversion. |

## Building & Testing Any Library

Each library under `c/` is self-contained and follows the same commands:

```bash
cd c/<library>
make          # Builds build/lib<name>.so and updates single_header/<name>.h
make test     # Runs the test suite against both the shared library and single header
make clean    # Removes build/
```

CMake is also supported in each library directory (`cmake -B build_cmake && cmake --build build_cmake`).
