# Test samples

| File | Contents |
| --- | --- |
| `sample.hwp` | HWP 5.0: a title, body text over three A4 pages and a 4x3 table |
| `sample.hwpx` | The same document as HWPX |

Both files are made for this project by `tools/samplegen/make_samples.py` (run it again to
rebuild them). They store no line layout, so the SDK lays the text out itself.

Larger sets of third-party sample documents are used only for local testing: keep them in
`samples/external/` (ignored by git) and never commit them.

```sh
for f in samples/external/*.hwp samples/external/*.hwpx; do build/hwpdump "$f" --info > /dev/null || echo "FAIL $f"; done
```
