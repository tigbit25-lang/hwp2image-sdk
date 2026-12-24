// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.api;

import hwpimg.model.Control;
import hwpimg.model.ControlKind;
import hwpimg.model.Document;
import hwpimg.model.Paragraph;
import hwpimg.model.Section;
import hwpimg.model.TableCell;
import hwpimg.model.TableControl;

import java.util.ArrayList;

/**
 * [한글] 문서 전체의 글자를 문단 순서대로 뽑는다 (표, 글상자, 머리말 포함).
 *
 * Plain-text dump of a document model. Used to verify the parsers (phase 1)
 * and handy for SDK users who also need the text.
 */
public final class TextExtractor {
    /**
     * Returns UTF-16 text: one line per paragraph, table cells separated by tabs,
     * rows by line breaks.
     */
    public static String extract(Document doc) {
        StringBuilder out = new StringBuilder();
        for (Section s : doc.sections) {
            appendParagraphs(s.paragraphs, out, 0);
        }
        return out.toString();
    }

    private static void appendParagraphs(ArrayList<Paragraph> paras, StringBuilder out, int depth) {
        if (depth > 16) return; // guard against pathological nesting
        for (Paragraph p : paras) {
            int objectIndex = 0;
            ArrayList<Control> objects = new ArrayList<>();
            for (Control c : p.controls) {
                if (Document.isObjectKind(c.kind())) {
                    objects.add(c);
                }
            }
            for (int k2 = 0; k2 < p.text.length(); k2++) {
                char ch = p.text.charAt(k2);
                if (ch == Document.OBJECT_CHAR) {
                    if (objectIndex < objects.size()) {
                        appendControl(objects.get(objectIndex++), out, depth + 1);
                    }
                } else if (ch != Document.FIELD_CHAR && ch != Document.SOFT_HYPHEN) { // 숨은 하이픈은 글자로 내지 않는다
                    out.append(ch);
                }
            }
            out.append('\n');
            // Footnotes/endnotes, headers and footers follow their paragraph.
            for (Control c : p.controls) {
                ControlKind k = c.kind();
                if (k == ControlKind.FOOTNOTE || k == ControlKind.ENDNOTE || k == ControlKind.HEADER
                        || k == ControlKind.FOOTER) {
                    appendControl(c, out, depth + 1);
                }
            }
        }
    }

    private static void appendControl(Control c, StringBuilder out, int depth) {
        if (c.kind() == ControlKind.TABLE) {
            TableControl t = (TableControl) c;
            int lastRow = -1;
            boolean first = true;
            if (out.length() != 0 && out.charAt(out.length() - 1) != '\n') {
                out.append('\n');
            }
            for (TableCell cell : t.cells) {
                if (!first) {
                    out.append(cell.row != lastRow ? '\n' : '\t');
                }
                first = false;
                lastRow = cell.row;
                if (cell.listIndex < 0 || cell.listIndex >= c.lists.size()) continue;
                StringBuilder cellText = new StringBuilder();
                appendParagraphs(c.lists.get(cell.listIndex), cellText, depth);
                while (cellText.length() != 0 && cellText.charAt(cellText.length() - 1) == '\n') {
                    cellText.setLength(cellText.length() - 1);
                }
                for (int k = 0; k < cellText.length(); k++) {
                    if (cellText.charAt(k) == '\n') {
                        cellText.setCharAt(k, ' ');
                    }
                }
                out.append(cellText.toString());
            }
            out.append('\n');
            return;
        }
        for (ArrayList<Paragraph> list : c.lists) {
            appendParagraphs(list, out, depth);
        }
        if (depth > 16) return;
        for (Control child : c.children) {
            appendControl(child, out, depth + 1);
        }
    }

    private TextExtractor() {}
}
