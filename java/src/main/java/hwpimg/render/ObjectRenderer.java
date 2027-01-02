// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.font.HancomMetrics;
import hwpimg.font.TextPainter;
import hwpimg.metafile.EmfPlayer;
import hwpimg.metafile.SvgPlayer;
import hwpimg.metafile.WmfPlayer;
import hwpimg.model.BorderFill;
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
import hwpimg.raster.Path;
import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;

import java.util.ArrayList;

/**
 * [한글] 그림, 도형, 차트, 글맵시 등 개체를 그린다.
 *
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
            // [한글] 옆에 단 캡션은 개체 높이 안에서 위·가운데·아래로 정렬한다 (n041의 한컴 2024 PDF).
            // A caption beside the object is aligned within the object's height.
            final double room = Math.max(0.0, h - ParagraphRenderer.listHeight(ctx, list, cw));
            final double cy = y + (cap.vertAlign == 1 ? room / 2 : cap.vertAlign == 2 ? room : 0);
            ParagraphRenderer.drawList(ctx, dev, list, cx, cy, cw);
        }
    }

    /** Draws an object with the top-left corner of its box at (x, y). */
    /** [한글] 칸 속 표를 나눠 그릴 끝인가: 걸친 칸이 가운데·아래 정렬이고 걸친 줄이 없다. */
    private static boolean sliceEdge(RenderContext ctx, TableControl table, double e) {
        return TableRenderer.alignedCellAt(ctx, table, e) && !TableRenderer.lineCrosses(ctx, table, e);
    }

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
                    // [한글] 쪽에서 나뉜 칸 속의 셀 나눔 표가 조각 위·아래 끝에 걸리면, 걸린 끝에서 그 표의 칸이 가운데·아래
                    // 정렬이고 그 끝에 걸친 줄이 없을 때 그 조각에 든 부분만 나눠 그린다 (C++ 와 같음).
                    // A cell-split table inside a split cell that crosses the part's edge is drawn as a slice.
                    double winTop = ctx.sliceWinTop;
                    double winBottom = ctx.sliceWinBottom;
                    double winFill = ctx.sliceWinFill;
                    double h = TableRenderer.geometry(ctx, table).rowY.back();
                    ctx.sliceWinTop = 1;
                    ctx.sliceWinBottom = 0;
                    ctx.sliceWinFill = 0;
                    boolean edgeTop = y < winTop - 0.5 && y + h > winTop + 0.5;
                    boolean edgeBottom = y < winBottom - 0.5 && y + h > winBottom + 0.5;
                    // [한글] 칸마다 쪽을 나눈 표의 칸 속 표는 이 조각에 정해 둔 행만 그린다 (layout.CellPager).
                    // A nested table split with its cell draws the rows planned for this part.
                    ArrayList<RenderContext.NestedPart> pieces = ctx.nestedParts.get(table);
                    if (pieces != null) {
                        boolean window = winTop < winBottom;
                        for (RenderContext.NestedPart p : pieces) {
                            if (window && (y + p.y < winTop - 1 || y + p.y >= winBottom)) continue;
                            // 행 안의 빈 자리에서 끝나면 아래 선을 그 끝에 긋는다. / A piece ending in a row's empty rest is closed there.
                            TableRenderer.drawSlice(ctx, dev, table, x, y + p.y, p.from, p.to, p.to < h - 1 ? 1 : 0, p.carry);
                        }
                    } else if (table.pageBreak == 2 && winTop < winBottom && (edgeTop || edgeBottom)
                            && (!edgeTop || sliceEdge(ctx, table, winTop - y))
                            && (!edgeBottom || sliceEdge(ctx, table, winBottom - y))) {
                        double sTop = Math.max(0.0, winTop - y);
                        double sBottom = Math.min(h, winBottom - y);
                        // [한글] 나뉜 칸이 쪽 끝까지 늘려 그려지면 칸 속 표의 나뉜 행도 늘려 그린다. 늘어난 끝은 칸 속 표의
                        // 아래 바깥 여백만큼 위이고, 늘어난 부분은 칸을 다 그린 뒤 다시 그린다 (C++ 와 같음).
                        double fill = 0;
                        if (edgeBottom && sBottom < h - 1 && winFill > winBottom + 0.5) {
                            fill = Math.max(0.0, winFill - winBottom - Math.max(0, table.placement.outerMargin[3]));
                        }
                        TableRenderer.drawSlice(ctx, dev, table, x, y + sTop, sTop, sBottom, fill);
                        if (fill > 0) ctx.nestedFills.add(new RenderContext.NestedFill(table, x, y + sTop, sTop, sBottom, fill));
                    } else {
                        TableRenderer.draw(ctx, dev, table, x, y);
                    }
                    ctx.sliceWinTop = winTop;
                    ctx.sliceWinBottom = winBottom;
                    ctx.sliceWinFill = winFill;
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
     * 글맵시: 줄마다 상자 높이를 나눠 갖고, 글자를 상자 너비에 맞게 가로로 늘린다.
     * 색은 채우기 색 (없으면 선 색, 그것도 없으면 검정).
     */
    private static void drawTextArt(RenderContext ctx, Device dev, GenericControl g, double[] box) {
        ArrayList<String> lines = new ArrayList<>();
        StringBuilder current = new StringBuilder();
        for (int k2 = 0; k2 < g.textArt.length(); k2++) {
            char ch = g.textArt.charAt(k2);
            if (ch == '\n') {
                lines.add(current.toString());
                current.setLength(0);
            } else {
                current.append(ch);
            }
        }
        lines.add(current.toString());
        if (box[2] <= 0 || box[3] <= 0) return;
        double spacing = Math.max(100, Math.min(400, g.textArtLineSpacing)) / 100.0;
        double n = (double) lines.size();
        // n 줄 + (n-1) 줄 간격 여백이 상자 높이를 채운다.
        double size = box[3] / (n + (n - 1) * (spacing - 1));
        CharStyle st = new CharStyle();
        st.fonts = ctx.fonts().resolve(g.textArtFont, g.textArtBold, false);
        st.metrics = HancomMetrics.find(g.textArtFont);
        st.size = size;
        BorderFill f = g.geometry.fill;
        int color = (f.fillType & 1) != 0 && f.backgroundColor != -1 ? f.backgroundColor : g.geometry.lineType != 0
                ? g.geometry.lineColor : 0;
        st.color = RenderContext.colorRef(color);
        if (st.color >> 24 == 0) {
            st.color = Bitmap.argb(255, 0, 0, 0);
        }
        double widest = 0;
        DoubleList widths = new DoubleList();
        for (String line : lines) {
            double w = 0;
            for (int k = 0; k < line.length(); ) {
                int[] units = {1};
                int cp = TextPainter.codePointAt(line, k, units);
                w += LineLayout.advance(st, cp, size);
                k += units[0];
            }
            widths.add(w);
            widest = Math.max(widest, w);
        }
        if (widest <= 0) return;
        double scale = box[2] / widest; // 가장 긴 줄이 상자 너비를 채운다
        for (int i = 0; i < lines.size(); i++) {
            double w = widths.get(i) * scale;
            double x = box[0] + (g.textArtAlign == 0 ? 0 : g.textArtAlign == 2 ? box[2] - w : (box[2] - w) / 2);
            double base = box[1] + (double) i * size * spacing + size * 0.86;
            for (int k = 0; k < lines.get(i).length(); ) {
                int[] units = {1};
                int cp = TextPainter.codePointAt(lines.get(i), k, units);
                double adv = LineLayout.advance(st, cp, size) * scale;
                dev.drawChar(st.fonts, cp, x, base, size, scale, st.color, adv);
                x += adv;
                k += units[0];
            }
        }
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
        if (!g.textArt.isEmpty()) {
            drawTextArt(ctx, dev, g, box);
        }
        for (int li = 0; li < g.lists.size(); li++) {
            if (li == g.caption.list) continue; // drawn outside the box
            ArrayList<Paragraph> list = g.lists.get(li);
            double inner = Math.max(0.0, box[2] - g.textMargin[0] - g.textMargin[1]);
            double top = box[1] + g.textMargin[2];
            // [한글] 세로쓰기 글상자: 단을 오른쪽에서 왼쪽으로 놓고 글자를 위에서 아래로 쌓는다.
            // A text box written vertically: columns from right to left, characters top to bottom.
            if (g.textDirection != 0) {
                double length = Math.max(0.0, box[3] - g.textMargin[2] - g.textMargin[3]);
                // [한글] 세로 정렬(위·가운데·아래)은 단 묶음을 상자 너비 안에서 오른쪽·가운데·왼쪽에 둔다 (한컴).
                // The vertical alignment places the columns across the width of the box.
                double room = Math.max(0.0, inner - ParagraphRenderer.listHeight(ctx, list, length));
                double moved = g.textVertAlign == 1 ? room / 2 : g.textVertAlign == 2 ? room : 0;
                ParagraphRenderer.drawListVertical(ctx, dev, list, box[0] + box[2] - g.textMargin[1] - moved, top, length,
                        g.textDirection);
                continue;
            }
            if (g.textVertAlign != 0) {
                double innerH = box[3] - g.textMargin[2] - g.textMargin[3];
                // [한글] 글상자 안에서 위아래로 글을 밀어내는 개체(표 등)도 내용의 높이에 넣는다. 한컴은 그 개체까지 들어가게
                // 글상자를 키워 저장하므로, 글만 세면 글이 아래로 밀린다.
                // Objects that push the text of the box up and down count as content: Hancom grows the box to hold them.
                double room = innerH - Math.max(ParagraphRenderer.listHeight(ctx, list, inner), ParagraphRenderer.flowingExtent(ctx, list, inner));
                if (room > 0) {
                    double offset = g.textVertAlign == 1 ? room / 2 : room;
                    // [한글] 글 뒤·글 앞에 놓인 문단 기준 개체(글상자 안의 표 등)가 정렬로 내린 자리에서 글상자 아래를
                    // 넘으면, 넘지 않을 만큼만 내린다 (칸과 같은 규칙, TableRenderer.drawSlice).
                    // Objects behind or in front of the text are not pushed below the box by the alignment.
                    offset = Math.min(offset, Math.max(0.0, innerH - ParagraphRenderer.layeredExtent(ctx, list, inner)));
                    top += offset;
                }
            }
            // [한글] 글상자 안 개체도 칸처럼 글 영역 위 끝보다 위로 나가지 않는다 (한컴 2024).
            // Objects in a text box stay below the top of its text, as in a cell.
            ctx.cellListTop = top;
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
        floatPosition(ctx, pl, paraTop, areaX, areaWidth, x, y, 0, 0);
    }

    /** Same, with the anchoring paragraph's left and right margins (C++ default arguments). */
    public static void floatPosition(RenderContext ctx, ObjectPlacement pl, double paraTop, double areaX,
            double areaWidth, double[] x, double[] y, double paraLeft, double paraRight) {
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
            case 3:
                // [한글] 문단 기준 가로 위치는 문단의 왼쪽·오른쪽 여백 안쪽에서 잰다 (C++ 와 같음)
                refX = areaX + paraLeft;
                refW = areaWidth - paraLeft - paraRight;
                flow = true;
                break;
            default:
                flow = true;
                break;
        }
        int ha = pl.horzAlign();
        if (ha == 1) {
            x[0] = refX + (refW - w) / 2 + pl.horzOffset;
        } else if (ha == 2 || ha == 4) {
            // [한글] 단·문단 기준으로 오른쪽에 맞춘 개체는 오른쪽 바깥 여백만큼 안쪽에 놓인다 (C++ 쪽 주석 참고).
            x[0] = refX + refW - w - pl.horzOffset - (flow ? pl.outerMargin[1] : 0);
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
        } else if (SvgPlayer.isSvg(mf)) {
            SvgPlayer.play(dev, mf, fx, fy, fw, fh);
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
        if (pic.video) drawPlayMark(dev, x, y, w, h);
        drawPictureBorder(dev, pic, x, y, w, h);
    }

    private static void addCircle(Path ring, double cx, double cy, double r, boolean reverse) {
        final double k = 0.5522847498;
        double s = reverse ? -1 : 1;
        ring.moveTo(cx + r, cy);
        ring.cubicTo(cx + r, cy + s * k * r, cx + k * r, cy + s * r, cx, cy + s * r);
        ring.cubicTo(cx - k * r, cy + s * r, cx - r, cy + s * k * r, cx - r, cy);
        ring.cubicTo(cx - r, cy - s * k * r, cx - k * r, cy - s * r, cx, cy - s * r);
        ring.cubicTo(cx + k * r, cy - s * r, cx + r, cy - s * k * r, cx + r, cy);
        ring.close();
    }

    /** [한글] 동영상 재생 표시: 가운데에 흰 고리와 흰 삼각형 (한컴 2024 PDF에서 잰 크기, 한 변 50pt). */
    public static void drawPlayMark(Device dev, double x, double y, double w, double h) {
        double side = Math.min(5020.0, 0.9 * Math.min(w, h));
        if (side <= 0) return;
        double cx = x + w / 2;
        double cy = y + h / 2;
        final int white = 0xFFFFFFFF;
        Path ring = new Path();
        addCircle(ring, cx, cy, 0.44 * side, false);
        addCircle(ring, cx, cy, 0.39 * side, true);
        dev.fillPath(ring, white);
        Path tri = new Path();
        tri.moveTo(cx - 0.17 * side, cy - 0.24 * side);
        tri.lineTo(cx + 0.22 * side, cy);
        tri.lineTo(cx - 0.17 * side, cy + 0.24 * side);
        tri.close();
        dev.fillPath(tri, white);
    }

    private ObjectRenderer() {}
}
