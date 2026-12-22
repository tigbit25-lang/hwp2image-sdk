#!/usr/bin/env python3
# Copyright (c) 2026 Wonki Moon
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Noncommercial use only; commercial use needs a separate license. See LICENSE.

"""Writes the test samples in samples/: the same short document as HWP 5.0 and HWPX.

    python3 tools/samplegen/make_samples.py [out-dir]

The text is written for this project. Both files hold a title, body paragraphs over about
three A4 pages and a 4x3 table with a header row. No line layout is stored, so readers lay
the text out themselves. Standard library only; a developer tool, not part of the SDK.
"""
import os
import struct
import sys
import zipfile
import zlib
from xml.sax.saxutils import escape

TITLE = "자체 제작 시험 문서"
INTRO = ("이 문서는 HWP 이미지 변환 SDK를 시험하려고 직접 만든 문서입니다. "
         "제목, 본문 문단, 표가 들어 있고 본문은 여러 쪽에 걸쳐 이어집니다.")
BODY = [
    "변환 시험은 문서를 읽고, 문단을 줄로 나누고, 줄을 쪽에 배치한 뒤 쪽마다 그림으로 그리는 순서로 진행합니다.",
    "가나다라마바사아자차카타파하. 한글 문장 사이에 English words와 숫자 1234567890이 섞여도 줄 나누기가 자연스러워야 합니다.",
    "표는 셀마다 테두리를 그리고, 셀 안의 글자는 셀 폭에 맞춰 줄을 나눕니다. 머리 행은 가운데 정렬합니다.",
    "쪽 번호, 머리말, 꼬리말은 이 문서에 없으며, 본문 글자 크기는 10포인트, 줄 간격은 160퍼센트입니다.",
]
TABLE = [
    ["항목", "설명", "결과"],
    ["문서 읽기", "HWP와 HWPX 문서 구조 해석", "통과"],
    ["줄 나누기", "글자 폭과 금칙에 따른 줄 나눔", "통과"],
    ["쪽 나누기", "본문 높이를 넘는 줄은 다음 쪽으로", "통과"],
]


def paragraphs():
    """(kind, text) in document order: title, intro, body..., table, body..."""
    out = [("title", TITLE), ("body", INTRO)]
    for i in range(6):
        out.append(("body", f"{i + 1}. " + BODY[i % len(BODY)] + " " + BODY[(i + 1) % len(BODY)]))
    out.append(("table", None))
    for i in range(6, 30):
        out.append(("body", f"{i + 1}. " + BODY[i % len(BODY)] + " " + BODY[(i + 2) % len(BODY)]))
    return out


# Page: A4, margins in HWPUNIT (1/7200 inch).
PAPER_W, PAPER_H = 59528, 84188
M_LEFT, M_RIGHT, M_TOP, M_BOTTOM, M_HEADER, M_FOOTER = 8504, 8504, 5668, 4252, 4252, 4252
BODY_W = PAPER_W - M_LEFT - M_RIGHT
COL_W = [9000, 24000, BODY_W - 33000]
ROW_H = 1800
CELL_PAD = (510, 510, 141, 141)

# ------------------------------------------------------------------ HWPX


