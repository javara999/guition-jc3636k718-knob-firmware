# guition-jc3636k718-knob-firmware

**English** | [한국어](README.ko.md)

<p align="center"><img src="docs/banner/banner.png" width="100%" alt="Guition JC3636K718 desk knob firmware with the PC agent radial menu"></p>

Arduino firmware for the **Guition JC3636K718** (1.8" round 360×360 LCD, rotary knob, touch, haptics,
bottom LED ring, battery) that turns it into a USB / Bluetooth desk knob: PC volume, mouse-wheel scrolling,
media keys, a timer, a fidget toy, and a radial shortcut menu on your PC — with automatic LCD blanking when idle.

> **At a glance:** the release binaries are plain USB / Bluetooth — Wi-Fi off, no cloud, no OTA. Home Assistant users
> can build with the optional Wi-Fi **HTTP mode**, which sends knob turns and taps to a URL such as an HA webhook
> ([Optional: Wi-Fi](#optional-wi-fi-http-mode-now-playing)).

<img src="docs/cat_face.png" width="240" alt="idle cat face">

### Demo

**Scroll** — the knob as a mouse wheel (here: reading a webtoon).

https://github.com/user-attachments/assets/4de1b80b-8c61-4770-8f6b-e713768c6225

**Radial** — with the PC agent, a knob turn picks a shortcut from a radial menu (here: Excel).

https://github.com/user-attachments/assets/e5d74abe-3f38-4837-a944-2560f5d6ea93

**Just want to use it?** Follow **[INSTALL.md](INSTALL.md)** — a step-by-step guide (copy, paste, check) with the
prebuilt files from [Releases](https://github.com/leeyj/guition-jc3636k718-knob-firmware/releases/latest): backup, install,
update and restore. No Arduino IDE needed. The Build / Flash sections below are for building it yourself.

> **Not for the Waveshare ESP32-S3-Knob-Touch-LCD-1.8.** The two knobs look alike, but they are different boards:
> other pins, and the Waveshare one has a second chip (ESP32-U4WDH). Its demo and schematic give a black screen
> on the JC3636K718. This repo was called `waveshare-knob-s3-firmware` until 1.1.0, when I still thought I had the
> Waveshare board — sorry for the confusion.
>
> The pin table below was verified on real hardware and matches the Guition seller's schematic.
> Check your board first (see [Check your board](#check-your-board)).

## Pins (verified on hardware)

| Signal | Waveshare knob (different board) | **Guition JC3636K718** |
|---|---|---|
| LCD QSPI CLK | 13 | **11** |
| LCD D0 / D1 / D2 / D3 | 15 / 16 / 17 / 18 | **13 / 14 / 15 / 16** |
| LCD CS | 14 | **12** |
| LCD RST | 21 | **17** |
| Backlight (PWM) | 47 | **21** |
| I2C SDA / SCL | 11 / 12 | **9 / 10** |
| Touch INT / RST (CST816, 0x15) | 9 / 10 | **7 / 8** |
| Knob | encoder A/B 8 / 7 | **GPIO 1 = clockwise, GPIO 2 = counter-clockwise** (see below) |
| Bottom LED ring | — | **GPIO 0, 12× WS2812, GRB order** |
| Haptics | DRV2605, ERM / library 1 in the demo | **DRV2605L (0x5A), LRA mode, library 6** |
| Battery voltage | — | **GPIO 6** (ADC, VCC_OUT ÷ 2) |

Hardware notes that cost me time:

- **One chip:** ESP32-S3R8 (8 MB PSRAM) + 16 MB flash. USB-C goes straight to the S3's native USB. No second MCU.
- **LCD** is an ST77916 on QSPI. It is driven here through Espressif's `esp_lcd_sh8601` QSPI driver with an
  ST77916 init table. Areas must start on even and end on odd pixels (rounder callback).
- **The knob is not a quadrature encoder.** It is two direction switches: each detent gives one LOW pulse on *one*
  pin only (slow detent 45–255 ms; a light brush gives 12–33 ms pulses — ignore those on the first detent).
  31 detents per turn, no push button.
- **GPIO 0 (LED ring) is a boot strapping pin** and is also wired to a BOOT button on the bottom board — it sits inside
  the small hole next to the USB-C port (press it with a pin while switching power on = download mode; it is often called "reset"). The firmware holds GPIO 0 high in deep sleep.
- **No reset button:** the power slide switch (PWR, on the side) is the reset.
- **Haptics feel much better in LRA mode, library 6** (effect 7 "Soft Bump" for detents).
- **The board does not sense VBUS:** pulling the USB cable only produces a bus SUSPEND, the stack still says "mounted".
  Treat suspended as unplugged. The battery ADC reads ≈4.4 V with USB in (charger output), ≈4.1 V right after unplugging.
- Wait for the USB CDC port (up to 4 s) before initialising the panel; a build without that wait gave a blank screen.
- Bluetooth needs internal RAM: start the BLE stack at boot before the display, keep the LVGL pool in PSRAM
  (`lvgl_config/lv_conf.h`), and override `bleInUse()` (ESP32 core 3.3.x otherwise frees the BLE memory at boot).

## Check your board

Flash, open the serial port (115200, **DTR and RTS on**) and look for:

```
[i2c] DRV2605 ok, CST816 ok
```

`MISSING` on both means your I2C is not on SDA 9 / SCL 10 → your board is a different revision or a different
knob (e.g. the Waveshare one). Use that board's own pins.

## Features

<p>
<img src="docs/screens/mode-list.png" width="170" alt="mode list">
<img src="docs/screens/pc-volume.png" width="170" alt="PC volume">
<img src="docs/screens/scroll.png" width="170" alt="Scroll">
<img src="docs/screens/media.png" width="170" alt="Media">
</p>
<p>
<img src="docs/screens/timer.png" width="170" alt="Timer">
<img src="docs/screens/toy.png" width="170" alt="Toy">
<img src="docs/screens/bt.png" width="170" alt="Bluetooth slots">
<img src="docs/screens/agent-menu.png" width="170" alt="PC agent radial menu">
</p>

<sub>Screenshots taken from the device with the serial command `s` (`tools/screenshot.py`). The last one is the PC agent's menu on the PC.</sub>

| Mode | Turn | Tap | Other |
|---|---|---|---|
| **Volume** | volume up/down (1 key per detent) | play/pause | double tap = PC / 3.5mm audio output (USB + Agent); speaker icon = mute |
| **Scroll** | mouse wheel, high-resolution + acceleration | vertical ↔ horizontal (double tap → Radial) | bottom button = `accel` / `fine` (+ direction button while no PC agent runs). Swipe left → **Media** page |
| *Media* (Scroll page 2) | next / previous track (one per detent) | play/pause | swipe right → back to Scroll |
| **Timer** | set minutes (0–60) | start / pause | LED ring shows remaining time; buzzes when done |
| **Toy** | click sounds (two kinds, by direction) | stop | flick and let go = spinning top. Sends nothing |
| **BT** | browse 3 Bluetooth slots | connect / pair | trash icon = forget |
| **Radial** | events for the [PC agent](pc_agent/) | event (double tap → Scroll) | swipe sideways = switch shortcut set. USB or Bluetooth |

- Swipe up/down to cycle the visible modes in configured order (wrap at both ends; default 360 ms disc rotation, selectable vertical slide or instant transition in PC agent Knob settings). Scroll enters its first page. Horizontal gestures are unchanged. Leaving Radial closes the PC menu.
- Long-press the screen → mode list (turn or swipe, tap anywhere to pick). The last mode is remembered.
- **Double tap** jumps straight between **Scroll** and **Radial** (wherever they are in the list). On Scroll a single
  tap therefore switches the axis 0.4 s late; on Radial the first tap still goes to the agent at once.
  The window is `DOUBLE_TAP_MS` in `knob/modes.h`.
- **Your own list and direction (1.3.0):** mode order, hidden modes, Scroll direction (vertical and horizontal
  separately) and the two Scroll colours are kept on the knob. Not everyone expects the same way — it is the same
  argument as "natural scrolling" on a Mac. Change them in the PC agent's settings window (**Knob** button), or,
  without the agent, with the arrow button on the Scroll screen (the arrow = where clockwise goes; tap = flip this
  axis). While the agent runs that button is hidden and the settings window is the place. BT can't be hidden
  (you would never pair again). Hide Radial or Scroll and the double tap is off; a Scroll tap then switches at once.
- A light haptic tick when a finger lands; taps within 1 s of turning are ignored on the volume / scroll pages
  (no accidental axis switch while scrolling).
- Bottom LED ring glows dimly in the mode colour and brightens while you turn.
- After 60 seconds without meaningful activity the animated cat appears; after 300 seconds total the LCD backlight turns off. The first touch/turn only wakes the screen. Actual audio playback, host volume/route changes and automatic mode changes keep or wake the display; periodic heartbeats and silent PCM do not.
- Bottom of the screen: a battery symbol (charging, or 5 steps; red at 1 step or less). Version and battery
  voltage (or `USB`) are under the mode list. The last battery run time (`bat 5h12m`) is in the boot log.
- **On battery** (PC not holding the USB link): dims after 30 s, cat after 60 s, backlight off and deep sleep after 5 min of inactivity; knob or touch wakes it. Running/ringing timers and pairing keep the screen awake.
- Tuning numbers (detent size, acceleration, haptic effects, colours, timeouts) are in \`knob/modes.h\`; knob debounce, backlight and USB voltage threshold are at the top of \`knob/knob.ino\`.

### Bluetooth (BLE HID)

When USB is not connected, PC volume / Scroll / Media / Radial go over Bluetooth to the host in the selected slot
(`Main PC`, `Laptop`, `Etc` — rename them in `knob/modes.h`).

1. **BT** mode → turn to an empty slot → tap. A 60 s pairing window opens.
2. On the PC / phone, add the Bluetooth device **Desk Knob**.
3. The knob shows a 6-digit number. If it matches the host's, **tap** (turn = no).

Tap a paired slot to use it; only that host is accepted. With USB plugged in, input goes over USB.
The battery % in the host's Bluetooth list is a rough guess from the voltage (no fuel gauge on the board).
Tested: Windows 11. Other hosts: please report in an issue.

> **Updating from 1.2.0 – 1.2.3 and want Radial over Bluetooth?** 1.2.4 adds a report to the Bluetooth HID
> descriptor, and Windows keeps the old one it saved at pairing. Remove **Desk Knob** in Windows Bluetooth settings,
> forget the slot on the knob (BT mode → trash), and pair again. Volume / Scroll / Media keep working without this.

### Radial + PC agent (Windows)

[`pc_agent/`](pc_agent/) draws a round shortcut menu on the PC (optional; for now it needs Python to run or build — no prebuilt exe yet). In **Radial** mode the knob sends only
turn / tap / swipe events (a vendor HID report); the agent decides which keys to send from its own `config.json`.
A slot can also be an **adjust slot** (e.g. zoom): tap it, then every knob step sends its clockwise / counter-clockwise
keys until you tap, swipe or leave it alone. Through a12, vertical swipes control the PC menu. From a13, vertical swipes switch knob modes; leaving Radial closes the PC menu.
The knob name turns grey (`Radial (no agent)`) while the agent is not running. See [pc_agent/README.md](pc_agent/README.md).
The settings window's **Knob** button reads and writes the knob's own list / direction / colours (firmware 1.3.0+).

<img src="docs/screens/agent-in-use.png" width="640" alt="radial menu over PowerPoint: one knob turn picks an align command for the selected shapes">

Keys for each slot are set in the agent's settings window (sets, icon, name, keys, live preview).
The agent and its settings window are in English and Korean (follows the Windows display language; other
languages = drop a JSON file into `lang/`, see [pc_agent/README.md](pc_agent/README.md)).

<img src="docs/screens/agent-settings.png" width="760" alt="settings window: sets, slots with icon, name and keys, live preview">

### Safety choices

Wi-Fi off by default, no OTA, no listening ports, **no HID keyboard** on USB or Bluetooth (the mouse only sends
wheel values). Data from the PC or the network never turns into input. A new Bluetooth host can pair only inside
a window you open on the knob, confirmed on the knob screen.

What the PC *can* set (1.3.0): one fixed-format settings report changes only the mode order, hidden modes, Scroll
direction and Scroll colours. The knob checks every field and keeps its old values on anything wrong. Any program
on a connected PC can send it (no admin rights needed), but it can never change keys or actions, and BT can't be hidden.

### Optional: Wi-Fi (HTTP mode, now playing)

Off by default. Two optional features, both **outgoing only** (nothing listens on the knob, no OTA):

- **HTTP mode** (e.g. Home Assistant): a mode **HTTP** at the end of the list. Turning sends `POST HTTP_URL` with
  `{"event":"turn","delta":-3}`, tapping sends `{"event":"tap"}`; a `"value": 42` in the reply is shown on screen.
- **Now playing**: while something plays, the idle screen shows the album cover, title and artist instead of the cat
  (4 s after you last touched the knob). A touch only takes it down, a turn takes it down and acts at once.
  The knob does not know any music service: **you run a small server** that speaks the format in the Wi-Fi doc
  (no example server is included).

To turn on:

1. Copy `knob/secrets.example.h` to `knob/secrets.h` and fill in Wi-Fi plus `HTTP_URL` (HTTP mode), `NP_BASE_URL` (now playing) or both.
   **`secrets.h` is git-ignored — never commit it.**
2. In `knob/knob.ino` set `#define KNOB_WIFI 1` (and `#define KNOB_NOW_PLAYING 1` for now playing), then build.

**Settings, wire format, timings, security notes and troubleshooting: [docs/wifi.md](docs/wifi.md).** In short:
what comes back only changes the screen, never USB or Bluetooth input; use `http://` and IP addresses on your home
network; your Wi-Fi password, URLs and keys end up inside the binary — never share a binary built with your `secrets.h`.

Reserved for later (not handled yet): vendor HID output report byte0 **4** (track text) and **5** (cover piece),
for a possible PC-agent source of now playing.

### Serial commands

Open the serial port (115200) and send one character:

| Key | |
|---|---|
| `l` / `L` | dump the RAM log (last 32 KB / all of 1 MB). Lines are kept while on battery too — plug USB back in before the next deep sleep and send `l` |
| `z` | deep sleep now |
| `m` | memory and Bluetooth state |
| `u` | pretend USB is unplugged (try the Bluetooth path while still seeing the log) |
| `b` / `h` | start BLE now / show BLE report handles |
| `k` | Bluetooth bond store: bonded hosts (+ slot) and subscription (CCCD) records per host |
| `o` | settings: mode order, Scroll direction and colours |
| `s` | screenshot: `python tools/screenshot.py --port COMx -o shot.png` saves the current screen as a PNG (needs `pip install pyserial pillow`) |
| `v` | battery discharge log as CSV (one point every 30 min on battery, last 3 days) — helps tune the battery % curve |

Please attach `l` output (and a screenshot if the screen looks wrong) to bug reports.

## What you need

| | What | Notes |
|---|---|---|
| 1 | **USB-C data cable** | Charge-only cables do not show a COM port. No USB driver is needed (the ESP32-S3 has native USB) |
| 2 | **Arduino IDE 2.x** ([download](https://www.arduino.cc/en/software)) or `arduino-cli` | Tested with arduino-cli 1.5.1 |
| 3 | **ESP32 board package by Espressif, 3.3.x** | IDE: *Boards Manager* → search `esp32` → install *esp32 by Espressif Systems*. Tested 3.3.10 |
| 4 | **LVGL 9.2.2** | IDE: *Library Manager* → search `lvgl` → install **9.2.2** (not 8.x, not 9.3+) |
| 5 | **`lvgl_config/lv_conf.h`** from this repo | Copy it **next to** the `lvgl` library folder: `Documents/Arduino/libraries/lv_conf.h`. Since 1.2.0 it puts the LVGL pool in PSRAM — copy it again if you had the 1.1.0 one |
| 6 | **esptool** | Already included with the ESP32 package: `%LOCALAPPDATA%\Arduino15\packages\esp32\tools\esptool_py\<version>\esptool.exe` (Windows). Or `pip install esptool`. Older versions are called `esptool.py` and spell commands with `_` (`read_flash`, `write_flash`) |
| 7 | Windows PowerShell | Only for `tools/flash.ps1`. On macOS/Linux use the esptool commands below |
| 8 | *(optional)* Python 3 + Pillow (+ Chrome / pyserial) | Only to redraw the cat (`tools/face/make_face.py`, Chrome) or take screenshots (`tools/screenshot.py`, pyserial) |
| 9 | *(optional)* Windows + Python 3.12 | Only for the [PC agent](pc_agent/) (Radial mode) |

## Build

1. Open `knob/knob.ino` in the IDE and pick **ESP32S3 Dev Module** with:
   USB CDC On Boot = **Enabled**, USB Mode = **USB-OTG (TinyUSB)**, Flash Size = **16MB**,
   Partition Scheme = **Custom**, PSRAM = **OPI PSRAM**. (With USB Mode = Hardware CDC the build stops with an error.)
2. **Use the patched Arduino CLI build script** (plain Arduino IDE export omits the mandatory USB Audio IAD patch and may cause Windows Code 10):

```
powershell -NoProfile -ExecutionPolicy Bypass -File tools\build-knob.ps1
```

**USB audio:** Build with the script above rather than the unpatched Arduino USB library. It stages Arduino-ESP32 3.3.10's USB library, applies `tools/usb-uac1-iad.patch`, and explicitly selects it for compilation. This avoids Windows seeing the audio control/streaming interfaces as separate Code 10 devices. Output: `knob/build/patched/knob.ino.bin`. Git and Arduino CLI are required.

`knob/partitions.csv` is picked up automatically (one 6 MB app, no OTA). Output: `knob/build/patched/knob.ino.bin`,
`knob.ino.bootloader.bin`, `knob.ino.partitions.bin` (the IDE's *Export* puts them one folder deeper, in
`knob/build/esp32.esp32.esp32s3/` — use that path below, or `-Bin` for the script).

## Flash

Using the prebuilt release files? Follow [INSTALL.md](INSTALL.md) instead — this section is for your own build.

The IDE's *Upload* button / `arduino-cli upload` does **not** work with this USB setup. Use esptool (or the script).

**1. Download mode.** The stock firmware shows up only as a HID device (no COM port), so the first time you need
the button: switch the knob **off**, push a pin into the **small hole next to the USB-C port** ([photo](INSTALL.md#3-start-the-knob-in-download-mode)) and hold the button inside, switch the
power **on**, let go. A COM port appears (USB JTAG/serial, `303A:1001`). Check with:

```
esptool --port COMx chip-id
```

It should say `ESP32-S3`. The board has a battery, so it **stays** in download mode after unplugging — switch power
off and on to leave it.

**2. Back up your stock firmware — do this.** The seller's download package may contain firmware files, but I have
not checked whether they match what ships on the board, so a backup of your own board is the safe way back:

```
esptool --port COMx read-flash 0 0x1000000 stock_16MB.bin
esptool --port COMx verify-flash 0 stock_16MB.bin
```

If reading stops with `Packet content transfer stopped` / `The chip stopped responding`, add `--no-stub` after
`--port COMx` (slower, about 20 minutes).

**3. First flash over the stock firmware** — the stock partition table is different, so write all three files:

```
esptool --port COMx write-flash 0x0 knob/build/knob.ino.bootloader.bin 0x8000 knob/build/knob.ino.partitions.bin 0x10000 knob/build/knob.ino.bin
```

Then switch power off and on. (`tools\flash.ps1 -RomPort COMx -First` does the same on Windows.)

Tested in 1.2.1: the stock image written back over the whole flash, then this step → boots normally. The release
`knob-<version>-full.bin` is these three files merged into one image for `0x0`.

**4. Later updates — no buttons needed.** The script sends a 1200-baud "touch" to the running firmware, which
reboots into download mode, then writes only the app:

```
powershell -File tools\flash.ps1 -Mac aa:bb:cc:dd:ee:ff
```

`-Mac` (from `esptool --port COMx read-mac`) makes sure the right board is written when several ESP32 boards
are plugged in (they all use the same USB ID). Without the script: download mode, then
`esptool --port COMx write-flash 0x10000 knob/build/knob.ino.bin`.
Settings (mode, Bluetooth pairings) live in NVS and survive updates.

**Restore the stock firmware:** download mode, then `esptool --port COMx write-flash 0 stock_16MB.bin`.

## The cat

`tools/face/cat.html` is the drawing (SVG). `python tools/face/make_face.py` renders it with headless Chrome into
`knob/face_cat.c` (360×360 RGB565). The eyes are drawn by the firmware (`cat_eye` in `knob.ino`) so they can blink.
Make it your own cat.

## For developers

Changing the firmware (by hand or with an AI tool)? Start here:

- [docs/code-map.md](docs/code-map.md) — where things are in `knob.ino`, safety rules, NVS keys, the vendor HID
  protocol, a full add-a-mode checklist, and the traps we already fell into
- [docs/hardware.md](docs/hardware.md) — every pin including unused parts (audio, mic, microSD), memory budget
- [docs/release-build.md](docs/release-build.md) — building a .bin to share without your user name or Wi-Fi
  password inside it

## Changes

Full history with details and upgrade notes: [CHANGELOG.md](CHANGELOG.md).

- **PC agent 0.7.0** (2026-12-05, firmware unchanged) — going to another app **closes a menu the knob opened** (like a
  Windows popup menu), Chrome tab switches are no longer missed, the selected slot is a lighter wedge + thicker arc
  with **colours you pick** (`sel_arc_color` / `sel_fill_color`), and `build_exe.bat` no longer deletes your
  `config.json` when rebuilding.
- **1.4.1** — **pairing fix**: another paired computer that kept reconnecting could hold the knob during the pairing
  window, so the new device never listed it. Now every other host is dropped. Update with the app.bin, no re-pairing.
- **1.4.0** — **optional now playing**: with a build that turns it on, the idle screen shows the album cover, title and
  artist from your own server over Wi-Fi ([docs/wifi.md](docs/wifi.md)). The release binaries leave it off and behave
  like 1.3.2. Update with the app.bin, no re-pairing.
- **1.3.2** — **one click = one step**: a click that doesn't quite pass the detent springs back and closed the switch
  twice (two Shorts skipped, a jump in Excel). That second pulse is now ignored. Update with the app.bin, no re-pairing.
- **1.3.0 + PC agent 0.6.0** — **your own mode list and Scroll direction**: reorder and hide modes, reverse Scroll
  (vertical / horizontal separately) and pick the two Scroll colours. Kept on the knob; set in the agent's settings
  window (**Knob** button) or, without the agent, with a direction button on the Scroll screen. No re-pairing,
  settings kept. Older agents keep working with 1.3.0; agent 0.6.0 with older firmware just greys out the Knob window.
- **1.2.11** — double tap Radial → Scroll no longer misses the second tap: a tap in Radial flashes only the LED ring
  (the screen ring fade was redrawing right when the second tap came), and touch is read every 10 ms instead of 30,
  so very short or very fast taps are seen. **Fix:** one knob detent could count as two (mode list: PC volume →
  one click → Timer); the mode list now moves one item per step. No re-pairing, settings kept.
- **PC agent 0.5.0** (2026-12-03, firmware unchanged) — **sets follow the app**: give a set `"apps": ["POWERPNT.EXE"]`
  and it is chosen when you click PowerPoint; `"*"` = common set for the rest. Knob **battery %** in the tray tooltip
  (Bluetooth) with a low-battery notification at 15 %. Source split into smaller files; behaviour otherwise unchanged.
- **PC agent 0.4.0** (2026-12-02, firmware unchanged) — ``Alt+` `` now **pins** the menu (stays on screen, drag to move;
  knob swipe up unpins). Numeric keypad keys (`numplus`, `num0`…) and mouse wheel keys (`ctrl+wheelup`, `wheelright`…).
  Fix: adjust-slot steps were sent about 0.3 s late. **Changed:** the keyboard-only path (hotkey → wheel → hotkey runs) is gone.
- **1.2.10** — **fix:** pairing a second or third host could silently delete the first host's pairing
  (the bond store was full and the BLE library dropped the oldest host). Slots are never dropped now.
  Serial command `k` shows the bond store. Update recommended if you use Bluetooth with more than one host.
- **1.2.9** — double tap = Scroll ↔ Radial; vertical swipe on Radial is sent to the agent (down = back, up = close).
  No re-pairing needed (same Bluetooth descriptor as 1.2.4). The mode list order is unchanged.
  PC agent 0.3.0: adjust slots (`cw` / `ccw` / `close_s`), vertical swipe.
- **1.2.4** — Radial over Bluetooth (same 63-byte vendor report as USB; **re-pair once**, see Bluetooth above).
  Battery symbol (5 steps) at the bottom of the screen; version and voltage moved under the mode list; battery %
  from a voltage curve instead of a straight line; discharge log (`v`). PC agent 0.2.0: English / Korean UI,
  language files, Bluetooth.
- **1.2.1** — serial command `s` + `tools/screenshot.py` (screenshots over USB), screenshots in this README.
- **1.2.0** — repo renamed (it is a Guition JC3636K718, not the Waveshare knob). Bluetooth LE HID (3 slots),
  Toy, BT and Radial modes, PC agent 0.1.0 (`pc_agent/`), Scroll → Media page (swipe), accel / fine button,
  haptic tick on touch, taps right after turning ignored, mode list confirms the highlighted item on any tap,
  battery voltage, RAM log (`l`). NVS now stores the mode kind (1.1.0 settings carry over).
- **1.1.0** — optional Wi-Fi + HTTP mode.
- **1.0.0** — first release.

## Write-up (Korean)

How this firmware was made — the wrong pins, the BadUSB question, knob feel, the PC agent and more — is written up as a
blog series in Korean: [blog.carls-dev.org](https://blog.carls-dev.org/#knob). There is no English version; the code,
CHANGELOG and docs in this repo are the English reference.

## License

MIT — see `LICENSE`. A few bundled files keep their own licenses (Espressif driver: Apache-2.0, font: OFL 1.1,
ST77916 init table from a Waveshare demo) — see `THIRD_PARTY_NOTICES.md`.

Not affiliated with Guition or Waveshare. Hardware revisions differ; use at your own risk.
