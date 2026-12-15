#!/usr/bin/env python3
"""
Generates c/charconv/single_header/bcharconv.h from include/bcharconv.h and src/*.
Supports both stb-style (#define BCHARCONV_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BCHARCONV_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bcharconv.h")
INTERNAL_H = os.path.join(ROOT, "src", "bcharconv_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bcharconv_tables.c"),
    os.path.join(ROOT, "src", "bcharconv_int.c"),
    os.path.join(ROOT, "src", "bcharconv_float_to.c"),
    os.path.join(ROOT, "src", "bcharconv_float_from.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bcharconv.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bcharconv\.h|bcharconv_internal\.h)"\s*$')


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
 * single_header/bcharconv.h - Single-Header Pure C11 Boost.Charconv Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BCHARCONV_IMPLEMENTATION
 *       #include "bcharconv.h"
 *     In all other files:
 *       #include "bcharconv.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BCHARCONV_HEADER_ONLY
 *       #include "bcharconv.h"
 */
#ifdef BCHARCONV_HEADER_ONLY
#  ifndef BCHARCONV_STATIC
#    define BCHARCONV_STATIC
#  endif
#  ifndef BCHARCONV_IMPLEMENTATION
#    define BCHARCONV_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BCHARCONV_IMPLEMENTATION\n")
    parts.append("#ifndef BCHARCONV_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BCHARCONV_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BCHARCONV_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bcharconv_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bcharconv_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BCHARCONV_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BCHARCONV_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
