# `bdll` — Pure C11 Port of Boost.DLL

A standalone ISO C11 (+ POSIX/Linux `dlfcn`) port of **Boost.DLL** providing shared-library lifecycle management, automatic platform name decoration (`lib<name>.so`), strict `-Wpedantic`-clean function pointer loading, hidden-visibility plugin export aliases (`BOOST_DLL_ALIAS`), and binary/symbol filesystem path introspection.

## Architecture & Feature Overview

1. **Dynamic Shared Library Lifecycle (`bdll_shared_lib_t`)**
   - `bdll_load` / `bdll_load_self` / `bdll_unload` / `bdll_is_loaded`: Supports `BDLL_LAZY`, `BDLL_NOW`, `BDLL_LOCAL`, `BDLL_GLOBAL`, `BDLL_NODELETE`, `BDLL_NOLOAD`, `BDLL_DEEPBIND`, and `BDLL_DECORATE` (`path`, `lib<path>.so`, `./lib<path>.so`).
   - `bdll_location` & `bdll_last_error`: Queries canonical loaded shared-object path via `dlinfo(RTLD_DI_LINKMAP)` and per-handle / thread-local diagnostic messages.
2. **Strict ISO C11 Symbol & Function Loading**
   - `bdll_has_symbol`, `bdll_get_symbol`, `bdll_get_function`, and `BDLL_LOAD_FN(lib, "sym", &fn_ptr)`: Uses `sizeof` verification and `memcpy` rather than object-to-function pointer casts, compiling cleanly under `-std=c11 -Wpedantic -Werror` on both GCC and Clang.
3. **Plugin Export Aliases (`BDLL_EXPORT_ALIAS` = `BOOST_DLL_ALIAS`)**
   - Exports a default-visibility `bdll_alias_desc_t` descriptor for `static` or hidden functions and variables inside `-fvisibility=hidden` plugins, resolved via `bdll_has_alias`, `bdll_get_aliased_symbol`, `bdll_get_aliased_function`, and `BDLL_LOAD_ALIASED_FN`.
4. **Runtime Binary & Symbol Path Introspection**
   - `bdll_program_location` (`/proc/self/exe`), `bdll_symbol_location` (`dladdr`), `bdll_function_location` / `BDLL_FUNCTION_LOCATION`, and `bdll_this_line_location` (resolves the containing executable or `.so` of the calling translation unit).

## Dual Distribution

1. **Single-Header-Only**: `single_header/bdll.h` (`#define BDLL_HEADER_ONLY` or `#define BDLL_IMPLEMENTATION`, link with `-ldl`)
2. **Single Linkable Shared Library**: `build/libbdll.so` + `include/bdll.h`

## Building & Testing

```bash
make          # Builds build/libbdll.so and generates single_header/bdll.h
make test     # Runs test suite against both libbdll.so and single_header/bdll.h
make clean    # Removes build/
```
