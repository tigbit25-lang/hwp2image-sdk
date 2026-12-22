# Copyright (c) 2026 Wonki Moon
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Noncommercial use only; commercial use needs a separate license. See LICENSE.

"""Writes engine/src/hwpimg/font/HancomMetricsData.h from extract_widths.py output
(developer tool, not used at runtime).

usage: python gen_metrics.py widths.json engine/src/hwpimg/font/HancomMetricsData.h

Hancom lays out documents with its own fonts. The SDK embeds narrower fallback
fonts, so lines broken with their advances hold more text than Hancom's. This
table keeps only the advances (no glyph data) and maps HWP face names to them:
  * old HWP fonts (.hft, e.g. 한양신명조, 신명 중명조) print as Type 3 fonts with
    full-width Hangul, so they share the entry HFT;
  * Hancom gives spaces half an em in Korean fonts whatever the font's own space
    width; '#KR' is used for other Korean faces and carries just that space.
"""
import json,collections,sys
HFT_FACES=['한양신명조','한양중고딕','한양견명조','한양견고딕','한양궁서','한양그래픽','신명 중명조','신명 태고딕','신명 견명조','신명 중고딕','신명 태명조','신명 신명조','신명 신신명조','신명 디나루','신명 신그래픽','신명 신문명조','신명 세명조','신명 견고딕','신명 태그래픽','#신명조','#태고딕','#견명조','#중고딕','#디나루','#신중고딕','#세명조','#태명조','#견고딕','#중명조','#궁서','HCI Poppy','HCI Hollyhock','HCI Tulip','산세리프','명조','고딕','시스템','샘물','필기','휴먼옛체','태 나무','양재 튼튼B','딸기','옥수수','가는안상수체','중간안상수체','굵은안상수체']
d={k:{int(u):(1000 if w<0 else w) for u,w in v.items()} for k,v in json.load(open(sys.argv[1])).items()}
# HWP face name -> PDF font (regular, bold)
M=[
("함초롬바탕","HCRBatang","HCRBatang-Bold"),("함초롬돋움","HCRDotum","HCRDotum-Bold"),
("맑은 고딕","MalgunGothic","MalgunGothicBold"),("한컴바탕","Haansoft Batang",None),("한컴돋움","Haansoft Dotum",None),
("바탕","Batang",None),("바탕체","BatangChe",None),("굴림","Gulim",None),("굴림체","GulimChe",None),
("돋움","Dotum",None),("돋움체","DotumChe",None),("궁서","Gungsuh",None),("궁서체","GungsuhChe",None),("새굴림","New Gulim",None),
("휴먼명조","휴먼명조",None),("휴먼고딕","휴먼고딕",None),
("HY헤드라인M","H2hdrM",None),("HY중고딕","H2gtrM",None),("HY견고딕","H2gtrE",None),("HY신명조","H2mjsM",None),("HY견명조","H2mjrE",None),
("HY그래픽M","HYgprM",None),("HY그래픽","HYgprM",None),("HY울릉도B","HYwulB",None),("HY울릉도M","HYwulM",None),("HY해서M","HYhaeseo",None),
("HY수평선B","HYsupB",None),("HY수평선M","HYsupM",None),("HY동녘M","HYdnkM",None),("HY엽서M","H2porM",None),("HY견고딕B","HYgtrE",None),
("한컴 고딕","HancomGothicRegular","HancomGothicBold"),("한컴고딕","HancomGothicRegular","HancomGothicBold"),
("KoPub바탕체 Light","KoPubBatangLight",None),("KoPub바탕체 Medium","KoPubBatangMedium",None),("KoPub바탕체 Bold","KoPubBatangBold",None),
("KoPub돋움체 Light","KoPubDotumLight",None),("KoPub돋움체 Medium","KoPubDotumMedium",None),("KoPub돋움체 Bold","KoPubDotumBold",None),
("KoPubWorld바탕체 Light","KoPubWorldBatangLight",None),("KoPubWorld돋움체 Light","KoPubWorldDotumLight",None),("KoPubWorld돋움체 Bold","KoPubWorldDotumBold",None),
("Times New Roman","TimesNewRomanPSMT","TimesNewRomanPS-BoldMT"),("Arial","ArialMT","Arial-BoldMT"),("Courier New","CourierNewPSMT",None),
("Calibri","Calibri","Calibri-Bold"),("Palatino Linotype","PalatinoLinotype-Roman","PalatinoLinotype-Bold"),("Lucida Console","LucidaConsole",None),
("Wingdings","Wingdings-Regular",None),
("HCR Batang","HCRBatang","HCRBatang-Bold"),("HCR Dotum","HCRDotum","HCRDotum-Bold"),
("Haansoft Batang","Haansoft Batang",None),("Haansoft Dotum","Haansoft Dotum",None),("Malgun Gothic","MalgunGothic","MalgunGothicBold"),
("Batang","Batang",None),("BatangChe","BatangChe",None),("Gulim","Gulim",None),("GulimChe","GulimChe",None),("Dotum","Dotum",None),("DotumChe","DotumChe",None),
("Gungsuh","Gungsuh",None),("GungsuhChe","GungsuhChe",None),("New Gulim","New Gulim",None),
("HYHeadLine-Medium","H2hdrM",None),("HYHeadLine M","H2hdrM",None),("HYGothic-Medium","H2gtrM",None),("HYGothic-Extra","H2gtrE",None),
("HYSinMyeongJo-Medium","H2mjsM",None),("HYMyeongJo-Extra","H2mjrE",None),("HYGraphic-Medium","HYgprM",None),("HYPost-Medium","H2porM",None),
("HYhaeseo","HYhaeseo",None),("HY해서","HYhaeseo",None),("HY엽서L","H2porM",None),
("한컴 윤고딕 230","HaanYGodic23",None),("한컴 윤고딕 240","HaanYGodic24",None),("한컴 윤고딕 250","HaanYGodic25",None),("한컴 윤고딕 760","HaanYoonGothic760",None),
("나눔명조","NanumMyeongjo",None),("Verdana","Verdana-Bold",None),("DejaVu Serif","DejaVuSerif","DejaVuSerif-Bold"),
("Times New Roman Italic","TimesNewRomanPS-ItalicMT",None),
("Segoe UI Symbol","SegoeUISymbol",None),("Segoe UI Emoji","SegoeUIEmoji",None),("Arial Black","Arial-Black",None),
]
d['HFT']={32:500}
d['KR']={32:500}
for f in list(d):
    if f.startswith(('HCR','Haansoft','Batang','Dotum','Gulim','Gungsuh','New Gulim','H2','HY','휴먼')): d[f]=dict(d[f]); d[f][32]=500

