// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.metafile.EmfPlayer;
import hwpimg.metafile.WmfPlayer;
import hwpimg.model.Caption;
import hwpimg.model.Control;
import hwpimg.model.ControlKind;
import hwpimg.model.EquationControl;
import hwpimg.model.GenericControl;
import hwpimg.model.ObjectPlacement;
import hwpimg.model.Paragraph;
import hwpimg.model.PictureControl;
import hwpimg.model.ShapeGeometry;
import hwpimg.model.TableControl;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;

import java.util.ArrayList;

/**
 * Draws tables, pictures and text boxes, and works out where floating
 * objects go from their placement (relative to the paper, page, column or
 * paragraph, with alignment and offsets).
 */
public final class ObjectRenderer {
    private static final int MAX_DEPTH = 12;
    private static final double HWPUNIT_PER_PIXEL = 75.0; // 96 dpi, the usual reference for picture crops

    /**
     * The control's caption beside its box (x, y, w, h); `top`/`bottom` say whether the box's
     * first and last parts are on this page (a split table shows its caption once).
     * Shift from an object's stored position to its box when a top or left caption takes the
     * first part of the space the position describes.
     */
    public static void captionShift(RenderContext ctx, Control control, double w, double[] dx, double[] dy) {
        dx[0] = 0;
        dy[0] = 0;
        Caption cap = control.caption;
        if (cap.list < 0 || cap.list >= control.lists.size()) return;
        if (cap.side == 2) {
            dy[0] = ParagraphRenderer.listHeight(ctx, control.lists.get(cap.list), w) + cap.gap;
        } else if (cap.side == 0) {
            dx[0] = (cap.width > 0 ? cap.width : w / 3) + cap.gap;
        }
    }

    public static void drawCaption(RenderContext ctx, Device dev, Control control, double x, double y, double w,
            double h, boolean top, boolean bottom) {
        Caption cap = control.caption;
        if (cap.list < 0 || cap.list >= control.lists.size()) return;
        ArrayList<Paragraph> list = control.lists.get(cap.list);
        // Captions sit outside the object's box: above or below it across its width, or beside it.
        if (cap.side == 2 || cap.side == 3) {
            if ((cap.side == 2 && !top) || (cap.side == 3 && !bottom)) return;
            double ch = ParagraphRenderer.listHeight(ctx, list, w);
            double cy = cap.side == 2 ? y - cap.gap - ch : y + h + cap.gap;
            ParagraphRenderer.drawList(ctx, dev, list, x, cy, w);
        } else {
            if (!top) return;
            double cw = cap.width > 0 ? cap.width : w / 3;
            double cx = cap.side == 0 ? x - cap.gap - cw : x + w + cap.gap;
            ParagraphRenderer.drawList(ctx, dev, list, cx, y, cw);
        }
    }

    /** Draws an object with the top-left corner of its box at (x, y). */
    public static void draw(RenderContext ctx, Device dev, Control control, double x, double y) {
        if (ctx.depth >= MAX_DEPTH) return;
        if (control.caption.list >= 0) {
            ObjectPlacement pl = LineLayout.placementOf(control);
            if (pl != null) {
                double h = pl.height;
                if (control.kind() == ControlKind.TABLE) {
                    h = TableRenderer.geometry(ctx, (TableControl) control).rowY.back();
                }
                drawCaption(ctx, dev, control, x, y, pl.width, h, true, true);
            }
        }
        ctx.depth++;
        switch (control.kind()) {
            case TABLE:
                {
                    TableControl table = (TableControl) control;
                    TableRenderer.draw(ctx, dev, table, x, y);
                    break;
                }
            case PICTURE:
                {
                    PictureControl pic = (PictureControl) control;
                    drawPicture(ctx, dev, pic, x, y, pic.placement.width, pic.placement.height);
                    break;
                }
            case SHAPE:
                {
                    GenericControl g = control instanceof GenericControl ? (GenericControl) control : null;
                    if (g == null) break;
                    double[] m = new double[6];
                    double[] sx = {0};
                    double[] sy = {0};
                    if (g.children.isEmpty()) {
                        ShapeRenderer.shadowOrigin(g.geometry, g.placement.width, g.placement.height, sx, sy);
                    }
                    ShapeRenderer.topMatrix(g.geometry, x + sx[0], y + sy[0], g.placement.width, g.placement.height,
                            m);
                    drawShape(ctx, dev, g, m, x + sx[0], y + sy[0]);
                    break;
                }
            case EQUATION:
                EquationRenderer.draw(ctx, dev, (EquationControl) control, x, y);
                break;
            default:
                break;
        }
        ctx.depth--;
    }

