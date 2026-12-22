// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Windows.Forms;

namespace HwpImage.TestApp
{
    /// <summary>
    /// Local test program for the SDK: opens HWP/HWPX files, shows extracted text and page previews,
    /// saves pages in every output format, and draws font samples with the built-in fonts.
    /// </summary>
    internal sealed class MainForm : Form
    {
        private static readonly string[] FontNames =
        {
            "함초롬바탕", "함초롬돋움", "바탕", "돋움", "굴림", "궁서", "맑은 고딕", "한컴 윤고딕 230",
            "HY헤드라인M", "HY신명조", "나눔고딕", "나눔명조", "Times New Roman", "Arial"
        };

        private const string SampleText =
            "한글 문서를 이미지로 변환합니다.\n" +
            "The quick brown fox jumps over the lazy dog. 0123456789\n" +
            "漢字 混用 文書 ①②③ ※ → ㈜ ㎡ ℃";

        // Toolbar
        private readonly ComboBox _format = new ComboBox();
        private readonly NumericUpDown _dpi = new NumericUpDown();
        private readonly NumericUpDown _quality = new NumericUpDown();
        private readonly ComboBox _tiff = new ComboBox();
        private readonly CheckBox _vectorPdf = new CheckBox();
        private readonly Label _fontDirLabel = new Label();

        // Document tab
        private readonly Label _docInfo = new Label();
        private readonly NumericUpDown _page = new NumericUpDown();
        private readonly Label _pageCount = new Label();
        private readonly PictureBox _pagePreview = new PictureBox();
        private readonly Label _pageMessage = new Label();
        private readonly TextBox _text = new TextBox();

        // Font tab
        private readonly TextBox _sampleInput = new TextBox();
        private readonly ComboBox _fontName = new ComboBox();
        private readonly NumericUpDown _fontSize = new NumericUpDown();
        private readonly CheckBox _bold = new CheckBox();
        private readonly CheckBox _italic = new CheckBox();
        private readonly PictureBox _samplePreview = new PictureBox();

        private readonly ToolStripStatusLabel _status = new ToolStripStatusLabel();

        private HwpDocument _document;
        private string _documentPath;
        private int _pages;

        public MainForm()
        {
            Text = "HWP Image SDK 테스트";
            Font = new Font("맑은 고딕", 9f);
            Size = new Size(1200, 850);
            StartPosition = FormStartPosition.CenterScreen;
            AllowDrop = true;
            DragEnter += (s, e) => e.Effect = e.Data.GetDataPresent(DataFormats.FileDrop) ? DragDropEffects.Copy : DragDropEffects.None;
            DragDrop += (s, e) =>
            {
                var files = (string[])e.Data.GetData(DataFormats.FileDrop);
                if (files != null && files.Length > 0) OpenDocument(files[0]);
            };

            var tabs = new TabControl { Dock = DockStyle.Fill };
            tabs.TabPages.Add(BuildDocumentTab());
            tabs.TabPages.Add(BuildTextTab());
            tabs.TabPages.Add(BuildFontTab());

            var statusStrip = new StatusStrip();
            _status.Spring = true;
            _status.TextAlign = ContentAlignment.MiddleLeft;
            statusStrip.Items.Add(_status);

            Controls.Add(tabs);
            Controls.Add(BuildToolbar());
            Controls.Add(statusStrip);

            Load += (s, e) => CheckNativeLibrary();
            FormClosed += (s, e) => CloseDocument();
        }

        // ------------------------------------------------------------------ layout