def hwpx_header():
    langs = ["HANGUL", "LATIN", "HANJA", "JAPANESE", "OTHER", "SYMBOL", "USER"]
    faces = "".join(
        f'<hh:fontface lang="{l}" fontCnt="2"><hh:font id="0" face="함초롬바탕" type="TTF" isEmbedded="0"/>'
        f'<hh:font id="1" face="함초롬돋움" type="TTF" isEmbedded="0"/></hh:fontface>' for l in langs)

    def border(bid, kind):
        sides = "".join(f'<hh:{s}Border type="{kind}" width="0.12 mm" color="#000000"/>'
                        for s in ("left", "right", "top", "bottom"))
        return (f'<hh:borderFill id="{bid}" threeD="0" shadow="0" centerLine="NONE" breakCellSeparateLine="0">'
                f'<hh:slash type="NONE" Crooked="0" isCounter="0"/><hh:backSlash type="NONE" Crooked="0" isCounter="0"/>'
                f'{sides}<hh:diagonal type="NONE" width="0.1 mm" color="#000000"/></hh:borderFill>')

    def char(cid, height, face, bold):
        refs = " ".join(f'{l.lower()}="{face}"' for l in langs)
        same = lambda v: " ".join(f'{l.lower()}="{v}"' for l in langs)
        return (f'<hh:charPr id="{cid}" height="{height}" textColor="#000000" shadeColor="none" useFontSpace="0" '
                f'useKerning="0" symMark="NONE" borderFillIDRef="1"><hh:fontRef {refs}/><hh:ratio {same(100)}/>'
                f'<hh:spacing {same(0)}/><hh:relSz {same(100)}/><hh:offset {same(0)}/>'
                + ("<hh:bold/>" if bold else "") + "</hh:charPr>")

    def para(pid, align, after):
        return (f'<hh:paraPr id="{pid}" tabPrIDRef="0" condense="0" fontLineHeight="0" snapToGrid="1" '
                f'suppressLineNumbers="0" checked="0"><hh:align horizontal="{align}" vertical="BASELINE"/>'
                f'<hh:heading type="NONE" idRef="0" level="0"/><hh:breakSetting breakLatinWord="KEEP_WORD" '
                f'breakNonLatinWord="KEEP_WORD" widowOrphan="0" keepWithNext="0" keepLines="0" pageBreakBefore="0" '
                f'lineWrap="BREAK"/><hh:margin><hc:intent value="0" unit="HWPUNIT"/><hc:left value="0" unit="HWPUNIT"/>'
                f'<hc:right value="0" unit="HWPUNIT"/><hc:prev value="0" unit="HWPUNIT"/>'
                f'<hc:next value="{after}" unit="HWPUNIT"/></hh:margin><hh:lineSpacing type="PERCENT" value="160" '
                f'unit="HWPUNIT"/><hh:border borderFillIDRef="1" offsetLeft="0" offsetRight="0" offsetTop="0" '
                f'offsetBottom="0" connect="0" ignoreMargin="0"/></hh:paraPr>')

    return ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
            '<hh:head xmlns:hh="http://www.hancom.co.kr/hwpml/2011/head" '
            'xmlns:hp="http://www.hancom.co.kr/hwpml/2011/paragraph" '
            'xmlns:hc="http://www.hancom.co.kr/hwpml/2011/core" version="1.4" secCnt="1">'
            '<hh:beginNum page="1" footnote="1" endnote="1" pic="1" tbl="1" equation="1"/><hh:refList>'
            f'<hh:fontfaces itemCnt="7">{faces}</hh:fontfaces>'
            f'<hh:borderFills itemCnt="2">{border(1, "NONE")}{border(2, "SOLID")}</hh:borderFills>'
            '<hh:tabProperties itemCnt="1"><hh:tabPr id="0" autoTabLeft="0" autoTabRight="0"/></hh:tabProperties>'
            f'<hh:charProperties itemCnt="2">{char(0, 1000, 0, False)}{char(1, 1600, 1, True)}</hh:charProperties>'
            f'<hh:paraProperties itemCnt="3">{para(0, "JUSTIFY", 600)}{para(1, "CENTER", 1400)}{para(2, "CENTER", 0)}'
            '</hh:paraProperties><hh:styles itemCnt="1"><hh:style id="0" type="PARA" name="바탕글" engName="Normal" '
            'paraPrIDRef="0" charPrIDRef="0" nextStyleIDRef="0" langID="1042" lockForm="0"/></hh:styles>'
            '</hh:refList></hh:head>')


