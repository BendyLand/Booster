#!/usr/bin/env python3
"""
Generates c/program_options/single_header/bpo.h from include/bpo.h and src/*.
Supports both stb-style (#define BPO_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BPO_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bpo.h")
INTERNAL_H = os.path.join(ROOT, "src", "bpo_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bpo_desc.c"),
    os.path.join(ROOT, "src", "bpo_vm.c"),
    os.path.join(ROOT, "src", "bpo_parsers.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bpo.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bpo\.h|bpo_internal\.h)"\s*$')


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
 * single_header/bpo.h - Single-Header Pure C Boost.Program_options Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BPO_IMPLEMENTATION
 *       #include "bpo.h"
 *     In all other files:
 *       #include "bpo.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BPO_HEADER_ONLY
 *       #include "bpo.h"
 */
#ifdef BPO_HEADER_ONLY
#  ifndef BPO_STATIC
#    define BPO_STATIC
#  endif
#  ifndef BPO_IMPLEMENTATION
#    define BPO_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BPO_IMPLEMENTATION\n")
    parts.append("#ifndef BPO_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BPO_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BPO_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bpo_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bpo_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BPO_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BPO_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