    /**
     * Draws a shape mapped by `m`, its text box and its group members (placed from the
     * top-level group's origin).
     */
    private static void drawShape(RenderContext ctx, Device dev, GenericControl g, double[] m, double groupX,
            double groupY) {
        ShapeRenderer.draw(ctx, dev, g.geometry, m);
        double[] box = new double[4];
        ShapeRenderer.bounds(g.geometry, m, box);
        if (g.geometry.originalWidth <= 0 && g.hasPlacement) {
            box[2] = g.placement.width;
            box[3] = g.placement.height;
        }
        for (int li = 0; li < g.lists.size(); li++) {
            if (li == g.caption.list) continue; // drawn outside the box
            ArrayList<Paragraph> list = g.lists.get(li);
            double inner = Math.max(0.0, box[2] - g.textMargin[0] - g.textMargin[1]);
            double top = box[1] + g.textMargin[2];
            if (g.textVertAlign != 0) {
                double room = box[3] - g.textMargin[2] - g.textMargin[3] - ParagraphRenderer.listHeight(ctx, list,
                        inner);
                if (room > 0) {
                    top += g.textVertAlign == 1 ? room / 2 : room;
                }
            }
            ParagraphRenderer.drawList(ctx, dev, list, box[0] + g.textMargin[0], top, inner);
        }
        // Members of a group: their matrices place them in the top-level group's box.
        for (Control child : g.children) {
            if (ctx.depth >= MAX_DEPTH) break;
            ctx.depth++;
            if (child.kind() == ControlKind.PICTURE) {
                PictureControl pic = (PictureControl) child;
                double[] cm = new double[6];
                if (pic.geometry.inGroup) {
                    ShapeRenderer.groupMatrix(pic.geometry, groupX, groupY, cm);
                } else {
                    ShapeRenderer.boxMatrix(pic.geometry, groupX + pic.placement.horzOffset,
                            groupY + pic.placement.vertOffset, pic.placement.width, pic.placement.height, cm);
                }
                double[] pb = new double[4];
                ShapeRenderer.bounds(pic.geometry, cm, pb);
                if (pic.geometry.originalWidth <= 0) {
                    pb[0] = groupX;
                    pb[1] = groupY;
                    pb[2] = g.placement.width;
                    pb[3] = g.placement.height;
                }
                drawPicture(ctx, dev, pic, pb[0], pb[1], pb[2], pb[3]);
            } else {
                GenericControl member = child instanceof GenericControl ? (GenericControl) child : null;
                if (member != null) {
                    double[] cm = new double[6];
                    if (member.geometry.inGroup) {
                        ShapeRenderer.groupMatrix(member.geometry, groupX, groupY, cm);
                    } else {
                        ShapeRenderer.boxMatrix(member.geometry, groupX + member.placement.horzOffset,
                                groupY + member.placement.vertOffset, member.placement.width, member.placement.height,
                                cm);
                    }
                    drawShape(ctx, dev, member, cm, groupX, groupY);
                } else {
                    draw(ctx, dev, child, groupX, groupY);
                }
            }
            ctx.depth--;
        }
    }

    /**
     * Top-left corner of a floating object's box. `paraTop` is the top of the anchoring
     * paragraph, `areaX`/`areaWidth` the column or cell it is in.
     */
    public static void floatPosition(RenderContext ctx, ObjectPlacement pl, double paraTop, double areaX,
            double areaWidth, double[] x, double[] y) {
        double w = pl.width;
        double h = pl.height;
        // Horizontal reference: 0 paper, 1 page (body), 2 column, 3 paragraph.
        double refX = areaX;
        double refW = areaWidth;
        boolean flow = false;
        switch (pl.horzRelTo()) {
            case 0:
                refX = 0;
                refW = ctx.paperWidth;
                break;
            case 1:
                refX = ctx.bodyX;
                refW = ctx.bodyWidth;
                break;
            default:
                flow = true;
                break;
        }
        int ha = pl.horzAlign();
        if (ha == 1) {
            x[0] = refX + (refW - w) / 2 + pl.horzOffset;
        } else if (ha == 2 || ha == 4) {
            x[0] = refX + refW - w - pl.horzOffset;
        } else {
            x[0] = refX + pl.horzOffset + (flow ? pl.outerMargin[0] : 0);
        }
        // Vertical reference: 0 paper, 1 page (body), 2 paragraph.
        int va = pl.vertAlign();
        if (pl.vertRelTo() == 2) {
            y[0] = paraTop + pl.vertOffset + pl.outerMargin[2];
            return;
        }
        double refY = pl.vertRelTo() == 0 ? 0 : ctx.bodyY;
        double refH = pl.vertRelTo() == 0 ? ctx.paperHeight : ctx.bodyHeight;
        if (va == 1) {
            y[0] = refY + (refH - h) / 2 + pl.vertOffset;
        } else if (va == 2 || va == 4) {
            y[0] = refY + refH - h - pl.vertOffset;
        } else {
            y[0] = refY + pl.vertOffset;
        }
    }