SEC_PR = (
    '<hp:secPr id="" textDirection="HORIZONTAL" spaceColumns="1134" tabStop="8000" outlineShapeIDRef="0" '
    'memoShapeIDRef="0" textVerticalWidthHead="0" masterPageCnt="0"><hp:grid lineGrid="0" charGrid="0" '
    'wonggojiFormat="0"/><hp:startNum pageStartsOn="BOTH" page="0" pic="0" tbl="0" equation="0"/>'
    '<hp:visibility hideFirstHeader="0" hideFirstFooter="0" hideFirstMasterPage="0" border="SHOW_ALL" '
    'fill="SHOW_ALL" hideFirstPageNum="0" hideFirstEmptyLine="0" showLineNumber="0"/>'
    f'<hp:pagePr landscape="WIDELY" width="{PAPER_W}" height="{PAPER_H}" gutterType="LEFT_ONLY">'
    f'<hp:margin header="{M_HEADER}" footer="{M_FOOTER}" gutter="0" left="{M_LEFT}" right="{M_RIGHT}" '
    f'top="{M_TOP}" bottom="{M_BOTTOM}"/></hp:pagePr></hp:secPr>'
    '<hp:ctrl><hp:colPr id="" type="NEWSPAPER" layout="LEFT" colCount="1" sameSz="1" sameGap="0"/></hp:ctrl>')


def hwpx_para(pid, ppr, cpr, inner):
    return (f'<hp:p id="{pid}" paraPrIDRef="{ppr}" styleIDRef="0" pageBreak="0" columnBreak="0" merged="0">'
            f'<hp:run charPrIDRef="{cpr}">{inner}</hp:run></hp:p>')


def hwpx_table():
    rows = []
    for r, row in enumerate(TABLE):
        cells = []
        for c, text in enumerate(row):
            ppr = 2 if r == 0 else 0
            cells.append(
                '<hp:tc name="" header="0" hasMargin="0" protect="0" editable="0" dirty="0" borderFillIDRef="2">'
                '<hp:subList id="" textDirection="HORIZONTAL" lineWrap="BREAK" vertAlign="CENTER" '
                'linkListIDRef="0" linkListNextIDRef="0" textWidth="0" textHeight="0" hasTextRef="0" hasNumRef="0">'
                + hwpx_para(0, ppr, 0, f"<hp:t>{escape(text)}</hp:t>") +
                f'</hp:subList><hp:cellAddr colAddr="{c}" rowAddr="{r}"/><hp:cellSpan colSpan="1" rowSpan="1"/>'
                f'<hp:cellSz width="{COL_W[c]}" height="{ROW_H}"/><hp:cellMargin left="{CELL_PAD[0]}" '
                f'right="{CELL_PAD[1]}" top="{CELL_PAD[2]}" bottom="{CELL_PAD[3]}"/></hp:tc>')
        rows.append("<hp:tr>" + "".join(cells) + "</hp:tr>")
    return (f'<hp:tbl id="1" zOrder="0" numberingType="TABLE" textWrap="TOP_AND_BOTTOM" textFlow="BOTH_SIDES" '
            f'lock="0" dropcapstyle="None" pageBreak="CELL" repeatHeader="1" rowCnt="{len(TABLE)}" colCnt="3" '
            f'cellSpacing="0" borderFillIDRef="2" noAdjust="0"><hp:sz width="{sum(COL_W)}" widthRelTo="ABSOLUTE" '
            f'height="{ROW_H * len(TABLE)}" heightRelTo="ABSOLUTE" protect="0"/><hp:pos treatAsChar="1" '
            'affectLSpacing="0" flowWithText="1" allowOverlap="0" holdAnchorAndSO="0" vertRelTo="PARA" '
            'horzRelTo="PARA" vertAlign="TOP" horzAlign="LEFT" vertOffset="0" horzOffset="0"/>'
            '<hp:outMargin left="0" right="0" top="0" bottom="0"/>'
            f'<hp:inMargin left="{CELL_PAD[0]}" right="{CELL_PAD[1]}" top="{CELL_PAD[2]}" bottom="{CELL_PAD[3]}"/>'
            + "".join(rows) + "</hp:tbl>")


