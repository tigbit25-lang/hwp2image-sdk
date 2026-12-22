// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.crypto;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.ByteList;

/**
 * [한글] HWP 5.0 암호 문서 풀기.
 *
 * Stream decryption for HWP 5.0 files:
 *  - distribution (read-only) documents keep their sections in ViewText/SectionN,
 *    led by a DISTRIBUTE_DOC_DATA record that hides an AES-128 key; the rest of
 *    the stream is AES-128 ECB;
 *  - password documents (FileHeader EncryptVersion 4) encrypt every stream with
 *    AES-128 in 1-bit CFB mode under a key derived from the password with SHA-1.
 */
public final class HwpCrypto {
    private static final int TAG_DISTRIBUTE_DOC_DATA = 0x10 + 12;

    /** The 256-byte DISTRIBUTE_DOC_DATA payload, decoded with the Visual C++ rand() sequence. */
    public static ByteList decodeDistributeData(ByteList data, int offset) {
        if (offset + 256 > data.size()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "DISTRIBUTE_DOC_DATA is too short");
        }
        ByteList out = data.sub(offset, (offset + 256));
        int seed = out.get(0) | (out.get(1) << 8) | (out.get(2) << 16) | (out.get(3) << 24);
        int remaining = 0;
        int key = 0;
        for (int i = 0; i < 256; i++) {
            if (remaining == 0) {
                seed = seed * 214013 + 2531011;
                key = (seed >>> 16) & 0x7FFF & 0xFF;
                seed = seed * 214013 + 2531011;
                remaining = ((seed >>> 16) & 0x7FFF & 0x0F) + 1;
            }
            if (i >= 4) {
                out.set(i, (out.get(i) ^ key) & 0xFF);
            }
            remaining--;
        }
        return out;
    }

    /**
     * Decrypts a ViewText section stream. The result is still DEFLATE compressed
     * when the document is. Throws HwpException(CorruptFile) on a malformed stream.
     */
    public static ByteList decryptDistributionStream(ByteList raw) {
        if (raw.size() < 4) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "ViewText stream is too short");
        }
        int header = raw.get(0) | (raw.get(1) << 8) | (raw.get(2) << 16) | (raw.get(3) << 24);
        int pos = 4;
        int size = header >>> 20;
        if (size == 0xFFF) {
            if (raw.size() < 8) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "ViewText stream is too short");
            }
            size = raw.get(4) | (raw.get(5) << 8) | (raw.get(6) << 16) | (raw.get(7) << 24);
            pos = 8;
        }
        if ((header & 0x3FF) != TAG_DISTRIBUTE_DOC_DATA || pos + size > raw.size()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "ViewText stream has no DISTRIBUTE_DOC_DATA record");
        }
        ByteList decoded = decodeDistributeData(raw, pos);
        int keyAt = 4 + (decoded.get(0) & 0x0F);
        ByteList key = decoded.sub(keyAt, (keyAt + 16));
        return Aes.decryptEcb(key, raw, pos + size);
    }

    /** AES-128 key for an HWP 5.0 password document. `password` is UTF-8. */
    public static ByteList hwp5PasswordKey(String password) {
        ByteList input = new ByteList();
        int previous = 0xEC;
        ByteList chars = ByteList.utf8Bytes(password);
        for (int k = 0; k < chars.size(); k++) {
            int b = chars.get(k);
            input.add(((previous << 1) | (previous >> 7)) & 0xFF);
            input.add(b);
            previous = b;
        }
        ByteList digest = Sha.sha1(input);
        digest.resize(16);
        return digest;
    }

    /** Decrypts one stream of an HWP 5.0 password document (AES-128 CFB-1, zero IV). */
    public static ByteList decryptHwp5Stream(ByteList raw, ByteList key) {
        Aes aes = new Aes(key);
        byte[] reg = new byte[16];
        ByteList out = new ByteList(raw.size(), 0);
        for (int i = 0; i < raw.size(); i++) {
            int in = raw.get(i);
            int result = 0;
            for (int bit = 7; bit >= 0; bit--) {
                byte[] block = new byte[16];
                for (int j = 0; j < 16; j++) {
                    block[j] = (byte) reg[j];
                }
                aes.encryptBlock(block, 0);
                int inBit = (in >> bit) & 1;
                result = (result | (((inBit ^ ((block[0] & 0xFF) >> 7)) & 1) << bit)) & 0xFF;
                // Shift the register left by one bit and feed the ciphertext bit in.
                for (int j = 0; j < 15; j++) {
                    reg[j] = (byte) ((((reg[j] & 0xFF) << 1) | ((reg[j + 1] & 0xFF) >> 7)));
                }
                reg[15] = (byte) ((((reg[15] & 0xFF) << 1) | inBit));
            }
            out.set(i, result);
        }
        return out;
    }

    private HwpCrypto() {}
}
