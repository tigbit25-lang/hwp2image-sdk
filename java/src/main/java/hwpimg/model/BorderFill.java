// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.IntList;

public final class BorderFill {
    public int attr = 0;
    public BorderLine left = new BorderLine();
    public BorderLine right = new BorderLine();
    public BorderLine top = new BorderLine();
    public BorderLine bottom = new BorderLine();
    public BorderLine diagonal = new BorderLine();
    public long fillType = 0; // bit0 solid colour, bit1 image, bit2 gradient
    public int backgroundColor = -1; // 0xFFFFFFFF = none
    public int patternColor = 0;
    // Hatch drawn over the background colour in patternColor: -1 none, 0 horizontal, 1 vertical,
    // 2 back slash, 3 slash, 4 cross, 5 diagonal cross.
    public int patternType = -1;
    public int alpha = 0; // transparency of the fill: 0 opaque .. 255 clear
    public int imageBinDataId = 0; // when fillType has the image bit
    // How the image fills the box: 0 tile, 1-4 tile along one edge (top, bottom, left, right),
    // 5 stretch to the box, 6-14 original size placed at the centre / an edge / a corner
    // (centre, centre top, centre bottom, left centre, left top, left bottom, right centre,
    // right top, right bottom), 15 zoom keeping the aspect ratio.
    public int imageMode = 5;
    // Picture adjustments in percent (-100..100) and effect (0 none, 1 grey, 2 black and white).
    public int imageBrightness = 0;
    public int imageContrast = 0;
    public int imageEffect = 0;
    // Gradient (fillType bit 2): 1 linear, 2 radial, 3 conical, 4 square; angle in degrees,
    // centre in percent of the box; colours COLORREF from the centre outwards.
    public int gradientType = 1;
    public int gradientAngle = 0;
    public int gradientCenterX = 0;
    public int gradientCenterY = 0;
    public IntList gradientColors = new IntList();

    /** Deep copy (C++ value semantics). */
    public BorderFill copy() {
        BorderFill c = new BorderFill();
        c.attr = attr;
        c.left = left.copy();
        c.right = right.copy();
        c.top = top.copy();
        c.bottom = bottom.copy();
        c.diagonal = diagonal.copy();
        c.fillType = fillType;
        c.backgroundColor = backgroundColor;
        c.patternColor = patternColor;
        c.patternType = patternType;
        c.alpha = alpha;
        c.imageBinDataId = imageBinDataId;
        c.imageMode = imageMode;
        c.imageBrightness = imageBrightness;
        c.imageContrast = imageContrast;
        c.imageEffect = imageEffect;
        c.gradientType = gradientType;
        c.gradientAngle = gradientAngle;
        c.gradientCenterX = gradientCenterX;
        c.gradientCenterY = gradientCenterY;
        c.gradientColors = gradientColors.copy();
        return c;
    }
}