        private Control BuildToolbar()
        {
            var bar = new FlowLayoutPanel
            {
                Dock = DockStyle.Top,
                AutoSize = true,
                Padding = new Padding(4),
                WrapContents = true
            };

            bar.Controls.Add(MakeButton("파일 열기...", (s, e) => ChooseDocument()));
            bar.Controls.Add(MakeButton("글꼴 폴더...", (s, e) => ChooseFontDirectory()));
            bar.Controls.Add(MakeButton("내장 글꼴만", (s, e) => SetFontDirectory("")));
            _fontDirLabel.AutoSize = true;
            _fontDirLabel.Margin = new Padding(4, 8, 16, 0);
            _fontDirLabel.Text = "글꼴: 설치된 글꼴";
            bar.Controls.Add(_fontDirLabel);

            bar.Controls.Add(MakeLabel("형식"));
            _format.DropDownStyle = ComboBoxStyle.DropDownList;
            _format.Items.AddRange(new object[] { "PNG", "JPEG", "TIFF", "PDF" });
            _format.SelectedIndex = 0;
            _format.Width = 70;
            bar.Controls.Add(_format);

            bar.Controls.Add(MakeLabel("DPI"));
            _dpi.Minimum = 1;
            _dpi.Maximum = 1200;
            _dpi.Value = 96;
            _dpi.Width = 60;
            bar.Controls.Add(_dpi);

            bar.Controls.Add(MakeLabel("JPEG 품질"));
            _quality.Minimum = 1;
            _quality.Maximum = 100;
            _quality.Value = 90;
            _quality.Width = 50;
            bar.Controls.Add(_quality);

            bar.Controls.Add(MakeLabel("TIFF 압축"));
            _tiff.DropDownStyle = ComboBoxStyle.DropDownList;
            _tiff.Items.AddRange(new object[] { "없음", "LZW", "PackBits" });
            _tiff.SelectedIndex = 1;
            _tiff.Width = 80;
            bar.Controls.Add(_tiff);

            _vectorPdf.Text = "벡터 PDF";
            _vectorPdf.AutoSize = true;
            _vectorPdf.Margin = new Padding(8, 6, 2, 0);
            bar.Controls.Add(_vectorPdf);

            bar.Controls.Add(MakeButton("현재 쪽 저장...", (s, e) => SaveCurrentPage()));
            bar.Controls.Add(MakeButton("전체 저장...", (s, e) => SaveAllPages()));
            return bar;
        }

        private TabPage BuildDocumentTab()
        {
            var page = new TabPage("문서 미리보기");

            var side = new FlowLayoutPanel
            {
                Dock = DockStyle.Left,
                Width = 260,
                FlowDirection = FlowDirection.TopDown,
                WrapContents = false,
                Padding = new Padding(6)
            };
            _docInfo.AutoSize = false;
            _docInfo.Size = new Size(240, 120);
            _docInfo.Text = "파일을 열거나 창에 끌어다 놓으세요.\n(.hwp, .hwpx)";
            side.Controls.Add(_docInfo);

            var nav = new FlowLayoutPanel { AutoSize = true, WrapContents = false };
            nav.Controls.Add(MakeButton("◀", (s, e) => StepPage(-1), 36));
            _page.Minimum = 1;
            _page.Maximum = 1;
            _page.Width = 60;
            _page.ValueChanged += (s, e) => RenderCurrentPage();
            nav.Controls.Add(_page);
            nav.Controls.Add(MakeButton("▶", (s, e) => StepPage(1), 36));
            _pageCount.AutoSize = true;
            _pageCount.Margin = new Padding(4, 8, 0, 0);
            nav.Controls.Add(_pageCount);
            side.Controls.Add(nav);
            side.Controls.Add(MakeButton("다시 그리기", (s, e) => RenderCurrentPage(), 120));

            var scroll = new Panel { Dock = DockStyle.Fill, AutoScroll = true, BackColor = Color.FromArgb(90, 90, 90) };
            _pagePreview.SizeMode = PictureBoxSizeMode.AutoSize;
            _pagePreview.Location = new Point(10, 10);
            scroll.Controls.Add(_pagePreview);
            _pageMessage.AutoSize = true;
            _pageMessage.ForeColor = Color.White;
            _pageMessage.Location = new Point(20, 20);
            _pageMessage.MaximumSize = new Size(700, 0);
            scroll.Controls.Add(_pageMessage);

            page.Controls.Add(scroll);
            page.Controls.Add(side);
            return page;
        }

