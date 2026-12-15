#!/usr/bin/env python3
"""
Generates c/bloom/single_header/bbloom.h from include/bbloom.h and src/*.
Supports both stb-style (#define BBLOOM_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BBLOOM_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bbloom.h")
INTERNAL_H = os.path.join(ROOT, "src", "bbloom_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bbloom_hash.c"),
    os.path.join(ROOT, "src", "bbloom_filter.c"),
    os.path.join(ROOT, "src", "bbloom_ops.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bbloom.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bbloom\.h|bbloom_internal\.h)"\s*$')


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
 * single_header/bbloom.h - Single-Header Pure C11 Boost.Bloom Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BBLOOM_IMPLEMENTATION
 *       #include "bbloom.h"
 *     In all other files:
 *       #include "bbloom.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BBLOOM_HEADER_ONLY
 *       #include "bbloom.h"
 */
#ifdef BBLOOM_HEADER_ONLY
#  ifndef BBLOOM_STATIC
#    define BBLOOM_STATIC
#  endif
#  ifndef BBLOOM_IMPLEMENTATION
#    define BBLOOM_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BBLOOM_IMPLEMENTATION\n")
    parts.append("#ifndef BBLOOM_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BBLOOM_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BBLOOM_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bbloom_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bbloom_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BBLOOM_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BBLOOM_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
