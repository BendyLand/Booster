#!/usr/bin/env python3
"""
Generates c/regex/single_header/bregex.h from include/bregex.h and src/*.
Supports both stb-style (#define BREGEX_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BREGEX_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bregex.h")
INTERNAL_H = os.path.join(ROOT, "src", "bregex_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bregex_compile.c"),
    os.path.join(ROOT, "src", "bregex_match.c"),
    os.path.join(ROOT, "src", "bregex_replace.c"),
    os.path.join(ROOT, "src", "bregex_posix.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bregex.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bregex\.h|bregex_internal\.h)"\s*$')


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
 * single_header/bregex.h - Single-Header Pure C Boost.Regex Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BREGEX_IMPLEMENTATION
 *       #include "bregex.h"
 *     In all other files:
 *       #include "bregex.h"
 *
 *   Option B (Pure header-only / static inline-able in single TU):
 *       #define BREGEX_HEADER_ONLY
 *       #include "bregex.h"
 */
#ifdef BREGEX_HEADER_ONLY
#  ifndef BREGEX_STATIC
#    define BREGEX_STATIC
#  endif
#  ifndef BREGEX_IMPLEMENTATION
#    define BREGEX_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BREGEX_IMPLEMENTATION\n")
    parts.append("#ifndef BREGEX_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BREGEX_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BREGEX_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bregex_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bregex_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BREGEX_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BREGEX_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
