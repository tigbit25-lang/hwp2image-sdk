# Test samples

| File | Contents |
| --- | --- |
| `sample.hwp` | HWP 5.0: a title, body text over three A4 pages and a 4x3 table |
| `sample.hwpx` | The same document as HWPX |

Both files are made for this project by `tools/samplegen/make_samples.py` (run it again to
rebuild them). They store no line layout, so the SDK lays the text out itself.

`public/` holds public statute forms with Hancom's reference prints; see
[public/README.md](public/README.md) for where each comes from and why it may be stored here.
No other third-party documents are used.
