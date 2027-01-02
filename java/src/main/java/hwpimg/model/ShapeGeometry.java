// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.IntList;

/**
 * Drawing data of a shape object: its outline, line and fill, and where its own
 * coordinates land on the page.
 */
public final class ShapeGeometry {
    public static final int NONE = 0; // group, picture or unknown object
    public static final int LINE = 1;
    public static final int RECT = 2;
    public static final int ELLIPSE = 3;
    public static final int ARC = 4;
    public static final int POLYGON = 5;
    public static final int CURVE = 6;

    public int type = NONE;
    // Size of the shape's own coordinate space (HWPUNIT).
    public int originalWidth = 0;
    public int originalHeight = 0;
    // Size the shape is drawn at (0 when not stored).
    public int currentWidth = 0;
    public int currentHeight = 0;
    // Member of a group: `matrix` maps own coordinates to the top-level group's box.
    public boolean inGroup = false;
    // x' = m[0]*x + m[1]*y + m[2],  y' = m[3]*x + m[4]*y + m[5]
    public double[] matrix = {1, 0, 0, 0, 1, 0};
    // Outline: colour COLORREF, width HWPUNIT, type as border lines (0 none, 1 solid, 2 dash, ...).
    public int lineColor = 0;
    public int lineWidth = 0;
    public int lineType = 0;
    // Line ends (open outlines): style 0 none, 1 arrow, 2 spear, 3 concave arrow, 4 diamond, 5 circle,
    // 6 box; size 0..8 = (length small/medium/large) * 3 + (width small/medium/large); fill for 4..6.
    // Shadow: type 0 none, 1-4 parallel (left-top, right-top, left-bottom, right-bottom), 5-8 sheared,
    // 9-12 perspective, 13 smaller, 14 larger; colour COLORREF; offset HWPUNIT; alpha 0 opaque .. 255 clear.
    public int shadowType = 0;
    public int shadowColor = 0xB2B2B2;
    public int shadowOffsetX = 0;
    public int shadowOffsetY = 0;
    public int shadowAlpha = 0;
    public int headStyle = 0;
    public int tailStyle = 0;
    public int headSize = 0;
    public int tailSize = 0;
    public boolean headFill = true;
    public boolean tailFill = true;
    // Fill (fillType, colours, gradient, picture) and its transparency (0 opaque ... 255 clear).
    public BorderFill fill = new BorderFill();
    public int fillAlpha = 0;
    public int roundRate = 0; // RECT: corner radius in percent of the shorter side
    public int arcType = 0; // ARC: 0 arc, 1 pie, 2 chord
    /**
     * [한글] 연결선을 지나는 점의 목록(x, y 쌍, 첫 점이 시작점이고 마지막 점이 끝점)으로 놓는다. route: 0 직선, 1 꺾임, 2 곡선.
     * 이어진 개체를 옮기면 한컴은 이 목록만 고치고 시작점과 끝점은 그대로 두므로, 목록이 있으면 목록을 따른다.
     * Sets a connector to the points it passes, its start and end included: 0 straight, 1 bent, 2 curved.
     * Hancom may leave the plain start and end behind when a joined object moves, so the list wins.
     */
    public void setConnector(int route, IntList passed) {
        if (route < 0 || route > 2 || points.size() != 4 || passed.size() < 4) return;
        points.clear();
        if (route == 0) {
            points.addAll(passed.sub(0, 2));
            points.addAll(passed.sub(passed.size() - 2, passed.size()));
            return;
        }
        points.addAll(passed);
        if (route == 2) segmentTypes.assign(1, 1);
    }
    // LINE: start and end (a connector also has the points it passes, segmentTypes[0] = 1 when curved); ARC: centre, axis 1, axis 2; POLYGON/CURVE: the points (x, y pairs).
    public IntList points = new IntList();
    // CURVE: per segment 0 straight, 1 curved.
    public IntList segmentTypes = new IntList();

    /**
     * Sets the line ends from an HWP outline attribute word (bits 10-15/16-21 styles,
     * 22-25/26-29 sizes, 30/31 fills).
     */
    public void setLineEnds(long attr) {
        headStyle = (int) ((attr >> 10) & 0x3F);
        tailStyle = (int) ((attr >> 16) & 0x3F);
        headSize = (int) ((attr >> 22) & 0xF);
        tailSize = (int) ((attr >> 26) & 0xF);
        headFill = ((attr >> 30) & 1) != 0;
        tailFill = ((attr >> 31) & 1) != 0;
    }
}
