# Copyright (c) 2026 Wonki Moon
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Noncommercial use only; commercial use needs a separate license. See LICENSE.

"""Collects the glyph advance widths of the fonts in PDFs printed by Hancom Office
(developer tool, not used at runtime).

usage: python extract_widths.py OUT.json FILE.pdf...

Hancom embeds its fonts as CID TrueType subsets whose width arrays and
ToUnicode maps give the advance of every character it printed. For each font
the most common width per code point is kept (1/1000 em); key -1 holds the
font's default width. Needs pdfminer.six. The output feeds gen_metrics.py.
"""
import sys, os, json, collections
from pdfminer.pdfparser import PDFParser
from pdfminer.pdfdocument import PDFDocument
from pdfminer.pdfpage import PDFPage
from pdfminer.pdfinterp import PDFResourceManager
from pdfminer.pdftypes import resolve1
import logging; logging.disable(logging.CRITICAL)
out=collections.defaultdict(lambda: collections.defaultdict(collections.Counter))
def fname(spec):
    bf=resolve1(spec.get('BaseFont'))
    n=bf.name if hasattr(bf,'name') else str(bf)
    if isinstance(n,bytes): n=n.decode('cp949','replace')
    if '+' in n: n=n.split('+',1)[1]
    return n
outPath=sys.argv[1]
files=sys.argv[2:]
for i,f in enumerate(files):
    try:
        fp=open(f,'rb'); doc=PDFDocument(PDFParser(fp)); rm=PDFResourceManager()
        seen=set()
        for page in PDFPage.create_pages(doc):
            fonts=resolve1(page.resources.get('Font')) if page.resources else None
            if not fonts: continue
            for k,ref in fonts.items():
                key=getattr(ref,'objid',None)
                if key in seen: continue
                seen.add(key)
                spec=resolve1(ref)
                if resolve1(spec.get('Subtype')).name!='Type0': continue
                try: font=rm.get_font(key,spec)
                except Exception: continue
                name=fname(spec)
                um=getattr(font,'unicode_map',None)
                if um is None: continue
                for cid,w in font.widths.items():
                    try: u=um.get_unichr(cid)
                    except Exception: continue
                    if len(u)!=1: continue
                    out[name][ord(u)][int(round(w))]+=1
                if font.default_width is not None:
                    out[name][-1][int(font.default_width)]+=1
        fp.close()
    except Exception as e:
        pass
res={n:{str(u):c.most_common(1)[0][0] for u,c in m.items()} for n,m in out.items()}
json.dump(res,open(outPath,'w'),ensure_ascii=False)
print(len(res),'fonts')
