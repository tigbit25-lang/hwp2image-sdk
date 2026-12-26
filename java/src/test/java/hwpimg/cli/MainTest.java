// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.cli;

import static org.junit.Assert.assertEquals;

import java.nio.charset.StandardCharsets;
import org.junit.Test;

/** 명령줄 도구의 콘솔 인코딩 고르기. */
public class MainTest {
    /** Windows 콘솔 코드 페이지 65001(UTF-8)을 알리는 "cp65001" 은 UTF-8 로 읽어 한국어가 깨지지 않게 합니다. */
    @Test
    public void utf8ConsoleCodePageIsUtf8() {
        System.setProperty("hwpimgtest.encoding", "cp65001");
        try {
            assertEquals(StandardCharsets.UTF_8, Main.consoleCharset("hwpimgtest"));
        } finally {
            System.clearProperty("hwpimgtest.encoding");
        }
    }

    /** 스트림별 인코딩이 없으면 sun.<스트림>.encoding 을, 모르는 이름이면 다음 후보를 봅니다. */
    @Test
    public void fallsBackToTheNextKnownEncoding() {
        System.setProperty("hwpimgtest.encoding", "no-such-charset");
        System.setProperty("sun.hwpimgtest.encoding", "UTF-16LE");
        try {
            assertEquals(StandardCharsets.UTF_16LE, Main.consoleCharset("hwpimgtest"));
        } finally {
            System.clearProperty("hwpimgtest.encoding");
            System.clearProperty("sun.hwpimgtest.encoding");
        }
    }

    /** --encoding 옵션으로 고른 인코딩을 쓰고, 모르는 이름은 무시합니다. */
    @Test
    public void encodingOptionPicksTheCharset() {
        assertEquals("UTF-8", Main.encodingOption(new String[] {"a.hwp", "--encoding", "utf-8"}));
        assertEquals("UTF-8", Main.encodingOption(new String[] {"--encoding", "cp65001", "a.hwp"}));
        org.junit.Assert.assertNull(Main.encodingOption(new String[] {"--encoding", "no-such-charset"}));
    }
}