        private TabPage BuildTextTab()
        {
            var page = new TabPage("추출 텍스트");
            _text.Multiline = true;
            _text.ReadOnly = true;
            _text.ScrollBars = ScrollBars.Both;
            _text.WordWrap = false;
            _text.Dock = DockStyle.Fill;
            _text.Font = new Font("맑은 고딕", 10f);
            page.Controls.Add(_text);
            return page;
        }

        private TabPage BuildFontTab()
        {
            var page = new TabPage("글꼴·출력 시험");

            var top = new TableLayoutPanel { Dock = DockStyle.Top, Height = 150, ColumnCount = 2, Padding = new Padding(6) };
            top.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            top.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 420));

            _sampleInput.Multiline = true;
            _sampleInput.ScrollBars = ScrollBars.Vertical;
            _sampleInput.Dock = DockStyle.Fill;
            _sampleInput.Text = SampleText.Replace("\n", Environment.NewLine);
            top.Controls.Add(_sampleInput, 0, 0);

            var options = new FlowLayoutPanel { Dock = DockStyle.Fill, FlowDirection = FlowDirection.LeftToRight };
            options.Controls.Add(MakeLabel("글꼴 이름"));
            _fontName.Items.AddRange(FontNames);
            _fontName.Text = FontNames[0];
            _fontName.Width = 200;
            options.Controls.Add(_fontName);
            options.SetFlowBreak(_fontName, true);
            options.Controls.Add(MakeLabel("크기(pt)"));
            _fontSize.Minimum = 1;
            _fontSize.Maximum = 500;
            _fontSize.DecimalPlaces = 1;
            _fontSize.Value = 20;
            _fontSize.Width = 70;
            options.Controls.Add(_fontSize);
            _bold.Text = "굵게";
            _bold.AutoSize = true;
            options.Controls.Add(_bold);
            _italic.Text = "기울임";
            _italic.AutoSize = true;
            options.Controls.Add(_italic);
            options.SetFlowBreak(_italic, true);
            options.Controls.Add(MakeButton("그리기", (s, e) => RenderSample(), 90));
            options.Controls.Add(MakeButton("선택한 형식으로 저장...", (s, e) => SaveSample(), 170));
            top.Controls.Add(options, 1, 0);

            var scroll = new Panel { Dock = DockStyle.Fill, AutoScroll = true, BackColor = Color.FromArgb(90, 90, 90) };
            _samplePreview.SizeMode = PictureBoxSizeMode.AutoSize;
            _samplePreview.Location = new Point(10, 10);
            scroll.Controls.Add(_samplePreview);

