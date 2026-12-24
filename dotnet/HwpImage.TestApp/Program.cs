// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

using System;
using System.Windows.Forms;

namespace HwpImage.TestApp
{
    internal static class Program
    {
        [STAThread]
        // [한글] 확인용 윈도우 앱 시작점. 인수로 문서 경로를 주면 창이 뜬 뒤 그 문서를 연다.
        private static void Main(string[] args)
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            var form = new MainForm();
            if (args.Length > 0) form.Shown += (s, e) => form.OpenDocument(args[0]);
            Application.Run(form);
        }
    }
}
