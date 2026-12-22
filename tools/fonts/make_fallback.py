# Copyright (c) 2026 Wonki Moon
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Noncommercial use only; commercial use needs a separate license. See LICENSE.

"""Builds fonts/NotoSerifKR-Fallback.ttf (developer tool, not used at runtime).

The SDK embeds the Nanum fonts unmodified. They cover Hangul and Latin but no
Hanja, so this script cuts the characters Nanum lacks (Hanja, extra symbols)
out of Noto Serif KR at weight 400. Noto Serif KR is under the SIL Open Font
License 1.1 with no Reserved Font Name, so a subset may be redistributed.

Requires: pip install fonttools
Source:   https://github.com/google/fonts/tree/main/ofl/notoserifkr  (NotoSerifKR[wght].ttf)
Usage:    python tools/fonts/make_fallback.py <NotoSerifKR[wght].ttf>
"""
import os
import sys

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

here = os.path.dirname(os.path.abspath(__file__))
fonts = os.path.join(here, "..", "..", "fonts")

covered = set()
for name in ("NanumGothic-Regular.ttf", "NanumMyeongjo-Regular.ttf"):
    covered |= set(TTFont(os.path.join(fonts, name)).getBestCmap())

font = instancer.instantiateVariableFont(TTFont(sys.argv[1]), {"wght": 400})
wanted = sorted(set(font.getBestCmap()) - covered)

options = subset.Options()
options.layout_features = []
options.hinting = False
options.name_IDs = ["*"]
options.name_languages = ["*"]
options.notdef_outline = True
subsetter = subset.Subsetter(options)
subsetter.populate(unicodes=wanted)
subsetter.subset(font)
for tag in ("DSIG", "STAT", "HVAR", "MVAR", "GDEF", "GPOS", "GSUB"):
    if tag in font:
        del font[tag]
font.save(os.path.join(fonts, "NotoSerifKR-Fallback.ttf"))
print("characters:", len(wanted))