            page.Controls.Add(scroll);
            page.Controls.Add(top);
            return page;
        }

        private static Button MakeButton(string text, EventHandler click, int width = 0)
        {
            var b = new Button { Text = text, AutoSize = width == 0, Height = 26 };
            if (width > 0) b.Width = width;
            b.Click += click;
            return b;
        }

        private static Label MakeLabel(string text)
        {
            return new Label { Text = text, AutoSize = true, Margin = new Padding(8, 8, 2, 0) };
        }

        // ------------------------------------------------------------------ options

        private RenderOptions CurrentOptions(ImageFormat? overrideFormat = null)
        {
            return new RenderOptions
            {
                Format = overrideFormat ?? (ImageFormat)_format.SelectedIndex,
                Dpi = (int)_dpi.Value,
                JpegQuality = (int)_quality.Value,
                TiffCompression = (TiffCompression)_tiff.SelectedIndex,
                VectorPdf = _vectorPdf.Checked
            };
        }

        private static string Extension(ImageFormat f)
        {
            switch (f)
            {
                case ImageFormat.Jpeg: return ".jpg";
                case ImageFormat.Tiff: return ".tif";
                case ImageFormat.Pdf: return ".pdf";
                default: return ".png";
            }
        }

        private static string Filter(ImageFormat f)
        {
            switch (f)
            {
                case ImageFormat.Jpeg: return "JPEG (*.jpg)|*.jpg";
                case ImageFormat.Tiff: return "TIFF (*.tif)|*.tif";
                case ImageFormat.Pdf: return "PDF (*.pdf)|*.pdf";
                default: return "PNG (*.png)|*.png";
            }
        }

        // ------------------------------------------------------------------ actions

        private void CheckNativeLibrary()
        {
            try
            {
                HwpDocument.RenderText("x", "", 10, false, false);
                SetStatus("hwpimg.dll 로드 완료 (" + (Environment.Is64BitProcess ? "x64" : "x86") + ")");
            }
            catch (Exception ex)
            {
                MessageBox.Show(this,
                    "hwpimg.dll을 불러오지 못했습니다.\n\n" + ex.Message +
                    "\n\n저장소 루트에서 build.cmd를 먼저 실행해 x64\\hwpimg.dll과 x86\\hwpimg.dll을 만든 뒤 " +
                    "이 프로그램을 다시 빌드하세요.",
                    Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private void ChooseDocument()
        {
            using (var dlg = new OpenFileDialog { Filter = "한글 문서 (*.hwp;*.hwpx)|*.hwp;*.hwpx|모든 파일 (*.*)|*.*" })
            {
                if (dlg.ShowDialog(this) == DialogResult.OK) OpenDocument(dlg.FileName);
            }
        }

        public void OpenDocument(string path)
        {
            CloseDocument();
            var sw = Stopwatch.StartNew();
            try
            {
                _document = OpenWithPasswordPrompt(path);
                if (_document == null) return; // the password prompt was cancelled
                _documentPath = path;
            }
            catch (Exception ex)
            {
                ShowError("문서를 열지 못했습니다", ex);
                return;
            }
            long openMs = sw.ElapsedMilliseconds;

            string text;
            try
            {
                text = _document.ExtractText();
            }
            catch (Exception ex)
            {
                text = "텍스트 추출 실패: " + ex.Message;
            }
            _text.Text = text.Replace("\r\n", "\n").Replace("\n", Environment.NewLine);

            _pages = 0;
            string pageNote;
            try
            {
                _pages = _document.PageCount;
                pageNote = _pages + "쪽";
            }
            catch (HwpImageException ex)
            {
                pageNote = "쪽 수를 아직 알 수 없음 (" + ex.Code + ")";
            }

            var info = new FileInfo(path);
            _docInfo.Text = info.Name + "\n" + (info.Length / 1024) + " KB\n열기 " + openMs + " ms\n" +
                            "텍스트 " + text.Length + "자\n" + pageNote;
            _page.Maximum = Math.Max(1, _pages);
            _page.Value = 1;
            _pageCount.Text = _pages > 0 ? "/ " + _pages : "";
            Text = "HWP Image SDK 테스트 - " + info.Name;
            SetStatus("열었습니다: " + path);
            RenderCurrentPage();
        }

        /// <summary>Opens the file, asking for the password while the document needs one. Null when cancelled.</summary>
        private HwpDocument OpenWithPasswordPrompt(string path)
        {
            string password = null;
            while (true)
            {
                try
                {
                    return password == null ? HwpDocument.Open(path) : HwpDocument.Open(path, password);
                }
                catch (HwpImageException ex)
                {
                    if (ex.Code != ErrorCode.Encrypted && ex.Code != ErrorCode.WrongPassword) throw;
                    string prompt = ex.Code == ErrorCode.WrongPassword
                        ? "암호가 맞지 않습니다. 다시 입력하세요."
                        : "암호가 걸린 문서입니다. 암호를 입력하세요.";
                    password = AskPassword(prompt);
                    if (password == null) return null;
                }
            }
        }

        private string AskPassword(string prompt)
        {
            using (var form = new Form())
            using (var label = new Label { Text = prompt, AutoSize = true, Left = 12, Top = 12 })
            using (var box = new TextBox { UseSystemPasswordChar = true, Left = 12, Top = 40, Width = 260 })
            using (var ok = new Button { Text = "확인", DialogResult = DialogResult.OK, Left = 116, Top = 72, Width = 75 })
            using (var cancel = new Button { Text = "취소", DialogResult = DialogResult.Cancel, Left = 197, Top = 72, Width = 75 })
            {
                form.Text = "문서 암호";
                form.FormBorderStyle = FormBorderStyle.FixedDialog;
                form.StartPosition = FormStartPosition.CenterParent;
                form.MinimizeBox = false;
                form.MaximizeBox = false;
                form.ClientSize = new Size(286, 108);
                form.Controls.AddRange(new Control[] { label, box, ok, cancel });
                form.AcceptButton = ok;
                form.CancelButton = cancel;
                return form.ShowDialog(this) == DialogResult.OK ? box.Text : null;
            }
        }

        private void CloseDocument()
        {
            if (_document != null)
            {
                _document.Dispose();
                _document = null;
            }
            _documentPath = null;
            SetPreview(_pagePreview, null);
        }

        private void StepPage(int delta)
        {
            decimal v = _page.Value + delta;
            if (v >= _page.Minimum && v <= _page.Maximum) _page.Value = v;
        }

        private void RenderCurrentPage()
        {
            if (_document == null) return;
            var sw = Stopwatch.StartNew();
            try
            {
                byte[] png = _document.RenderPage((int)_page.Value - 1, CurrentOptions(ImageFormat.Png));
                SetPreview(_pagePreview, png);
                _pageMessage.Visible = false;
                SetStatus((int)_page.Value + "쪽 렌더링 " + sw.ElapsedMilliseconds + " ms");
            }
            catch (HwpImageException ex)
            {
                SetPreview(_pagePreview, null);
                _pageMessage.Text = "렌더링 실패 (" + ex.Code + "): " + ex.Message;
                _pageMessage.Visible = true;
                SetStatus(_pageMessage.Text.Split('\n')[0]);
            }
        }

        private void SaveCurrentPage()
        {
            if (_document == null)
            {
                SetStatus("먼저 문서를 여세요.");
                return;
            }
            var options = CurrentOptions();
            string name = Path.GetFileNameWithoutExtension(_documentPath) + "_p" + _page.Value + Extension(options.Format);
            using (var dlg = new SaveFileDialog { Filter = Filter(options.Format), FileName = name })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                var sw = Stopwatch.StartNew();
                try
                {
                    _document.SavePage((int)_page.Value - 1, dlg.FileName, options);
                    SetStatus("저장: " + dlg.FileName + " (" + sw.ElapsedMilliseconds + " ms)");
                }
                catch (Exception ex)
                {
                    ShowError("저장하지 못했습니다", ex);
                }
            }
        }

        private void SaveAllPages()
        {
            if (_document == null)
            {
                SetStatus("먼저 문서를 여세요.");
                return;
            }
            var options = CurrentOptions();
            string baseName = Path.GetFileNameWithoutExtension(_documentPath);
            string folder;
            if (options.Format == ImageFormat.Tiff || options.Format == ImageFormat.Pdf)
            {
                // One multi-page file.
                using (var dlg = new SaveFileDialog { Filter = Filter(options.Format), FileName = baseName + Extension(options.Format) })
                {
                    if (dlg.ShowDialog(this) != DialogResult.OK) return;
                    var sw = Stopwatch.StartNew();
                    try
                    {
                        _document.SaveAll(dlg.FileName, options);
                        SetStatus("저장: " + dlg.FileName + " (" + _pages + "쪽, " + sw.ElapsedMilliseconds + " ms)");
                    }
                    catch (Exception ex)
                    {
                        ShowError("저장하지 못했습니다", ex);
                    }
                }
                return;
            }
            // PNG/JPEG: one file per page in a folder.
            using (var dlg = new FolderBrowserDialog { Description = "쪽마다 " + Extension(options.Format) + " 파일을 저장할 폴더" })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                folder = dlg.SelectedPath;
            }
            var timer = Stopwatch.StartNew();
            try
            {
                Cursor = Cursors.WaitCursor;
                string[] paths = _document.SavePages(folder, baseName, options);
                SetStatus("저장: " + folder + " (" + paths.Length + "개 파일, " + timer.ElapsedMilliseconds + " ms)");
            }
            catch (Exception ex)
            {
                ShowError("저장하지 못했습니다", ex);
            }
            finally
            {
                Cursor = Cursors.Default;
            }
        }

        private void ChooseFontDirectory()
        {
            using (var dlg = new FolderBrowserDialog
            {
                Description = "문서 글꼴 이름으로 먼저 찾을 글꼴 폴더 (.ttf, .ttc)",
                SelectedPath = Environment.GetFolderPath(Environment.SpecialFolder.Fonts)
            })
            {
                if (dlg.ShowDialog(this) == DialogResult.OK) SetFontDirectory(dlg.SelectedPath);
            }
        }

        private void SetFontDirectory(string dir)
        {
            var sw = Stopwatch.StartNew();
            try
            {
                HwpDocument.SetFontDirectory(dir);
                _fontDirLabel.Text = dir.Length == 0 ? "글꼴: 내장" : "글꼴: " + dir;
                SetStatus((dir.Length == 0 ? "내장 글꼴만 씁니다" : "글꼴 폴더 색인 완료") + " (" + sw.ElapsedMilliseconds + " ms)");
                if (_samplePreview.Image != null) RenderSample();
            }
            catch (Exception ex)
            {
                ShowError("글꼴 폴더를 설정하지 못했습니다", ex);
            }
        }

        private byte[] RenderSampleBytes(RenderOptions options)
        {
            string text = _sampleInput.Text.Replace("\r\n", "\n");
            return HwpDocument.RenderText(text, _fontName.Text, (double)_fontSize.Value, _bold.Checked, _italic.Checked, options);
        }

        private void RenderSample()
        {
            var sw = Stopwatch.StartNew();
            try
            {
                byte[] png = RenderSampleBytes(CurrentOptions(ImageFormat.Png));
                SetPreview(_samplePreview, png);
                SetStatus("글꼴 견본 " + sw.ElapsedMilliseconds + " ms, PNG " + png.Length + " bytes");
            }
            catch (Exception ex)
            {
                ShowError("그리지 못했습니다", ex);
            }
        }

        private void SaveSample()
        {
            var options = CurrentOptions();
            using (var dlg = new SaveFileDialog { Filter = Filter(options.Format), FileName = "font-sample" + Extension(options.Format) })
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                try
                {
                    byte[] data = RenderSampleBytes(options);
                    File.WriteAllBytes(dlg.FileName, data);
                    SetStatus("저장: " + dlg.FileName + " (" + data.Length + " bytes)");
                }
                catch (Exception ex)
                {
                    ShowError("저장하지 못했습니다", ex);
                }
            }
        }

        // ------------------------------------------------------------------ helpers

        private static void SetPreview(PictureBox box, byte[] png)
        {
            Image old = box.Image;
            box.Image = null;
            if (old != null) old.Dispose();
            if (png == null) return;
            using (var ms = new MemoryStream(png))
            using (var decoded = Image.FromStream(ms))
            {
                box.Image = new Bitmap(decoded);
            }
        }

        private void SetStatus(string message)
        {
            _status.Text = message;
        }

        private void ShowError(string title, Exception ex)
        {
            var hwp = ex as HwpImageException;
            string detail = hwp != null ? "[" + hwp.Code + "] " + hwp.Message : ex.Message;
            SetStatus(title + ": " + detail);
            MessageBox.Show(this, detail, title, MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }
}
