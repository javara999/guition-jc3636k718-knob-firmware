# Changelog

Firmware (`knob/`) and PC agent (`pc_agent/`) versions, newest first. Prebuilt binaries are on the
[Releases](https://github.com/leeyj/guition-jc3636k718-knob-firmware/releases) page for tagged versions.
Each version has a short Korean summary (한국어 요약) at the end.

Firmware numbers skip some values (1.2.2, 1.2.3, 1.2.5–1.2.8): those were development builds on my own knob
and were never published. Their changes are included in the next published version.

---

## 1.4.2a6 — 2026-12-15 (remove cylinder roll)

- Remove Cylinder Roll from the firmware, UI and HID settings choices. The remaining animations are Off, Slide, Disc Rotate, 3D Flip, Radar Sweep and Zoom Tunnel.
- Keep the Zoom Tunnel renderer, timing, 560 ms duration and existing upward/downward zoom directions **unchanged**.
- Automatically migrate persisted animation value 6 (former Cylinder Roll) to value 5 (Zoom Tunnel) during device settings load, saving the normalized value to NVS. All other menu/user settings are preserved.
- Retain the 16 ms composited transition refresh, USB Audio IAD fix, and 3.5 mm audio safety protection.

**한국어:** 실린더 롤만 제거하고 줌 터널의 방향·속도·효과는 변경하지 않았습니다. 실린더 롤을 선택했던 노브는 줌 터널로 자동 전환됩니다.

---

## 1.4.2a5 — 2026-12-15 (zoom tunnel and cylinder roll)

- Remove Iris from the firmware animation choices and agent menu. Its former value 5 becomes Zoom Tunnel; add Cylinder Roll at value 6. Existing Iris selection therefore switches to Zoom Tunnel automatically.
- Zoom Tunnel shrinks the old page into a dark central tunnel and enlarges the next page with a small center crossfade. Reverse swipes zoom through both pages.
- Cylinder Roll scrolls the old and new menu textures around a horizontal-axis barrel, with row-based perspective, edge shading and fixed-point pixel mapping.
- Reuse the existing single PSRAM RGB565 canvas and temporary 16 ms refresh timer; log rendered frame count, average/peak render cost and maximum frame gap.
- Preserve Radar/Rotate/Flip/Slide/Off, USB audio IAD for Windows, and 3.5 mm volume protection. PC agent provides both new choices with firmware version gating.

**한국어:** 아이리스를 삭제하고 줌 터널·실린더 롤을 추가했습니다. 기존 아이리스 설정값(5)은 줌 터널로 전환되며 나머지 설정은 유지됩니다.

---

## 1.4.2a4 — 2026-12-15 (smoother iris)

- Increase iris duration from 380 ms to 520 ms and its temporary refresh interval from 16 ms to 12 ms. Other animations retain their timing.
- Use a linear radius progression instead of ease-in/out so middle frames advance in smaller, even increments.
- Use scanline span composition: RGB565 bulk copies inside the circle and alpha blending only near the narrow circular boundary, replacing whole-frame per-pixel distance tests.
- Record the iris frame count, mean/peak composition cost and maximum frame interval in the circular log. Preserve NVS settings, USB Audio IAD and 3.5 mm volume safety.

**한국어:** 아이리스 전환 중간 프레임을 늘리고 움직임을 균등화했습니다. 화면 전체 검사 대신 원형 경계 부분만 합성해 부하를 줄였습니다.

---

## 1.4.2a3 — 2026-12-15 (radar sweep and iris animations)

- Add radar sweep transition (clockwise for swipe up, counterclockwise for swipe down). Cache an 8-bit angle table in PSRAM for fast per-frame rendering.
- Add iris transition (center-out for swipe up, outside-in for swipe down) using squared-distance arithmetic, with a soft blended edge.
- Reuse the single RGB565 output canvas and the 16 ms refresh loop; retain the previous rotate, flip, slide and off modes and preserve existing NVS mode settings.
- Add both choices to the PC agent's Korean/English menu, with firmware version gating for older devices; update the HID settings serializer/parser and tests.
- Keep the UAC1 USB audio IAD patch and 3.5 mm volume safety guard unchanged.

**한국어:** 레이더 스윕과 아이리스 화면 전환 애니메이션 추가. 제스처 방향을 반영하고 PC 에이전트에서도 선택 가능합니다.

---

## 1.4.2a2 — 2026-12-15 (smooth rotating-disc transition)

- Replace two simultaneous LVGL software-rotated 360x360 PSRAM canvases with one fixed-point RGB565 compositing canvas.
- Shorter overlap means most frames sample only one image; preserve rotating-disc appearance and swipe direction.
- During rotation, raise the LVGL animation/display timer from 33 ms to 16 ms; automatically restore 33 ms afterward.
- Extend rotation time from 360 to 420 ms and log frames, mean composition time and peak composition time once per transition.
- Preserve other animation modes, USB Audio IAD fix and 3.5 mm safe-output behavior.

**한국어:** 원판 회전 중 두 화면을 동시에 변환하는 방식 대신 단일 RGB565 합성 프레임을 사용하고 회전 중에만 갱신 주기를 16ms로 높여 끊김을 줄였습니다.

---

## 1.4.2a1 — 2026-12-14 (GitHub / Gitea integration)

- Merge the GitHub 1.4.1 branch (optional now-playing display, Bluetooth pairing fixes, PC-agent 0.7.0 updates, documentation) with the Gitea development branch (USB Audio Class 1, hardware volume control, 3.5 mm safety cap, radial gesture and animation options, 5-minute display idle timeout).
- Keep the UAC1 IAD patched Arduino build script and audio-route safety pre-check; do not alter the deployed ESP32 firmware until the combined firmware is separately validated.
- Preserve both source histories in a merge commit; all custom features remain opt-in where available.

**한국어 요약:** GitHub 1.4.1 기능과 Gitea의 USB 오디오·제스처·애니메이션·볼륨 안전 기능을 통합. 기존 실기 펌웨어는 별도 검증 전까지 유지합니다.

---

## PC agent — 2026-12-14 (safe 3.5 mm output switching)

- When switching from PC playback to the knob's analog 3.5 mm output, pre-limit the *knob's own* Windows endpoint to no more than 25%, or the current source volume if it is lower.
- Preserve source mute when switching; never increase or unmute an existing knob endpoint.
- Read back the actual endpoint level before changing the Windows default playback device. If the level cannot be set or verified, refuse the switch and keep the PC output.
- Pre-arm the knob audio endpoint at agent connection and after leaving it, so it is not left at a dangerous remembered high volume.
- Other PC audio endpoints and communications defaults remain unchanged; intentional adjustments while the jack stays selected remain possible.
- Automated PC-agent tests: 32 passed. Confirmed on connected Windows 10 PC that the knob's volume changed from 28% to 25% and the setting was verified. No firmware flashing required.

**한국어 요약:** 3.5mm 출력 전환 전에 노브 오디오 볼륨을 25% 이하(기존 PC 볼륨이 더 낮으면 해당 값)로 제한합니다. 설정을 검증하지 못하면 전환을 취소하며, 음소거를 유지합니다. 실기에서 28% → 25% 정상 적용을 확인했습니다.

---

## 1.3.2a17 — 2026-12-14 (Windows USB Audio compatibility)

- **USB Audio Code 10 fix:** The previous firmware builds had used the stock Arduino-ESP32 USB library, causing Windows 10 to enumerate UAC1 AudioControl and AudioStreaming as separate devices. Now the UAC1 Interface Association Descriptor (IAD) patch is explicitly included in the build.
- **Reproducible build:** Add `tools/build-knob.ps1` and `tools/usb-uac1-iad.patch`. The script stages the patched USB library, selects it for compilation and checks the verbose compiler output. It does not modify the global Arduino installation.
- Increment the USB device descriptor revision to `0x0104` to trigger fresh Windows USB enumeration, without changing the HID protocol or saved knob settings.
- **Verified on Windows 10:** Flashed firmware `1.3.2a17` (flash hash verified). The `TinyUSB UAC1` media device starts normally (Code 0), the obsolete separate MI_04 audio device disappears, and Windows shows one active knob playback endpoint. USB HID, COM7 and saved animation=3 still work.

**한국어 요약:** Windows 10의 USB 오디오 Code 10 오류 수정. UAC1 IAD 패치를 반드시 포함하도록 전용 빌드 스크립트 추가. ESP32 실기 플래싱 및 USB 오디오 정상 인식(Code 0), HID/COM7 동작 확인.

## 1.3.2a16 — 2026-12-14 (3D flip direction correction)

- Reverse the horizontal-axis 3D flip perspective so upward and downward swipes tilt in the expected directions.
- Keep the 400 ms transition and existing animation options unchanged.
- Source commit: `26ae85f`.

**한국어 요약:** 상·하 제스처에 따른 3D 플립 회전 방향을 수정. 다른 애니메이션과 설정은 유지.

## 1.3.2a15 — 2026-12-14 (3D flip animation)

- Add a horizontal-axis 3D flip transition for mode changes, with gesture-direction-dependent perspective and easing.
- Make `3D flip` selectable from the PC agent settings (Korean and English); preserve existing slide, disc rotation and disabled transitions.
- Firmware setting remains stored on the device. PC agent tests: 21 passed.
- Source commit: `3f3cc04`.

**한국어 요약:** 화면 중심 가로축을 기준으로 뒤집히는 3D 플립 애니메이션 추가. PC 에이전트에서 선택 가능.

## 1.3.2a14 — 2026-12-14 (selectable disc rotation)

- Add selectable disc-rotation animation for vertical mode swipes, plus agent configuration.
- Earlier vertical-swipe mode navigation is preserved, including wraparound across visible modes.
- Source commit: `87e8487`.

**한국어 요약:** 원판 회전 애니메이션 및 PC 에이전트 선택 기능 추가.

---

## 1.4.1 — 2026-12-06

### Firmware
- **Fix: while pairing, another paired computer could hold the knob so the new device never saw it.** During the
  pairing window the knob drops every host except the one being paired, but with several paired hosts reconnecting
  (here a laptop and a desktop, dozens of times a minute) some of them stayed connected until the window closed. While
  connected the knob does not advertise, so the device you were pairing did not list it. Three causes, all fixed:
  - A host that reconnected within 3 s got the same connection handle back, and the "don't drop the same link twice"
    guard matched on the handle alone, so the new link was never dropped. Same link now = same handle **and** same
    connect time.
  - When encryption finished before the connect callback and the knob dropped that link, the library never reported
    the disconnect, so the knob kept believing it was connected. Disconnects are now taken from NimBLE directly
    (log `[bt] link down`).
  - A drop right after early encryption was sometimes refused by the stack (`rc 7`). A link the knob decided to drop
    is now asked again every 0.5 s until it is gone (log `[bt] drop N again`), and if a second host connects in the
    meantime the old link is ended before the new one is tracked (`[bt] drop N (replaced by M)`).
- Tested on a knob with three paired hosts, a 60 s pairing window and two of them reconnecting all the time: every
  reconnect was dropped and the knob kept advertising (before: one host held the link for 49-57 s).
- Same Bluetooth descriptor and settings as 1.3.0 — update with `knob-1.4.1-app.bin`, no re-pairing.
- Workaround for 1.4.0 and older: turn off Bluetooth on your other paired computers while pairing a new one.

**한국어 요약:** 고침: 묶는 동안 다른 묶인 컴퓨터가 다이얼을 붙잡아 새 기기 목록에 다이얼이 안 뜨던 것. 묶인 기기
여럿이 계속 다시 붙으면 일부가 페어링 창이 끝날 때까지 연결을 잡았고, 그동안 다이얼은 광고를 멈춤. 원인 셋 모두 고침 —
① 3초 안에 다시 붙으면 같은 연결 번호를 받는데 "같은 연결 두 번 안 끊기" 가 번호만 봐서 새 연결을 안 끊음 → 번호 +
연결 시각으로 ② 암호화가 먼저 끝난 연결을 끊으면 라이브러리가 끊김을 안 알려 줘 연결된 줄 앎 → NimBLE 끊김 사건을
직접 받음 (`[bt] link down`) ③ 그 직후 끊기가 거절될 때가 있음 (`rc 7`) → 끊기로 한 연결은 0.5초마다 다시
(`drop N again`), 그 사이 다른 기기가 붙으면 옛 연결부터 끊음 (`replaced by`). 묶인 기기 셋·계속 다시 붙는 둘로
시험: 매번 끊기고 광고 유지 (전: 한 기기가 49~57초 잡음). 블루투스·설정 1.3.0 과 같음, app.bin 으로 업데이트
(다시 묶기 필요 없음). 1.4.0 이하 우회: 새 기기를 묶는 동안 다른 묶인 컴퓨터의 블루투스를 끄기.

---

## PC agent 0.7.0 — 2026-12-05 (firmware unchanged, works with 1.3.0+)

- **The menu belongs to the app it was opened for**, like a Windows popup menu: going to another app now closes a menu
  the knob opened (adjust mode included) and the set switches at once. Before, the switch waited for the 3 s close, so
  a tap in the newly clicked app could still send the old set's keys. A pinned menu leaves adjust mode and redraws
  with the new set; only dragging it still makes the switch wait until you drop it.
- **Fix: Chrome tab switches were sometimes missed** until the next app change. A taskbar click can be followed by a
  late foreground event for the taskbar itself (about 9 ms after); the agent trusted that event and watched the wrong
  window's title. It now asks Windows for the real foreground window each time; `agent.log` notes
  `foreground event X is stale, now Y` when it happens.
- **Selected slot stands out more**: a lighter wedge behind the icon plus a thicker rim arc (was a soft bubble and a
  thin arc). Both colours are settings — top-level `sel_arc_color` (default `#0A84FF`, also the adjust-mode arc) and
  `sel_fill_color` (default `#1E2C42`), and two colour pickers in the settings window (**General**). An existing
  `config.json` without them gets the defaults.
- **`build_exe.bat` keeps your files**: PyInstaller wipes `dist\desk_agent`, which deleted the `config.json`,
  `usage_log.csv`, `agent.log` and `state.json` kept next to the exe. They are now moved aside and put back.

**한국어 요약:** PC agent 0.7.0 (펌웨어 그대로). **메뉴는 연 앱의 것** — 다른 앱으로 가면 다이얼로 연 메뉴가 닫히고
(조절 포함) 세트가 바로 바뀜 (전에는 3초 닫힘을 기다려, 새로 누른 앱에 옛 세트 키가 갈 수 있었음). 고정 메뉴는 조절만
끝내고 새 세트로, 끌고 있을 때만 기다림. **크롬 탭 전환을 가끔 놓치던 것 고침** (작업 표시줄 클릭 뒤 늦게 온 알림을 믿었음
→ 매번 지금 앞 창을 다시 물음). **고른 칸이 더 잘 보이게** — 밝힌 부채꼴 + 두꺼운 호, 색 둘 (`sel_arc_color`·
`sel_fill_color`) 은 설정 화면 **전체** 에서 고름. **`build_exe.bat` 이 다시 빌드할 때 사용자 파일을 지우던 것 고침.**

---

## 1.4.0 — 2026-12-05

### Firmware
- **New, optional: now playing.** While something plays, the idle screen shows the album cover (round), title and
  artist instead of the cat — 4 s after you last touched the knob. A touch only takes it down, a turn takes it down and
  acts at once. Source = **your own small server** on the home network over Wi-Fi: the knob keeps one server-sent event
  stream open and fetches each new cover (180 x 180 RGB565). The knob knows no music service, and no example server is
  included. Format, timings, security notes and troubleshooting: [docs/wifi.md](docs/wifi.md).
- **Two build switches**, both off in the release binaries: `KNOB_NOW_PLAYING` (cover screen + Korean font) and
  `KNOB_WIFI`. With both off the firmware behaves exactly like 1.3.2 (same symbols, same size).
- **Wi-Fi builds: the HTTP mode now appears only when `HTTP_URL` is set** in `secrets.h` (before: always with
  `KNOB_WIFI 1`). Setting `KNOB_WIFI 1` with neither `HTTP_URL` nor `NP_BASE_URL` stops the build with a message.
- Text is cut at UTF-8 character boundaries; Korean titles use a NanumGothic subset (`font_kr20.c`, SIL OFL 1.1 —
  see `THIRD_PARTY_NOTICES.md`).
- Reserved, not handled yet: vendor HID output report byte0 **4** (track text) and **5** (cover piece), for a possible
  later source where the PC agent sends now-playing over USB / Bluetooth.
- Docs: the Wi-Fi part of the README moved to [docs/wifi.md](docs/wifi.md) / [docs/wifi.ko.md](docs/wifi.ko.md).
- Same Bluetooth descriptor and settings as 1.3.0 — update with `knob-1.4.0-app.bin`, no re-pairing.

**한국어 요약:** 새 기능 (선택): 곡 표시 — 음악이 나오는 동안 대기 화면이 고양이 대신 앨범 커버 (둥글게)·제목·가수
(마지막 조작 4초 뒤). 터치는 커버만 내리고, 노브는 내리면서 바로 동작. 정보는 **직접 만든 집 안 서버** 에서 Wi-Fi 로
받음 (SSE 하나 + 새 커버마다 180×180 RGB565). 예시 서버는 없음. 규격·보안·문제 찾기 = [docs/wifi.ko.md](docs/wifi.ko.md).
빌드 스위치 둘 (`KNOB_NOW_PLAYING`·`KNOB_WIFI`), Release bin 은 둘 다 꺼져 있어 1.3.2 와 똑같이 동작.
Wi-Fi 빌드는 이제 `HTTP_URL` 이 있을 때만 HTTP 모드가 나옴. 한글 글꼴 = 나눔고딕 일부 (OFL). HID 출력 4·5 번은
나중 PC agent 출처용으로 예약. 블루투스·설정 1.3.0 과 같음, app.bin 으로 업데이트 (다시 묶기 필요 없음).

---

## 1.3.2 — 2026-12-04

### Firmware
- **Fix: one knob click could scroll two steps** (two Shorts skipped, a jump in Excel). If a click does not quite pass
  the detent, the knob springs back — and the direction switch closes a second time on the way back, on the **same**
  pin, 114–234 ms after the first pulse and just as long (39–180 ms). Measured: casual one-clicks counted 2+ steps
  about 1 in 3 times (careful ones about 1 in 30). Now, after a lone slow detent, one more pulse on the same pin within
  250 ms is ignored as spring-back. From the third pulse on, counting is as before.
- **Contact bounce** (a pulse under 15 ms) inside that 250 ms window is ignored once without using up the spring-back
  check — otherwise a bounce could take its place and the real spring-back would be counted.
- The cost: two deliberate clicks within 250 ms count as one, and a fast spin that starts with a slow detent loses at
  most two pulses. Applies to every mode (volume, scroll, timer...). In the serial log these pulses show as
  `(ignored, back)` / `(ignored, bounce)`.
- 1.3.1 was a development build (spring-back only) and was not published.
- Same Bluetooth descriptor and settings as 1.3.0 — update with `knob-1.3.2-app.bin`, no re-pairing.

**한국어 요약:** 노브 한 칸에 두 칸 가던 것 고침 (쇼츠 두 개 넘어감, 엑셀에서 튕김). 한 칸을 다 못 넘기고 반발로
돌아올 때 같은 핀이 한 번 더 닫힘 (첫 펄스 뒤 114~234ms) → 천천히 한 칸 뒤 250ms 안 같은 핀 펄스 하나는 버림.
그 창 안 15ms 미만 떨림 하나는 이 자리를 안 쓰고 버림. 대가: 250ms 안 일부러 두 칸 = 한 칸, 빠른 돌림 첫 두 펄스까지 덜 셈.
1.3.1 은 공개 안 함. 블루투스·설정 1.3.0 과 같음, app.bin 으로 업데이트 (다시 묶기 필요 없음).

---

## 1.3.0 + PC agent 0.6.0 — 2026-12-03

### Firmware
- **Your own mode list**: change the order of the long-press mode list and hide modes you don't use. **BT can't be
  hidden** (it is the only way to pair again). With Radial or Scroll hidden the double tap is off and a Scroll tap
  switches the axis at once. If the remembered mode is hidden, the knob starts in the first visible one.
- **Scroll direction**, vertical and horizontal separately: clockwise = down / right (as before) or up / left.
  People don't agree on which is natural (the old "natural scrolling" argument), so it is a setting now.
  The ring flash still follows your hand; only the wheel value is reversed.
- **Scroll colours**: the two accent colours (vertical, horizontal); the dark ring colour is made from them.
- Where to change them: the PC agent's settings window (**Knob** button), or **without the agent** a new arrow button
  on the Scroll screen, right of `accel` (the arrow shows where clockwise goes; tap = flip this axis, long press =
  mode list). While the agent runs, that button is hidden and the settings window is the place. Both edit the same
  value, kept on the knob (NVS keys `order`, `rev_v`, `rev_h`, `col_v`, `col_h`).
- **Settings channel** on the existing vendor report (ID 6, 63 bytes, USB and Bluetooth, descriptor unchanged):
  output byte0 `2` = read, `3` = write, then `'K' 'S'`, a body (format, reverse bits, count, mode kinds, two RGB) and
  a checksum. The knob checks everything (format, count, known kinds, no duplicates, BT included, unused bits 0,
  checksum) and changes nothing on any error; it answers with input event `5` (result code + current values + the
  mode kinds of this build + firmware version). NVS is written only when a value really changes. Layout: `SET_*` in
  `knob/modes.h`. It can never change keys or actions. Any program on a connected PC can send it (no admin rights).
- USB output reports are read 63 bytes at a time from a bigger queue (8 reports); a report that is out of step drops
  the queue so the next one starts clean.
- Serial `o` = current settings.
- Same Bluetooth descriptor — no re-pairing. Settings kept; the new ones start at the old behaviour.

### PC agent 0.6.0
- Settings window: **Knob** button (top bar) — reads the knob when opened; mode list with ▲▼ and show / hide
  (BT locked), reverse vertical / horizontal, two colours (+ default colours), **Apply to knob**. Separate from
  saving `config.json`. On a refusal it shows the reason and the knob's unchanged values. No knob, or firmware before
  1.3.0 (no answer within 1 s) = a note and a locked window; everything else works as before.
- `hid_log.py`: `settings_out`, `parse_settings`, `settings_request`. The running agent ignores the settings answer
  (it reaches every program that has the knob open).
- Agent 0.5.0 keeps working with firmware 1.3.0 (it only sends "alive", byte0 `1`).

**한국어 요약:** 펌웨어 1.3.0 + PC agent 0.6.0. **모드 목록 순서·숨기기** (BT 는 못 숨김, Radial·Scroll 중 하나를 숨기면
더블탭 꺼짐), **Scroll 방향** (세로·가로 따로 — '자연스러운 스크롤' 처럼 사람마다 다름), **Scroll 색 두 개**. 다이얼에 저장되고,
agent 설정 화면의 **다이얼** 버튼이나, agent 없이 쓰면 Scroll 화면의 새 화살표 버튼으로 바꿈 (agent 가 켜져 있으면 버튼은 숨음).
기존 벤더 보고서로 읽기(2)·쓰기(3) — 다이얼이 칸마다 검사하고 틀리면 아무것도 안 바꿈, 키·동작은 못 바꿈. 값이 바뀔 때만 NVS 씀.
시리얼 `o`. 다시 묶기 필요 없음, 설정 그대로. 옛 agent 0.5.0 도 그대로 동작, agent 0.6.0 + 옛 펌웨어면 다이얼 창만 잠김.

---

## 1.2.11 — 2026-12-03

### Firmware
- **Fix: double tap Radial → Scroll missed the second tap** about half the time. A tap in Radial started the
  450 ms screen ring fade, which kept LVGL redrawing exactly when the second tap came; touch is polled (the read
  sees only the state at that moment), so a short second tap fell between reads. A Radial tap now flashes only the
  LED ring. Scroll → Radial was not affected (its first tap draws nothing).
- **Touch is read every 10 ms** (LVGL default 30 ms). Taps shorter than the read period, or a lift between two fast
  taps shorter than it, were never seen. Measured: many taps are held 20–35 ms. One read is 7 bytes over I2C (~0.3 ms).
- **Fix: one knob detent could count as two** — in the mode list, PC volume → one click → Timer (Scroll skipped).
  A brush or contact bounce just before the detent gave a short pulse (6–33 ms, held back), and the real detent
  pulse that followed within 400 ms was taken as "two short pulses = fast spin started" = 2 steps. Now that rule
  needs the second pulse to be short too; a long one (≥ 40 ms) is one slow detent. Measured slow detents: 54–348 ms.
  The same double count could hit the first step in other modes (volume, scroll).
- **The mode list moves one item per knob step**, so a bounce can never skip an item there.
- Same Bluetooth descriptor and settings as 1.2.10 — update with `knob-1.2.11-app.bin`, no re-pairing.

**한국어 요약:** Radial → Scroll 더블탭이 절반쯤 안 되던 것 고침 — Radial 탭의 화면 링 반짝임(450ms 다시 그리기)
때문에 짧은 두 번째 탭이 터치 읽기 사이에 빠졌음 → Radial 탭은 LED 링만 반짝임. 터치 읽기 30 → 10ms 로 아주 짧은
탭·빠른 투탭도 잡힘. 노브 한 칸이 두 칸으로 세어지던 것 고침 (모드 목록에서 PC volume → 한 칸 → Timer: 딸깍 직전 떨림·스침 펄스 + 진짜 펄스를 '빠른 돌림 시작' 으로 봤음 → 둘째 펄스가 길면 한 칸), 모드 목록은 한 번에 한 칸씩. 블루투스·설정 1.2.10 과 같음, app.bin 으로 업데이트 (다시 묶기 필요 없음).

---

## PC agent 0.5.0 — 2026-12-03 (works with 1.2.10 and 1.2.11)

- **Set per app (auto switching).** A set can list the apps it is for: `"apps": ["POWERPNT.EXE"]`; `"apps": ["*"]` =
  the common set for every app no set lists. Clicking an app switches the knob's set. A set you picked by hand stays
  until you go to another app. Optional `"titles"` (text in the window title) splits one exe into several sets, and
  top-level `"ignore_apps"` passes over more windows. The settings window has both fields per set.
  Configs without `apps` / `titles` work as before (auto switching off). The samples now have `apps` and a common set
  (Zoom, Undo, Redo, Switch tab) — an existing `config.json` is not changed.
- **Knob battery in the tray.** The tooltip shows the knob's battery % (read from Windows' Bluetooth device
  properties; `(last seen)` while the knob is away). A notification appears once at 15 % or less. Nothing over USB only.
