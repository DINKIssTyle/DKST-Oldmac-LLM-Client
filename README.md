# DKST LLM Chat for Macintosh (68k / PowerPC)

<div align="center">
  <img src="res/main.png" alt="main.png" width="800">
  <br><br>
</div>

Classic Mac OS (**System 7.1 ~ Mac OS 9.2.2**, **68k & PowerPC Fat Binary**)에서 동작하는 OpenAI, oMLX, LM Studio, Anthropic 호환 한국어 지원 LLM 채팅 클라이언트입니다.


<div align="center"><br>
  <img src="res/video.webp" alt="main.png" width="800">
<br><br></div>

## 주요 기능
- **채팅 UI**: 스크롤 가능한 히스토리 창(선택/복사/`Cmd+A` 전체 선택 지원), `TSMTE` 기반 한글 직접(인라인) 입력창, `Send` 버튼 또는 `Return`/`Enter` 전송(`Shift+Return` 줄바꿈), `Clear` 버튼, `Image...` 첨부 버튼, **`Think: Auto/Off/Low/Med/High`** 씽킹 정도 드롭다운, `Settings...` 버튼.
- **실시간 스트리밍 (기본 켜짐)**: SSE 실시간 델타 수신 및 같은 줄 제자리 상태 표시(`AI: 답변 준비중...` → `AI: 생각중...` → 실시간 답변 타이핑).
- **이미지 보내기 & 받기**:
  - **보내기 (Vision)**: `Image...` 버튼 또는 **Finder 드래그앤드랍(System 7.5+ Drag Manager)**으로 로컬 JPEG/PNG/GIF/WebP 이미지(최대 1MB)를 선택해 Base64로 OpenAI, oMLX, LM Studio(`/api/v1/chat` `data_url` 및 `/v1/chat/completions`), Anthropic(`/v1/messages`) 규격에 맞춰 전송.
  - **받기**: `/image <프롬프트>` 명령(`/v1/images/generations` `b64_json`) 또는 일반 응답 내 Data URI(`data:image/...;base64,...`) 이미지를 자동 디코딩하여 `StandardPutFile`로 저장(Mac OS File Type `'JPEG'`/`'PNGf'`/`'GIFf'` 자동 설정)하고, QuickTime 3+ 설치 환경에서는 미리보기 창으로 즉시 표시.
- **엔드포인트 호환**: `Host:Port`만 입력하면 드롭다운 메뉴에서 선택한 엔드포인트(`OpenAI`, `oMLX`, `LM Studio`, `Anthropic`)에 맞는 경로와 헤더를 자동 적용.
- **동적 모델 목록 & 씽킹 자동 감지**: `Fetch` 버튼으로 `/v1/models`에서 모델 목록을 불러와 드롭다운 메뉴에서 선택하며, 씽킹(Reasoning) 지원 모델 여부를 자동 판별.
- **세부 옵션**: **API Key 마스킹(`****`)**, System Prompt(한국어 지원), Temperature(비워두면 자동), **서체(Chat Font) 및 크기(9~18pt)**, **Streaming (Real-time)** 토글, **최대 히스토리(Max History)** + **`No History`** / **`Follow Server (Stateful)`** 체크박스 2종.
  - **LM Studio + `Follow Server (Stateful)`**: 네이티브 `/api/v1/chat` + `previous_response_id`를 사용하여 올드맥이 전체 히스토리를 재전송하지 않고 서버 측 상태를 유지합니다.
  - **LM Studio + `No History`**: `"store": false`로 완전 단발성 요청을 보냅니다.
- **한국어 표시 및 입력**: Mac OS 8.5+ TEC 없이도 System 7.1~9.2.2 전 버전에서 동작하는 내장 KS X 1001(3,337자) UTF-8 ↔ MacKorean 양방향 코덱 + `TSMTE` 인라인 입력(미지원 OS 자동 폴백).
- **듀얼 네트워크 스택**: PowerPC 네이티브 **Open Transport** 우선 감지 + 68k **MacTCP(`.IPP` + `'dnrp'` DNS 리졸버)** 지원 (`TCP/IP` 및 `MacTCP` 제어판 모두 호환).

## 호스트 단위 테스트 빌드 및 실행 (Linux / macOS)
```bash
cmake -B build-host -DHOST_TESTS=ON
cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

## Retro68 68k + PowerPC Fat Binary 빌드
[Retro68](https://github.com/autc04/Retro68) 툴체인 설치 후 아래 명령으로 68k, PowerPC, Fat Binary(`.bin`, `.dsk`)를 빌드합니다:
```bash
RETRO68_ROOT=/path/to/Retro68-build/toolchain ./scripts/build_fat.sh
```

## 외부 HTTPS 클라우드 API 연결 (선택)
로컬 LLM(oMLX, LM Studio 등)은 올드맥에서 `PC_IP:포트`로 직접 연결합니다.
OpenAI/Anthropic 공식 클라우드처럼 HTTPS가 필요한 경우, 같은 LAN의 PC/Mac에서 동봉된 경량 브리지(Python 3 표준 라이브러리 전용)를 실행한 뒤 올드맥 설정에 `PC_IP:8080`을 입력하세요:
```bash
# OpenAI 공식 API 중계
python3 proxy/llm_bridge.py --port 8080 --target https://api.openai.com

# Anthropic 공식 API 중계
python3 proxy/llm_bridge.py --port 8081 --target https://api.anthropic.com
```

---
Created by DINKIssTyle on 2026. Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
