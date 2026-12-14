#!/usr/bin/env python3
"""
Generates c/json/single_header/bjson.h from include/bjson.h and src/*.
Supports both stb-style (#define BJSON_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BJSON_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bjson.h")
INTERNAL_H = os.path.join(ROOT, "src", "bjson_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bjson_dom.c"),
    os.path.join(ROOT, "src", "bjson_parser.c"),
    os.path.join(ROOT, "src", "bjson_serialize_ptr.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bjson.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bjson\.h|bjson_internal\.h)"\s*$')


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
 * single_header/bjson.h - Single-Header Pure C Boost.JSON Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BJSON_IMPLEMENTATION
 *       #include "bjson.h"
 *     In all other files:
 *       #include "bjson.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BJSON_HEADER_ONLY
 *       #include "bjson.h"
 */
#ifdef BJSON_HEADER_ONLY
#  ifndef BJSON_STATIC
#    define BJSON_STATIC
#  endif
#  ifndef BJSON_IMPLEMENTATION
#    define BJSON_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BJSON_IMPLEMENTATION\n")
    parts.append("#ifndef BJSON_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BJSON_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BJSON_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bjson_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bjson_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BJSON_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BJSON_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
