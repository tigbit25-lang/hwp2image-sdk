# Copyright (c) 2026 Wonki Moon
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Noncommercial use only; commercial use needs a separate license. See LICENSE.

"""[한글] HancomMetricsData.h 에 없던 글자 폭을 더하고, 달라진 폭을 바꾼다 (개발 도구, 실행 중에는 쓰지 않음).
Adds missing advances to engine/src/hwpimg/font/HancomMetricsData.h and replaces changed ones
(developer tool, not used at runtime).

usage: python merge_widths.py widths.json engine/src/hwpimg/font/HancomMetricsData.h

widths.json: {"PDF font name": {"code point": width}} taken from the font width arrays of PDFs Hancom Office printed.
"""
import json
import re
import sys

PER_LINE = 16


def array(text, name):
    m = re.search(r"(const int\d+_t %s\[\w+(?: \+ 1)?\] = \{\n)(.*?)(\n\};)" % name, text, re.S)
    return m, [int(v) for v in re.findall(r"-?\d+", m[2])]


def rows(values):
    return ",\n".join("    " + ", ".join(str(v) for v in values[i:i + PER_LINE]) for i in range(0, len(values), PER_LINE))


def main():
    extra = json.load(open(sys.argv[1], encoding="utf-8"))
    path = sys.argv[2]
    text = open(path, encoding="utf-8").read()
    block = re.search(r"FONT_NAMES\[FONT_COUNT\] = \{(.*?)\};", text, re.S)[1]
    names = [json.loads('"%s"' % n) for n in re.findall(r'u"([^"]*)"', block)]
    _, offsets = array(text, "OFFSETS")
    _, points = array(text, "CODE_POINTS")
    _, widths = array(text, "WIDTHS")
    _, hangul = array(text, "HANGUL_WIDTH")
    new_offsets, new_points, new_widths = [0], [], []
    for i, name in enumerate(names):
        table = dict(zip(points[offsets[i]:offsets[i + 1]], widths[offsets[i]:offsets[i + 1]]))
        for u, w in extra.get(name, {}).items():
            u = int(u)
            if u in (32, 0xA0, 0xFFFF, 0xFFFD, 0xFEFF) or (0xAC00 <= u <= 0xD7A3 and w == hangul[i]):
                continue
            table[u] = w
        for u in sorted(table):
            new_points.append(u)
            new_widths.append(table[u])
        new_offsets.append(len(new_points))
    for name, values in (("OFFSETS", new_offsets), ("CODE_POINTS", new_points), ("WIDTHS", new_widths)):
        m, _ = array(text, name)
        text = text[:m.start()] + m[1] + rows(values) + m[3] + text[m.end():]
    text = re.sub(r"ENTRY_COUNT = \d+;", "ENTRY_COUNT = %d;" % len(new_points), text)
    open(path, "w", encoding="utf-8", newline="\n").write(text)
    print(len(points), "->", len(new_points))


if __name__ == "__main__":
    main()
