# Third-party notices

This SDK links no third-party code. It embeds the fonts listed at the end of this
file.

The SDK's own license (LICENSE, PolyForm Noncommercial 1.0.0) does not apply to the
third-party material listed here, which stays under its own terms.

## Code page 949 table

`engine/src/hwpimg/io/Cp949Table.cpp` holds the Korean Windows code page (949)
mapping to Unicode, generated from the published Microsoft mapping
(unicode.org, Public/MAPPINGS/VENDORS/MICSFT/WINDOWS/CP949.TXT).

## Embedded fonts

The library embeds these fonts (see fonts/README.md). All are licensed under the
SIL Open Font License, Version 1.1; the full license texts are in fonts/OFL-Nanum.txt
fonts/OFL-NotoSerifKR.txt and fonts/substitute/OFL-*.txt.

- Nanum Gothic, Nanum Myeongjo (Regular, Bold), unmodified.
  Copyright (c) 2010, NHN Corporation, with Reserved Font Names Nanum, NanumGothic,
  NanumMyeongjo and others.
- Noto Serif KR, a subset (Hanja and symbols, weight 400) made with
  tools/fonts/make_fallback.py. Copyright 2012 Google Inc. No Reserved Font Name.
- Subsets (letters and digits) under other names, made with tools/fonts/make_substitutes.py,
  in the native library only (not in the Java JAR):
  - HwpSubGothic: Noto Sans KR. Copyright 2014-2021 Adobe, with Reserved Font Name "Source".
  - HwpSubHeadline: Gothic A1 ExtraBold. (C) Copyright HanYang I&C Co.,Ltd.
  - HwpSubArial, HwpSubTimes, HwpSubCourier: Arimo, Tinos, Cousine. Copyright 2026 The Arimo,
    Tinos and Cousine Project Authors.
  - HwpSubCalibri: Carlito. Copyright 2013 The Carlito Project Authors, with Reserved Font
    Name "Carlito".
