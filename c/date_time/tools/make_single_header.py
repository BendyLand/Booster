#!/usr/bin/env python3
"""
Generates c/date_time/single_header/bdt.h from include/bdt.h and src/*.
Supports both stb-style (#define BDT_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BDT_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bdt.h")
INTERNAL_H = os.path.join(ROOT, "src", "bdt_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bdt.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bdt.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bdt\.h|bdt_internal\.h)"\s*$')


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
 * single_header/bdt.h - Single-Header Pure C11 Boost.Date_Time Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BDT_IMPLEMENTATION
 *       #include "bdt.h"
 *     In all other files:
 *       #include "bdt.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BDT_HEADER_ONLY
 *       #include "bdt.h"
 */
#ifdef BDT_HEADER_ONLY
#  ifndef BDT_STATIC
#    define BDT_STATIC
#  endif
#  ifndef BDT_IMPLEMENTATION
#    define BDT_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BDT_IMPLEMENTATION\n")
    parts.append("#ifndef BDT_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BDT_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BDT_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bdt_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bdt_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BDT_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BDT_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
