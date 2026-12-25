#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Adjust only the handset microphone's DEC7 control, preserving XML formatting."""
import argparse
from pathlib import Path
import re
from xml.parsers import expat


def patch(data, gain=8):
    if gain not in (0, 4, 8):
        raise ValueError("Choose 0, 4 or 8 dB above stock")
    parser = expat.ParserCreate()
    stack, controls = [], []
    routes = 0

    def start(tag, attrs):
        nonlocal routes
        node = (tag, attrs.get("name"))
        if node == ("path", "handset-mic") and len(stack) == 1:
            routes += 1
        if (node == ("ctl", "DEC7 Volume") and len(stack) == 2
                and stack[-1] == ("path", "handset-mic")):
            if attrs.get("value") != "100":
                raise ValueError("Unexpected microphone baseline")
            controls.append(parser.CurrentByteIndex)
        stack.append(node)

    parser.StartElementHandler = start
    parser.EndElementHandler = lambda _: stack.pop()
    parser.Parse(data, True)
    if routes != 1 or len(controls) != 1:
        raise ValueError("Expected exactly one handset-mic route with one DEC7 Volume")
    offset = controls[0]
    tag = data[offset:data.index(b">", offset)]
    match = re.search(rb"""\svalue\s*=\s*(['"])(100)\1""", tag)
    if not match:
        raise ValueError("Expected a literal DEC7 value of 100")
    index = offset + match.start(2)
    return data[:index] + str(100 + gain).encode() + data[index + 3:]


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    cli.add_argument("output", type=Path)
    cli.add_argument("--gain", type=int, choices=[0, 4, 8], default=8)
    args = cli.parse_args()
    if Path(__file__).resolve().parents[2] in args.output.resolve().parents:
        cli.error("Use a new external output path")
    result = patch(args.source.read_bytes(), args.gain)
    with args.output.open("xb") as stream:
        stream.write(result)