    /** Draws a WMF/EMF picture (or the metafile preview of an OLE object) into the box. */
    private static void drawMetafile(RenderContext ctx, Device dev, PictureControl pic, double x, double y, double w,
            double h) {
        ByteList mf = ctx.metafile(pic.binDataId);
        // 미리보기가 없는 옛 차트: 저장된 데이터로 차트를 그린다.
        if (mf == null) {
            mf = pic.chartXml != null ? ctx.ooxmlChart(pic.chartXml, w, h) : ctx.chart(pic.binDataId, w, h);
        }
        if (mf == null) return;
        double fx = x;
        double fy = y;
        double fw = w;
        double fh = h;
        boolean cropped = pic.cropRight > pic.cropLeft && pic.cropBottom > pic.cropTop && pic.originalWidth > 0
                && pic.originalHeight > 0;
        if (cropped) {
            // Draw the whole picture so that the visible part lands in the box.
            double kx = w / (pic.cropRight - pic.cropLeft);
            double ky = h / (pic.cropBottom - pic.cropTop);
            fx = x - pic.cropLeft * kx;
            fy = y - pic.cropTop * ky;
            fw = pic.originalWidth * kx;
            fh = pic.originalHeight * ky;
        }
        dev.pushClip(x, y, w, h);
        if (EmfPlayer.isEmf(mf)) {
            EmfPlayer.play(ctx, dev, mf, fx, fy, fw, fh);
        } else {
            WmfPlayer.play(ctx, dev, mf, fx, fy, fw, fh);
        }
        dev.popClip();
        drawPictureBorder(dev, pic, x, y, w, h);
    }

    private static void drawPictureBorder(Device dev, PictureControl pic, double x, double y, double w, double h) {
        ShapeGeometry g = pic.geometry;
        if (g.lineType > 0 && g.lineColor != -1) {
            double lw = g.lineWidth > 0 ? g.lineWidth : 28.0;
            int color = RenderContext.colorRef(g.lineColor);
            dev.drawLine(x, y, x + w, y, lw, color, g.lineType);
            dev.drawLine(x, y + h, x + w, y + h, lw, color, g.lineType);
            dev.drawLine(x, y, x, y + h, lw, color, g.lineType);
            dev.drawLine(x + w, y, x + w, y + h, lw, color, g.lineType);
        }
    }

    /** Draws a picture (with its crop) into the box. */
    public static void drawPicture(RenderContext ctx, Device dev, PictureControl pic, double x, double y, double w,
            double h) {
        if (w <= 0 || h <= 0) return;
        Bitmap img = ctx.image(pic.binDataId);
        if (img == null) {
            drawMetafile(ctx, dev, pic, x, y, w, h);
            return;
        }
        if (pic.brightness != 0 || pic.contrast != 0 || pic.effect != 0) {
            // Washed-out watermark, grey scale ...: adjust a copy of the image.
            img = BorderPainter.adjust(img, pic.brightness, pic.contrast, pic.effect);
        }
        double iw = img.width();
        double ih = img.height();
        double sx = 0;
        double sy = 0;
        double sw = iw;
        double sh = ih;
        boolean cropped = pic.cropRight > pic.cropLeft && pic.cropBottom > pic.cropTop;
        if (cropped) {
            // Crop coordinates are HWPUNIT of the original image size.
            double refW = pic.originalWidth > 0 ? pic.originalWidth : Math.max(iw * HWPUNIT_PER_PIXEL,
                    1.0 * pic.cropRight);
            double refH = pic.originalHeight > 0 ? pic.originalHeight : Math.max(ih * HWPUNIT_PER_PIXEL,
                    1.0 * pic.cropBottom);
            sx = pic.cropLeft * iw / refW;
            sy = pic.cropTop * ih / refH;
            sw = (pic.cropRight - pic.cropLeft) * iw / refW;
            sh = (pic.cropBottom - pic.cropTop) * ih / refH;
            sx = Math.max(0.0, Math.min(sx, iw - 1));
            sy = Math.max(0.0, Math.min(sy, ih - 1));
            sw = Math.max(1.0, Math.min(sw, iw - sx));
            sh = Math.max(1.0, Math.min(sh, ih - sy));
        }
        // A picture turned a quarter turn (e.g. a camera photo stored on its side): the part shown
        // is turned before it fills the box.
        double[] m = pic.geometry.matrix;
        boolean quarter = Math.abs(m[0]) < 1e-9 && Math.abs(m[4]) < 1e-9 && Math.abs(m[1]) > 1e-9
                && Math.abs(m[3]) > 1e-9;
        if (quarter) {
            int x0 = (int) sx;
            int y0 = (int) sy;
            int cw = Math.max(1, Math.min((int) sw, img.width() - x0));
            int ch = Math.max(1, Math.min((int) sh, img.height() - y0));
            Bitmap turned = new Bitmap(ch, cw, 0);
            boolean clockwise = m[1] < 0; // the top of the picture goes to the right
            for (int yy = 0; yy < ch; yy++) {
                for (int xx = 0; xx < cw; xx++) {
                    int v = img.get(x0 + xx, y0 + yy);
                    if (clockwise) {
                        turned.set(ch - 1 - yy, xx, v);
                    } else {
                        turned.set(yy, cw - 1 - xx, v);
                    }
                }
            }
            dev.drawImage(turned, 0, 0, ch, cw, x, y, w, h);
            drawPictureBorder(dev, pic, x, y, w, h);
            return;
        }
        dev.drawImage(img, sx, sy, sw, sh, x, y, w, h);
        drawPictureBorder(dev, pic, x, y, w, h);
    }

    private ObjectRenderer() {}
}
