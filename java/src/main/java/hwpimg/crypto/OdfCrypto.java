// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.crypto;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.io.Inflate;
import hwpimg.util.ByteList;
import hwpimg.util.Str;
import hwpimg.xml.XmlElement;
import hwpimg.xml.XmlParser;

import java.util.ArrayList;

/**
 * [한글] HWPX 암호 문서 풀기 (ODF 방식).
 *
 * Password-protected HWPX packages follow the ODF manifest scheme: each protected
 * part is raw DEFLATE data encrypted with AES-256-CBC. The key comes from
 * PBKDF2 (HMAC-SHA1 or HMAC-SHA256, both seen in Hancom files) over SHA-256 of the
 * password; SHA-256 of the first 1 KiB of the plain part verifies the password.
 */
public final class OdfCrypto {
    private static final int MAX_ITERATIONS = 1000000;

    public static class Entry {
        public String path = "";
        public ByteList checksum = new ByteList(); // SHA-256 of the first 1024 plain bytes
        public ByteList iv = new ByteList();
        public ByteList salt = new ByteList();
        public int iterations = 0;
        public int keySize = 32;
    }

    private static boolean endsWith(String s, String tail) {
        return s.length() >= tail.length() && Str.compare(s, s.length() - tail.length(), tail.length(), tail) == 0;
    }

    private static void collect(XmlElement e, ArrayList<XmlElement> out) {
        if (e.is("file-entry")) {
            out.add(e);
        }
        for (XmlElement c : e.children) {
            if (!c.isText()) {
                collect(c, out);
            }
        }
    }

    // namespace
    public static ByteList base64(String text) {
        ByteList out = new ByteList();
        int acc = 0;
        int bits = 0;
        for (int k = 0; k < text.length(); k++) {
            char ch = text.charAt(k);
            int v = 0;
            if (ch >= 'A' && ch <= 'Z') {
                v = ch - 'A';
            } else if (ch >= 'a' && ch <= 'z') {
                v = ch - 'a' + 26;
            } else if (ch >= '0' && ch <= '9') {
                v = ch - '0' + 52;
            } else if (ch == '+') {
                v = 62;
            } else if (ch == '/') {
                v = 63;
            } else {
                continue; // padding and whitespace
            }
            acc = ((acc << 6) | v) & 0xFFFFFF;
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                out.add((acc >> bits) & 0xFF);
            }
        }
        return out;
    }

    /**
     * Reads the encrypted entries from META-INF/manifest.xml. Throws Unsupported for
     * algorithms other than AES-256-CBC / PBKDF2 / SHA-256.
     */
    public static ArrayList<Entry> readManifest(ByteList manifest) {
        XmlElement root = XmlParser.parse(manifest);
        ArrayList<XmlElement> files = new ArrayList<>();
        collect(root, files);
        ArrayList<Entry> entries = new ArrayList<>();
        for (XmlElement f : files) {
            XmlElement enc = f.child("encryption-data");
            if (enc == null) continue;
            XmlElement alg = enc.child("algorithm");
            XmlElement kd = enc.child("key-derivation");
            XmlElement sk = enc.child("start-key-generation");
            if (alg == null || kd == null || sk == null) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "HWPX manifest encryption data is incomplete");
            }
            Entry e = new Entry();
            e.path = f.attr("full-path", "");
            e.checksum = base64(enc.attr("checksum", ""));
            e.iv = base64(alg.attr("initialisation-vector", ""));
            e.salt = base64(kd.attr("salt", ""));
            e.iterations = kd.attrInt("iteration-count", 0);
            e.keySize = kd.attrInt("key-size", 0);
            if (!endsWith(alg.attr("algorithm-name", ""), "#aes256-cbc") || e.keySize != 32 || e.iv.size() != 16
                    || e.salt.isEmpty() || e.iterations <= 0 || e.iterations > MAX_ITERATIONS
                    || !endsWith(sk.attr("start-key-generation-name", ""), "#sha256")
                    || !endsWith(enc.attr("checksum-type", ""), "#sha256-1k") || e.checksum.size() != 32
                    || e.path.isEmpty()) {
                throw new HwpException(ErrorCode.UNSUPPORTED, "This HWPX encryption scheme is not supported");
            }
            entries.add(e);
        }
        return entries;
    }

    /** Decrypts and inflates one part. Throws WrongPassword when the checksum does not match. */
    public static ByteList decrypt(Entry entry, String password, ByteList ciphertext) {
        if (ciphertext.isEmpty() || ciphertext.size() % 16 != 0) {
            throw new HwpException(ErrorCode.WRONG_PASSWORD, "The password is not correct");
        }
        ByteList startKey = Sha.sha256(ByteList.utf8Bytes(password));
        int[] prfs = {Sha.Algorithm.SHA1, Sha.Algorithm.SHA256};
        for (int prf : prfs) {
            ByteList key = Sha.pbkdf2(prf, startKey, entry.salt, entry.iterations, entry.keySize);
            ByteList plain = new ByteList();
            try {
                plain = Inflate.inflateRaw(Aes.decryptCbc(key, entry.iv, ciphertext));
            } catch (RuntimeException e) {
                continue;
            }
            ByteList head = plain.sub(0, (plain.size() < 1024 ? plain.size() : 1024));
            if (Sha.sha256(head).equals(entry.checksum)) return plain;
        }
        throw new HwpException(ErrorCode.WRONG_PASSWORD, "The password is not correct");
    }

    private OdfCrypto() {}
}
