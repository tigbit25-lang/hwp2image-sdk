// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.ByteList;

public final class PictureControl extends Control {
    public ObjectPlacement placement = new ObjectPlacement();
    public int binDataId = 0; // 1-based reference into DocInfo.binData
    // Visible part of the original image, in HWPUNIT of its original size (0,0,0,0 = whole image).
    public int cropLeft = 0;
    public int cropTop = 0;
    public int cropRight = 0;
    public int cropBottom = 0;
    // Original image size in HWPUNIT when known (HWPX imgDim), else 0.
    public int originalWidth = 0;
    public int originalHeight = 0;
    // Picture adjustments: brightness and contrast (-100..100) and effect (0 real, 1 grey
    // scale, 2 black and white); Hancom's watermark is brightness 70, contrast -50.
    public int brightness = 0;
    public int contrast = 0;
    public int effect = 0;
    public ShapeGeometry geometry = new ShapeGeometry(); // place inside a group
    public boolean ole = false; // embedded OLE object: binDataId holds the compound file with its preview
    public boolean video = false; // 동영상: binDataId 는 미리보기 그림, 그 위에 재생 표시를 그린다
    // HWPX 차트(hp:chart)의 OOXML 차트 부분 바이트 (미리보기가 없을 때 이것으로 그린다).
    public ByteList chartXml;

    public PictureControl() { super(ControlKind.PICTURE, Document.ctrlId('$', 'p', 'i', 'c')); }
}
