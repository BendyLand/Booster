#!/usr/bin/env python3
"""
Generates c/process/single_header/bproc.h from include/bproc.h and src/*.
Supports both stb-style (#define BPROC_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BPROC_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bproc.h")
INTERNAL_H = os.path.join(ROOT, "src", "bproc_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bproc_env.c"),
    os.path.join(ROOT, "src", "bproc_pipe.c"),
    os.path.join(ROOT, "src", "bproc_process.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bproc.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bproc\.h|bproc_internal\.h)"\s*$')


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
 * single_header/bproc.h - Single-Header Pure C Boost.Process Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file (before any system headers):
 *       #define BPROC_IMPLEMENTATION
 *       #include "bproc.h"
 *     In all other files:
 *       #include "bproc.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BPROC_HEADER_ONLY
 *       #include "bproc.h"
 */
#ifdef BPROC_HEADER_ONLY
#  ifndef BPROC_STATIC
#    define BPROC_STATIC
#  endif
#  ifndef BPROC_IMPLEMENTATION
#    define BPROC_IMPLEMENTATION
#  endif
#endif

#ifdef BPROC_IMPLEMENTATION
#  ifndef _XOPEN_SOURCE
#    define _XOPEN_SOURCE 700
#  endif
#  ifndef _DEFAULT_SOURCE
#    define _DEFAULT_SOURCE 1
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BPROC_IMPLEMENTATION\n")
    parts.append("#ifndef BPROC_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BPROC_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BPROC_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bproc_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bproc_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BPROC_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BPROC_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
