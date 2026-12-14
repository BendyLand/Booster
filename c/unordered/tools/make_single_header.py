#!/usr/bin/env python3
"""
Generates c/unordered/single_header/bunord.h from include/bunord.h and src/*.
Supports both stb-style (#define BUNORD_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BUNORD_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bunord.h")
INTERNAL_H = os.path.join(ROOT, "src", "bunord_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bunord_hash.c"),
    os.path.join(ROOT, "src", "bunord_flat.c"),
    os.path.join(ROOT, "src", "bunord_node.c"),
    os.path.join(ROOT, "src", "bunord_concurrent.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bunord.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bunord\.h|bunord_internal\.h)"\s*$')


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
 * single_header/bunord.h - Single-Header Pure C Boost.Unordered + Container_Hash Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -pthread):
 *     In ONE .c file (before any system headers):
 *       #define BUNORD_IMPLEMENTATION
 *       #include "bunord.h"
 *     In all other files:
 *       #include "bunord.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -pthread):
 *       #define BUNORD_HEADER_ONLY
 *       #include "bunord.h"
 */
#ifdef BUNORD_HEADER_ONLY
#  ifndef BUNORD_STATIC
#    define BUNORD_STATIC
#  endif
#  ifndef BUNORD_IMPLEMENTATION
#    define BUNORD_IMPLEMENTATION
#  endif
#endif

#ifdef BUNORD_IMPLEMENTATION
#  ifndef _XOPEN_SOURCE
#    define _XOPEN_SOURCE 700
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BUNORD_IMPLEMENTATION\n")
    parts.append("#ifndef BUNORD_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BUNORD_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BUNORD_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bunord_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bunord_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BUNORD_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BUNORD_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
