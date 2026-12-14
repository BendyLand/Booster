#!/usr/bin/env python3
"""
Generates c/lockfree/single_header/blf.h from include/blf.h and src/*.
Supports both stb-style (#define BLF_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BLF_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "blf.h")
INTERNAL_H = os.path.join(ROOT, "src", "blf_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "blf_queues_stack.c"),
    os.path.join(ROOT, "src", "blf_ring.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "blf.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(blf\.h|blf_internal\.h)"\s*$')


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
 * single_header/blf.h - Single-Header Pure C11 Boost.Lockfree + Circular_Buffer Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BLF_IMPLEMENTATION
 *       #include "blf.h"
 *     In all other files:
 *       #include "blf.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BLF_HEADER_ONLY
 *       #include "blf.h"
 */
#ifdef BLF_HEADER_ONLY
#  ifndef BLF_STATIC
#    define BLF_STATIC
#  endif
#  ifndef BLF_IMPLEMENTATION
#    define BLF_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BLF_IMPLEMENTATION\n")
    parts.append("#ifndef BLF_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BLF_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BLF_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin blf_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End blf_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BLF_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BLF_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
