#!/usr/bin/env python3
"""
Generates c/hash2/single_header/bhash2.h from include/bhash2.h and src/*.
Supports both stb-style (#define BHASH2_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BHASH2_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bhash2.h")
INTERNAL_H = os.path.join(ROOT, "src", "bhash2_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bhash2_fast.c"),
    os.path.join(ROOT, "src", "bhash2_crypto.c"),
    os.path.join(ROOT, "src", "bhash2_append.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bhash2.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bhash2\.h|bhash2_internal\.h)"\s*$')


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
 * single_header/bhash2.h - Single-Header Pure C11 Boost.Hash2 Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BHASH2_IMPLEMENTATION
 *       #include "bhash2.h"
 *     In all other files:
 *       #include "bhash2.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BHASH2_HEADER_ONLY
 *       #include "bhash2.h"
 */
#ifdef BHASH2_HEADER_ONLY
#  ifndef BHASH2_STATIC
#    define BHASH2_STATIC
#  endif
#  ifndef BHASH2_IMPLEMENTATION
#    define BHASH2_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BHASH2_IMPLEMENTATION\n")
    parts.append("#ifndef BHASH2_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BHASH2_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BHASH2_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bhash2_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bhash2_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BHASH2_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BHASH2_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
