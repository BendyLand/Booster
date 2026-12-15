#!/usr/bin/env python3
"""
Generates c/log/single_header/blog.h from include/blog.h and src/blog_*.
Supports both stb-style (#define BLOG_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BLOG_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "blog.h")
INTERNAL_H = os.path.join(ROOT, "src", "blog_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "blog_core.c"),
    os.path.join(ROOT, "src", "blog_async.c"),
    os.path.join(ROOT, "src", "blog_format.c"),
    os.path.join(ROOT, "src", "blog_sinks.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "blog.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(blog\.h|blog_internal\.h)"\s*$')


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
 * single_header/blog.h - Single-Header Pure C11 (+ POSIX pthreads) Boost.Log Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -pthread):
 *     In ONE .c file before including this header:
 *       #define BLOG_IMPLEMENTATION
 *       #include "blog.h"
 *     In all other files:
 *       #include "blog.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -pthread):
 *       #define BLOG_HEADER_ONLY
 *       #include "blog.h"
 */
#ifdef BLOG_HEADER_ONLY
#  ifndef BLOG_STATIC
#    define BLOG_STATIC
#  endif
#  ifndef BLOG_IMPLEMENTATION
#    define BLOG_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BLOG_IMPLEMENTATION\n")
    parts.append("#ifndef BLOG_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BLOG_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#define BLOG_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin blog_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End blog_internal.h --- */\n\n")

    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")
    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")

    parts.append("#endif /* BLOG_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BLOG_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
