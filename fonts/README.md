# 내장 글꼴

빌드할 때 `tools/fontembed`가 아래 파일을 압축해 `hwpimg.dll`(엔진) 안에 넣습니다. 실행 중에는 이 폴더가 필요 없습니다.

| 파일 | 용도 | 출처 | 라이선스 |
| --- | --- | --- | --- |
| NanumMyeongjo-Regular.ttf, NanumMyeongjo-Bold.ttf | 바탕·명조 계열 | [google/fonts ofl/nanummyeongjo](https://github.com/google/fonts/tree/main/ofl/nanummyeongjo), 수정 없음 | OFL 1.1 ([OFL-Nanum.txt](OFL-Nanum.txt)) |
| NanumGothic-Regular.ttf, NanumGothic-Bold.ttf | 돋움·굴림·고딕 계열 | [google/fonts ofl/nanumgothic](https://github.com/google/fonts/tree/main/ofl/nanumgothic), 수정 없음 | OFL 1.1 ([OFL-Nanum.txt](OFL-Nanum.txt)) |
| NotoSerifKR-Fallback.ttf | 나눔 글꼴에 없는 한자 8,000여 자와 기호 | [google/fonts ofl/notoserifkr](https://github.com/google/fonts/tree/main/ofl/notoserifkr)를 [make_fallback.py](../tools/fonts/make_fallback.py)로 잘라냄 | OFL 1.1 ([OFL-NotoSerifKR.txt](OFL-NotoSerifKR.txt)) |

OFL은 글꼴을 프로그램에 넣어 함께 배포하거나 판매하는 것을 허용합니다. 글꼴 파일만 따로 판매할 수는 없고, 배포할 때 저작권 표시와 라이선스 문서를 함께 넣어야 합니다(`THIRD_PARTY_NOTICES.md`). 나눔 글꼴은 "Nanum" 이름이 예약되어 있어 수정하지 않은 원본을 씁니다.
