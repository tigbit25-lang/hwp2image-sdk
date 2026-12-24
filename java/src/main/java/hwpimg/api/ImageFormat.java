// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.api;

public enum ImageFormat {
    PNG(0),
    JPEG(1),
    TIFF(2),
    PDF(3);

    private final int value;

    ImageFormat(int value) { this.value = value; }

    /** Number stored in files and used by the C++ and C# versions. */
    public int value() { return value; }

    public static ImageFormat fromValue(int value) {
        for (ImageFormat v : values()) {
            if (v.value == value) return v;
        }
        return PNG;
    }
}
