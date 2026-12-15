#!/usr/bin/env python3
"""
Generates c/circular_buffer/single_header/bcbuf.h from include/bcbuf.h and src/*.
Supports both stb-style (#define BCBUF_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BCBUF_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bcbuf.h")
INTERNAL_H = os.path.join(ROOT, "src", "bcbuf_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bcbuf_ring.c"),
    os.path.join(ROOT, "src", "bcbuf_vring.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bcbuf.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bcbuf\.h|bcbuf_internal\.h)"\s*$')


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
 * single_header/bcbuf.h - Single-Header Pure C11 Boost.Circular_Buffer Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file (before any system headers):
 *       #define BCBUF_IMPLEMENTATION
 *       #include "bcbuf.h"
 *     In all other files:
 *       #include "bcbuf.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BCBUF_HEADER_ONLY
 *       #include "bcbuf.h"
 */
#ifdef BCBUF_HEADER_ONLY
#  ifndef BCBUF_STATIC
#    define BCBUF_STATIC
#  endif
#  ifndef BCBUF_IMPLEMENTATION
#    define BCBUF_IMPLEMENTATION
#  endif
#endif

#ifdef BCBUF_IMPLEMENTATION
#  if !defined(_GNU_SOURCE)
#    define _GNU_SOURCE 1
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BCBUF_IMPLEMENTATION\n")
    parts.append("#ifndef BCBUF_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BCBUF_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#define BCBUF_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bcbuf_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bcbuf_internal.h --- */\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BCBUF_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BCBUF_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
