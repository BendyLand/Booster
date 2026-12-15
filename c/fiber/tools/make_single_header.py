#!/usr/bin/env python3
"""
Generates c/fiber/single_header/bfiber.h from include/bfiber.h and src/*.
Supports both stb-style (#define BFIBER_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BFIBER_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bfiber.h")
INTERNAL_H = os.path.join(ROOT, "src", "bfiber_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bfiber_ctx.c"),
    os.path.join(ROOT, "src", "bfiber_sched.c"),
    os.path.join(ROOT, "src", "bfiber_sync.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bfiber.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bfiber\.h|bfiber_internal\.h)"\s*$')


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
 * single_header/bfiber.h - Single-Header Pure C11 Boost.Fiber Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BFIBER_IMPLEMENTATION
 *       #include "bfiber.h"
 *     In all other files:
 *       #include "bfiber.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BFIBER_HEADER_ONLY
 *       #include "bfiber.h"
 */
#ifdef BFIBER_HEADER_ONLY
#  ifndef BFIBER_STATIC
#    define BFIBER_STATIC
#  endif
#  ifndef BFIBER_IMPLEMENTATION
#    define BFIBER_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BFIBER_IMPLEMENTATION\n")
    parts.append("#ifndef BFIBER_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BFIBER_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BFIBER_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bfiber_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bfiber_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BFIBER_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BFIBER_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
