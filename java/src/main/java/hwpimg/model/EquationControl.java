// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

/** Equation object: script in the HWP equation language, drawn by equation.EquationRenderer. */
public final class EquationControl extends GenericControl {
    public String script = "";
    public int fontSize = 1000; // HWPUNIT (1/100 pt)
    public int color = 0; // COLORREF
    public int baseline = 0; // distance of the baseline from the top, in percent of the height (0 = unknown)
    public String fontName = "";

    public EquationControl() {
        super(ControlKind.EQUATION, Document.ctrlId('e', 'q', 'e', 'd'));
        hasPlacement = true;
    }
}