- **Source split** (no behaviour change): `menu.py` (menu state), `dial.py` (knob), `mouse_hook.py`, `applog.py`,
  `autoswitch.py`, `battery.py`; `agent.py` puts them together; `t0_mouse.py` is now a small entry point
  (`python t0_mouse.py` works as before). Rebuild the exe with the new `desk_agent.spec`.

**한국어 요약:** PC agent 0.5.0 (펌웨어 그대로). **앱마다 세트 자동 전환** — 세트에 `apps` (`"*"` = 공통 세트),
필요하면 `titles`·`ignore_apps`. 손으로 넘긴 세트는 다른 앱으로 갈 때까지 유지, `apps`·`titles` 없는 옛 설정은 그대로.
트레이 툴팁에 **다이얼 배터리 %** (블루투스) + 15% 알림. 소스를 파일별로 나눔 (동작 변화 없음, exe 는 새 spec 으로 다시 빌드).

---

## PC agent 0.4.0 — 2026-12-02 (firmware unchanged, 1.2.10)

- **Pinned menu.** ``Alt+` `` opens the menu pinned (or pins the one the knob opened, also in adjust mode); pressed
  again it unpins and closes. A pinned menu does not close by itself and stays after running a slot, so you can
  switch between e.g. align and zoom without reopening it.
  - Knob while pinned: turn = choose, tap = run, swipe sideways = switch set, **swipe up = unpin and close**
    (also from adjust mode), swipe down = nothing. In adjust mode tap / swipe sideways / swipe down go back to the menu.
  - Drag the circle with the mouse to move it. The center is saved in `state.json` (next to `config.json`, ignored by
    git) and the next pin opens there; if that monitor is gone it opens next to the pointer.
  - While pinned `Esc` is not taken from your apps and the mouse wheel is not hooked; the wheel over the circle
    chooses / adjusts.
- **Changed:** the hotkey no longer runs the selected slot. The keyboard-only path (hotkey → mouse wheel → hotkey runs)
  is gone; `t0_mouse.py` alone can open, pin and choose but not run.
- **Numeric keypad keys:** `num0`..`num9`, `numplus` `numminus` `numstar` `numslash` `numdot` (aliases `numadd` `numsub`
  `nummul` `numdiv` `numdec`). Some apps only take these (Paint brush size = Ctrl + numpad +/−). The settings window
  records keypad keys; the menu shows them as `Num+`, `Num5`, ….
- **Mouse wheel keys:** `wheelup` `wheeldown` `wheelleft` `wheelright` — one notch while the modifiers are held, sent to
  the window under the pointer (e.g. PowerPoint zoom = `ctrl+wheelup` / `ctrl+wheeldown`, Excel sideways =
  `wheelright` / `wheelleft`). Shown as `Wheel↑` etc. Not allowed in `hotkey`.
- **Fix:** adjust-slot steps were sent about 0.3 s late (the mouse hook now runs on its own thread, and the agent's own
  wheel input passes through it).

**한국어 요약:** PC agent 0.4.0 (펌웨어 그대로). ``Alt+` `` = 메뉴 **고정** — 실행해도 안 닫히고 끌어서 옮김
(자리는 `state.json`), 다이얼 위로 쓸기 또는 ``Alt+` `` 로 풂. **바뀐 동작:** 단축키로 실행하는 키보드 길은 없어짐.
숫자 키패드 키 (`numplus`·`num0` 등, 그림판 굵기처럼 키패드만 받는 앱용)와 마우스 휠 키 (`ctrl+wheelup`·`wheelright` 등,
포인터 아래 창으로 감) 추가. 조절 칸이 0.3초쯤 늦게 가던 것 고침.

---

## Docs — 2026-12-02 (no version change)

- README (en, ko): two short demo videos under the cat — Scroll (mouse wheel) and Radial (PC agent menu in Excel).

**한국어 요약:** README 영·한 고양이 그림 아래에 데모 영상 두 개 (Scroll, Excel 에서 Radial).

---

## 1.2.10 — 2026-12-02

### Firmware
- **Fix: pairing another host could delete an existing host's pairing.** The NimBLE bond store is fixed in the
  prebuilt ESP32 core: 3 bonds and **8 subscription (CCCD) records**. A Windows host subscribes to about 5
  (consumer, wheel, agent, battery, GATT Service Changed), so the second host already overflows it. The BLE
  library's default handler (`ble_store_util_status_rr`) then unpairs the **oldest** host, and its slot shows
  as empty on the next refresh — no message on the screen.
- New handler (`BtDevCb::onStoreStatus`):
  - Subscription table full → delete another host's subscription records only (a host without a slot first).
    The bond stays. Our reports are sent with `ble_gatts_notify_custom`, which does not look at subscriptions,
    so wheel / media keys / Radial keep working; the host subscribes again when it reconnects.
  - Bond table full → unpair only a bond that no slot holds. If every bond belongs to a slot, the new pairing
    is refused instead (slots are never dropped).
- Serial command `k`: bonded hosts with their slot and subscription count (send `b` first if BLE is off).
- Already lost a slot? Remove the knob in the host's Bluetooth settings and pair that slot again after updating.

**한국어 요약:** 버그 수정 — 두 번째·세 번째 기기를 묶으면 처음 묶은 기기 묶음이 조용히 지워질 수 있었음
(구독 기록 8칸에 Windows 한 대가 약 5개를 씀 → 넘치면 라이브러리가 가장 오래된 기기를 지움). 이제 넘치면
다른 기기의 구독 기록만 지우고 묶음은 남김. 묶음 칸이 차면 칸 없는 묶음만 지우고, 없으면 새 묶기를 거부.
시리얼 `k` = 저장소 보기. 이미 칸이 사라졌으면 업데이트 뒤 PC 에서 다이얼을 제거하고 다시 묶기.

---

## 1.2.9 — 2026-12-01 · PC agent 0.3.0

### Firmware
- **Double tap = Scroll ↔ Radial.** Double tap on Scroll (first page) jumps to Radial and back. The modes are
  found by kind, not by list position, so this works wherever they are in the list.
  - On Scroll a single tap (vertical ↔ horizontal) now waits `DOUBLE_TAP_MS` (400 ms) before switching.
  - On Radial the first tap still goes to the agent at once (harmless while its menu is closed); the second tap
    is not sent.
  - Turning the knob between the two taps cancels the double tap.
- **Vertical swipe on Radial** is sent to the PC agent as a new event (`AGENT_EV_SWIPE_V = 4`, +1 up / −1 down).
  The knob does not decide what it means; the agent does. Other modes ignore vertical swipes.
- The mode list order and the saved-mode NVS key are unchanged.

### PC agent 0.3.0
- **Adjust slots** — a slot can have `cw` + `ccw` (and optional `close_s`) instead of `keys`. Tap it and the
  menu stays open: every knob step sends the clockwise / counter-clockwise keys (e.g. zoom in / out). Tap, swipe
  sideways, `Esc`, the hotkey or `close_s` seconds without input end it. Fast turns queue at most 8 steps (sent
  20 ms apart); turning the other way drops the queued steps. With the hotkey path, the mouse wheel adjusts.
- Settings window: each slot has a **Shortcut / Adjust** choice, ↻ / ↺ key fields and a close time.
- **Vertical swipe** (firmware 1.2.9): down = one step back (adjust mode → menu with the same slot selected,
  menu → closed), up = close all.
- `hid_log.py` names `swipe` and `vswipe` events.
- Usage log: new events `adjust`, `done`, `back`, `close`.

### Compatibility
- **No re-pairing needed** — the Bluetooth HID descriptor is the same as 1.2.4.
- Old agent + new firmware: vertical swipes are ignored. New agent + old firmware: no vertical swipes are sent;
  everything else works.

**한국어 요약:** 더블탭 = Scroll ↔ Radial (Scroll 한 번 탭은 0.4초 늦게 축 바꿈). Radial 에서 세로 쓸기를 agent 로
보냄. PC agent 0.3.0: 조절 칸 (`cw`/`ccw`/`close_s` — 탭한 뒤 돌리는 칸마다 키), 세로 쓸기 (아래 = 한 단계 뒤로,
위 = 다 닫기). 다시 묶을 필요 없음, 모드 목록 순서 그대로.

---

## Docs — 2026-12-01 (no version change)
- README: Wi-Fi / HTTP mode — what was tested (plain `http://` on a local server, by IP), `https://` has no
  certificate check yet, Wi-Fi password / URL / auth header end up in the binary and flash (do not share your build).
