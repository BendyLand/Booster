#!/usr/bin/env python3
"""
Generates c/multiprecision/single_header/bmp.h from include/bmp.h and src/*.
Supports both stb-style (#define BMP_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BMP_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bmp.h")
INTERNAL_H = os.path.join(ROOT, "src", "bmp_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bmp_core.c"),
    os.path.join(ROOT, "src", "bmp_arith.c"),
    os.path.join(ROOT, "src", "bmp_numtheory_io.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bmp.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bmp\.h|bmp_internal\.h)"\s*$')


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
 * single_header/bmp.h - Single-Header Pure C11 Boost.Multiprecision (cpp_int) Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BMP_IMPLEMENTATION
 *       #include "bmp.h"
 *     In all other files:
 *       #include "bmp.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BMP_HEADER_ONLY
 *       #include "bmp.h"
 */
#ifdef BMP_HEADER_ONLY
#  ifndef BMP_STATIC
#    define BMP_STATIC
#  endif
#  ifndef BMP_IMPLEMENTATION
#    define BMP_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BMP_IMPLEMENTATION\n")
    parts.append("#ifndef BMP_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BMP_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BMP_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bmp_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bmp_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BMP_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BMP_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
