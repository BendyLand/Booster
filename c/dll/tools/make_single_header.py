#!/usr/bin/env python3
"""
Generates c/dll/single_header/bdll.h from include/bdll.h and src/*.
Supports both stb-style (#define BDLL_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BDLL_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bdll.h")
INTERNAL_H = os.path.join(ROOT, "src", "bdll_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bdll_location.c"),
    os.path.join(ROOT, "src", "bdll_lib.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bdll.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bdll\.h|bdll_internal\.h)"\s*$')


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
 * single_header/bdll.h - Single-Header Pure C11 Boost.DLL Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -ldl):
 *     In ONE .c file (before any system headers):
 *       #define BDLL_IMPLEMENTATION
 *       #include "bdll.h"
 *     In all other files:
 *       #include "bdll.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -ldl):
 *       #define BDLL_HEADER_ONLY
 *       #include "bdll.h"
 */
#ifdef BDLL_HEADER_ONLY
#  ifndef BDLL_STATIC
#    define BDLL_STATIC
#  endif
#  ifndef BDLL_IMPLEMENTATION
#    define BDLL_IMPLEMENTATION
#  endif
#endif

#ifdef BDLL_IMPLEMENTATION
#  if !defined(_GNU_SOURCE)
#    define _GNU_SOURCE 1
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BDLL_IMPLEMENTATION\n")
    parts.append("#ifndef BDLL_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BDLL_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#define BDLL_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bdll_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bdll_internal.h --- */\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BDLL_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BDLL_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