- Social preview banner (`docs/banner/`, with source HTML) and a banner at the top of the README.

---

## [1.2.4](https://github.com/leeyj/guition-jc3636k718-knob-firmware/releases/tag/v1.2.4) — 2026-12-01 · PC agent 0.2.0

### Firmware
- **Radial over Bluetooth** — the same 63-byte vendor report as USB (input / output / feature, report ID 6).
  The knob name shows `Radial  BT` when connected over Bluetooth.
- **Battery symbol** at the bottom of the screen (charging, or 5 steps; red at 1 step or less).
- Version and battery voltage (or `USB`) moved under the mode list.
- Battery % from a voltage curve instead of a straight line; discharge log over serial (`v`).
- Optional Wi-Fi build: IP / Wi-Fi status no longer drawn on screen (log only).

### PC agent 0.2.0
- **English and Korean UI** from JSON language files (`lang/en.json`, `lang/ko.json`). `"language": "auto"`
  follows the Windows display language; add a language by dropping `lang/<code>.json` next to the exe.
  Missing keys fall back to English.
- First start copies a sample config in your Windows language (`config.ko.json.sample` / `config.json.sample`).
- Works with Radial over Bluetooth (firmware 1.2.4) as well as USB; messages say "USB or Bluetooth".

### Upgrade note
- **Already paired over Bluetooth with 1.2.0 – 1.2.3?** To use Radial over Bluetooth, remove **Desk Knob** in
  Windows Bluetooth settings, forget the slot on the knob (BT mode → trash) and pair again. Windows keeps the old
  descriptor from pairing. Volume / Scroll / Media keep working without this.

