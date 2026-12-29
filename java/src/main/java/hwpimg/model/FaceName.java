// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public final class FaceName {
    public String name = "";
    public String substituteName = ""; // alternative font if present
    public int substituteType = 0;
    // [한글] 글꼴 종류: 0 모름, 1 트루타입(TTF), 2 한컴 전용(HFT). / Font kind: 0 unknown, 1 TrueType, 2 Hancom's own HFT.
    public int type = 0;
}
