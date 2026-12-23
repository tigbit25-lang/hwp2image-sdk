// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// 성능 측정(C#): Bench.exe <목록.txt> <결과폴더> <png|jpg|tif|pdf|vpdf> <dpi> <반복> <스레드>
// 목록의 문서를 반복해서 변환하고 "반복,문서,쪽수,ms" 와 "#round,반복,전체ms" 를 출력한다. Bench.java 와 같은 일을 한다.
using System;
using System.Diagnostics;
using System.IO;
using System.Threading;
using HwpImage;

internal static class Bench
{
    private static int Main(string[] a)
    {
        string[] files = File.ReadAllLines(a[0]);
        string outDir = a[1];
        var options = new RenderOptions { Dpi = int.Parse(a[3]), VectorPdf = a[2] == "vpdf" };
        switch (a[2])
        {
            case "jpg": options.Format = ImageFormat.Jpeg; break;
            case "tif": options.Format = ImageFormat.Tiff; break;
            case "pdf": case "vpdf": options.Format = ImageFormat.Pdf; break;
        }
        int rounds = int.Parse(a[4]), threads = int.Parse(a[5]), failed = 0;
        Directory.CreateDirectory(outDir);
        // 컴퓨터에 설치된 글꼴은 쓰지 않고 내장 글꼴만 쓴다. 어느 컴퓨터에서나 같은 일을 재기 위해서다.
        HwpDocument.SetFontDirectory("");
        for (int r = 1; r <= rounds; r++)
        {
            int next = -1;
            var lines = new string[files.Length];
            var all = Stopwatch.StartNew();
            var workers = new Thread[threads];
            for (int t = 0; t < threads; t++)
            {
                workers[t] = new Thread(() =>
                {
                    int i;
                    while ((i = Interlocked.Increment(ref next)) < files.Length)
                    {
                        string name = Path.GetFileName(files[i]);
                        var sw = Stopwatch.StartNew();
                        int pages = -1;
                        try
                        {
                            using (var doc = HwpDocument.Open(files[i]))
                            {
                                pages = doc.PageCount;
                                doc.SavePages(outDir, name, options);
                            }
                        }
                        catch (HwpImageException e)
                        {
                            Interlocked.Increment(ref failed);
                            Console.Error.WriteLine(name + ": " + e.Message);
                        }
                        lines[i] = r + "," + name + "," + pages + "," +
                            sw.Elapsed.TotalMilliseconds.ToString("F2", System.Globalization.CultureInfo.InvariantCulture);
                    }
                });
                workers[t].Start();
            }
            foreach (var w in workers) w.Join();
            string total = all.Elapsed.TotalMilliseconds.ToString("F1", System.Globalization.CultureInfo.InvariantCulture);
            foreach (string line in lines) Console.WriteLine(line);
            Console.WriteLine("#round," + r + "," + total);
        }
        return failed == 0 ? 0 : 1;
    }
}
