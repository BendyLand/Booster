#!/usr/bin/env python3
"""
Generates c/qvm/single_header/bqvm.h from include/bqvm.h and src/*.
Supports both stb-style (#define BQVM_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BQVM_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bqvm.h")
INTERNAL_H = os.path.join(ROOT, "src", "bqvm_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bqvm_vec.c"),
    os.path.join(ROOT, "src", "bqvm_mat.c"),
    os.path.join(ROOT, "src", "bqvm_quat.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bqvm.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bqvm\.h|bqvm_internal\.h)"\s*$')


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
 * single_header/bqvm.h - Single-Header Pure C11 Boost.QVM Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BQVM_IMPLEMENTATION
 *       #include "bqvm.h"
 *     In all other files:
 *       #include "bqvm.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BQVM_HEADER_ONLY
 *       #include "bqvm.h"
 */
#ifdef BQVM_HEADER_ONLY
#  ifndef BQVM_STATIC
#    define BQVM_STATIC
#  endif
#  ifndef BQVM_IMPLEMENTATION
#    define BQVM_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BQVM_IMPLEMENTATION\n")
    parts.append("#ifndef BQVM_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BQVM_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BQVM_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bqvm_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bqvm_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BQVM_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BQVM_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
