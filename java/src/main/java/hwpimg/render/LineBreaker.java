// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.font.TextPainter;
import hwpimg.model.Caption;
import hwpimg.model.Control;
import hwpimg.model.ControlKind;
import hwpimg.model.Document;
import hwpimg.model.EquationControl;
import hwpimg.model.GenericControl;
import hwpimg.model.Lang;
import hwpimg.model.LineSeg;
import hwpimg.model.LineSpacingType;
import hwpimg.model.ObjectPlacement;
import hwpimg.model.ParaShape;
import hwpimg.model.Paragraph;
import hwpimg.model.TabDef;
import hwpimg.model.TableControl;
import hwpimg.util.BoolList;
import hwpimg.util.DoubleList;
import hwpimg.util.MathUtil;

import java.util.ArrayList;

/**
 * [한글] 저장된 줄 정보가 없거나 맞지 않는 문단의 줄을 나눈다.
 *
 * Breaks a paragraph into lines when the file carries no stored line
 * segments (some HWPX writers omit them). Greedy: breaks after spaces,
 * or between characters when a word does not fit. Vertical positions
 * start at the paragraph's spacing-before and grow by line height plus
 * line spacing.
 */
public final class LineBreaker {
    private static boolean isHangul(int c) {
        return (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F);
    }

