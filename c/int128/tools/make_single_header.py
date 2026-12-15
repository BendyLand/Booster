#!/usr/bin/env python3
"""
Generates c/int128/single_header/bi128.h from include/bi128.h and src/*.
Supports both stb-style (#define BI128_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BI128_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bi128.h")
INTERNAL_H = os.path.join(ROOT, "src", "bi128_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bi128_arith.c"),
    os.path.join(ROOT, "src", "bi128_bits_conv.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bi128.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bi128\.h|bi128_internal\.h)"\s*$')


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
 * single_header/bi128.h - Single-Header Pure C11 Boost.Int128 Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BI128_IMPLEMENTATION
 *       #include "bi128.h"
 *     In all other files:
 *       #include "bi128.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BI128_HEADER_ONLY
 *       #include "bi128.h"
 */
#ifdef BI128_HEADER_ONLY
#  ifndef BI128_STATIC
#    define BI128_STATIC
#  endif
#  ifndef BI128_IMPLEMENTATION
#    define BI128_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BI128_IMPLEMENTATION\n")
    parts.append("#ifndef BI128_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BI128_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BI128_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bi128_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bi128_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BI128_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BI128_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
