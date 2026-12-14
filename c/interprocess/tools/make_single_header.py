#!/usr/bin/env python3
"""
Generates c/interprocess/single_header/bipc.h from include/bipc.h and src/*.
Supports both stb-style (#define BIPC_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BIPC_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bipc.h")
INTERNAL_H = os.path.join(ROOT, "src", "bipc_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bipc_shm.c"),
    os.path.join(ROOT, "src", "bipc_sync.c"),
    os.path.join(ROOT, "src", "bipc_managed.c"),
    os.path.join(ROOT, "src", "bipc_mq.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bipc.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bipc\.h|bipc_internal\.h)"\s*$')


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
 * single_header/bipc.h - Single-Header Pure C Boost.Interprocess Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -pthread):
 *     In ONE .c file (before any system headers):
 *       #define BIPC_IMPLEMENTATION
 *       #include "bipc.h"
 *     In all other files:
 *       #include "bipc.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -pthread):
 *       #define BIPC_HEADER_ONLY
 *       #include "bipc.h"
 */
#ifdef BIPC_HEADER_ONLY
#  ifndef BIPC_STATIC
#    define BIPC_STATIC
#  endif
#  ifndef BIPC_IMPLEMENTATION
#    define BIPC_IMPLEMENTATION
#  endif
#endif

#ifdef BIPC_IMPLEMENTATION
#  ifndef _XOPEN_SOURCE
#    define _XOPEN_SOURCE 700
#  endif
#  ifndef _DEFAULT_SOURCE
#    define _DEFAULT_SOURCE 1
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BIPC_IMPLEMENTATION\n")
    parts.append("#ifndef BIPC_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BIPC_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BIPC_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bipc_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bipc_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BIPC_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BIPC_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
