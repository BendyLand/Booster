#!/usr/bin/env python3
"""
Generates c/filesystem/single_header/bfs.h from include/bfs.h and src/*.
Supports both stb-style (#define BFS_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BFS_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bfs.h")
INTERNAL_H = os.path.join(ROOT, "src", "bfs_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bfs_path.c"),
    os.path.join(ROOT, "src", "bfs_ops.c"),
    os.path.join(ROOT, "src", "bfs_dir.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bfs.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bfs\.h|bfs_internal\.h)"\s*$')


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
 * single_header/bfs.h - Single-Header Pure C Boost.Filesystem Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file (before any system headers):
 *       #define BFS_IMPLEMENTATION
 *       #include "bfs.h"
 *     In all other files:
 *       #include "bfs.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BFS_HEADER_ONLY
 *       #include "bfs.h"
 */
#ifdef BFS_HEADER_ONLY
#  ifndef BFS_STATIC
#    define BFS_STATIC
#  endif
#  ifndef BFS_IMPLEMENTATION
#    define BFS_IMPLEMENTATION
#  endif
#endif

#ifdef BFS_IMPLEMENTATION
#  ifndef _XOPEN_SOURCE
#    define _XOPEN_SOURCE 700
#  endif
#  ifndef _DEFAULT_SOURCE
#    define _DEFAULT_SOURCE 1
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BFS_IMPLEMENTATION\n")
    parts.append("#ifndef BFS_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BFS_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BFS_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bfs_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bfs_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BFS_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BFS_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
