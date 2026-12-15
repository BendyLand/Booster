#!/usr/bin/env python3
"""
Generates c/mqtt5/single_header/bmqtt5.h from include/bmqtt5.h and src/*.
Supports both stb-style (#define BMQTT5_IMPLEMENTATION in one .c file)
and pure single-TU header-only (#define BMQTT5_HEADER_ONLY before #include).
"""

import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_H = os.path.join(ROOT, "include", "bmqtt5.h")
INTERNAL_H = os.path.join(ROOT, "src", "bmqtt5_internal.h")
SOURCES = [
    os.path.join(ROOT, "src", "bmqtt5_primitives.c"),
    os.path.join(ROOT, "src", "bmqtt5_packets.c"),
    os.path.join(ROOT, "src", "bmqtt5_session.c"),
]
OUT_PATH = os.path.join(ROOT, "single_header", "bmqtt5.h")

LOCAL_INC_RE = re.compile(r'^\s*#\s*include\s*"(bmqtt5\.h|bmqtt5_internal\.h)"\s*$')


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
 * single_header/bmqtt5.h - Single-Header Pure C11 Boost.MQTT5 Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BMQTT5_IMPLEMENTATION
 *       #include "bmqtt5.h"
 *     In all other files:
 *       #include "bmqtt5.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BMQTT5_HEADER_ONLY
 *       #include "bmqtt5.h"
 */
#ifdef BMQTT5_HEADER_ONLY
#  ifndef BMQTT5_STATIC
#    define BMQTT5_STATIC
#  endif
#  ifndef BMQTT5_IMPLEMENTATION
#    define BMQTT5_IMPLEMENTATION
#  endif
#endif

"""

    parts = [banner, pub.strip(), "\n\n"]
    parts.append("#ifdef BMQTT5_IMPLEMENTATION\n")
    parts.append("#ifndef BMQTT5_IMPLEMENTATION_INCLUDED\n")
    parts.append("#define BMQTT5_IMPLEMENTATION_INCLUDED\n\n")
    parts.append("#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n")
    parts.append("#define BMQTT5_AMALGAMATED 1\n\n")
    parts.append("/* --- Begin bmqtt5_internal.h --- */\n")
    parts.append(read_stripped(INTERNAL_H))
    parts.append("/* --- End bmqtt5_internal.h --- */\n\n")

    for src in SOURCES:
        name = os.path.basename(src)
        parts.append(f"/* --- Begin {name} --- */\n")
        parts.append(read_stripped(src))
        parts.append(f"/* --- End {name} --- */\n\n")

    parts.append("#ifdef __cplusplus\n}\n#endif\n\n")
    parts.append("#endif /* BMQTT5_IMPLEMENTATION_INCLUDED */\n")
    parts.append("#endif /* BMQTT5_IMPLEMENTATION */\n")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("".join(parts))


if __name__ == "__main__":
    main()
