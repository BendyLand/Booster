#!/usr/bin/env python3
"""
Generates c/dynamic_bitset/single_header/bdbitset.h from include/bdbitset.h and src/*.
Supports both stb-style (#define BDBITSET_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BDBITSET_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bdbitset.h")
INTERNAL_H = os.path.join(ROOT, "src", "bdbitset_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bdbitset_core.c"),
    os.path.join(ROOT, "src", "bdbitset_ops.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bdbitset.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bdbitset\.h|bdbitset_internal\.h)"\s*$')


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
 * single_header/bdbitset.h - Single-Header Pure C11 Boost.Dynamic_Bitset Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BDBITSET_IMPLEMENTATION
 *       #include "bdbitset.h"
 *     In all other files:
 *       #include "bdbitset.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BDBITSET_HEADER_ONLY
 *       #include "bdbitset.h"
 */
#ifdef BDBITSET_HEADER_ONLY
#  ifndef BDBITSET_STATIC
#    define BDBITSET_STATIC
#  endif
#  ifndef BDBITSET_IMPLEMENTATION
#    define BDBITSET_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BDBITSET_IMPLEMENTATION\n")
    parts.append("#ifndef BDBITSET_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BDBITSET_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BDBITSET_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bdbitset_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bdbitset_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BDBITSET_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BDBITSET_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
