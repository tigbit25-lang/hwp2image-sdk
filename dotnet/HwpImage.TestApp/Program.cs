using System;
using System.Windows.Forms;

namespace HwpImage.TestApp
{
    internal static class Program
    {
        [STAThread]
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
