#!/usr/bin/env python3
"""
Generates c/test/single_header/btest.h from include/btest.h and src/*.
Supports both stb-style (#define BTEST_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BTEST_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "btest.h")
INTERNAL_H = os.path.join(ROOT, "src", "btest_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "btest_runner.c"),
    os.path.join(ROOT, "src", "btest_assert_diff.c"),
    os.path.join(ROOT, "src", "btest_prop_bench.c"),
    os.path.join(ROOT, "src", "btest_report.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "btest.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(btest\.h|btest_internal\.h)"\s*$')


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
 * single_header/btest.h - Single-Header Pure C11 Boost.Test Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BTEST_IMPLEMENTATION
 *       #include "btest.h"
 *     In all other files:
 *       #include "btest.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BTEST_HEADER_ONLY
 *       #include "btest.h"
 */
#ifdef BTEST_HEADER_ONLY
#  ifndef BTEST_STATIC
#    define BTEST_STATIC
#  endif
#  ifndef BTEST_IMPLEMENTATION
#    define BTEST_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BTEST_IMPLEMENTATION\n")
    parts.append("#ifndef BTEST_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BTEST_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#define BTEST_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin btest_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End btest_internal.h --- */\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BTEST_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BTEST_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
