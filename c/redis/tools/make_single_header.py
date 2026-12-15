#!/usr/bin/env python3
"""
Generates c/redis/single_header/bredis.h from include/bredis.h and src/*.
Supports both stb-style (#define BREDIS_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BREDIS_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bredis.h")
INTERNAL_H = os.path.join(ROOT, "src", "bredis_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bredis_parser.c"),
    os.path.join(ROOT, "src", "bredis_session.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bredis.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bredis\.h|bredis_internal\.h)"\s*$')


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
 * single_header/bredis.h - Single-Header Pure C11 Boost.Redis Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BREDIS_IMPLEMENTATION
 *       #include "bredis.h"
 *     In all other files:
 *       #include "bredis.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BREDIS_HEADER_ONLY
 *       #include "bredis.h"
 */
#ifdef BREDIS_HEADER_ONLY
#  ifndef BREDIS_STATIC
#    define BREDIS_STATIC
#  endif
#  ifndef BREDIS_IMPLEMENTATION
#    define BREDIS_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BREDIS_IMPLEMENTATION\n")
    parts.append("#ifndef BREDIS_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BREDIS_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BREDIS_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bredis_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bredis_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BREDIS_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BREDIS_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
