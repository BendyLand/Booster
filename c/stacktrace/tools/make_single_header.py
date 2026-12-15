#!/usr/bin/env python3
"""
Generates c/stacktrace/single_header/bstack.h from include/bstack.h and src/*.
Supports both stb-style (#define BSTACK_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BSTACK_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bstack.h")
INTERNAL_H = os.path.join(ROOT, "src", "bstack_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bstack_capture.c"),
    os.path.join(ROOT, "src", "bstack_resolve.c"),
    os.path.join(ROOT, "src", "bstack_safedump.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bstack.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bstack\.h|bstack_internal\.h)"\s*$')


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
 * single_header/bstack.h - Single-Header Pure C11 Boost.Stacktrace Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -ldl, optionally -rdynamic):
 *     In ONE .c file (before any system headers):
 *       #define BSTACK_IMPLEMENTATION
 *       #include "bstack.h"
 *     In all other files:
 *       #include "bstack.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -ldl):
 *       #define BSTACK_HEADER_ONLY
 *       #include "bstack.h"
 */
#ifdef BSTACK_HEADER_ONLY
#  ifndef BSTACK_STATIC
#    define BSTACK_STATIC
#  endif
#  ifndef BSTACK_IMPLEMENTATION
#    define BSTACK_IMPLEMENTATION
#  endif
#endif

#ifdef BSTACK_IMPLEMENTATION
#  if !defined(_GNU_SOURCE)
#    define _GNU_SOURCE 1
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BSTACK_IMPLEMENTATION\n")
    parts.append("#ifndef BSTACK_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BSTACK_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#define BSTACK_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bstack_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bstack_internal.h --- */\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BSTACK_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BSTACK_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
