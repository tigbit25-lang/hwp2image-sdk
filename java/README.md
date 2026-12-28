# hwp2image for Java

HWP 5.0, HWPX, HWP 3.x 문서를 이미지(PNG, JPEG, TIFF)와 PDF로 바꾸는 순수 Java 라이브러리입니다.
이 저장소의 C++ 엔진을 Java로 옮긴 것이라 결과가 C++, C# 판과 같습니다. DLL이나 외부 라이브러리는
필요 없고 JAR 파일 하나만 있으면 됩니다. **Java 8 이상**에서 실행됩니다.

## 명령줄에서 쓰기

```
java -jar hwp2image.jar 보고서.hwp                              # 쪽마다 PNG (보고서_p1.png ...)
java -jar hwp2image.jar 보고서.hwpx --format pdf --out 결과      # 쪽 그림 PDF
java -jar hwp2image.jar 보고서.hwp --format pdf --vector         # 글자 검색이 되는 벡터 PDF
java -jar hwp2image.jar *.hwp --format jpg --dpi 150 --quality 85
java -jar hwp2image.jar 보고서.hwp --format txt                  # 글자만
java -jar hwp2image.jar 보고서.hwp --info                        # 쪽 수만 보기
java -jar hwp2image.jar 보고서.hwp --info --encoding utf-8       # 화면 한국어가 깨지면 출력 인코딩을 직접 고름
```

모든 옵션은 `java -jar hwp2image.jar --help`로 볼 수 있습니다.

## 프로그램에서 쓰기

`hwp2image.jar`를 클래스패스에 넣고 `HwpDocument`를 씁니다.

```java
import hwpimg.HwpDocument;
import hwpimg.HwpException;
import hwpimg.api.ImageFormat;
import hwpimg.api.RenderOptions;

try (HwpDocument doc = HwpDocument.open("보고서.hwp")) {
    System.out.println(doc.pageCount() + "쪽");
    String text = doc.extractText();

    RenderOptions options = new RenderOptions();
    options.dpi = 150;
    doc.savePages("결과", "보고서", options);          // 결과/보고서_p1.png, _p2.png ...

    options.format = ImageFormat.PDF;                 // 기본은 쪽 그림 PDF
    options.vectorPdf = true;                         // 글자를 검색할 수 있는 벡터 PDF
    doc.saveAll("결과/보고서.pdf", options);
} catch (HwpException e) {
    System.err.println(e.code() + ": " + e.getMessage());
}
```

| 메서드 | 하는 일 |
| --- | --- |
| `HwpDocument.open(경로 / 바이트 [, 암호])` | 문서 열기 |
| `pageCount()`, `extractText()` | 쪽 수, 전체 글자 |
| `renderPage(쪽, 설정)` | 한 쪽을 파일 내용(`byte[]`)으로 (쪽 번호는 0부터) |
| `renderImage(쪽, dpi)` | 한 쪽을 `BufferedImage`로 |
| `savePage`, `savePages`, `saveAll` | 한 쪽, 쪽마다 하나씩, 전체를 한 파일로 저장 |
| `HwpDocument.setFontDirectory(폴더)` | 글꼴 폴더 지정 (프로그램 전체) |
| `HwpDocument.setMaxThreads(수)` | 문서 하나를 저장할 때 쓸 스레드 수 (0은 자동, 프로그램 전체) |

### 알아 둘 점

- 실패하면 언제나 `HwpException`만 던집니다. 손상된 문서도 마찬가지입니다.
- 서로 다른 문서는 여러 스레드에서 동시에 변환할 수 있습니다. 한 문서를 함께 써도 안전하지만
  쪽 그리기는 차례로 처리되므로, 빠르게 하려면 스레드마다 문서를 따로 여세요.
- `savePages`와 `saveAll`은 압축을 여러 스레드(CPU 수에 맞춰 최대 4개)에서 함께 합니다. 여러 문서를 이미
  동시에 변환하는 서버라면 `HwpDocument.setMaxThreads(1)`이 알맞습니다. 스레드 수와 관계없이 결과 파일은 같습니다.
- 기본은 JAR에 든 나눔·Noto 글꼴만 씁니다. 컴퓨터에 설치된 글꼴은 찾지 않으므로 Windows와 리눅스에서
  같은 결과가 나옵니다. 다른 글꼴로 그리려면 `setFontDirectory`나 `--fonts`로 글꼴 폴더를 알려 주세요.
- 리눅스에서 한글 이름의 파일을 열려면 `LANG=ko_KR.UTF-8`이나 `C.UTF-8` 같은 UTF-8 환경이어야 합니다.
- 쪽이 크거나 사진이 많은 문서, 높은 dpi에는 메모리가 더 필요합니다. `-Xmx2g` 정도를 권합니다.

## 빌드

JDK 8 이상과 Maven이 필요합니다. 저장소 전체를 받은 상태에서 빌드하세요(글꼴과 표본 문서를 함께 씁니다).

```
cd java
mvn package        # target/hwp2image.jar
```

## C++ 판과의 관계

패키지와 클래스 이름은 C++ 판의 폴더와 파일 이름과 같습니다. 예를 들어 `engine/src/hwpimg/layout/Paginator.cpp`는
`hwpimg/layout/Paginator.java`입니다. 규칙을 고칠 때는 두 쪽을 함께 고치세요. Java 판에만 있는 것은 다음과 같습니다.

- `hwpimg.HwpDocument`: 사용자용 API (C# 판의 HwpDocument와 같은 구성)
- `hwpimg.cli.Main`: 명령줄 도구
- `hwpimg.util`: `std::vector<int32_t>` 같은 C++ 자료형을 대신하는 작은 클래스들

사용 조건은 저장소의 `LICENSE`(PolyForm Noncommercial 1.0.0)와 같습니다.
