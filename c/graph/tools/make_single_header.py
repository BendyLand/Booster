#!/usr/bin/env python3
"""
Generates c/graph/single_header/bgraph.h from include/bgraph.h and src/*.
Supports both stb-style (#define BGRAPH_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BGRAPH_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bgraph.h")
INTERNAL_H = os.path.join(ROOT, "src", "bgraph_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bgraph_repr.c"),
    os.path.join(ROOT, "src", "bgraph_traverse.c"),
    os.path.join(ROOT, "src", "bgraph_paths_mst.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bgraph.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bgraph\.h|bgraph_internal\.h)"\s*$')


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
 * single_header/bgraph.h - Single-Header Pure C11 Boost.Graph Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BGRAPH_IMPLEMENTATION
 *       #include "bgraph.h"
 *     In all other files:
 *       #include "bgraph.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BGRAPH_HEADER_ONLY
 *       #include "bgraph.h"
 */
#ifdef BGRAPH_HEADER_ONLY
#  ifndef BGRAPH_STATIC
#    define BGRAPH_STATIC
#  endif
#  ifndef BGRAPH_IMPLEMENTATION
#    define BGRAPH_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BGRAPH_IMPLEMENTATION\n")
    parts.append("#ifndef BGRAPH_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BGRAPH_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BGRAPH_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bgraph_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bgraph_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BGRAPH_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BGRAPH_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
