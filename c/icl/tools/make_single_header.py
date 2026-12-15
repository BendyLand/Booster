#!/usr/bin/env python3
"""
Generates c/icl/single_header/bicl.h from include/bicl.h and src/*.
Supports both stb-style (#define BICL_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BICL_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bicl.h")
INTERNAL_H = os.path.join(ROOT, "src", "bicl_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bicl_interval.c"),
    os.path.join(ROOT, "src", "bicl_set.c"),
    os.path.join(ROOT, "src", "bicl_map.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bicl.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bicl\.h|bicl_internal\.h)"\s*$')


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
 * single_header/bicl.h - Single-Header Pure C11 Boost.ICL Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BICL_IMPLEMENTATION
 *       #include "bicl.h"
 *     In all other files:
 *       #include "bicl.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BICL_HEADER_ONLY
 *       #include "bicl.h"
 */
#ifdef BICL_HEADER_ONLY
#  ifndef BICL_STATIC
#    define BICL_STATIC
#  endif
#  ifndef BICL_IMPLEMENTATION
#    define BICL_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BICL_IMPLEMENTATION\n")
    parts.append("#ifndef BICL_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BICL_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BICL_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bicl_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bicl_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BICL_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BICL_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
