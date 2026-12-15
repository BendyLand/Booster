#!/usr/bin/env python3
"""
Generates c/sort/single_header/bsort.h from include/bsort.h and src/*.
Supports both stb-style (#define BSORT_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BSORT_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bsort.h")
INTERNAL_H = os.path.join(ROOT, "src", "bsort_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bsort_common.c"),
    os.path.join(ROOT, "src", "bsort_pdqsort.c"),
    os.path.join(ROOT, "src", "bsort_spreadsort.c"),
    os.path.join(ROOT, "src", "bsort_parallel.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bsort.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bsort\.h|bsort_internal\.h)"\s*$')


def read_stripped(path: str) -> str:
    lines = []
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            if LOCAL_INC_RE.match(line):
                continue
            lines.append(line)
    return "".join(lines).strip() + "\n"


def main() -> None:
    os.makedirs(os.path.dirname(OUT_PATH), exist_ok=True)
    with open(PUBLIC_H, "r", encoding="utf-8") as f:
        pub = f.read()

    banner = """/*
 * single_header/bsort.h - Single-Header Pure C11 (+ POSIX pthreads) Boost.Sort Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -pthread):
 *     In ONE .c file before including this header:
 *       #define BSORT_IMPLEMENTATION
 *       #include "bsort.h"
 *     In all other files:
 *       #include "bsort.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -pthread):
 *       #define BSORT_HEADER_ONLY
 *       #include "bsort.h"
 */
#ifdef BSORT_HEADER_ONLY
#  ifndef BSORT_STATIC
#    define BSORT_STATIC
#  endif
#  ifndef BSORT_IMPLEMENTATION
#    define BSORT_IMPLEMENTATION
#  endif
#endif

#if defined(BSORT_IMPLEMENTATION) && !defined(_XOPEN_SOURCE)
#  define _XOPEN_SOURCE 700
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BSORT_IMPLEMENTATION\n")
    parts.append("#ifndef BSORT_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BSORT_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BSORT_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bsort_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bsort_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BSORT_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BSORT_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
