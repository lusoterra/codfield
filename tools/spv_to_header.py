#!/usr/bin/env python3
import sys

out = sys.argv[1]
inputs = sys.argv[2:]
with open(out, "w") as f:
    f.write("#pragma once\n#include <cstdint>\n#include <cstddef>\n")
    for i, path in enumerate(inputs):
        data = open(path, "rb").read()
        name = ["kVertSpv", "kFragSpv"][i] if len(inputs) == 2 else f"kSpv{i}"
        f.write(f"static const uint8_t {name}[] = {{")
        for j, b in enumerate(data):
            if j % 24 == 0:
                f.write("\n  ")
            f.write(f"0x{b:02x},")
        f.write("\n};\n")
        f.write(f"static const size_t {name}Size = {len(data)};\n")
