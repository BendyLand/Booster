#!/usr/bin/env python3
"""
Generates c/container/single_header/bcont.h from include/bcont.h and src/*.
Supports both stb-style (#define BCONT_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BCONT_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bcont.h")
INTERNAL_H = os.path.join(ROOT, "src", "bcont_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bcont_pmr.c"),
    os.path.join(ROOT, "src", "bcont_vec.c"),
    os.path.join(ROOT, "src", "bcont_list_deque.c"),
    os.path.join(ROOT, "src", "bcont_assoc.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bcont.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bcont\.h|bcont_internal\.h)"\s*$')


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
 * single_header/bcont.h - Single-Header Pure C Boost.Container Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BCONT_IMPLEMENTATION
 *       #include "bcont.h"
 *     In all other files:
 *       #include "bcont.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BCONT_HEADER_ONLY
 *       #include "bcont.h"
 */
#ifdef BCONT_HEADER_ONLY
#  ifndef BCONT_STATIC
#    define BCONT_STATIC
#  endif
#  ifndef BCONT_IMPLEMENTATION
#    define BCONT_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BCONT_IMPLEMENTATION\n")
    parts.append("#ifndef BCONT_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BCONT_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BCONT_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bcont_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bcont_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BCONT_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BCONT_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