for f in HFT_FACES: M.append((f,'HFT',None))
M.append(('#KR','KR',None))
fonts=[]  # (pdfname)
for _,r,b in M:
    for n in (r,b):
        if n and n in d and n not in fonts: fonts.append(n)
def hangul_mode(m):
    c=collections.Counter(w for u,w in m.items() if 0xAC00<=u<=0xD7A3)
    return c.most_common(1)[0][0] if c else 0
lines=[]
names=[];hang=[];off=[0];cps=[];ws=[]
for f in fonts:
    m=d[f]; h=1000 if f=='HFT' else (-1 if f=='KR' else hangul_mode(m))
    ent=sorted((u,w) for u,w in m.items() if u>=0 and u not in (0xFFFF,0xFFFD,0xFEFF) and not (0xAC00<=u<=0xD7A3 and w==h))
    names.append(f); hang.append(h)
    for u,w in ent: cps.append(u); ws.append(w)
    off.append(len(cps))
def carr(vals,per=16):
    return ",\n".join("    "+", ".join(str(v) for v in vals[i:i+per]) for i in range(0,len(vals),per))
def cstr(s): return 'u"'+''.join(c if ord(c)<128 and c!='"' else '\\u%04x'%ord(c) for c in s)+'"'
out=[]
out.append("// Java mapping: hwpimg.font.HancomMetricsData")
out.append("//")
out.append("// Generated by tools/fontmetrics/gen_metrics.py; do not edit.")
out.append("//")
out.append("// Advance widths (1/1000 em) of the fonts Hancom Office lays text out")
out.append("// with, taken from the font width arrays of PDFs Hancom Office printed. Only widths, no")
out.append("// glyph data. Hangul syllables not listed use the font's Hangul width.")
out.append("#pragma once\n\n#include <cstdint>\n\nnamespace hwpimg {\nnamespace font {\nnamespace hancom_metrics {\n")
out.append("const int32_t FONT_COUNT = %d;"%len(fonts))
out.append("const char16_t* const FONT_NAMES[FONT_COUNT] = {\n    "+",\n    ".join(cstr(n) for n in names)+"\n};")
out.append("const int32_t HANGUL_WIDTH[FONT_COUNT] = {\n"+carr(hang)+"\n};")
out.append("// Entries of font i are [OFFSETS[i], OFFSETS[i + 1]) in CODE_POINTS / WIDTHS, sorted by code point.")
out.append("const int32_t OFFSETS[FONT_COUNT + 1] = {\n"+carr(off)+"\n};")
out.append("const int32_t ENTRY_COUNT = %d;"%len(cps))
out.append("const int32_t CODE_POINTS[ENTRY_COUNT] = {\n"+carr(cps)+"\n};")
out.append("const int16_t WIDTHS[ENTRY_COUNT] = {\n"+carr(ws)+"\n};")
amap=[(a,r,b) for a,r,b in M if r in d]
out.append("// HWP face names and the fonts above they use (regular, bold; empty = same as regular).")
out.append("const int32_t ALIAS_COUNT = %d;"%len(amap))
out.append("const char16_t* const ALIAS_FACES[ALIAS_COUNT] = {\n    "+",\n    ".join(cstr(a) for a,_,_ in amap)+"\n};")
out.append("const int32_t ALIAS_REGULAR[ALIAS_COUNT] = {\n"+carr([names.index(r) for _,r,_ in amap])+"\n};")
out.append("const int32_t ALIAS_BOLD[ALIAS_COUNT] = {\n"+carr([names.index(b) if b and b in names else -1 for _,_,b in amap])+"\n};")
out.append("\n} // namespace hancom_metrics\n} // namespace font\n} // namespace hwpimg")
open(sys.argv[2],'w').write("\n".join(out)+"\n")
print(len(fonts),len(cps),len(amap))
