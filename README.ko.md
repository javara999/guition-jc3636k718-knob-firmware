# guition-jc3636k718-knob-firmware

[English](README.md) | **한국어**

<p align="center"><img src="docs/banner/banner.png" width="100%" alt="Guition JC3636K718 데스크 다이얼 펌웨어와 PC agent 원형 메뉴"></p>

**Guition JC3636K718**(1.8인치 원형 360×360 LCD, 노브, 터치, 진동, 하단 LED 링, 배터리)용 Arduino 펌웨어입니다.
책상 위 USB·블루투스 노브로 씁니다. PC 음량, 마우스 휠 스크롤, 미디어 키, 타이머, 손장난 모드,
PC 화면의 원형 단축키 메뉴가 있고, 유휴 상태에서는 LCD 백라이트가 자동으로 꺼집니다.

> **한눈에:** 릴리스 바이너리는 USB·블루투스만 씁니다 — Wi-Fi 꺼짐, 클라우드 없음, OTA 없음. Home Assistant 사용자는
> 선택 기능인 Wi-Fi **HTTP 모드**를 켜고 빌드하면 노브 돌림·탭을 HA webhook 같은 URL 로 보낼 수 있습니다 ([선택: Wi-Fi](#선택-wi-fi-http-모드-지금-곡)).

<img src="docs/cat_face.png" width="240" alt="대기 화면 고양이">

### 데모

**Scroll** — 노브를 마우스 휠로 (웹툰 보기).

https://github.com/user-attachments/assets/4de1b80b-8c61-4770-8f6b-e713768c6225

**Radial** — PC agent 와 함께, 노브를 돌려 원형 메뉴에서 단축키를 고름 (Excel).

https://github.com/user-attachments/assets/e5d74abe-3f38-4837-a944-2560f5d6ea93

**쓰기만 하려면** **[INSTALL.ko.md](INSTALL.ko.md)** 를 따라 하세요. [Releases](https://github.com/leeyj/guition-jc3636k718-knob-firmware/releases/latest) 의
미리 빌드한 파일로 백업·설치·업데이트·되돌리기를 복사·붙여넣기만으로 합니다. Arduino IDE 는 필요 없습니다.
아래 빌드·굽기 절은 직접 빌드할 때만 보면 됩니다.

> **Waveshare ESP32-S3-Knob-Touch-LCD-1.8 용이 아닙니다.** 두 노브는 겉모습이 비슷하지만 다른 보드입니다.
> 핀이 다르고, Waveshare 쪽에는 두 번째 칩(ESP32-U4WDH)이 있습니다. Waveshare 예제·회로도대로 구우면 JC3636K718 에서는
> 화면이 까맣습니다. 이 저장소는 1.1.0 까지 `waveshare-knob-s3-firmware` 였습니다 — 제 보드를 Waveshare 판으로 잘못 알았습니다.
>
> 아래 핀 표는 실기기에서 확인한 값이고, Guition 판매자 회로도와 같습니다. [내 보드 확인](#내-보드-확인)부터 해 보세요.

## 핀 (실기기 확인)

| 신호 | Waveshare 노브 (다른 보드) | **Guition JC3636K718** |
|---|---|---|
| LCD QSPI CLK | 13 | **11** |
| LCD D0 / D1 / D2 / D3 | 15 / 16 / 17 / 18 | **13 / 14 / 15 / 16** |
| LCD CS | 14 | **12** |
| LCD RST | 21 | **17** |
| 백라이트 (PWM) | 47 | **21** |
| I2C SDA / SCL | 11 / 12 | **9 / 10** |
| 터치 INT / RST (CST816, 0x15) | 9 / 10 | **7 / 8** |
| 노브 | 인코더 A/B 8 / 7 | **GPIO 1 = 시계, GPIO 2 = 반시계** (아래 참고) |
| 하단 LED 링 | — | **GPIO 0, WS2812 12개, GRB 순서** |
| 진동 | DRV2605, 예제는 ERM·라이브러리 1 | **DRV2605L (0x5A), LRA 모드, 라이브러리 6** |
| 배터리 전압 | — | **GPIO 6** (ADC, VCC_OUT ÷ 2) |

시간을 많이 쓴 하드웨어 사실:

- **칩은 하나:** ESP32-S3R8 (PSRAM 8MB) + 플래시 16MB. USB-C 는 S3 내장 USB 에 바로 이어집니다. 두 번째 MCU 없음.
- **LCD** 는 QSPI 로 붙은 ST77916 입니다. Espressif `esp_lcd_sh8601` QSPI 드라이버에 ST77916 초기화 표를 넣어 씁니다.
  그리는 영역은 짝수에서 시작해 홀수에서 끝나야 합니다 (rounder 콜백).
- **노브는 사분 위상 인코더가 아닙니다.** 방향별 스위치 두 개라서, 한 칸마다 *한쪽* 핀에만 Low 펄스가 한 번 옵니다
  (천천히 한 칸 45~255ms, 살짝 스치면 12~33ms — 첫 칸에서는 이런 짧은 펄스를 버립니다). 한 바퀴 31칸, 누르기 버튼 없음.
- **GPIO 0 (LED 링)은 부트 스트래핑 핀**이고, 하판의 BOOT 버튼과도 이어져 있습니다 — USB-C 포트
  옆 작은 구멍 안에 있습니다 (핀으로 누른 채 전원을 켜면 다운로드 모드, 흔히 "리셋"이라 부름). 깊은 잠 동안 펌웨어가 GPIO 0 을 High 로 잡아 둡니다.
- **리셋 버튼 없음:** 옆면의 전원 슬라이드 스위치(PWR)가 리셋입니다.
- **진동은 LRA 모드·라이브러리 6 이 훨씬 낫습니다** (한 칸 = 효과 7 "Soft Bump").
- **보드가 VBUS 를 감지하지 않습니다:** USB 선을 뽑아도 버스 SUSPEND 만 오고 스택은 계속 "mounted" 라고 합니다.
  SUSPEND 를 '뽑힘' 으로 다룹니다. 배터리 ADC 는 USB 꽂힘 ≈4.4V (충전 IC 출력), 뺀 직후 ≈4.1V.
- 패널 초기화 전에 USB CDC 포트를 잠깐 (최대 4초) 기다립니다. 이 기다림이 없던 빌드는 화면이 안 나왔습니다.
- 블루투스는 내부 RAM 을 많이 씁니다: BLE 스택을 부팅 때 화면보다 먼저 켜고, LVGL 풀은 PSRAM 에 두고
  (`lvgl_config/lv_conf.h`), `bleInUse()` 를 덮어씁니다 (ESP32 core 3.3.x 는 안 그러면 부팅 때 BLE 메모리를 반납).

## 내 보드 확인

구운 뒤 시리얼 포트(115200, **DTR·RTS 켬**)를 열고 이 줄을 찾으세요:

```
[i2c] DRV2605 ok, CST816 ok
```

둘 다 `MISSING` 이면 I2C 가 SDA 9 / SCL 10 이 아닙니다 → 다른 판이거나 다른 노브(예: Waveshare 판)입니다. 그 보드의 핀을 쓰세요.

## 기능

<p>
<img src="docs/screens/mode-list.png" width="170" alt="모드 목록">
<img src="docs/screens/pc-volume.png" width="170" alt="PC volume">
<img src="docs/screens/scroll.png" width="170" alt="Scroll">
<img src="docs/screens/media.png" width="170" alt="Media">
</p>
<p>
<img src="docs/screens/timer.png" width="170" alt="Timer">
<img src="docs/screens/toy.png" width="170" alt="Toy">
<img src="docs/screens/bt.png" width="170" alt="블루투스 칸">
<img src="docs/screens/agent-menu.png" width="170" alt="PC agent 원형 메뉴">
</p>

<sub>시리얼 명령 `s` (`tools/screenshot.py`) 로 기기에서 뜬 화면입니다. 마지막 그림은 PC 에 뜨는 PC agent 메뉴입니다.</sub>

| 모드 | 돌리기 | 탭 | 그 밖 |
|---|---|---|---|
| **Volume** | 음량 올림·내림 (한 칸 = 키 한 번) | 재생/멈춤 | 두 번 탭 = PC / 3.5mm 출력 전환 (USB + Agent); 스피커 아이콘 = 음소거 |
| **Scroll** | 마우스 휠, 고해상도 + 가속 | 세로 ↔ 가로 (더블탭 → Radial) | 아래 버튼 = `accel` / `fine` (PC agent 가 안 켜져 있으면 + 방향 버튼). 왼쪽으로 쓸기 → **Media** 페이지 |
| *Media* (Scroll 2쪽) | 다음·이전 곡 (한 칸 = 한 곡) | 재생/멈춤 | 오른쪽으로 쓸기 → Scroll 로 |
| **Timer** | 분 맞추기 (0~60) | 시작 / 멈춤 | LED 링 = 남은 시간, 끝나면 진동 |
| **Toy** | 딸깍 소리 (방향마다 두 가지) | 멈춤 | 휙 돌리고 손 떼면 = 팽이. 아무것도 안 보냄 |
| **BT** | 블루투스 칸 3개 보기 | 연결 / 묶기 | 휴지통 = 지우기 |
| **Radial** | [PC agent](pc_agent/README.ko.md) 로 사건 | 사건 (더블탭 → Scroll) | 가로 쓸기 = 단축키 세트 바꾸기. USB·블루투스 |

- 화면 길게 누르기 → 모드 목록 (돌리거나 쓸어서 고르고, 아무 데나 탭하면 확정). 마지막 모드를 기억합니다.
- **더블탭**으로 **Scroll** ↔ **Radial** 을 바로 오갑니다 (목록 어디에 있든). 그래서 Scroll 의 한 번 탭(축 바꿈)은
  0.4초 늦게 바뀌고, Radial 의 첫 탭은 그대로 바로 agent 로 갑니다. 시간은 `knob/modes.h` 의 `DOUBLE_TAP_MS`.
- 위/아래로 쓸면 표시 모드 순서대로 다음/이전 모드로 순환합니다 (양 끝 연결, 기본 원판 회전 360ms; PC agent 다이얼 설정에서 세로 슬라이드/끄기도 선택 가능). Scroll은 첫 페이지로 진입하며 가로 쓸기는 유지합니다. Radial을 벗어나면 PC 메뉴를 닫습니다.
- **내 목록·내 방향 (1.3.0):** 모드 순서·숨김, Scroll 방향 (세로·가로 따로), Scroll 색 두 개를 다이얼에 저장합니다.
  어느 쪽이 자연스러운지는 사람마다 다릅니다 — 맥의 '자연스러운 스크롤' 논쟁과 같은 이야기입니다. PC agent 설정 화면의
  **다이얼** 버튼에서 바꾸고, agent 없이 쓰면 Scroll 화면의 화살표 버튼으로 바꿉니다 (화살표 = 시계 방향이 가는 쪽,
  탭 = 지금 축 뒤집기). agent 가 켜져 있는 동안은 이 버튼이 숨고 설정 화면에서만 바꿉니다. BT 는 숨길 수 없습니다
  (다시 묶을 길이 없어짐). Radial 이나 Scroll 을 숨기면 더블탭은 꺼지고, Scroll 탭은 기다림 없이 바로 바뀝니다.
- 손가락이 닿는 순간 가벼운 진동. 음량·스크롤 페이지에서는 돌린 뒤 1초 안의 탭을 버립니다 (스크롤하다 축이 바뀌지 않게).
- 하단 LED 링은 평소 모드 색으로 어둡게, 돌릴 때 밝아집니다.
- 60초 동안 유효한 입출력이 없으면 고양이 대기화면을 표시하고, 총 300초가 지나면 LCD 백라이트를 끕니다. 첫 터치·회전은 화면만 깨웁니다. 실제 오디오 출력, PC 볼륨/출력 변경, 자동 모드 변경은 활동으로 처리하며 반복 하트비트와 무음 PCM은 제외합니다.
- 화면 아래: 배터리 기호 (충전 중, 또는 5칸 — 1칸 이하면 빨강). 버전·배터리 전압 (USB 면 `USB`) 은 모드 목록 아래에 있습니다.
  마지막 배터리 사용 시간 (`bat 5h12m`) 은 부팅 로그에 있습니다.
- **배터리일 때** (PC가 USB를 안 잡을 때): 30초 후 밝기 감소, 60초 후 고양이 화면, 5분 후 백라이트 꺼짐 및 깊은 잠. 노브나 터치로 깨울 수 있습니다. 타이머 실행·알림 및 페어링 중에는 화면을 유지합니다.
- 칸 크기·가속·진동 효과·색·시간 값은 \`knob/modes.h\`, 노브 디바운스·백라이트·USB 전압 기준은 \`knob/knob.ino\` 상단에 있습니다.

### 블루투스 (BLE HID)

USB 가 안 꽂혀 있으면 PC volume·Scroll·Media·Radial 은 고른 칸의 기기로 블루투스로 갑니다
(`Main PC`, `Laptop`, `Etc` — 이름은 `knob/modes.h` 에서 바꿈).

1. **BT** 모드 → 빈 칸으로 돌림 → 탭. 60초 묶기 창이 열립니다.
2. PC·휴대폰에서 블루투스 기기 **Desk Knob** 을 추가합니다.
3. 다이얼에 6자리 숫자가 뜹니다. 상대 기기 숫자와 같으면 **탭** (돌리기 = 아니오).

묶인 칸을 탭하면 그 칸으로 씁니다. 그 기기만 받습니다. USB 가 꽂혀 있으면 USB 로 보냅니다.
상대 기기 블루투스 목록의 배터리 % 는 전압으로 어림한 값입니다 (보드에 잔량 칩 없음).
확인한 곳: Windows 11. 다른 기기는 이슈로 알려 주세요.

> **1.2.0~1.2.3 에서 올리고 Radial 을 블루투스로 쓰려면?** 1.2.4 는 블루투스 HID 서술자에 보고서를 하나 더하는데,
> Windows 는 묶을 때 받은 옛 서술자를 기억합니다. Windows 블루투스 설정에서 **Desk Knob** 을 제거하고,
> 다이얼에서 그 칸을 지운 뒤 (BT 모드 → 휴지통) 다시 묶으세요. 음량·Scroll·Media 는 이렇게 안 해도 그대로 됩니다.

### Radial + PC agent (Windows)

[`pc_agent/`](pc_agent/README.ko.md) 가 PC 화면에 원형 단축키 메뉴를 그립니다 (선택 기능; 지금은 실행·빌드에 Python 이 필요하고 미리 빌드한 exe 는 없습니다). **Radial** 모드에서 다이얼은
돌림·탭·쓸기 사건(벤더 HID 보고서)만 보내고, 무슨 키를 보낼지는 agent 의 `config.json` 이 정합니다.
칸을 **조절 칸** (예: 확대/축소) 으로 만들 수도 있습니다: 탭한 뒤 다이얼 한 칸마다 시계·반시계 키를 보내고, 탭·쓸기·가만히
두면 끝납니다. a12까지는 세로 쓸기로 뒤로/닫기를 실행합니다. a13부터는 세로 쓸기로 모드를 바꾸며 Radial을 벗어나면 PC 메뉴를 닫습니다.
agent 가 꺼져 있으면 이름줄이 회색 (`Radial (no agent)`) 입니다.
설정 화면의 **다이얼** 버튼은 다이얼에 저장된 목록·방향·색을 읽고 씁니다 (펌웨어 1.3.0 이상).

<img src="docs/screens/agent-in-use.png" width="640" alt="PowerPoint 위에 뜬 원형 메뉴: 다이얼을 돌려 고른 도형 정렬 명령을 고름">

칸마다 보낼 키는 agent 설정 화면에서 정합니다 (세트, 아이콘·이름·키, 미리 보기).
agent 와 설정 화면은 영어·한국어로 나옵니다 (Windows 표시 언어를 따름. 다른 언어는 `lang/` 에 JSON 파일을 넣으면 됨 —
[pc_agent/README.ko.md](pc_agent/README.ko.md) 참고).

<img src="docs/screens/agent-settings.png" width="760" alt="설정 화면: 세트, 칸마다 아이콘·이름·키, 미리 보기">

### 안전 선택

Wi-Fi 기본 꺼짐, OTA 없음, 듣는 포트 없음, USB·블루투스 모두 **HID 키보드 없음** (마우스는 휠 값만 보냄).
PC·네트워크에서 온 데이터는 입력이 되지 않습니다. 새 블루투스 기기는 다이얼에서 연 창 안에서, 다이얼 화면 확인을 거쳐야만 묶입니다.

PC 가 바꿀 수 *있는* 것 (1.3.0): 정해진 꼴의 설정 보고서 하나로 모드 순서·숨김·Scroll 방향·Scroll 색만 바꿉니다.
다이얼이 칸마다 검사하고, 틀린 게 있으면 아무것도 바꾸지 않습니다. 연결된 PC 의 어떤 프로그램이든 보낼 수 있지만
(관리자 권한 필요 없음) 키·동작은 바꿀 수 없고 BT 는 숨길 수 없습니다.

### 선택: Wi-Fi (HTTP 모드, 지금 곡)

기본은 꺼져 있습니다. 선택 기능 두 가지가 있고, 둘 다 **나가는 연결만** 합니다 (다이얼에서 듣는 포트 없음, OTA 없음):

- **HTTP 모드** (예: Home Assistant): 목록 끝에 **HTTP** 모드가 생깁니다. 돌리면 `POST HTTP_URL` 로
  `{"event":"turn","delta":-3}`, 탭하면 `{"event":"tap"}` 을 보내고, 응답의 `"value": 42` 를 화면에 띄웁니다.
- **지금 곡**: 곡이 나오는 동안 대기 화면이 고양이 대신 앨범 커버·곡명·가수가 됩니다 (마지막으로 만진 뒤 4초).
  터치는 화면만 내리고, 돌리면 내리면서 바로 동작합니다. 다이얼은 음악 서비스를 모릅니다:
  Wi-Fi 문서의 형식을 말하는 **작은 서버를 직접 돌려야** 합니다 (예시 서버는 없음).

켜려면:

1. `knob/secrets.example.h` 를 `knob/secrets.h` 로 복사하고 Wi-Fi 와 `HTTP_URL` (HTTP 모드), `NP_BASE_URL` (지금 곡) 중 쓸 것을 채웁니다.
   **`secrets.h` 는 git 이 무시합니다 — 절대 커밋하지 마세요.**
2. `knob/knob.ino` 에서 `#define KNOB_WIFI 1` (지금 곡은 `#define KNOB_NOW_PLAYING 1` 도) 로 바꾸고 빌드합니다.

**설정, 통신 형식, 시간 값, 보안 주의, 문제 찾기: [docs/wifi.ko.md](docs/wifi.ko.md).** 짧게: 받은 것은 화면만 바꾸고
USB·블루투스 입력이 되지 않습니다. 집 망 안에서 `http://` 와 IP 주소로 쓰세요. Wi-Fi 비밀번호·URL·키는 바이너리 안에
들어갑니다 — 내 `secrets.h` 로 빌드한 바이너리를 남에게 주지 마세요.

나중을 위해 예약 (아직 처리 안 함): 벤더 HID 출력 보고서 byte0 **4** (곡 글자) 와 **5** (커버 조각) — 지금 곡의 PC agent 출처용.

### 시리얼 명령

시리얼 포트(115200)를 열고 글자 하나를 보냅니다:

| 키 | |
|---|---|
| `l` / `L` | RAM 로그 출력 (마지막 32KB / 1MB 전부). 배터리로 쓰는 동안의 줄도 남음 — 다음 깊은 잠 전에 USB 를 다시 꽂고 `l` |
| `z` | 바로 깊은 잠 |
| `m` | 메모리·블루투스 상태 |
| `u` | USB 가 빠진 척 (로그를 보면서 블루투스 경로 시험) |
| `b` / `h` | BLE 바로 켜기 / BLE 보고서 손잡이 보기 |
| `k` | 블루투스 묶음 저장소: 묶인 기기(+ 칸)와 기기별 구독(CCCD) 기록 수 |
| `o` | 설정: 모드 순서, Scroll 방향과 색 |
| `s` | 화면 캡처: `python tools/screenshot.py --port COMx -o shot.png` 가 지금 화면을 PNG 로 저장 (`pip install pyserial pillow` 필요) |
| `v` | 배터리 방전 기록 CSV (배터리일 때 30분마다 한 점, 최근 3일) — 배터리 % 곡선을 맞추는 데 씀 |

버그를 알려 주실 때 `l` 출력을 붙여 주세요 (화면이 이상하면 캡처도).

## 준비물

| | 무엇 | 메모 |
|---|---|---|
| 1 | **USB-C 데이터 케이블** | 충전 전용 케이블은 COM 포트가 안 보입니다. USB 드라이버는 필요 없습니다 (ESP32-S3 내장 USB) |
| 2 | **Arduino IDE 2.x** ([내려받기](https://www.arduino.cc/en/software)) 또는 `arduino-cli` | arduino-cli 1.5.1 로 확인 |
| 3 | **Espressif ESP32 보드 패키지 3.3.x** | IDE: *보드 매니저* → `esp32` 검색 → *esp32 by Espressif Systems* 설치. 3.3.10 으로 확인 |
| 4 | **LVGL 9.2.2** | IDE: *라이브러리 매니저* → `lvgl` 검색 → **9.2.2** 설치 (8.x 도, 9.3 이상도 아님) |
| 5 | 이 저장소의 **`lvgl_config/lv_conf.h`** | `lvgl` 라이브러리 폴더 **옆에** 복사: `문서/Arduino/libraries/lv_conf.h`. 1.2.0 부터 LVGL 풀을 PSRAM 에 둡니다 — 1.1.0 것을 쓰고 있었다면 다시 복사 |
| 6 | **esptool** | ESP32 패키지에 이미 들어 있습니다: `%LOCALAPPDATA%\Arduino15\packages\esp32\tools\esptool_py\<버전>\esptool.exe` (Windows). 또는 `pip install esptool`. 옛 버전은 이름이 `esptool.py` 이고 명령에 `_` 를 씁니다 (`read_flash`, `write_flash`) |
| 7 | Windows PowerShell | `tools/flash.ps1` 쓸 때만. macOS/Linux 는 아래 esptool 명령으로 |
| 8 | *(선택)* Python 3 + Pillow (+ Chrome / pyserial) | 고양이를 다시 그릴 때 (`tools/face/make_face.py`, Chrome) 또는 화면 캡처 (`tools/screenshot.py`, pyserial) |
| 9 | *(선택)* Windows + Python 3.12 | [PC agent](pc_agent/README.ko.md) (Radial 모드) 쓸 때만 |

## 빌드

1. IDE 에서 `knob/knob.ino` 를 열고 보드 **ESP32S3 Dev Module**, 설정은:
   USB CDC On Boot = **Enabled**, USB Mode = **USB-OTG (TinyUSB)**, Flash Size = **16MB**,
   Partition Scheme = **Custom**, PSRAM = **OPI PSRAM**. (USB Mode 가 Hardware CDC 면 빌드가 오류로 멈춥니다.)
2. **아래 USB 오디오 패치 적용 스크립트로 빌드하세요.** Arduino IDE 기본 바이너리 내보내기는 IAD 패치가 누락되어 Windows에서 Code 10 오류가 발생할 수 있습니다:

```
powershell -NoProfile -ExecutionPolicy Bypass -File tools\build-knob.ps1
```

**USB 오디오 주의:** Arduino 기본 USB 라이브러리를 사용하면 Windows에서 오디오 인터페이스가 분리되어 Code 10 오류가 발생할 수 있습니다. 위 빌드 스크립트는 ESP32 3.3.10에 맞는 UAC1 IAD 패치를 적용하고 해당 라이브러리를 명시적으로 사용합니다. 빌드 파일: `knob/build/patched/knob.ino.bin`.

`knob/partitions.csv` 는 저절로 쓰입니다 (6MB 앱 하나, OTA 없음). 결과: `knob/build/patched/knob.ino.bin`,
`knob.ino.bootloader.bin`, `knob.ino.partitions.bin` (IDE 의 *내보내기* 는 한 폴더 더 안쪽
`knob/build/esp32.esp32.esp32s3/` 에 둡니다 — 아래 명령에서 그 경로를 쓰거나, 스크립트에 `-Bin` 으로).

## 굽기

릴리즈의 미리 빌드한 파일을 쓴다면 이 절 대신 [INSTALL.ko.md](INSTALL.ko.md) 를 따라 하세요. 이 절은 직접 빌드한 경우입니다.

IDE 의 *업로드* 버튼·`arduino-cli upload` 는 이 USB 설정에서 **안 됩니다**. esptool (또는 스크립트) 을 쓰세요.

**1. 다운로드 모드.** 기본 펌웨어는 HID 로만 보이고 COM 포트가 없어서 처음에는 버튼이 필요합니다: 전원 스위치를
**끄고**, **USB-C 포트 옆 작은 구멍 안 버튼**([사진](INSTALL.ko.md#3-다이얼을-다운로드-모드로-켜기))을 핀으로 누른 채 전원을 **켜고**, 손을 뗍니다. COM 포트(USB JTAG/serial, `303A:1001`)가 생깁니다. 확인:

```
esptool --port COMx chip-id
```

`ESP32-S3` 가 나와야 합니다.
배터리가 있어서 USB 를 뽑아도 다운로드 모드에 **그대로** 남습니다 — 나오려면 전원을 껐다 켜세요.

**2. 기본 펌웨어 백업 — 꼭 하세요.** 판매자 자료 묶음에 펌웨어 파일이 있을 수 있지만, 보드에 들어 있던 것과 같은지는
확인하지 않았습니다. 내 보드의 백업이 확실한 되돌리기 길입니다:

```
esptool --port COMx read-flash 0 0x1000000 stock_16MB.bin
esptool --port COMx verify-flash 0 stock_16MB.bin
```

읽다가 `Packet content transfer stopped` / `The chip stopped responding` 으로 멈추면 `--port COMx` 뒤에 `--no-stub` 을
넣으세요 (느림, 약 20분).

**3. 기본 펌웨어 위에 처음 굽기** — 기본 펌웨어의 파티션 표가 달라서 파일 세 개를 다 씁니다:

```
esptool --port COMx write-flash 0x0 knob/build/knob.ino.bootloader.bin 0x8000 knob/build/knob.ino.partitions.bin 0x10000 knob/build/knob.ino.bin
```

그다음 전원을 껐다 켜세요. (Windows 에서는 `tools\flash.ps1 -RomPort COMx -First` 가 같은 일을 합니다.)

1.2.1 에서 시험함: 기본 이미지를 플래시 전체에 다시 쓴 뒤 이 단계 → 정상 부팅. 릴리즈의 `knob-<버전>-full.bin` 은
이 세 파일을 `0x0` 용 이미지 하나로 합친 것입니다.

**4. 그다음부터 — 버튼 없이.** 스크립트가 돌고 있는 펌웨어에 1200 baud "터치" 를 보내면 다운로드 모드로 재부팅되고,
앱만 씁니다:

```
powershell -File tools\flash.ps1 -Mac aa:bb:cc:dd:ee:ff
```

`-Mac` (`esptool --port COMx read-mac` 으로 얻음) 은 ESP32 보드가 여러 개 꽂혀 있을 때 맞는 보드에 쓰게 해 줍니다
(모두 같은 USB ID 를 씀). 스크립트 없이: 다운로드 모드에서 `esptool --port COMx write-flash 0x10000 knob/build/knob.ino.bin`.
설정 (모드·블루투스 묶음) 은 NVS 에 있어 업데이트해도 남습니다.

**기본 펌웨어로 되돌리기:** 다운로드 모드에서 `esptool --port COMx write-flash 0 stock_16MB.bin`.

## 고양이

`tools/face/cat.html` 이 그림(SVG)입니다. `python tools/face/make_face.py` 가 헤드리스 Chrome 으로 그려
`knob/face_cat.c` (360×360 RGB565) 를 만듭니다. 눈은 깜빡여야 해서 펌웨어가 직접 그립니다 (`knob.ino` 의 `cat_eye`).
자기 고양이로 바꿔 보세요.

## 고치려는 분께

펌웨어를 고치려면 (직접이든 AI 도구로든) 여기부터 보세요:

- [docs/code-map.md](docs/code-map.md) (영어) — `knob.ino` 지도, 지킬 안전 규칙, NVS 키, 벤더 HID 규격,
  모드 추가 체크리스트 전체, 이미 밟은 함정
- [docs/hardware.ko.md](docs/hardware.ko.md) — 안 쓰는 부품(오디오·마이크·microSD)까지 전체 핀, 메모리 예산
- [docs/release-build.md](docs/release-build.md) (영어) — 나눌 .bin 에 내 사용자 이름·Wi-Fi 비밀번호가 안 들어가게 빌드하기

## 바뀐 것

자세한 이력과 업데이트 주의: [CHANGELOG.md](CHANGELOG.md) (영어 + 한국어 요약).

- **PC agent 0.7.0** (2026-12-05, 펌웨어 그대로) — 다른 앱으로 가면 **다이얼로 연 메뉴가 닫힘** (Windows 팝업 메뉴처럼),
  크롬 탭 전환을 놓치던 것 고침, 고른 칸 = 밝힌 부채꼴 + 두꺼운 호, **색은 고를 수 있음** (`sel_arc_color`·`sel_fill_color`),
  `build_exe.bat` 이 다시 빌드할 때 `config.json` 을 지우던 것 고침.
- **1.4.1** — **묶기 고침**: 계속 다시 붙는 다른 묶인 컴퓨터가 페어링 창 동안 다이얼을 붙잡아 새 기기 목록에 안 뜨던
  것을 고침. 이제 다른 기기는 매번 끊깁니다. app.bin 으로 업데이트, 다시 묶기 필요 없음.
- **1.4.0** — **곡 표시 (선택)**: 켜고 빌드하면 대기 화면에 직접 만든 서버에서 Wi-Fi 로 받은 앨범 커버·제목·가수가
  나옵니다 ([docs/wifi.ko.md](docs/wifi.ko.md)). Release bin 은 꺼져 있어 1.3.2 와 똑같이 동작합니다. app.bin 으로 업데이트, 다시 묶기 필요 없음.
- **1.3.2** — **한 칸 = 한 칸**: 한 칸을 다 못 넘기고 반발로 돌아오면 스위치가 두 번 닫혀 두 칸 가던 것 (쇼츠 두 개
  넘어감, 엑셀에서 튕김) — 그 두 번째 펄스를 버립니다. app.bin 으로 업데이트, 다시 묶기 필요 없음.
- **1.3.0 + PC agent 0.6.0** — **내 모드 목록과 Scroll 방향**: 모드 순서 바꾸기·숨기기, Scroll 뒤집기 (세로·가로 따로),
  Scroll 색 두 개. 다이얼에 저장되고, agent 설정 화면 (**다이얼** 버튼) 이나 agent 없이 Scroll 화면의 방향 버튼으로 바꿉니다.
  다시 묶기 필요 없음, 설정 그대로. 옛 agent 도 1.3.0 에서 그대로 되고, agent 0.6.0 + 옛 펌웨어면 다이얼 창만 잠깁니다.
- **1.2.11** — Radial → Scroll 더블탭에서 두 번째 탭을 놓치던 것 고침: Radial 탭은 LED 링만 반짝이고 (화면 링
  반짝임이 두 번째 탭 때 다시 그리고 있었음), 터치를 30ms 대신 10ms 마다 읽어 아주 짧거나 빠른 탭도 잡힘.
  **버그 수정:** 노브 한 칸이 두 칸으로 세어질 수 있었음 (모드 목록에서 PC volume → 한 칸 → Timer), 모드 목록은
  한 번에 한 칸씩. 다시 묶기 필요 없음, 설정 그대로.
- **PC agent 0.5.0** (2026-12-03, 펌웨어 그대로) — **세트가 앱을 따라감**: 세트에 `"apps": ["POWERPNT.EXE"]` 를 적으면
  PowerPoint 를 클릭할 때 그 세트로, `"*"` = 나머지 앱용 공통 세트. 트레이 툴팁에 **다이얼 배터리 %** (블루투스)와
  15% 알림. 소스를 작은 파일로 나눔 — 그 밖의 동작은 그대로.
- **PC agent 0.4.0** (2026-12-02, 펌웨어 그대로) — ``Alt+` `` = 메뉴 **고정** (화면에 남음, 끌어서 옮김, 다이얼 위로 쓸기로 풂).
  숫자 키패드 키 (`numplus`, `num0`…) 와 마우스 휠 키 (`ctrl+wheelup`, `wheelright`…). 조절 칸이 0.3초쯤 늦게 가던 것 고침.
  **바뀐 동작:** 키보드만 쓰는 길 (단축키 → 휠 → 단축키로 실행) 은 없어짐.
- **1.2.10** — **버그 수정:** 두 번째·세 번째 기기를 묶으면 처음 묶은 기기의 묶음이 조용히 지워질 수 있었음
  (묶음 저장소가 차면 BLE 라이브러리가 가장 오래된 기기를 지움). 이제 칸에 있는 기기는 지우지 않음.
  시리얼 명령 `k` 로 저장소 확인. 블루투스로 기기 둘 이상 쓰면 업데이트 권장.
- **1.2.9** — 더블탭 = Scroll ↔ Radial. Radial 에서 세로 쓸기를 agent 로 보냄 (아래 = 뒤로, 위 = 닫기).
  다시 묶을 필요 없음 (블루투스 서술자는 1.2.4 와 같음). 모드 목록 순서는 그대로.
  PC agent 0.3.0: 조절 칸 (`cw` / `ccw` / `close_s`), 세로 쓸기.
- **1.2.4** — Radial 블루투스 지원 (USB 와 같은 63바이트 벤더 보고서; **한 번 다시 묶어야 함**, 위 블루투스 절 참고).
  화면 아래 배터리 기호 (5칸), 버전·전압은 모드 목록 아래로, 배터리 % 를 직선 대신 전압 곡선으로, 방전 기록 (`v`).
  PC agent 0.2.0: 영어·한국어 화면, 언어 파일, 블루투스.
- **1.2.1** — 시리얼 명령 `s` + `tools/screenshot.py` (USB 로 화면 캡처), README 에 화면 그림.
- **1.2.0** — 저장소 이름 바꿈 (Waveshare 노브가 아니라 Guition JC3636K718). 블루투스 LE HID (칸 3개),
  Toy·BT·Radial 모드, PC agent 0.1.0 (`pc_agent/`), Scroll → Media 페이지 (쓸기), accel / fine 버튼,
  닿는 순간 진동, 돌린 직후 탭 무시, 모드 목록은 어디를 탭해도 강조된 항목 확정, 배터리 전압, RAM 로그 (`l`).
  NVS 에 모드 종류를 저장 (1.1.0 설정 그대로 이어짐).
- **1.1.0** — 선택 Wi-Fi + HTTP 모드.
- **1.0.0** — 첫 공개.

## 만든 이야기 (블로그)

핀 찾기, USB 보안, 손맛, PC agent 등 이 펌웨어를 만든 과정은 블로그 연재로 적고 있습니다:
[blog.carls-dev.org](https://blog.carls-dev.org/#knob)

## 라이선스

MIT — `LICENSE` 참고. 함께 들어 있는 몇 파일은 원래 라이선스를 따릅니다 (Espressif 드라이버: Apache-2.0, 글꼴: OFL 1.1,
Waveshare 예제에서 가져온 ST77916 초기화 표) — `THIRD_PARTY_NOTICES.md` 참고.

Guition·Waveshare 와 관계없습니다. 하드웨어 판이 다를 수 있으니 직접 판단해서 쓰세요.
