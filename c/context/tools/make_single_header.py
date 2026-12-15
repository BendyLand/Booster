#!/usr/bin/env python3
"""
Generates c/context/single_header/bctx.h from include/bctx.h and src/*.
Supports both stb-style (#define BCTX_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BCTX_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bctx.h")
INTERNAL_H = os.path.join(ROOT, "src", "bctx_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bctx_fcontext.c"),
    os.path.join(ROOT, "src", "bctx_stack.c"),
    os.path.join(ROOT, "src", "bctx_coro.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bctx.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bctx\.h|bctx_internal\.h)"\s*$')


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
 * single_header/bctx.h - Single-Header Pure C11 Boost.Context Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BCTX_IMPLEMENTATION
 *       #include "bctx.h"
 *     In all other files:
 *       #include "bctx.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BCTX_HEADER_ONLY
 *       #include "bctx.h"
 */
#ifdef BCTX_HEADER_ONLY
#  ifndef BCTX_STATIC
#    define BCTX_STATIC
#  endif
#  ifndef BCTX_IMPLEMENTATION
#    define BCTX_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BCTX_IMPLEMENTATION\n")
    parts.append("#ifndef BCTX_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BCTX_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BCTX_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bctx_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bctx_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BCTX_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BCTX_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