**한국어 요약:** Radial 블루투스 지원, 화면 아래 배터리 기호 (5칸), 버전·전압은 모드 목록 아래로, 배터리 % 전압 곡선,
방전 기록 (`v`). PC agent 0.2.0: 영어·한국어 화면, 언어 파일. **1.2.0~1.2.3 에서 블루투스로 묶었다면 Radial BT 를
쓰려면 다시 묶기** (Windows 에서 Desk Knob 제거 → 다이얼에서 칸 지우기 → 다시 묶기).

---

## Docs — 2026-11-30 (no version change)
- Step-by-step install guide for non-developers: [INSTALL.md](INSTALL.md) / [INSTALL.ko.md](INSTALL.ko.md),
  with a photo of the download-mode button (in the small hole next to the USB-C port) and the power switch.
- README: prebuilt releases, download mode, tested first flash over the stock firmware; PC agent screenshots
  (in use over PowerPoint, settings window).
- Issue templates ask for the download-mode `chip-id` output.

---

## [1.2.1](https://github.com/leeyj/guition-jc3636k718-knob-firmware/releases/tag/v1.2.1) — 2026-11-30 · PC agent 0.1.0

### Firmware
- Serial command `s`: dumps the whole screen (RGB565, base64 + CRC32). `tools/screenshot.py` saves it as PNG.
- README screenshots taken with it (`docs/screens/`).

