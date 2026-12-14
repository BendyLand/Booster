#!/usr/bin/env python3
"""
Generates c/random/single_header/brand.h from include/brand.h and src/*.
Supports both stb-style (#define BRAND_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BRAND_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "brand.h")
INTERNAL_H = os.path.join(ROOT, "src", "brand_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "brand.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "brand.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(brand\.h|brand_internal\.h)"\s*$')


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
 * single_header/brand.h - Single-Header Pure C11 Boost.Random Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BRAND_IMPLEMENTATION
 *       #include "brand.h"
 *     In all other files:
 *       #include "brand.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BRAND_HEADER_ONLY
 *       #include "brand.h"
 */
#ifdef BRAND_HEADER_ONLY
#  ifndef BRAND_STATIC
#    define BRAND_STATIC
#  endif
#  ifndef BRAND_IMPLEMENTATION
#    define BRAND_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BRAND_IMPLEMENTATION\n")
    parts.append("#ifndef BRAND_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BRAND_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BRAND_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin brand_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End brand_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BRAND_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BRAND_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
