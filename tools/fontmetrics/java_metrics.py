# Copyright (c) 2026 Wonki Moon
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Noncommercial use only; commercial use needs a separate license. See LICENSE.
"""HancomMetricsData.h 의 글자 폭을 Java 자료 파일(hancom-metrics.txt)로 옮긴다.

Writes the widths of HancomMetricsData.h as the Java resource hancom-metrics.txt.
usage: java_metrics.py HancomMetricsData.h hancom-metrics.txt
"""
import json
import re
import sys


def main():
    text = open(sys.argv[1], encoding="utf-8").read()

    def body(name):
        return re.search(r"\b%s\[[^\]]*\] = \{(.*?)\n\};" % name, text, re.S).group(1)

    def ints(name):
        return [int(v) for v in re.findall(r"-?\d+", body(name))]

    def strings(name):
        return [json.loads(v) for v in re.findall(r'u("(?:[^"\\]|\\.)*")', body(name))]

    offsets, codes, widths = ints("OFFSETS"), ints("CODE_POINTS"), ints("WIDTHS")
    old = open(sys.argv[2], encoding="utf-8").read().split("\n")
    out = [line for line in old if line.startswith("#")]
    for i, (name, hangul) in enumerate(zip(strings("FONT_NAMES"), ints("HANGUL_WIDTH"))):
        pairs = " ".join("%d:%d" % (codes[k], widths[k]) for k in range(offsets[i], offsets[i + 1]))
        out.append("font\t%s\t%d\t%s" % (name, hangul, pairs))
    for face, regular, bold in zip(strings("ALIAS_FACES"), ints("ALIAS_REGULAR"), ints("ALIAS_BOLD")):
        out.append("alias\t%s\t%d\t%d" % (face, regular, bold))
    with open(sys.argv[2], "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")


main()
