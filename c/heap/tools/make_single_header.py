#!/usr/bin/env python3
"""
Generates c/heap/single_header/bheap.h from include/bheap.h and src/*.
Supports both stb-style (#define BHEAP_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BHEAP_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bheap.h")
INTERNAL_H = os.path.join(ROOT, "src", "bheap_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bheap_common.c"),
    os.path.join(ROOT, "src", "bheap_pairing.c"),
    os.path.join(ROOT, "src", "bheap_dary.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bheap.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bheap\.h|bheap_internal\.h)"\s*$')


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
 * single_header/bheap.h - Single-Header Pure C11 Boost.Heap Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BHEAP_IMPLEMENTATION
 *       #include "bheap.h"
 *     In all other files:
 *       #include "bheap.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BHEAP_HEADER_ONLY
 *       #include "bheap.h"
 */
#ifdef BHEAP_HEADER_ONLY
#  ifndef BHEAP_STATIC
#    define BHEAP_STATIC
#  endif
#  ifndef BHEAP_IMPLEMENTATION
#    define BHEAP_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BHEAP_IMPLEMENTATION\n")
    parts.append("#ifndef BHEAP_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BHEAP_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#define BHEAP_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bheap_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bheap_internal.h --- */\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BHEAP_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BHEAP_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
