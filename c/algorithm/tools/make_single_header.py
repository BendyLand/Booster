#!/usr/bin/env python3
"""
Generates c/algorithm/single_header/balgo.h from include/balgo.h and src/*.
Supports both stb-style (#define BALGO_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BALGO_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "balgo.h")
INTERNAL_H = os.path.join(ROOT, "src", "balgo_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "balgo_search.c"),
    os.path.join(ROOT, "src", "balgo_sequence.c"),
    os.path.join(ROOT, "src", "balgo_numeric_util.c"),
    os.path.join(ROOT, "src", "balgo_string.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "balgo.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(balgo\.h|balgo_internal\.h)"\s*$')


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
 * single_header/balgo.h - Single-Header Pure C Boost.Algorithm Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BALGO_IMPLEMENTATION
 *       #include "balgo.h"
 *     In all other files:
 *       #include "balgo.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BALGO_HEADER_ONLY
 *       #include "balgo.h"
 */
#ifdef BALGO_HEADER_ONLY
#  ifndef BALGO_STATIC
#    define BALGO_STATIC
#  endif
#  ifndef BALGO_IMPLEMENTATION
#    define BALGO_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BALGO_IMPLEMENTATION\n")
    parts.append("#ifndef BALGO_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BALGO_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BALGO_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin balgo_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End balgo_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BALGO_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BALGO_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
