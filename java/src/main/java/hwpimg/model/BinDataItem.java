// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.ByteList;

public final class BinDataItem {
    public BinDataType type = BinDataType.EMBEDDING;
    public int id = 0; // 1-based id referenced by pictures (HWP: record order)
    public int storageId = 0; // HWP: number in the BinData/BINxxxx stream name
    public String extension = ""; // "png", "jpg", "bmp", ...
    public int compression = 0; // 0 = follow document, 1 = compressed, 2 = stored
    public String linkPath = "";
    public ByteList data = new ByteList(); // filled by the parser (decompressed)

    /** Deep copy (C++ value semantics). */
    public BinDataItem copy() {
        BinDataItem c = new BinDataItem();
        c.type = type;
        c.id = id;
        c.storageId = storageId;
        c.extension = extension;
        c.compression = compression;
        c.linkPath = linkPath;
        c.data = data.copy();
        return c;
    }

    /** Takes over the values of another object. */
    public void assign(BinDataItem o) {
        type = o.type;
        id = o.id;
        storageId = o.storageId;
        extension = o.extension;
        compression = o.compression;
        linkPath = o.linkPath;
        data = o.data;
    }
}
