#!/usr/bin/env python3
# Copyright (c) 2026 Wonki Moon
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Noncommercial use only; commercial use needs a separate license. See LICENSE.

"""samplegen 의 시험 문서를 본문만 늘려 약 300쪽으로 만든다: make_big.py <출력 폴더>"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "samplegen"))
import make_samples as m  # noqa: E402

short = m.paragraphs


def paragraphs():
    out = short()
    for i in range(30, 3300):
        out.append(("body", f"{i + 1}. " + m.BODY[i % len(m.BODY)] + " " + m.BODY[(i + 2) % len(m.BODY)]))
    return out


m.paragraphs = paragraphs
m.main()
