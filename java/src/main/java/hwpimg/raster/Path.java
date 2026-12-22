// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.raster;

import hwpimg.util.DoubleList;
import hwpimg.util.IntList;

/**
 * [한글] 그리기 경로 (직선, 곡선).
 *
 * Vector path made of move/line/quadratic/cubic/close commands in double
 * coordinates. Glyph outlines and (later) drawing objects are built as paths
 * and filled by Rasterizer.
 */
public final class Path {
    public static final int MOVE = 0;
    public static final int LINE = 1;
    public static final int QUAD = 2;
    public static final int CUBIC = 3;
    public static final int CLOSE = 4;

    private IntList verbs = new IntList();
    private DoubleList coords = new DoubleList();

    public boolean isEmpty() { return verbs.isEmpty(); }
    public IntList verbs() { return verbs; }
    public DoubleList coords() { return coords; }

    public void moveTo(double x, double y) {
        verbs.add(MOVE);
        coords.add(x);
        coords.add(y);
    }

    public void lineTo(double x, double y) {
        verbs.add(LINE);
        coords.add(x);
        coords.add(y);
    }

    public void quadTo(double cx, double cy, double x, double y) {
        verbs.add(QUAD);
        coords.add(cx);
        coords.add(cy);
        coords.add(x);
        coords.add(y);
    }

    public void cubicTo(double c1x, double c1y, double c2x, double c2y, double x, double y) {
        verbs.add(CUBIC);
        coords.add(c1x);
        coords.add(c1y);
        coords.add(c2x);
        coords.add(c2y);
        coords.add(x);
        coords.add(y);
    }

    public void close() { verbs.add(CLOSE); }

    /** Adds an axis-aligned rectangle as a closed sub-path. */
    public void addRect(double x, double y, double w, double h) {
        moveTo(x, y);
        lineTo(x + w, y);
        lineTo(x + w, y + h);
        lineTo(x, y + h);
        close();
    }

    /** Appends all sub-paths of `other`. */
    public void append(Path other) {
        verbs.addAll(other.verbs);
        coords.addAll(other.coords);
    }

    /**
     * Returns a copy with every point mapped by
     *   x' = a*x + c*y + e,  y' = b*x + d*y + f.
     */
    public Path transformed(double a, double b, double c, double d, double e, double f) {
        Path out = new Path();
        out.verbs = verbs.copy();
        out.coords.resize(coords.size());
        for (int i = 0; i + 1 < coords.size(); i += 2) {
            double x = coords.get(i);
            double y = coords.get(i + 1);
            out.coords.set(i, a * x + c * y + e);
            out.coords.set(i + 1, b * x + d * y + f);
        }
        return out;
    }

    /**
     * Bounding box of all points (control points included): {minX, minY, maxX, maxY}.
     * Returns false when the path has no points.
     */
    public boolean bounds(DoubleList out) {
        if (coords.isEmpty()) return false;
        double minX = coords.get(0);
        double minY = coords.get(1);
        double maxX = coords.get(0);
        double maxY = coords.get(1);
        for (int i = 0; i + 1 < coords.size(); i += 2) {
            double x = coords.get(i);
            double y = coords.get(i + 1);
            if (x < minX) {
                minX = x;
            }
            if (x > maxX) {
                maxX = x;
            }
            if (y < minY) {
                minY = y;
            }
            if (y > maxY) {
                maxY = y;
            }
        }
        out.assignValues(minX, minY, maxX, maxY);
        return true;
    }
}
