#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Apply the compatibility change only to the audited ARM64 Bluetooth build."""
import argparse
import hashlib
from pathlib import Path
import struct

ORIGINAL = "e6f661895667088f966f6be3cd108a4ab8534480242131db58f7769c6b1ceb2d"
PATCHED = "421b56b1667117bc3fae3547c03c79d7aad5a0f249b1fca62e82e95d823c0bf4"
TEXT_OFFSET, TEXT_LENGTH = 0x318000, 0xA9A53C
COUNTS = {0xF800865E: 18070, 0xF85F8E5E: 19160}


def patch(data):
    if len(data) != 15094480 or hashlib.sha256(data).hexdigest() != ORIGINAL:
        raise ValueError("Unsupported Bluetooth JNI build. Use the matching, unmodified APEX.")
    output = bytearray(data)
    counts = dict.fromkeys(COUNTS, 0)
    for pos in range(TEXT_OFFSET, TEXT_OFFSET + TEXT_LENGTH, 4):
        word, = struct.unpack_from("<I", data, pos)
        if word in counts:
            struct.pack_into("<I", output, pos, 0xD503201F)
            counts[word] += 1
    if counts != COUNTS or hashlib.sha256(output).hexdigest() != PATCHED:
        raise ValueError("SCS instruction counts or output digest do not match")
    return bytes(output)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    if Path(__file__).resolve().parents[2] in args.output.resolve().parents:
        cli.error("Use a new external output path")
    result = patch(args.source.read_bytes())
    with args.output.open("xb") as stream:
        stream.write(result)
    print(PATCHED)