    private static boolean isIdeograph(int c) {
        return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0xF900 && c <= 0xFAFF)
                || (c >= 0x3040 && c <= 0x30FF) || (c >= 0x3300 && c <= 0x33FF);
    }

    private static boolean isLatinLetter(int c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                || (c >= 0xC0 && c <= 0x24F);
    }

    // Characters that may not begin a line (closing marks and punctuation).
    private static boolean startForbidden(int c) {
        switch (c) {
            case ')':
            case ']':
            case '}':
            case ',':
            case '.':
            case ':':
            case ';':
            case '!':
            case '?':
            case '%':
            case 0x2019:
            case 0x201D:
            case 0x3001:
            case 0x3002:
            case 0x3009:
            case 0x300B:
            case 0x300D:
            case 0x300F:
            case 0x3011:
            case 0x3015:
            case 0xFF09:
            case 0xFF0C:
            case 0xFF0E:
            case 0xFF1A:
            case 0xFF1B:
            case 0xFF01:
            case 0xFF1F:
            case 0xFF05:
            case 0x00B7:
            case 0x2026:
            case 0x2025:
            case 0x00B0:
            case 0x2032:
            case 0x2033:
            case 0x2103:
            case 0x30FB:
            case 0x318D:
                return true;
            default:
                return false;
        }
    }

    // Characters that may not end a line (opening marks).
    private static boolean endForbidden(int c) {
        switch (c) {
            case '(':
            case '[':
            case '{':
            case '<':
            case 0x2018:
            case 0x201C:
            case 0x3008:
            case 0x300A:
            case 0x300C:
            case 0x300E:
            case 0x3010:
            case 0x3014:
            case 0xFF08:
                return true;
            default:
                return false;
        }
    }

    // [한글] 한글처럼 글자마다 나뉘는 부호: 전각 부호, 화살표, 수학 기호, 도형, 낫표 (저장된 줄에서 확인).
    // Symbols that break like Hangul: full-width marks, arrows, mathematical signs, shapes and corner brackets.
    private static boolean isWideSymbol(int c) {
        return c == 0xF7 || c == 0xD7 || (c >= 0x2190 && c <= 0x22FF) || (c >= 0x25A0 && c <= 0x26FF) || (c >= 0x3001 && c <= 0x303F)
                || (c >= 0xFF01 && c <= 0xFF5E);
    }

    // True when a line may end just before text[k], given the paragraph's break units.
    public static boolean canBreakBefore(String text, int k, int latinUnit, int otherUnit) {
        if (k == 0 || k >= text.length()) return false;
        int c = text.charAt(k);
        int prev = text.charAt(k - 1);
        if (c >= 0xDC00 && c <= 0xDFFF) return false; // inside a surrogate pair
        if (prev == ' ' || prev == 0x3000 || prev == 0x2007) return true;
        if (prev == Document.SOFT_HYPHEN) return true; // [한글] 숨은 하이픈 뒤에서 나눌 수 있다
        // [한글] 가운뎃점 대신 쓰는 아래아(ㆍ)는 글자 단위로 나누는 문단에서 줄 머리에 올 수 있다 (저장된 줄 391개 가운데 388개).
        // The letter used as a middle dot may start a line where Hangul breaks between letters.
        if (c == 0x318D && otherUnit == 1 && isHangul(prev)) return true;
        if (startForbidden(c) || endForbidden(prev)) return false;
        // [한글] 영문을 글자 단위로 나누면 숫자와 반각 부호 사이에서도 나눈다 ("-----" 등, 저장된 줄 1,301개에서 확인).
        // Where Latin breaks between letters, so do digits and ASCII marks.
        if (latinUnit == 2 && (c < 0x80 || prev < 0x80)) return true;
        if (otherUnit == 1) {
            // [한글] 여는 괄호는 뒤따르는 글자를 따른다: 괄호 안이 한글로 시작하면 영문이나 부호 뒤에서도 그 앞에서 나눈다.
            // An opening bracket goes with what follows it: before one holding Hangul a line may break after anything.
            if (endForbidden(c)) {
                int next = k + 1;
                while (next < text.length() && endForbidden(text.charAt(next))) next++;
                if (next < text.length() && (isHangul(text.charAt(next)) || isIdeograph(text.charAt(next)))) return true;
            }
            if ((isWideSymbol(c) && c != 0xFF5E) || isWideSymbol(prev)) return true;
        }
        boolean cl = isLatinLetter(c);
        boolean pl = isLatinLetter(prev);
        if (cl && pl) return latinUnit == 2;
        if (isIdeograph(c) || isIdeograph(prev)) return true;
        if (isHangul(c) || isHangul(prev)) return otherUnit == 1;
        return false;
    }

    /** Line spacing added after a line of height `lineHeight` for a paragraph shape. */
    public static double lineSpacing(ParaShape ps, double lineHeight) {
        switch (ps.lineSpacingType) {
            case FIXED:
                return Math.max(0.0, ps.lineSpacing - lineHeight);
            case BETWEEN_LINES:
                return ps.lineSpacing;
            case AT_LEAST:
                return Math.max(0.0, ps.lineSpacing - lineHeight);
            default:
                return lineHeight * (ps.lineSpacing - 100) / 100.0;
        }
    }

    public static ArrayList<LineSeg> breakLines(RenderContext ctx, Paragraph para, double width) {
        return breakLines(ctx, para, width, null);
    }

    /**
     * [한글] 줄을 나누는 자리는 주어진 시작 위치(저장된 줄 정보)를 그대로 쓰고, 줄 높이와 세로 위치만 새로 잰다.
     * Keeps the given line starts (from stored lines) and measures heights and positions again.
     */
    public static ArrayList<LineSeg> breakLines(RenderContext ctx, Paragraph para, double width, int[] starts) {
        ParaShape ps = ctx.paraShape(para.paraShapeId);
        double segWidth = Math.max(1.0, width - ps.leftMargin - ps.rightMargin);
        ArrayList<Control> objects = new ArrayList<>();
        ArrayList<Control> fields = new ArrayList<>();
        LineLayout.inlineControls(para, objects, fields);
        // Widths and heights per UTF-16 index (second half of a surrogate pair gets 0).
        int n = para.text.length();
        DoubleList widths = new DoubleList(n, 0.0);
        DoubleList heights = new DoubleList(n, 0.0);
        // [한글] 글자마다 더해지는 자간. 줄 끝 글자의 자간은 줄에 들어가는지 볼 때 세지 않는다 (저장된 줄 약 5만 개에서 확인).
        // Letter spacing of each character. That of a line's last character does not count when the line is filled.
        DoubleList spacings = new DoubleList(n, 0.0);
        // [한글] 줄 기준선은 글자와 개체의 기준선 위 높이 가운데 가장 큰 값이다 (수식이 든 저장된 줄 9,507개에서 확인).
        // The line's baseline lies below its top by the largest ascent of its characters and objects.
        DoubleList ascents = new DoubleList(n, 0.0);
        BoolList isObject = new BoolList(n, false);
        // [한글] 글자처럼 놓인 표·그림·도형. 앞 글자가 무엇이든 그 앞에서, 줄 머리에 올 수 있는 글자라면 그 뒤에서 줄을 나눌 수 있다.
        // 수식은 앞뒤 글자와 한 낱말로 묶인다 (저장된 줄 48개와 21개에서 확인).
        // Tables, pictures and shapes set as characters: a line may break before them after any character, and after them
        // before any that may start a line. An equation stays with the word around it.
        BoolList loose = new BoolList(n, false);
        DoubleList marks = new DoubleList(n, 0.0); // 개체 글자 자신의 크기 / the size of an object's own character
        int objIdx = 0;
        int fieldIdx = 0;
        // [한글] 줄 높이는 상대 크기와 위·아래 첨자로 줄거나 늘기 전의 글자 크기를 따른다 (저장된 줄 236개에서 예외 없음).
        // Line heights follow the font size before the relative size and super- or subscript apply.
        double defaultHeight = ctx.style(para.charShapeAt(0), Lang.LANG_HANGUL).lineSize;
        for (int k = 0; k < n; ) {
            int[] units = {1};
            int cp = TextPainter.codePointAt(para.text, k, units);
            CharStyle st = ctx.styleFor(para.charShapeAt(k), cp);
            heights.set(k, st.lineSize);
            if (cp == Document.OBJECT_CHAR) {
                marks.set(k, st.lineSize);
                if (objIdx < objects.size()) {
                    ObjectPlacement pl = LineLayout.placementOf(objects.get(objIdx));
                    if (pl != null && pl.treatAsChar() && para.lineSegs.isEmpty()
                            && objects.get(objIdx).kind() == ControlKind.EQUATION) {
                        pl = EquationRenderer.refit(ctx, (EquationControl) objects.get(objIdx));
                    }
                    if (pl != null && pl.treatAsChar()) {
                        loose.set(k, objects.get(objIdx).kind() != ControlKind.EQUATION);
                        widths.set(k, pl.width + pl.outerMargin[0] + pl.outerMargin[1]);
                        double objH = pl.height;
                        if (objects.get(objIdx).kind() == ControlKind.TABLE) {
                            // Rows grow to fit their text.
                            TableControl table = (TableControl) objects.get(objIdx);
                            objH = TableRenderer.inlineHeight(ctx, table);
                        }
                        Caption cap = objects.get(objIdx).caption;
                        if (cap.list >= 0 && cap.list < objects.get(objIdx).lists.size()
                                && (cap.side == 2 || cap.side == 3)) {
                            objH += ParagraphRenderer.listHeight(ctx, objects.get(objIdx).lists.get(cap.list),
                                    pl.width) + cap.gap;
                        }
                        heights.set(k, objH + pl.outerMargin[2] + pl.outerMargin[3]);
                        isObject.set(k, !pl.affectsLineSpacing());
                        if (objects.get(objIdx).kind() == ControlKind.EQUATION) {
                            ascents.set(k, pl.outerMargin[2] + ctx.equationAscent((EquationControl) objects.get(objIdx)));
                        }
                    } else {
                        heights.set(k, st.lineSize);
                    }
                }
                objIdx++;
            } else if (cp == '\t') {
                // 너비는 줄에서의 자리에 따라 다르므로 줄을 채울 때 구한다 / set while the line is filled
            } else if (cp == Document.FIELD_CHAR) {
                if (fieldIdx < fields.size() && fields.get(fieldIdx).kind() == ControlKind.COMPOSE) {
                    GenericControl g = (GenericControl) fields.get(fieldIdx);
                    widths.set(k, LineLayout.composeWidth(ctx, para.charShapeAt(k), g));
                }
                fieldIdx++;
            } else if (cp != '\n' && cp != '\r') {
                widths.set(k, LineLayout.charWidth(st, cp));
                spacings.set(k, widths.get(k) - LineLayout.advance(st, cp, st.size));
                // [한글] 세로쓰기: 한중일 글자는 정사각 칸만큼 내려간다 (drawLineVertical 과 같은 규칙).
                if (ctx.verticalText && cp >= 0x2E80) widths.set(k, Math.max(widths.get(k), st.size));
            }
            k += units[0];
        }
        ArrayList<LineSeg> segs = new ArrayList<>();
        double y = ps.spacingBefore;
        int lineStart = 0;
        boolean first = true;
        double condense = ps.minSpace() / 100.0;
        int latinUnit = ps.latinBreakUnit();
        int otherUnit = ps.nonLatinBreakUnit();
        // [한글] '한 줄로 입력' 문단은 아무리 길어도 나누지 않는다. 그릴 때 줄 너비에 맞게 좁힌다 (LineLayout, issue9085의 한컴 2024 PDF).
        // A one-line paragraph is never broken; it is narrowed to the line when drawn.
        boolean oneLine = ps.oneLine() || para.oneLine;
        RenderContext.ParaHeadText head = ctx.paraHead(para);
        double headWidth = head != null ? ctx.paraHeadWidth(para, head) : 0.0;
        TabDef tabs = ctx.tabDef(ps.tabDefId);
        final double tabLeft = Math.max(0, ps.leftMargin);
        while (true) {
            double indentOff = first ? LineLayout.firstIndent(ctx, para, segWidth)
                    : LineLayout.hangingIndent(ctx, para, segWidth);
            if (!first && head != null && head.head != null && head.head.autoIndent) {
                indentOff = Math.max(indentOff, Math.max(0, ps.indent) + headWidth);
            }
            double avail = segWidth - indentOff - (first ? headWidth : 0.0);
            double w = 0; // width of the line so far
            double shrink = 0; // how much its inner spaces may shrink
            boolean hasText = false; // spaces before the first character never shrink
            double textEnd = 0; // where the last character that is no space ends
            int k = lineStart;
            int lastBreak = 0; // index the line may end before, 0 = none
            // [한글] 정해진 줄 시작 위치가 있으면 다음 시작 위치(또는 강제 줄바꿈)까지가 한 줄이다.
            int forcedEnd = n;
            if (starts != null) {
                for (int st : starts) {
                    if (st > lineStart) {
                        forcedEnd = Math.min(n, st);
                        break;
                    }
                }
            }
            while (starts != null && k < forcedEnd) {
                char c = para.text.charAt(k);
                k++;
                if (c == '\n' || c == '\r') break;
            }
            while (starts == null && k < n) {
                char c = para.text.charAt(k);
                if (c == '\n' || c == '\r') {
                    k++;
                    break;
                }
                boolean space = c == ' ' || c == 0x3000;
                if (!space && k > lineStart && (loose.get(k) || (loose.get(k - 1) && !startForbidden(c))
                        || canBreakBefore(para.text, k, latinUnit, otherUnit))) {
                    lastBreak = k;
                }
                if (c == '\t') {
                    double follow = 0;
                    int j = k + 1;
                    for (; j < n && para.text.charAt(j) != '\t' && para.text.charAt(j) != '\n'
                            && para.text.charAt(j) != '\r'; j++) {
                        follow += widths.get(j);
                    }
                    final double pen = indentOff + (first ? headWidth : 0.0) + w;
                    widths.set(k, LineLayout.tabEnd(tabs, pen, tabLeft, segWidth, follow,
                            j >= n || para.text.charAt(j) != '\t', new int[1]) - pen);
                }
                // [한글] 빈칸을 줄이지 않고 잰 글이 이미 줄 너비를 채웠으면 그 뒤로 새 낱말을 시작하지 않는다. 빈칸을 줄이는 것은
                // 줄에 걸친 낱말을 마저 넣을 때뿐이다 (저장된 줄 약 2만 5천 개에서 확인).
                // No new word starts once the text fills the line with its spaces at full width: shrinking them only
                // makes room for the word that crosses the line's end.
                if (!oneLine && !space && shrink > 0 && para.text.charAt(k - 1) == ' ' && textEnd >= avail) break;
                if (!oneLine && !space && k > lineStart && w + widths.get(k) - spacings.get(k) - shrink > avail + 0.5) {
                    // [한글] 나눌 자리가 없어 글자 단위로 자를 때, 줄 맨 앞에 올 수 없는 글자(닫는 괄호 등)는
                    // 다음 줄로 넘기지 않고 이 줄 끝에 붙인다 (한컴 2024: 글자 사이를 좁혀 한 줄에 넣는다).
                    if (lastBreak > lineStart) {
                        k = lastBreak;
                        break;
                    }
                    if (!startForbidden(c)) {
                        break;
                    }
                }
                w += widths.get(k);
                if (space) {
                    if (hasText) {
                        shrink += (widths.get(k) - spacings.get(k)) * condense;
                    }
                } else if (widths.get(k) > 0) {
                    hasText = true;
                    textEnd = w;
                }
                k++;
                if (space) {
                    lastBreak = k;
                }
            }
            double h = 0;
            double ascent = 0;
            double textH = 0; // tallest text, without objects: percent line spacing follows it
            for (int i = lineStart; i < k; i++) {
                h = Math.max(h, heights.get(i));
                ascent = Math.max(ascent, ascents.get(i) > 0 ? ascents.get(i) : heights.get(i) * 0.85);
                textH = Math.max(textH, isObject.get(i) ? marks.get(i) : Math.max(heights.get(i), marks.get(i)));
            }
            // [한글] 마지막 줄의 높이와 줄 간격은 문단 끝 표시의 글자 크기도 센다. 개체만 있는 줄의 줄 간격은 개체 글자와 문단 끝
            // 표시 가운데 큰 크기를 따른다 (저장된 줄 335개에서 예외 없음).
            // The paragraph end mark counts in the last line's height and spacing; a line of objects alone takes its spacing
            // from the larger of the object characters and the end mark.
            if (k >= n) {
                double endSize = ctx.style(para.charShapeAt(n), Lang.LANG_HANGUL).lineSize;
                h = Math.max(h, endSize);
                ascent = Math.max(ascent, endSize * 0.85);
                textH = Math.max(textH, endSize);
            }
            if (h <= 0) {
                h = defaultHeight;
            }
            if (textH <= 0) {
                textH = defaultHeight;
            }
            LineSeg seg = new LineSeg();
            seg.textStart = lineStart;
            seg.vertPos = (int) MathUtil.lround(y);
            seg.lineHeight = (int) MathUtil.lround(h);
            seg.textHeight = seg.lineHeight;
            seg.baselineGap = (int) MathUtil.lround(ascent > 0 ? ascent : h * 0.85);
            seg.lineSpacing = (int) MathUtil.lround(ps.lineSpacingType == LineSpacingType.PERCENT
                    ? lineSpacing(ps, textH) : lineSpacing(ps, h));
            seg.columnStart = ps.leftMargin;
            seg.segmentWidth = (int) MathUtil.lround(segWidth);
            segs.add(seg.copy());
            y += seg.lineHeight + seg.lineSpacing;
            first = false;
            if (k >= n) break;
            if (k <= lineStart) {
                k = lineStart + 1; // always make progress
            }
            lineStart = k;
        }
        return segs;
    }

    private LineBreaker() {}
}
