#!/usr/bin/env python3
"""
Generates c/uuid/single_header/buuid.h from include/buuid.h and src/*.
Supports both stb-style (#define BUUID_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BUUID_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "buuid.h")
INTERNAL_H = os.path.join(ROOT, "src", "buuid_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "buuid.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "buuid.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(buuid\.h|buuid_internal\.h)"\s*$')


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
 * single_header/buuid.h - Single-Header Pure C11 Boost.UUID Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BUUID_IMPLEMENTATION
 *       #include "buuid.h"
 *     In all other files:
 *       #include "buuid.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BUUID_HEADER_ONLY
 *       #include "buuid.h"
 */
#ifdef BUUID_HEADER_ONLY
#  ifndef BUUID_STATIC
#    define BUUID_STATIC
#  endif
#  ifndef BUUID_IMPLEMENTATION
#    define BUUID_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BUUID_IMPLEMENTATION\n")
    parts.append("#ifndef BUUID_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BUUID_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BUUID_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin buuid_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End buuid_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BUUID_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BUUID_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
