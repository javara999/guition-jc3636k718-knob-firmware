# 따라하기: 다이얼에 펌웨어 설치하기 (Windows)

[English](INSTALL.md) · [README](README.ko.md)

명령어를 몰라도 됩니다. 아래 순서대로 **복사 → 붙여넣기 → 결과 확인**만 하면 됩니다.
각 단계 끝의 ✅ 와 같은 글자가 보이면 다음 단계로 넘어가세요. 다르면 [문제가 생기면](#문제가-생기면) 을 보세요.

- 대상 기기: **Guition JC3636K718** (1.8인치 원형 화면 다이얼). Waveshare 노브와 비슷하게 생겼지만 다른 기기입니다.
- 걸리는 시간: 30분~1시간 (백업이 대부분).
- 이 안내는 Windows 10/11 기준입니다.

## 0. 준비물

- [ ] **USB-C 데이터 케이블** — 충전 전용 케이블은 안 됩니다. 휴대폰과 PC 사이에 파일이 오가는 케이블이면 됩니다.
- [ ] **핀** — 휴대폰 유심 핀이나 편 클립.
- [ ] **PC 의 빈 공간 20MB 정도** (백업 파일이 16MB).

## 1. 작업 폴더 만들고 파일 모으기

1. 파일 탐색기에서 **C 드라이브**를 열고 새 폴더를 만들어 이름을 **`knob`** 으로 합니다 → `C:\knob`
2. **펌웨어 받기**: [최신 릴리즈 페이지](https://github.com/leeyj/guition-jc3636k718-knob-firmware/releases/latest) 아래쪽 *Assets* 에서
   두 파일을 받아 `C:\knob` 에 넣습니다.
   - `knob-1.4.1-full.bin` (처음 설치용)
   - `knob-1.4.1-app.bin` (나중 업데이트용)
3. **굽는 도구(esptool) 받기**: [esptool 릴리즈 페이지](https://github.com/espressif/esptool/releases/latest) 의 *Assets* 에서
   **`esptool-v5.…-windows-amd64.zip`** 을 받습니다 (이름에 `windows-amd64` 가 들어간 것).
   - zip 을 열면 `esptool-windows-amd64` 폴더가 있습니다. 그 안의 **`esptool.exe` 하나만** `C:\knob` 로 복사합니다.

✅ `C:\knob` 폴더에 이렇게 3개가 있으면 됩니다:

```
esptool.exe
knob-1.4.1-app.bin
knob-1.4.1-full.bin
```

> 파일 이름 끝(`.bin`, `.exe`)이 안 보이면: 탐색기 위쪽 *보기 → 표시 → 파일 확장명* 을 켜세요.

## 2. PowerShell 창 열기 (명령을 붙여 넣을 곳)

1. 탐색기에서 `C:\knob` 폴더를 연 상태로, 위쪽 **주소 표시줄**(`C:\knob` 이 적힌 곳)을 클릭합니다.
2. 그 자리에 `powershell` 이라고 쓰고 **Enter**.
3. 검은(또는 파란) 창이 열리고 마지막 줄이 이렇게 보입니다:

```
PS C:\knob>
```

✅ `PS C:\knob>` 이 보이면 됩니다. 이 창은 끝날 때까지 **닫지 마세요**.

> **붙여 넣는 법:** 아래 회색 상자의 명령을 복사한 뒤 PowerShell 창에서 **마우스 오른쪽 버튼**을 누르면 붙여 넣어집니다. 그다음 **Enter**.
> 명령은 **한 번에 한 상자씩** 붙여 넣으세요.

## 3. 다이얼을 '다운로드 모드'로 켜기

다운로드 모드 = 펌웨어를 읽고 쓸 수 있는 상태입니다. 화면은 꺼져 있거나 그대로 멈춰 있어도 정상입니다.

1. 다이얼을 USB-C 케이블로 PC 에 꽂습니다.
2. 옆면의 **전원 스위치(PWR)를 끕니다.**
3. **USB-C 포트 바로 왼쪽의 작은 구멍**에 핀을 넣어 안쪽 버튼을 **누른 채로**
4. **전원 스위치를 켭니다.** 그다음 핀을 뗍니다.

<img src="docs/install/buttons.png" width="420" alt="옆면: USB-C 포트 왼쪽의 버튼 구멍(Reset button), 오른쪽의 전원 스위치(PWR)">

> 사진에서 **Reset button** 이라고 표시한 구멍이 그 버튼입니다 (흔히 리셋이라고 부르지만 실제 역할은 다운로드 모드용 BOOT 버튼).
> 사진 출처: [Guition 제품 페이지](https://www.guition.com/ko/esp32-display-module/1-8-inch-knob-display) 사진을 편집 (표시 추가). 색은 실제 기기와 다를 수 있습니다.

이제 몇 번 포트로 잡혔는지 봅니다:

1. 키보드 **Windows 키 + X** → **장치 관리자**.
2. **포트(COM & LPT)** 를 펼칩니다.
3. **`USB 직렬 장치(COM5)`** 처럼 새로 생긴 줄을 찾습니다. 괄호 안 **COM 뒤 숫자**를 기억하세요.
   (영문 Windows 는 `USB Serial Device (COM5)`)

> 어느 줄인지 모르겠으면: 케이블을 뺐다가 다시 꽂아 보세요. 사라졌다가 다시 나타나는 줄이 다이얼입니다.
> **포트(COM & LPT)** 가 아예 없거나 새 줄이 안 생기면 → [문제가 생기면](#문제가-생기면) 1번.

PowerShell 창에 아래를 붙여 넣되, **`COM5` 의 숫자만 장치 관리자에서 본 숫자로 바꿔서** Enter:

```
$port = "COM5"
```

(아무 글자도 안 나오는 게 정상입니다.) 이제 연결을 확인합니다:

```
.\esptool.exe --port $port chip-id
```

✅ 결과에 이런 줄이 보이면 됩니다:

```
Connected to ESP32-S3 on COM5:
Chip type:          ESP32-S3 (QFN56) (revision v0.2)
```

> 아래쪽에 `Warning: ESP32-S3 has no chip ID. Reading MAC address instead.` 가 나와도 정상입니다.
> 처음 실행할 때 백신이나 Windows 가 `esptool.exe` 를 검사하느라 몇 초 걸릴 수 있습니다.

## 4. 원래 펌웨어 백업 (꼭 하세요)

**이 백업이 원래 상태로 돌아갈 수 있는 유일한 방법입니다.** 건너뛰지 마세요.

```
.\esptool.exe --port $port read-flash 0 0x1000000 stock_16MB.bin
```

몇 분 동안 퍼센트가 올라갑니다. **끝날 때까지 케이블을 뽑거나 전원을 끄지 마세요.**

✅ 마지막 부분에 이런 줄이 보이면 됩니다:

```
Read 16777216 bytes from 0x00000000 ...
```

> 중간에 `Packet content transfer stopped` 또는 `The chip stopped responding` 으로 멈추면:
> 3번 단계(다운로드 모드 켜기)의 1~4를 다시 하고, 아래 **느린 방법**을 붙여 넣으세요. 15~20분 걸립니다.
>
> ```
> .\esptool.exe --port $port --no-stub read-flash 0 0x1000000 stock_16MB.bin
> ```

이제 백업이 제대로 됐는지 확인합니다:

```
.\esptool.exe --port $port verify-flash 0 stock_16MB.bin
```

✅ 이 줄이 보여야 합니다:

```
Verification successful (digest matched).
```

> **이 줄이 안 나오면 5번으로 넘어가지 마세요.** 4번 처음부터 다시 하세요.

마지막으로 `C:\knob\stock_16MB.bin` (크기 16,384KB) 을 **USB 메모리나 클라우드에도 복사**해 두세요.

## 5. 새 펌웨어 설치

```
.\esptool.exe --port $port write-flash 0 knob-1.4.1-full.bin
```

10초~1분 걸립니다. 끝날 때까지 케이블을 뽑지 마세요.

✅ 이 줄들이 보이고:

```
Hash of data verified.
Hard resetting via RTS pin...
```

다이얼이 스스로 다시 켜지면서 **PC 볼륨 화면**이 나오면 성공입니다.

<img src="docs/screens/pc-volume.png" width="200" alt="설치 직후 화면: PC 볼륨">

- 화면이 안 바뀌면 전원 스위치를 껐다 켜세요.
- 화면을 **길게 누르면** 모드 목록이 나옵니다. 사용법은 [README](README.ko.md) 를 보세요.
- 장치 관리자의 COM 번호가 바뀌어도 정상입니다 (새 펌웨어가 다른 번호로 잡힘).

PowerShell 창은 이제 닫아도 됩니다. 🎉

## 나중에: 새 버전으로 업데이트

설정(모드, 블루투스 연결)은 그대로 남습니다.

1. 릴리즈 페이지에서 새 **`knob-…-app.bin`** 을 받아 `C:\knob` 에 넣습니다.
2. 2번처럼 `C:\knob` 에서 PowerShell 을 엽니다.
3. 3번처럼 다운로드 모드로 켜고, 장치 관리자에서 숫자를 다시 확인해 `$port = "COM…"` 을 붙여 넣습니다 (숫자가 바뀌었을 수 있음).
4. 아래 명령에서 **파일 이름을 받은 파일 이름으로 바꿔서** 붙여 넣습니다:

```
.\esptool.exe --port $port write-flash 0x10000 knob-1.4.1-app.bin
```

✅ `Hash of data verified.` 가 나오고 다이얼이 다시 켜지면 끝입니다.

> 주의: 업데이트에는 **`-app.bin`** 을, 주소는 **`0x10000`** 을 씁니다. `-full.bin` 을 쓰면 설정이 지워집니다 (고장 나지는 않음).

## 원래 펌웨어로 되돌리기

1. 2번처럼 `C:\knob` 에서 PowerShell 을 엽니다 (`stock_16MB.bin` 이 이 폴더에 있어야 함).
2. 3번처럼 다운로드 모드로 켜고 `$port = "COM…"` 을 붙여 넣습니다.
3. 붙여 넣기:

```
.\esptool.exe --port $port write-flash 0 stock_16MB.bin
```

✅ `Hash of data verified.` 가 나오면 **전원 스위치를 껐다 켭니다.** 원래 화면이 나옵니다.
(원래 펌웨어는 장치 관리자의 포트 목록에 안 보이는 게 정상입니다.)

## 문제가 생기면

| 보이는 것 | 할 일 |
|---|---|
| 1. 장치 관리자에 새 `USB 직렬 장치` 가 안 생김 | 다른 케이블(데이터 케이블)이나 PC 의 다른 USB 포트로. 3번 단계를 처음부터 다시: 전원 끔 → USB-C 옆 구멍 버튼 누른 채 → 전원 켬 |
| 2. `'.\esptool.exe' 용어가 … 인식되지 않습니다` | `esptool.exe` 가 `C:\knob` 에 없거나, PowerShell 을 다른 폴더에서 열었습니다. 창 맨 앞이 `PS C:\knob>` 인지 확인 |
| 3. `could not open port` / `액세스가 거부되었습니다` | `$port` 숫자가 틀렸거나, 다른 프로그램(Arduino IDE, 시리얼 모니터 등)이 포트를 쓰고 있습니다. 그 프로그램을 닫고 숫자를 다시 확인 |
| 4. `Failed to connect` / `No serial data received` | 다운로드 모드가 아닙니다. 3번 단계의 1~4 다시 |
| 5. PowerShell 창을 새로 연 뒤 명령마다 이상한 오류 | 새 창에서는 `$port = "COM…"` 을 다시 붙여 넣어야 합니다 |
| 6. 쓰는 도중 케이블이 빠짐 / 오류로 멈춤 | 당황하지 마세요. 3번처럼 다운로드 모드로 켜고 **같은 명령을 다시** 붙여 넣으면 됩니다 |
| 7. 설치 뒤 화면이 검정 | 전원 스위치를 껐다 켜기. 그래도 안 되면 5번을 다시 |
| 8. 그 밖의 오류 | PowerShell 창의 글자를 전부 복사해서 [이슈](https://github.com/leeyj/guition-jc3636k718-knob-firmware/issues) 로 보내 주세요 |

### (선택) 받은 파일이 맞는지 확인

릴리즈 페이지의 `SHA256SUMS.txt` 를 열고, PowerShell 에서:

```
Get-FileHash knob-1.4.1-full.bin
```

나오는 긴 글자(Hash)가 `SHA256SUMS.txt` 의 같은 파일 줄과 같으면 됩니다 (대문자·소문자 차이는 무시).