def hwpx_section():
    out = []
    for i, (kind, text) in enumerate(paragraphs()):
        if kind == "title":
            out.append(hwpx_para(i, 1, 1, SEC_PR + f"<hp:t>{escape(text)}</hp:t>"))
        elif kind == "table":
            out.append(hwpx_para(i, 0, 0, hwpx_table() + "<hp:t/>"))
        else:
            out.append(hwpx_para(i, 0, 0, f"<hp:t>{escape(text)}</hp:t>"))
    return ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
            '<hs:sec xmlns:hs="http://www.hancom.co.kr/hwpml/2011/section" '
            'xmlns:hp="http://www.hancom.co.kr/hwpml/2011/paragraph" '
            'xmlns:hc="http://www.hancom.co.kr/hwpml/2011/core">' + "".join(out) + "</hs:sec>")


def write_hwpx(path):
    files = [
        ("mimetype", "application/hwp+zip"),
        ("version.xml", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><hv:HCFVersion '
                        'xmlns:hv="http://www.hancom.co.kr/hwpml/2011/version" tagetApplication="WORDPROCESSOR" '
                        'major="5" minor="1" micro="1" buildNumber="0" os="1" xmlVersion="1.4" '
                        'application="hwp-image-sdk samplegen" appVersion="1"/>'),
        ("META-INF/container.xml", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><ocf:container '
                                   'xmlns:ocf="urn:oasis:names:tc:opendocument:xmlns:container"><ocf:rootfiles>'
                                   '<ocf:rootfile full-path="Contents/content.hpf" '
                                   'media-type="application/hwpml-package+xml"/></ocf:rootfiles></ocf:container>'),
        ("META-INF/manifest.xml", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><odf:manifest '
                                  'xmlns:odf="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0"/>'),
        ("Contents/content.hpf", '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><opf:package '
                                 'xmlns:opf="http://www.idpf.org/2007/opf/" version="" unique-identifier="" id="">'
                                 f'<opf:metadata><opf:title>{TITLE}</opf:title><opf:language>ko</opf:language>'
                                 '</opf:metadata><opf:manifest><opf:item id="header" href="Contents/header.xml" '
                                 'media-type="application/xml"/><opf:item id="section0" href="Contents/section0.xml" '
                                 'media-type="application/xml"/></opf:manifest><opf:spine><opf:itemref idref="header"/>'
                                 '<opf:itemref idref="section0"/></opf:spine></opf:package>'),
        ("Contents/header.xml", hwpx_header()),
        ("Contents/section0.xml", hwpx_section()),
    ]
    with zipfile.ZipFile(path, "w") as z:
        for name, text in files:
            info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_STORED if name == "mimetype" else zipfile.ZIP_DEFLATED
            z.writestr(info, text.encode("utf-8"))

# ------------------------------------------------------------------ HWP 5.0

DOCUMENT_PROPERTIES, ID_MAPPINGS, FACE_NAME, BORDER_FILL, CHAR_SHAPE, TAB_DEF, PARA_SHAPE, STYLE = (
    0x10, 0x11, 0x13, 0x14, 0x15, 0x16, 0x19, 0x1A)
PARA_HEADER, PARA_TEXT, PARA_CHAR_SHAPE, CTRL_HEADER, LIST_HEADER, PAGE_DEF, FOOTNOTE_SHAPE, PAGE_BORDER_FILL, \
    TABLE_REC = 0x42, 0x43, 0x44, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4D


def rec(tag, level, data):
    if len(data) < 0xFFF:
        return struct.pack("<I", tag | (level << 10) | (len(data) << 20)) + data
    return struct.pack("<II", tag | (level << 10) | (0xFFF << 20), len(data)) + data


