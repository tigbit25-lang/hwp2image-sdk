# 엔진 코딩 규칙 (Java 이식 대비)

엔진(`engine/src/hwpimg`)은 나중에 Java로 한 파일씩 옮깁니다. 옮길 때 구조를 바꾸지 않아도 되도록 다음 규칙을 지킵니다.

## 의존성

- C++17 표준 라이브러리만 사용합니다. 서드파티 라이브러리와 OS API(Win32, GDI, GDI+, WIC, DirectWrite, POSIX)는 쓰지 않습니다.
- 파일 입출력은 `io::FileUtil` 한 곳에서만 합니다. Windows 전용 코드는 `native/`의 DLL 경계에만 둡니다.

## 구조

- 네임스페이스와 폴더는 Java 패키지와 같게 둡니다: `hwpimg::io::Inflate` ↔ `hwpimg.io.Inflate`.
- 파일마다 클래스 하나를 원칙으로 하고, 각 헤더 첫머리에 `Java mapping:` 주석으로 대응 클래스를 적습니다.
- 새 소스 파일(.cpp, .h, .cs, .py)은 맨 위에 다른 파일과 같은 저작권·라이선스 주석 세 줄(`Copyright`, `SPDX-License-Identifier`, 비상업용 안내)을 넣고, `Java mapping:`은 그 아래에 둡니다. 외부 자료에서 만든 데이터 파일(`HancomMetricsData.h`, `Cp949Table.cpp`)에는 넣지 않습니다.
- 상속은 단일 상속과 인터페이스(순수 가상 클래스)만 씁니다. 다중 구현 상속, 연산자 오버로딩, 매크로, 템플릿 메타프로그래밍, 포인터 연산은 쓰지 않습니다. 단순한 템플릿 함수(Java 제네릭 메서드로 옮길 수 있는 것)는 허용합니다.
- 소유권은 `std::unique_ptr`/`std::shared_ptr`과 값 타입으로만 표현합니다. raw `new`/`delete`는 C API 경계에서만 씁니다.
- 오류는 `HwpException`(코드 + 메시지)으로 던집니다. Java의 `RuntimeException` 하위 클래스로 옮깁니다.

## 숫자와 문자열

- 고정 크기 정수만 씁니다: `int32_t`(Java `int`), `int64_t`(Java `long`), `double`.
- **unsigned 타입은 쓰지 않습니다.** 바이트를 숫자로 바꾸는 일은 `io::ByteReader`에서만 하며, `uint32` 값은 `int64_t`로 돌려줍니다. 비트 연산에서 부호 없는 오른쪽 이동이 필요하면 주석으로 Java의 `>>>`를 적습니다.
- 바이트 버퍼는 `std::vector<uint8_t>`(Java `byte[]`)이며, 읽을 때 항상 `& 0xFF`로 값을 얻습니다.
- 문서 텍스트는 UTF-16 `std::u16string`(Java `String`)입니다. UTF-8 `std::string`은 경로, XML, 로그에만 씁니다.

## 테스트

- 외부 테스트 프레임워크 없이 `tests/test_main.cpp`에 테스트를 둡니다. Java로 옮길 때 같은 입력 파일로 같은 결과가 나오는지 비교합니다.
