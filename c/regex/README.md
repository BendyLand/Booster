# `bregex` — Pure C Boost.Regex Port (`c/regex`)

A pure ISO C11 regular expression engine modeled directly on **Boost.Regex**'s architecture, state-machine design, and API surface, shipped as both a **single-header-only library** (`single_header/bregex.h`) and a **compiled shared library** (`build/libbregex.so`).

---

## Architectural Mapping from Boost.Regex

| Boost.Regex (C++) | `bregex` (`c/regex`) | Design Notes |
|---|---|---|
| `re_detail::re_syntax_base` & `syntax_element_type` (`states.hpp`) | `bregex_state_t` & `bregex_state_type_t` (`src/bregex_internal.h`) | Arena-allocated state graph nodes with inline modifier masks (`BR_MOD_ICASE`, `BR_MOD_NO_M`, `BR_MOD_S`, `BR_MOD_X`), literal byte pool, and 256-bit character-set bitmaps. |
| `basic_regex_parser` + `basic_regex_creator` | `src/bregex_compile.c` | Two-phase compilation: recursive-descent parser across grammars (`perl`/`ECMAScript`, `extended`, `basic`, `awk`, `grep`, `egrep`, `literal`), jump shortcutting, literal coalescing, fixed-length lookbehind analyzer, and `create_startmap()` 256-bit fast-skip bitmap. |
| `perl_matcher` (`perl_matcher_non_recursive.hpp`) & POSIX matcher | `src/bregex_match.c` | Non-recursive explicit heap-stack VM (`br_frame_t` frames for choices, lookaround/atomic barriers, and capture/repeater undo records), POSIX leftmost-longest mode, `BREGEX_MATCH_PARTIAL` streaming prefix matching, and `BREGEX_ERR_COMPLEXITY` protection. |
| `basic_regex`, `sub_match`, `match_results`, `regex_replace`, `regex_iterator`, `regex_token_iterator` | `include/bregex.h` & `src/bregex_replace.c` | Complete C equivalents supporting Perl/Boost-extended format (`$&`, `$1`, `$+{name}`, `` $` ``, `$'`, `\u`, `\l`, `\U...\E`, `\L...\E`, `(?1yes:no)`), Sed format, Literal format, zero-length iterator progression, and `-1` field splitting. |
| `<boost/cregex.hpp>` (`posix_api.cpp`) | `src/bregex_posix.c` | `bregex_regcomp`, `bregex_regexec` (with `BREG_STARTEND`, `BREG_PERL`, `BREG_NEWLINE`), `bregex_regerror`, `bregex_regfree`. |

---

## Building & Testing

### Using Make
```bash
cd c/regex
make          # Outputs a single linkable build/libbregex.so (and updates single_header/bregex.h)
make test     # Runs the full test suite against BOTH build/libbregex.so and single_header/bregex.h
```

### Using CMake
```bash
cd c/regex
cmake -B build_cmake
cmake --build build_cmake
ctest --test-dir build_cmake --output-on-failure
```

---

## Distribution Options

### 1. Single-Header-Only (`single_header/bregex.h`)
For a single file or private static linkage:
```c
#define BREGEX_HEADER_ONLY
#include "bregex.h"
```
Or across multiple `.c` files (`stb`-style):
```c
/* In one .c file: */
#define BREGEX_IMPLEMENTATION
#include "bregex.h"
```

### 2. Compiled Shared Library (`build/libbregex.so` + `include/bregex.h`)
```bash
gcc -std=c11 app.c -Ic/regex/include -Lc/regex/build -lbregex -Wl,-rpath,'$ORIGIN' -o app
```
