#!/usr/bin/env python3
"""
Generates c/geometry/single_header/bgeom.h from include/bgeom.h and src/*.
Supports both stb-style (#define BGEOM_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BGEOM_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bgeom.h")
INTERNAL_H = os.path.join(ROOT, "src", "bgeom_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bgeom_prim_poly.c"),
    os.path.join(ROOT, "src", "bgeom_boolean.c"),
    os.path.join(ROOT, "src", "bgeom_rtree.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bgeom.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bgeom\.h|bgeom_internal\.h)"\s*$')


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
 * single_header/bgeom.h - Single-Header Pure C11 Boost.Geometry Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BGEOM_IMPLEMENTATION
 *       #include "bgeom.h"
 *     In all other files:
 *       #include "bgeom.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BGEOM_HEADER_ONLY
 *       #include "bgeom.h"
 */
#ifdef BGEOM_HEADER_ONLY
#  ifndef BGEOM_STATIC
#    define BGEOM_STATIC
#  endif
#  ifndef BGEOM_IMPLEMENTATION
#    define BGEOM_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BGEOM_IMPLEMENTATION\n")
    parts.append("#ifndef BGEOM_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BGEOM_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BGEOM_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bgeom_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bgeom_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BGEOM_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BGEOM_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
