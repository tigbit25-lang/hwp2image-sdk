# hwp-image-sdk

HWP 5.0 / HWPX 문서를 PNG, JPEG, TIFF, PDF로 변환하는 Windows용 SDK입니다.

- **엔진**: 표준 C++17만 사용합니다. 외부 라이브러리(zlib, libpng, FreeType, Skia 등)와 Windows API(GDI, GDI+, WIC)를 쓰지 않으며, 나중에 Java로 그대로 옮길 수 있게 작성합니다. ([코딩 규칙](docs/CODING_RULES.md))
- **hwpimg.dll**: 엔진을 감싼 C API ([native/include/hwpimg.h](native/include/hwpimg.h))
- **HwpImage.Net.dll**: .NET Framework 4.8용 C# 래퍼 (P/Invoke)

> **비상업용 라이선스**: 소스는 공개되어 있고 비상업적 목적으로는 무료로 쓸 수 있습니다. 상업적으로 쓰려면 저작권자의 별도 라이선스가 필요합니다. ([라이선스](#라이선스))

## 진행 상황

| 단계 | 내용 | 상태 |
| --- | --- | --- |
| 0. 기반 | CMake 빌드, C API DLL, C# 래퍼, 테스트, CI | 완료 |
| 1. 파일 읽기 | CFB, Inflate, HWP 5.0 파서, ZIP, XML, HWPX 파서, 텍스트 추출 | 완료 |
| 2. 인코더 | Deflate 압축기, PNG, JPEG(baseline), TIFF(무압축/LZW/PackBits, 다중 페이지), PDF(쪽 이미지 또는 벡터: 글꼴 부분 내장, 글자 검색·복사 가능) | 완료 |
| 3. 글꼴·래스터 | TrueType/TTC 파서, 안티앨리어싱 래스터라이저, 글리프 캐시, 내장 글꼴과 글꼴 대체 | 완료 |
| 4. 조판·렌더링 | 문단, 줄·쪽 나누기, 다단, 표(쪽 넘김 분할), 그림, 글상자, 도형, 머리말·꼬리말, 각주, 쪽 번호 | 완료 |
| 5. API 연결 | C API `render_page`·`export_all`, C# `RenderPage`·`SavePage`·`SavePages`·`SaveAll`, 테스트 프로그램 미리보기 | 완료 |
| 6. HWP 3.x | 조합형 글자, 글자·문단 모양, 표, 그림, 수식, 그리기 개체, 캡션, 문단·쪽 테두리, 머리말·꼬리말, 각주, 다단, 저장된 줄 배치, 암호 문서(DES) | 완료 |

4단계 검증: 줄 나누기는 한컴이 쓰는 글꼴의 글자 폭(`tools/fontmetrics`로 뽑은 폭 표)과 한컴 규칙(공백은 반 글자, 글자·어절 단위, 줄머리·줄끝 금칙, 최소 공백)을 따릅니다. HWP 5.0·HWPX·HWP 3.x 문서에 저장된 줄 위치가 있으면 그대로 써서 쪽 나눔을 맞춥니다. 시험 문서는 이 프로젝트에서 직접 만든 것과 저작권 보호 대상이 아닌 공개 법령 서식(`samples/public/`, 한컴 PDF 함께 수록)만 씁니다.

3단계 검증: 내장 글꼴 5종의 글리프를 3개 중 1개꼴로(약 2만 개) 그려 fontTools로 잰 외곽선 면적과 비교했습니다. 겹치는 윤곽이 없는 글리프는 3% 안에서 같고, 차이가 큰 글리프는 FreeType(Pillow) 렌더링과 눈으로 대조해 같음을 확인했습니다. TTC(wqy-zenhei 3개 face)와 다른 TrueType 글꼴도 오류 없이 읽습니다.

2단계 검증: `imgtest`로 만든 시험 이미지를 Pillow와 poppler(pdfimages)로 다시 읽어 PNG·TIFF·PDF 이미지가 원본과 픽셀 단위로 같고, JPEG는 품질 90에서 PSNR 46.5dB임을 확인했습니다. A4 300dpi(2480×3508) 한 쪽을 8가지 출력으로 모두 만드는 데 약 3초가 걸립니다.

1단계 검증: 직접 만든 HWP 5.0·HWPX 시험 문서를 읽어 두 판의 추출 텍스트가 같음을 확인합니다.

## 내려받기 (빌드된 파일)

- **최신 main 빌드**: 저장소의 [Releases → latest](../../releases/tag/latest)에서 `HwpImageSDK-win.zip`을 받습니다. main에 병합될 때마다 자동으로 바뀝니다.
- **브랜치·PR 빌드**: [Actions](../../actions)의 각 실행 결과 아래 `HwpImageSDK-win` 아티팩트 (90일 보관)

압축 안의 구성:

```
bin/x64/hwpimg.dll, bin/x86/hwpimg.dll   네이티브 DLL (VC++ 재배포 패키지 불필요)
bin/HwpImage.Net.dll (+ .xml)            .NET Framework 4.8 래퍼
include/hwpimg.h, lib/x64|x86/hwpimg.lib C/C++에서 쓸 헤더와 가져오기 라이브러리
TestApp/HwpImage.TestApp.exe             WinForms 테스트 프로그램 (바로 실행)
Sample/HwpImage.Sample.exe               콘솔 예제
LICENSE.txt                              SDK 라이선스 (PolyForm Noncommercial 1.0.0)
licenses/                                글꼴 라이선스 (OFL)
```

## 빌드

### Windows (Visual Studio 2022 이상)

```bat
build.cmd
```

`build\win-x64\Release\hwpimg.dll`, `build\win-x86\Release\hwpimg.dll`을 만들고 엔진 테스트를 돌린 뒤 `dotnet\HwpImage.sln`을 빌드합니다. CRT는 정적 링크(/MT)라 VC++ 재배포 패키지가 필요 없습니다.

### Linux (엔진 개발·테스트용)

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
build/hwpimg_tests samples
build/hwpdump samples/sample.hwp            # 텍스트 추출
build/hwpdump samples/sample.hwp --info     # 문서 정보
build/hwpdump samples/sample.hwp --records BodyText/Section0   # 레코드 트리
build/imgtest /tmp/out                          # 시험 이미지를 PNG/JPEG/TIFF/PDF로 저장
build/fonttest /tmp/out/fonts.png [글꼴 폴더]     # 내장 글꼴 견본
build/hwprender samples/sample.hwp /tmp/out/p 96   # 모든 쪽을 /tmp/out/p-01.png ... 로
build/hwprender samples/sample.hwp /tmp/out/doc 96 --vector-pdf   # 벡터 PDF 한 파일 /tmp/out/doc.pdf
```

## 글꼴

글꼴은 DLL 안에 들어 있어 PC에 설치된 글꼴이 없어도 렌더링됩니다. 글꼴은 모두 SIL Open Font License 1.1을 따르며, SDK의 비상업용 라이선스가 적용되지 않습니다. ([fonts/README.md](fonts/README.md))

| 문서 글꼴 이름 | 내장 글꼴 |
| --- | --- |
| 바탕, 명조, 궁서, Times 등 (기본값) | 나눔명조 일반/굵게 |
| 맑은 고딕, 함초롬돋움, 나눔고딕 등 | 나눔고딕 일반/굵게 |
| 돋움, 굴림, 중고딕, 휴먼고딕, 그래픽, 한양견고딕 등 그 밖의 고딕 | Noto Sans KR (보통/굵게) |
| HY헤드라인M, HY견고딕, 휴먼옛체 등 제목용 | Gothic A1 ExtraBold |
| Arial, Times New Roman, Calibri, Courier New | Arimo, Tinos, Carlito, Cousine (원래 글꼴과 글자 폭이 같음) |
| 위 글꼴에 없는 한자·기호 | Noto Serif KR 부분집합 |

배포할 수 없는 글꼴은 한컴 2024가 만든 PDF의 글자 모양과 가장 비슷한 오픈소스 글꼴로 대신합니다. 이 글꼴들(`fonts/substitute/`)은 글자와 숫자만 담고 문장 부호와 기호는 나눔 글꼴에서 가져옵니다. 궁서와 손글씨 계열은 비슷한 글꼴이 없어 나눔 글꼴로 그립니다. Java 판도 같은 글꼴을 JAR에 넣어 씁니다.

기본으로는 DLL에 들어 있는 글꼴만 씁니다. PC에 설치된 글꼴(윈도우 글꼴 등)은 쓰지 않으므로 윈도우와 리눅스, 어느 PC에서나 같은 결과가 나옵니다. 줄 나눔과 쪽 수는 글꼴 파일이 아니라 한컴 글자 폭 표로 정하므로 글꼴이 바뀌어도 달라지지 않습니다. 쓸 수 있는 글꼴 폴더가 따로 있으면 `HwpDocument.SetFontDirectory(폴더)`(C API `hwpimg_set_font_dir`)로 지정해 같은 이름의 글꼴을 먼저 쓰게 할 수 있고, 빈 문자열을 주면 다시 내장 글꼴만 씁니다. `hwprender`는 `--fonts 폴더`로 지정합니다. 어떤 글꼴에도 없는 글자는 빈 자리로 두고, 글꼴의 "없는 글자" 네모는 그리지 않습니다. 굵게·기울임 글꼴이 없으면 윤곽을 두껍게 하거나 기울여 흉내 냅니다. 내장 글꼴은 압축해 약 8.7MB가 DLL에 더해지며, `-DHWPIMG_EMBED_FONTS=OFF`로 빼고 빌드할 수 있습니다.

## 테스트 프로그램 (Windows)

`build.cmd`를 실행하면 WinForms 테스트 프로그램도 함께 빌드됩니다.

```bat
dotnet\HwpImage.TestApp\bin\Release\net48\HwpImage.TestApp.exe [파일.hwp]
```

- **문서 미리보기**: .hwp/.hwpx를 열거나 창에 끌어다 놓고, 쪽을 넘기며 봅니다. 툴바에서 고른 형식(PNG/JPEG/TIFF/PDF), DPI, JPEG 품질, TIFF 압축으로 지금 쪽을 저장하거나, **전체 저장...**으로 모든 쪽을 저장합니다(PNG·JPEG는 폴더에 쪽마다, TIFF·PDF는 한 파일).
- **추출 텍스트**: 문서 전체 텍스트
- **글꼴·출력 시험**: 입력한 글을 글꼴 이름·크기·굵게·기울임으로 그려 보고 네 가지 형식으로 저장합니다. 문서 글꼴 이름이 어떤 내장 글꼴로 바뀌는지 확인할 수 있습니다.
- **글꼴 폴더...**: 따로 준비한 글꼴 폴더를 지정하면 같은 이름의 글꼴을 먼저 씁니다 (기본은 내장 글꼴만).

## C# 사용 예

```csharp
using HwpImage;

using (var doc = HwpDocument.Open(@"C:\in\sample.hwp"))
{
    string text = doc.ExtractText();
    int pages = doc.PageCount;

    // 한 쪽(0부터 셈)을 파일로, 또는 메모리로
    doc.SavePage(0, @"C:\out\p1.png", new RenderOptions { Format = ImageFormat.Png, Dpi = 150 });
    byte[] jpeg = doc.RenderPage(1, new RenderOptions { Format = ImageFormat.Jpeg, JpegQuality = 90 });

    // 모든 쪽: C:\out\sample_p1.png, sample_p2.png ...
    string[] files = doc.SavePages(@"C:\out", "sample", new RenderOptions { Format = ImageFormat.Png });

    // 여러 쪽 TIFF, PDF 한 파일
    doc.SaveAll(@"C:\out\all.tif", new RenderOptions { Format = ImageFormat.Tiff });
    doc.SaveAll(@"C:\out\doc.pdf", new RenderOptions { Format = ImageFormat.Pdf });

    // 벡터 PDF: 글자는 글꼴을 부분 내장한 진짜 글자(검색·복사 가능), 선·도형은 벡터,
    // 그림은 원본 해상도. 그러데이션만 Dpi 해상도의 그림으로 들어갑니다.
    doc.SaveAll(@"C:\out\doc-vector.pdf", new RenderOptions { Format = ImageFormat.Pdf, VectorPdf = true });
}
```

벡터 PDF는 C API에서 `HwpRenderOptions.pdfVector = 1`입니다(API 버전 4에서 추가, 이전 크기의 구조체도 그대로 받습니다). 사용 허락 정보(OS/2 fsType)가 내장을 막은 글꼴은 글자 모양을 윤곽선으로 그려 넣습니다.

암호가 걸린 문서와 손상된 문서는 열거나 변환하지 않고 오류 코드만 돌려줍니다. 암호 문서는 `ErrorCode.Encrypted`(C API `HWPIMG_E_ENCRYPTED`, 5), 손상 문서는 `ErrorCode.CorruptFile`(`HWPIMG_E_CORRUPT_FILE`, 4)입니다. 암호를 받는 `HwpDocument.Open(path, password)`와 C API `hwpimg_open_file_with_password`, `hwpimg_open_memory_with_password`는 호환을 위해 남겼지만 암호를 쓰지 않습니다.

```csharp
HwpDocument doc;
try { doc = HwpDocument.Open(path); }
catch (HwpImageException e) when (e.Code == ErrorCode.Encrypted) { doc = HwpDocument.Open(path, AskUser()); }
```

`SavePages`와 `SaveAll`(C API `hwpimg_save_pages`, `hwpimg_export_all`)은 쪽을 차례로 그리면서 압축을 여러 스레드에서 함께 하므로 `SavePage`를 쪽마다 부르는 것보다 빠릅니다. 스레드는 CPU 수에 맞춰 최대 4개까지 쓰고, `HwpDocument.SetMaxThreads(n)`(C API `hwpimg_set_max_threads`, API 버전 5에서 추가)로 바꿀 수 있습니다. 여러 문서를 이미 동시에 변환하는 서버라면 1이 알맞습니다. 스레드 수와 관계없이 결과 파일은 같습니다.

`HwpDocument`는 여러 스레드에서 함께 써도 됩니다(문서마다 잠금, 압축은 동시에). 잘못된 쪽 번호는 `HwpImageException`(`ErrorCode.PageOutOfRange`)으로 알려 줍니다.

배포 시 `HwpImage.Net.dll` 옆에 `x64\hwpimg.dll`, `x86\hwpimg.dll`을 두면 래퍼가 프로세스 비트에 맞는 DLL을 로드합니다.

## Java 판 (JAR)

같은 엔진을 순수 Java로 옮긴 판이 [`java/`](java/README.md)에 있습니다. DLL 없이 `hwp2image.jar` 하나로
Java 8 이상에서 실행되고, 결과는 C++, C# 판과 같습니다.

```
mvn -f java/pom.xml package
java -jar java/target/hwp2image.jar 문서.hwp --format pdf --out 결과
```

엔진을 고칠 때는 C++ 판과 Java 판을 함께 고쳐야 합니다.

## 지원 범위와 한계

| 구분 | 지원 |
| --- | --- |
| 글자 | 글꼴·크기·장평·자간, 굵게·기울임, 밑줄·취소선, 글자 색, 형광펜, 위·아래 첨자 |
| 문단 | 왼쪽·오른쪽·가운데·양쪽·배분 정렬, 들여쓰기·내어쓰기, 줄 간격, 탭(점 끌기 포함), 문단 띠, 문단 테두리·배경, 개요 번호·문단 번호(수준별 번호 모양)·글머리표(자동 내어 쓰기) |
| 쪽 | 용지·여백·가로 방향, 구역, 쪽·단 나누기, 다단, 머리말·꼬리말(양쪽/홀수/짝수), 바탕쪽(양쪽/홀수/짝수, 다음 구역으로 이어짐), 쪽 테두리·배경, 감추기(구역 첫 쪽 감추기 포함), 새 번호, 쪽 번호 위치·모양, 총 쪽수 |
| 표 | 셀 합치기, 테두리 선 종류, 대각선, 셀 배경(단색·그러데이션·그림), 쪽을 넘는 표 나누기(제목 줄 반복, 쪽보다 큰 셀 나누기), 셀 안 세로 정렬, 캡션(위·아래·왼쪽·오른쪽) |
| 개체 | 그림(PNG·JPEG·GIF·BMP·TIFF·PCX, 자르기, 테두리), WMF·EMF 벡터 그림, 차트·OLE 개체(문서에 저장된 미리보기 그림), 글자처럼 취급·자리 차지·글 앞/뒤 배치, 셀 안에서 겹치지 않게 쌓기, 캡션 |
| 수식 | 한컴 수식 스크립트: 분수, 근호, 위·아래 첨자, 합·적분·극한, 괄호 늘이기, 행렬·cases, 그리스 문자와 기호, 글자 꾸밈 |
| 도형 | 선, 사각형(둥근 모서리), 타원, 호, 다각형, 곡선, 묶음 개체, 글상자(여백·세로 정렬), 선 종류·굵기, 화살표 등 선 끝 모양, 그림자(평행·기울임·작게·크게), 단색·그러데이션·그림 채우기, 투명도, 회전·대칭 |
| 문서 종류 | HWP 5.0, HWPX, HWP 3.x(암호 문서 포함), 배포용 문서(읽기 전용, 암호 없이 열림), 암호 문서(호출하는 쪽이 준 암호로 열림: HWP 5.0은 한글 2007 이후 저장 방식, HWPX는 AES-256) |
| 주석 | 각주(번호, 구분선, 표 안의 각주는 그 행이 놓인 쪽에, 자리가 모자란 각주는 다음 쪽으로), 미주(문서 끝·구역 끝에 모아 다단으로 흘림, 구분선 모양과 간격, 번호 앞뒤 문자) |

아직 그리지 않는 것: 미리보기 그림이 없는 옛 한글 차트(HWPChart), WMF/EMF의 무늬 채우기(평균 색으로 칠함)와 EMF+ 전용 기록, 글맵시, 원근 그림자(평행 그림자로 대신 그림), 덧말·글자 겹치기. 한글 2007 이전 방식으로 암호를 건 HWP 5.0 문서는 `ErrorCode.Unsupported`로 거부합니다. 한컴에 없는 글꼴은 내장 글꼴로 바꿔 그리므로, 글자 폭이 달라 줄이 조금 다르게 보일 수 있습니다(줄 나눔 자체는 문서에 저장된 위치를 따릅니다).

## 폴더 구조

```
engine/src/hwpimg/   엔진 (Java 패키지 hwpimg.* 와 1:1)
  io/                ByteReader, Inflate, Deflate, Checksum, CfbReader, ZipReader, FileUtil
  xml/               XmlParser
  model/             문서 모델 (HWP·HWPX 공통)
  hwp/               HWP 5.0 파서
  hwpx/              HWPX 파서
  raster/            Bitmap (ARGB, Java int[]), Path, Rasterizer, Canvas
  font/              TrueTypeFont, FontManager, GlyphCache, TextPainter, 내장 글꼴
  codec/             PngEncoder, JpegEncoder, TiffWriter, PdfWriter
  layout/            Paginator: 줄·표·개체를 쪽과 단에 배치
  render/            PageRenderer, ParagraphRenderer, TableRenderer, ObjectRenderer, ShapeRenderer, Device
  api/               DocumentLoader, DocumentRenderer, TextExtractor, ImageExporter
native/              C API (hwpimg.dll)
java/                순수 Java 판 (Maven 프로젝트, hwp2image.jar)
dotnet/              HwpImage.Net (C# 래퍼), HwpImage.Sample (콘솔), HwpImage.TestApp (WinForms 테스트 프로그램)
tools/hwpdump/       디버깅용 덤프 도구 (--layout: 줄·개체·도형 정보)
tools/hwprender/     쪽을 PNG로 그리는 도구 (hwprender 파일 접두어 [dpi] [첫쪽] [끝쪽] [--list])
tools/fontembed/     빌드 중 fonts/*.ttf를 C++ 소스로 바꾸는 도구
fonts/               내장 글꼴과 라이선스
tests/               엔진 테스트 (외부 테스트 프레임워크 없음)
samples/             테스트 문서
```

## 라이선스

본 제품은 한글과컴퓨터의 한글 문서 파일(.hwp) 공개 문서를 참고하여 개발하였습니다.

이 SDK는 [PolyForm Noncommercial License 1.0.0](LICENSE)을 따릅니다. 아래는 이해를 돕는 요약이며, 효력은 LICENSE 원문에 있습니다.

- **허용**: 비상업적 목적의 사용, 수정, 재배포. 개인 학습·연구·취미와 교육기관, 공공 연구기관, 자선단체, 정부기관의 사용이 포함됩니다.
- **상업적 사용**: 이 라이선스로는 허용되지 않습니다. 저작권자(Wonki Moon)에게 별도 상용 라이선스를 받아야 합니다.
- **재배포**: LICENSE 원문(또는 그 주소)과 `Required Notice:` 줄을 함께 전달해야 합니다.

내장 글꼴은 SIL Open Font License 1.1을 그대로 따릅니다. ([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)) `samples/public/`의 공개 법령 서식에도 이 라이선스가 적용되지 않습니다. ([samples/public/README.md](samples/public/README.md))

2026년 12월 라이선스 변경 전에 MIT 라이선스로 받은 버전에는 MIT 조건이 그대로 적용됩니다.
