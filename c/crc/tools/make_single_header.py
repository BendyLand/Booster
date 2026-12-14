#!/usr/bin/env python3
"""
Generates c/crc/single_header/bcrc.h from include/bcrc.h and src/*.
Supports both stb-style (#define BCRC_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BCRC_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bcrc.h")
INTERNAL_H = os.path.join(ROOT, "src", "bcrc_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bcrc.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bcrc.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bcrc\.h|bcrc_internal\.h)"\s*$')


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
 * single_header/bcrc.h - Single-Header Pure C11 Boost.CRC Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BCRC_IMPLEMENTATION
 *       #include "bcrc.h"
 *     In all other files:
 *       #include "bcrc.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BCRC_HEADER_ONLY
 *       #include "bcrc.h"
 */
#ifdef BCRC_HEADER_ONLY
#  ifndef BCRC_STATIC
#    define BCRC_STATIC
#  endif
#  ifndef BCRC_IMPLEMENTATION
#    define BCRC_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BCRC_IMPLEMENTATION\n")
    parts.append("#ifndef BCRC_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BCRC_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BCRC_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bcrc_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bcrc_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BCRC_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BCRC_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