### PC agent
- `draw.py` preview uses the sample config when there is no `config.json`.

First prebuilt release (`knob-1.2.1-full.bin` for first install, `knob-1.2.1-app.bin` for updates).

**한국어 요약:** 시리얼 명령 `s` + `tools/screenshot.py` (USB 로 화면 캡처), README 화면 그림. 첫 미리 빌드한 릴리즈.

---

## 1.2.0 — 2026-11-29 · PC agent 0.1.0

### Repository
- Renamed to `guition-jc3636k718-knob-firmware`: the board is a **Guition JC3636K718**, not the Waveshare
  ESP32-S3-Knob-Touch-LCD-1.8 (different revision and pins). The old URL redirects.
- README: pin table for both boards, board notes (single chip, no reset button — the power switch resets),
  the USB-C flip / `chip-id` search for a second chip removed (no second chip on this board).
- Ko-fi funding link.

### Firmware
- **Bluetooth LE HID** — 3 slots (`Main PC`, `Laptop`, `Etc`), numeric-comparison pairing, Consumer Control +
  wheel only (no keyboard). Used when USB is not connected.
- New modes: **Toy** (click sounds by direction, flick = spinning top; sends nothing), **BT** (choose / pair /
  forget slots), **Radial** (vendor HID events for the PC agent).
