#!/usr/bin/env python3
import gzip
import os
import re
import sys

def sanitize_symbol(name: str) -> str:
    return re.sub(r"[^a-zA-Z0-9_]", "_", name)

def main() -> None:
    if len(sys.argv) != 3:
        sys.exit(f"Usage: {sys.argv[0]} <input_file> <output_header>")

    in_path, out_path = sys.argv[1], sys.argv[2]
    symbol = sanitize_symbol(os.path.basename(in_path))

    with open(in_path, "rb") as f:
        raw = f.read()

    # mtime=0 ensures reproducible builds (no changing timestamps in the gzip header)
    compressed = gzip.compress(raw, compresslevel=9, mtime=0)

    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("/*\n\
 * SPDX-FileCopyrightText: 2026 David Brill\n\
 * SPDX-License-Identifier: MIT\n\
 */\n")
        f.write("#pragma once\n")
        f.write("#include <array>\n")
        f.write("#include <cstddef>\n\n")
        f.write(f"// Generated from {os.path.basename(in_path)} ")
        f.write(f"({len(raw)} bytes -> {len(compressed)} bytes gzipped)\n")
        f.write(
            f"inline constexpr std::array<std::byte, {len(compressed)}> {symbol}_gz = {{\n"
        )

        for i in range(0, len(compressed), 12):
            chunk = compressed[i : i + 12]
            hex_bytes = ", ".join(f"std::byte{{0x{b:02x}}}" for b in chunk)
            f.write(f"    {hex_bytes},\n")

        f.write("};\n")

if __name__ == "__main__":
    main()