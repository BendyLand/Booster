#!/usr/bin/env python3
"""
Generates c/beast/single_header/bbeast.h from include/bbeast.h and src/*.
Supports both stb-style (#define BBEAST_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BBEAST_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bbeast.h")
INTERNAL_H = os.path.join(ROOT, "src", "bbeast_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bbeast_http.c"),
    os.path.join(ROOT, "src", "bbeast_ws.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bbeast.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bbeast\.h|bbeast_internal\.h)"\s*$')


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
 * single_header/bbeast.h - Single-Header Pure C Boost.Beast Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BBEAST_IMPLEMENTATION
 *       #include "bbeast.h"
 *     In all other files:
 *       #include "bbeast.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BBEAST_HEADER_ONLY
 *       #include "bbeast.h"
 */
#ifdef BBEAST_HEADER_ONLY
#  ifndef BBEAST_STATIC
#    define BBEAST_STATIC
#  endif
#  ifndef BBEAST_IMPLEMENTATION
#    define BBEAST_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BBEAST_IMPLEMENTATION\n")
    parts.append("#ifndef BBEAST_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BBEAST_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BBEAST_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bbeast_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bbeast_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BBEAST_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BBEAST_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