- Scroll → second page **Media** (swipe left): next / previous track, tap = play/pause.
- Scroll bottom button `accel` / `fine`.
- Haptic tick when a finger lands; taps within 1 s of turning are ignored on volume / scroll pages.
- Mode list: a tap anywhere confirms the highlighted item.
- Battery voltage (GPIO 6 ADC).
- RAM log in PSRAM, dumped with serial `l` (logs survive being unplugged until power-off / deep sleep).
- NVS stores the mode **kind** instead of the list index (1.1.0 settings carry over).
- LVGL memory pool in PSRAM (`lvgl_config/lv_conf.h`) — Bluetooth needs the internal RAM.

### PC agent 0.1.0 (new, `pc_agent/`)
- Round shortcut menu on the PC: turn = choose, tap = run, swipe = switch set. Also works without the knob
  (hotkey ``Alt+` `` + mouse wheel).
- `config.json` with sets and slots (keys, icon, timing), settings window with live preview and key recording,
  tray icon, usage log, `build_exe.bat` (folder or single-file exe, pinned versions).
- The knob sends events only; keys come from the PC's `config.json`.

**한국어 요약:** 저장소 이름 바꿈 (Guition JC3636K718). 블루투스 LE HID (칸 3개), Toy·BT·Radial 모드, Scroll →
Media 페이지, accel/fine 버튼, 닿는 순간 진동, 돌린 직후 탭 무시, 배터리 전압, RAM 로그 (`l`). PC agent 0.1.0 첫 공개.

---

## Docs — 2026-11-28 (no version change)
- README: prerequisites list, esptool-first flashing, first flash over the stock firmware marked as untested,
  backup recommended.
- Issue templates: board report (`hardware`) and bug.

---

## 1.1.0 — 2026-11-28

- Optional **Wi-Fi + HTTP mode** (`KNOB_WIFI 1` in `knob.ino`, off by default; needs `secrets.h`).
  Turn / tap send a JSON POST to your URL; the `"value"` in the reply is shown on screen. Outgoing requests only.

**한국어 요약:** 선택 Wi-Fi + HTTP 모드 (`KNOB_WIFI 1`, 기본 꺼짐).

---

## 1.0.0 — 2026-11-28

- First release: USB HID knob firmware — PC volume, Scroll (high-resolution wheel + acceleration), Timer,
  mode list (long press), LED ring, haptic detents, deep sleep on battery, idle cat face.
- Pin table verified on hardware, `tools/flash.ps1`, MIT license (third-party files keep their own licenses).

**한국어 요약:** 첫 공개 — USB HID 다이얼 (PC 음량·스크롤·타이머·모드 목록·LED 링·진동·배터리 잠·고양이 얼굴).
