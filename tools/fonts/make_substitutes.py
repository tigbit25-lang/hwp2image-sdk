# Copyright (c) 2026 Wonki Moon
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Noncommercial use only; commercial use needs a separate license. See LICENSE.

"""Builds the look-alike fonts in fonts/substitute (developer tool, not used at runtime).

These fonts stand in for document fonts the SDK may not ship (돋움, 굴림, HY견고딕,
Arial, Times New Roman, Calibri, Courier New ...). Each file keeps only letters and
digits: spaces, punctuation and symbols keep coming from the Nanum fonts, so their
widths and shapes do not change. All sources are under the SIL Open Font License 1.1.
Files are renamed because Carlito has a Reserved Font Name; the others follow suit.

Requires: pip install fonttools
Sources (https://github.com/google/fonts/tree/main/ofl):
  notosanskr/NotoSansKR[wght].ttf  gothica1/GothicA1-ExtraBold.ttf
  arimo/Arimo[wght].ttf  tinos/Tinos-{Regular,Bold}.ttf
  carlito/Carlito-{Regular,Bold}.ttf  cousine/Cousine-{Regular,Bold}.ttf
Usage: python tools/fonts/make_substitutes.py <folder with the source files>
"""
import os
import sys

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

src = sys.argv[1]
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "fonts", "substitute")

DIGITS = list(range(0x30, 0x3A))
LATIN = DIGITS + [c for c in range(0x41, 0x250) if chr(c).isalpha()]
KOREAN = LATIN + list(range(0x3131, 0x318F)) + list(range(0xAC00, 0xD7A4))

# (output name, source file, weight or None, characters)
FONTS = [
    # Weights picked by comparing the ink of the glyphs with Hancom 2024 PDFs.
    ("HwpSubGothic-Regular", "NotoSansKR[wght].ttf", 350, KOREAN),
    ("HwpSubGothic-Bold", "NotoSansKR[wght].ttf", 600, KOREAN),
    ("HwpSubHeadline", "GothicA1-ExtraBold.ttf", None, KOREAN),
    ("HwpSubArial-Regular", "Arimo[wght].ttf", 400, LATIN),
    ("HwpSubArial-Bold", "Arimo[wght].ttf", 700, LATIN),
    ("HwpSubTimes-Regular", "Tinos-Regular.ttf", None, LATIN),
    ("HwpSubTimes-Bold", "Tinos-Bold.ttf", None, LATIN),
    ("HwpSubCalibri-Regular", "Carlito-Regular.ttf", None, LATIN),
    ("HwpSubCalibri-Bold", "Carlito-Bold.ttf", None, LATIN),
    ("HwpSubCourier-Regular", "Cousine-Regular.ttf", None, LATIN),
    ("HwpSubCourier-Bold", "Cousine-Bold.ttf", None, LATIN),
]

for name, source, weight, chars in FONTS:
    font = TTFont(os.path.join(src, source))
    options = subset.Options()
    options.layout_features = []
    options.hinting = False
    options.name_IDs = [0, 1, 2, 4, 6, 13, 14]
    options.notdef_outline = True
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=chars)
    subsetter.subset(font)
    if weight is not None:
        font = instancer.instantiateVariableFont(font, {"wght": weight})
    for tag in ("DSIG", "STAT", "HVAR", "MVAR", "GDEF", "GPOS", "GSUB", "gasp", "vhea", "vmtx", "VORG"):
        if tag in font:
            del font[tag]
    family, _, style = name.partition("-")
    bold = style == "Bold"
    table = font["name"]
    for record in list(table.names):
        if record.nameID in (1, 2, 4, 6):
            table.names.remove(record)
    for name_id, text in ((1, family), (2, "Bold" if bold else "Regular"), (4, name.replace("-", " ")), (6, name)):
        table.setName(text, name_id, 3, 1, 0x409)
    font["OS/2"].usWeightClass = 700 if bold else 400
    font["OS/2"].fsSelection = (font["OS/2"].fsSelection & ~0x61) | (0x20 if bold else 0x40)
    font["head"].macStyle = 1 if bold else 0
    path = os.path.join(out, name + ".ttf")
    font.save(path)
    print(name, os.path.getsize(path))