def hstr(s):
    u = s.encode("utf-16-le")
    return struct.pack("<H", len(u) // 2) + u


def ctrl_id(s):
    return (ord(s[0]) << 24) | (ord(s[1]) << 16) | (ord(s[2]) << 8) | ord(s[3])


def doc_info():
    out = rec(DOCUMENT_PROPERTIES, 0, struct.pack("<7H3I", 1, 1, 1, 1, 1, 1, 1, 0, 0, 0))
    # bin data, 7 face counts, border fills, char shapes, tab defs, numberings, bullets, para shapes, styles,
    # memo shapes, track changes, track change authors
    out += rec(ID_MAPPINGS, 0, struct.pack("<18i", 0, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 0, 0, 3, 1, 0, 0, 0))
    for _ in range(7):
        for name in ("함초롬바탕", "함초롬돋움"):
            out += rec(FACE_NAME, 1, struct.pack("<B", 0) + hstr(name))
    for kind in (0, 1):  # 0 none, 1 solid
        sides = b"".join(struct.pack("<BBI", kind, 1, 0) for _ in range(4))
        out += rec(BORDER_FILL, 1, struct.pack("<H", 0) + sides + struct.pack("<BBI", 0, 0, 0) + struct.pack("<II", 0, 0))
    for size, face, bold in ((1000, 0, False), (1600, 1, True)):
        out += rec(CHAR_SHAPE, 1, struct.pack("<7H", *([face] * 7)) + bytes([100] * 7) + bytes(7) + bytes([100] * 7)
                   + bytes(7) + struct.pack("<iI", size, 2 if bold else 0) + struct.pack("<bb", 10, 10)
                   + struct.pack("<IIIIHI", 0, 0, 0xFFFFFFFF, 0xB2B2B2, 1, 0))
    out += rec(TAB_DEF, 1, struct.pack("<Ii", 0, 0))
    for align, after in ((0, 600), (3, 1400), (3, 0)):  # 0 justify, 3 centre
        attr1 = align << 2
        # margins and spacing are stored doubled
        out += rec(PARA_SHAPE, 1, struct.pack("<I6i", attr1, 0, 0, 0, 0, after * 2, 160)
                   + struct.pack("<HHH4h", 0, 0, 1, 0, 0, 0, 0) + struct.pack("<III", 0, 0, 160))
    out += rec(STYLE, 1, hstr("바탕글") + hstr("Normal") + struct.pack("<BBhHH", 0, 0, 1042, 0, 0) + struct.pack("<H", 0))
    return out


def para_records(level, text_units, ps_id, cs_id, ctrls=b"", mask=0):
    """PARA_HEADER with text (a list of UTF-16 code units ending in 13) and one char shape."""
    n = len(text_units)
    head = struct.pack("<IIHBBHHHI", n, mask, ps_id, 0, 0, 1, 0, 0, 0)
    out = rec(PARA_HEADER, level, head)
    out += rec(PARA_TEXT, level + 1, struct.pack(f"<{n}H", *text_units))
    out += rec(PARA_CHAR_SHAPE, level + 1, struct.pack("<II", 0, cs_id))
    return out + ctrls


def units(s):
    b = s.encode("utf-16-le")
    return list(struct.unpack(f"<{len(b) // 2}H", b))


def ext_ctrl(code, cid):
    i = ctrl_id(cid)
    return [code, i & 0xFFFF, i >> 16, 0, 0, 0, 0, code]


def section_def(level):
    secd = rec(CTRL_HEADER, level, struct.pack("<IIhHHIHHHHHH", ctrl_id("secd"), 0, 1134, 0, 0, 8000, 0, 0, 0, 0, 0, 0))
    secd += rec(PAGE_DEF, level + 1, struct.pack("<10I", PAPER_W, PAPER_H, M_LEFT, M_RIGHT, M_TOP, M_BOTTOM,
                                                M_HEADER, M_FOOTER, 0, 0))
    for _ in range(2):
        secd += rec(FOOTNOTE_SHAPE, level + 1, struct.pack("<IHHHHiHHHBBI", 0, 0, 0, ord(")"), 1, -1, 850, 567, 283,
                                                          1, 1, 0) + struct.pack("<H", 0))
    for _ in range(3):
        secd += rec(PAGE_BORDER_FILL, level + 1, struct.pack("<I4hH", 1, 1417, 1417, 1417, 1417, 1))
    cold = rec(CTRL_HEADER, level, struct.pack("<IHhH", ctrl_id("cold"), 1 << 2, 0, 0))
    return secd + cold


def table_ctrl(level):
    n_rows, n_cols = len(TABLE), 3
    width, height = sum(COL_W), ROW_H * n_rows
    attr = 1 | (2 << 3) | (3 << 8) | (1 << 21)  # like a character, para-relative, top and bottom
    out = rec(CTRL_HEADER, level, struct.pack("<IIiiIIi4hIiH", ctrl_id("tbl "), attr, 0, 0, width, height, 0,
                                              0, 0, 0, 0, 0, 0, 0))
    out += rec(TABLE_REC, level + 1, struct.pack("<IHHh4h", 2, n_rows, n_cols, 0, *CELL_PAD)
               + struct.pack(f"<{n_rows}H", *([n_cols] * n_rows)) + struct.pack("<HH", 2, 0))
    for r, row in enumerate(TABLE):
        for c, text in enumerate(row):
            list_attr = 1 << 21  # vertical centre
            out += rec(LIST_HEADER, level + 1, struct.pack("<hIH", 1, list_attr, 0)
                       + struct.pack("<HHHHII4hH", c, r, 1, 1, COL_W[c], ROW_H, *CELL_PAD, 2)
                       + struct.pack("<I", COL_W[c] - CELL_PAD[0] - CELL_PAD[1]) + bytes(13))
            out += para_records(level + 1, units(text) + [13], 2 if r == 0 else 0, 0)
    return out


def body_text():
    out = b""
    for kind, text in paragraphs():
        if kind == "title":
            u = ext_ctrl(2, "secd") + ext_ctrl(2, "cold") + units(text) + [13]
            out += para_records(0, u, 1, 1, section_def(1), mask=1 << 2)
        elif kind == "table":
            out += para_records(0, ext_ctrl(11, "tbl ") + [13], 0, 0, table_ctrl(1), mask=1 << 11)
        else:
            out += para_records(0, units(text) + [13], 0, 0)
    return out


def deflate_raw(data):
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    return c.compress(data) + c.flush()


def file_header():
    sig = b"HWP Document File".ljust(32, b"\0")
    return sig + struct.pack("<III", 0x05010001, 1, 0) + bytes(256 - 44)


def summary_info():
    """A minimal property set stream with only the title."""
    title = TITLE.encode("utf-16-le") + b"\0\0"
    prop = struct.pack("<II", 0x1F, len(title) // 2) + title
    prop += bytes((-len(prop)) % 4)
    section = struct.pack("<II", 8 + 8 + len(prop), 1) + struct.pack("<II", 2, 16) + prop
    fmtid = bytes.fromhex("e0859ff2f94f6810ab9108002b27b3d9")
    head = struct.pack("<HHI", 0xFFFE, 0, 0x00020006) + bytes(16) + struct.pack("<I", 1) + fmtid + struct.pack("<I", 48)
    return head + section


# ------------------------------------------------------------------ CFB writer

SECTOR, MINI, CUTOFF = 512, 64, 4096
FREESECT, ENDOFCHAIN, FATSECT, NOSTREAM = 0xFFFFFFFF, 0xFFFFFFFE, 0xFFFFFFFD, 0xFFFFFFFF


def write_cfb(path, streams):
    """streams: {"Name" or "Storage/Name": bytes}. One level of storages."""
    # Directory tree: root -> storages/streams (children as a simple right-leaning chain, all black).
    entries = [{"name": "Root Entry", "type": 5, "children": [], "data": b""}]
    storages = {}
    for full, data in streams.items():
        parent = 0
        if "/" in full:
            sname, name = full.split("/", 1)
            if sname not in storages:
                storages[sname] = len(entries)
                entries.append({"name": sname, "type": 1, "children": [], "data": b""})
                entries[0]["children"].append(storages[sname])
            parent = storages[sname]
        else:
            name = full
        entries.append({"name": name, "type": 2, "children": [], "data": data})
        entries[parent]["children"].append(len(entries) - 1)

    def key(i):
        n = entries[i]["name"]
        return (len(n), n.upper())

    for e in entries:
        kids = sorted(e["children"], key=key)
        e["child"] = kids[0] if kids else NOSTREAM
        for a, b in zip(kids, kids[1:]):
            entries[a]["right"] = b
    # Mini stream for small streams.
    mini = bytearray()
    minifat = []
    for e in entries:
        if e["type"] == 2 and len(e["data"]) < CUTOFF:
            n = max(1, (len(e["data"]) + MINI - 1) // MINI) if e["data"] else 0
            e["start"] = len(minifat) if n else ENDOFCHAIN
            for k in range(n):
                minifat.append(len(minifat) + 1 if k < n - 1 else ENDOFCHAIN)
            mini += e["data"] + bytes(n * MINI - len(e["data"]))
    sectors = []  # list of 512-byte blobs; fat built alongside
    fat = []

    def alloc(blob):
        n = (len(blob) + SECTOR - 1) // SECTOR
        if n == 0:
            return ENDOFCHAIN
        start = len(sectors)
        blob = blob + bytes(n * SECTOR - len(blob))
        for k in range(n):
            sectors.append(blob[k * SECTOR:(k + 1) * SECTOR])
            fat.append(start + k + 1 if k < n - 1 else ENDOFCHAIN)
        return start

    for e in entries:
        if e["type"] == 2 and len(e["data"]) >= CUTOFF:
            e["start"] = alloc(e["data"])
    entries[0]["start"] = alloc(bytes(mini)) if mini else ENDOFCHAIN
    entries[0]["size"] = len(mini)
    minifat_blob = b"".join(struct.pack("<I", v) for v in minifat)
    minifat_blob += struct.pack("<I", FREESECT) * ((-len(minifat)) % (SECTOR // 4))
    minifat_start = alloc(minifat_blob) if minifat else ENDOFCHAIN
    dir_blob = b""
    for e in entries:
        name = e["name"].encode("utf-16-le") + b"\0\0"
        size = e.get("size", len(e["data"])) if e["type"] != 1 else 0
        start = e.get("start", 0) if e["type"] != 1 else 0
        dir_blob += (name.ljust(64, b"\0") + struct.pack("<HBB", len(name), e["type"], 1)
                     + struct.pack("<III", NOSTREAM, e.get("right", NOSTREAM), e["child"]) + bytes(16)
                     + struct.pack("<I", 0) + bytes(16) + struct.pack("<IIi", start, size, 0))
    dir_blob += bytes((-len(dir_blob)) % SECTOR)
    dir_start = alloc(dir_blob)
    # FAT sectors themselves (one sector holds 128 entries; this tool writes small files).
    n_fat = 1
    while len(fat) + n_fat > n_fat * (SECTOR // 4):
        n_fat += 1
    fat_start = len(sectors)
    for k in range(n_fat):
        fat.append(FATSECT)
        sectors.append(b"")
    fat += [FREESECT] * (n_fat * (SECTOR // 4) - len(fat))
    fat_blob = b"".join(struct.pack("<I", v) for v in fat)
    for k in range(n_fat):
        sectors[fat_start + k] = fat_blob[k * SECTOR:(k + 1) * SECTOR]
    assert n_fat <= 109
    difat = [fat_start + k for k in range(n_fat)] + [FREESECT] * (109 - n_fat)
    header = (bytes.fromhex("d0cf11e0a1b11ae1") + bytes(16) + struct.pack("<HHHHH", 0x3E, 3, 0xFFFE, 9, 6)
              + bytes(6) + struct.pack("<IIIIIIIII", 0, n_fat, dir_start, 0, CUTOFF, minifat_start,
                                       (len(minifat_blob) // SECTOR) if minifat else 0, ENDOFCHAIN, 0)
              + struct.pack("<109I", *difat))
    with open(path, "wb") as f:
        f.write(header)
        for s in sectors:
            f.write(s)


def write_hwp(path):
    write_cfb(path, {
        "FileHeader": file_header(),
        "DocInfo": deflate_raw(doc_info()),
        "BodyText/Section0": deflate_raw(body_text()),
        "\x05HwpSummaryInformation": summary_info(),
    })


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..", "samples")
    os.makedirs(out, exist_ok=True)
    write_hwp(os.path.join(out, "sample.hwp"))
    write_hwpx(os.path.join(out, "sample.hwpx"))
    print("wrote", os.path.join(out, "sample.hwp"), os.path.join(out, "sample.hwpx"))


if __name__ == "__main__":
    main()
