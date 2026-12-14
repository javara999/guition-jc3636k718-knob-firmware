# Hardware notes — Guition JC3636K718

Everything we know about the board, including the parts this firmware does **not** use.
Short version of the pins the firmware uses: [README → Pins](../README.md#pins-verified-on-hardware).
한국어: [hardware.ko.md](hardware.ko.md)

**Source column:** *verified* = the firmware drives it and it works on our unit · *measured* = probed on our unit,
not used by the firmware · *vendor* = from the seller's schematic / example only, **not tested by us**.
Boards are sold in several revisions — check yours first ([README → Check your board](../README.md#check-your-board)).

## 1. Board

| | |
|---|---|
| MCU | ESP32-S3R8 (8 MB octal PSRAM), 16 MB flash. **One chip** — USB-C goes straight to the S3's native USB (no USB-UART bridge, no second MCU) |
| Display | 1.8" round 360×360, ST77916 over QSPI. Areas must start on even and end on odd pixels |
| Touch | CST816 at I2C 0x15 |
| Knob | **two direction switches**, not a quadrature encoder. 31 detents per turn, no push button |
| Haptics | DRV2605L at I2C 0x5A, LRA motor (library 6 feels best). EN tied to 3V3, IN/TRIG tied to GND → I2C only |
| LED ring | 12× WS2812 under the case, GRB order, 100 Ω in the data line |
| Battery | Li-ion with on-board charger. Voltage readable on GPIO 6. Charge status is **not** readable (only a LED on the bottom board) |
| Buttons | No reset button: the side power slide switch (PWR) is the reset. BOOT button inside the small hole left of the USB-C port |

## 2. Pins (all)

| GPIO | Signal | Source | This firmware |
|---|---|---|---|
| 0 | LED ring data **and** BOOT button (to GND, 10 k pull-up). Strapping pin | verified | LED ring. Held high in deep sleep |
| 1 / 2 | Knob clockwise / counter-clockwise switch (10 k pull-ups) | verified | used |
| 3 / 45 / 42 | Audio I2S BCK / WS / DOUT → PCM5100A DAC → 3.5 mm jack | vendor | **not used** |
| 4 / 5 | PDM microphone DATA / CLK | vendor | **not used** |
| 6 | Battery voltage ADC = VCC_OUT ÷ 2 (10 k / 10 k) | verified | used |
| 7 / 8 | Touch INT / RST | verified | used |
| 9 / 10 | I2C SDA / SCL (touch + haptics share the bus, 2.2 k pull-ups) | verified | used |
| 11 / 12 | LCD QSPI CLK / CS | verified | used |
| 13–16 | LCD QSPI D0–D3 | verified | used |
| 17 | LCD RST | verified | used |
| 18 | LCD TE (tearing effect) | vendor | not used (no visible tearing) |
| 19 / 20 | USB D- / D+ (native USB) | verified | TinyUSB CDC + HID |
| 21 | Backlight (AO3400, high = on) | verified | LEDC PWM |
| 38 / 39 / 40 | microSD CMD / CLK / D0 | measured (1-bit mode works) | not used |
| 41 / 48 / 47 | microSD D1 / D2 / D3 (10 k pull-ups) | vendor | not used |
| 46 | Audio: speaker amp (NS4150B) enable per the schematic; another project drives it high as DAC mute release. Strapping pin | vendor | not used |
| 43 / 44 | UART0 TX / RX → test pads on the bottom board | vendor | not used |

Cautions:
- **GPIO 0 and 46 are strapping pins.** The schematic notes: no pull-up on 45 / 46. GPIO 0 low at reset = download mode.
- Deep-sleep wake pins must be RTC-capable (GPIO 0–21 on the S3). The firmware wakes on the knob (1 / 2) and touch INT (7).
- Avoid 19 / 20 (USB) and the flash / PSRAM pins (26–37 on the S3R8) when porting.

## 3. What is there, what is used

| Part | Status |
|---|---|
| Display, touch, knob, haptics, LED ring, battery voltage, deep sleep | used |
| USB HID (Consumer Control + wheel + vendor) and CDC | used |
| Bluetooth LE | used (HID). The S3 has **no Bluetooth Classic** → no A2DP audio |
| Wi-Fi | optional, off by default (`KNOB_WIFI`) |
| microSD | works (1-bit tested), not used |
| Microphone, 3.5 mm DAC output | wired per the schematic, **not tested by us** |
| Speaker | amp and connector footprint exist, **no speaker fitted** and no sound holes in the case |
| Charge status | not wired to any GPIO |
| Second encoder | footprint on the main board, not wired to any GPIO |
| Keyboard HID, OTA, listening sockets | left out on purpose (see [code-map.md → Safety rules](code-map.md#7-safety-rules)) |

## 4. Battery

- GPIO 6 reads VCC_OUT ÷ 2. On USB power it reads ≈ 4.4 V (charger output); on battery ≈ 4.1 V when full.
  The firmware treats ≥ 4.3 V as "USB powered" (`BAT_USB_MV` in `knob.ino`).
- Battery % (`bat_pct` in `knob.ino`) uses a provisional table (`BAT_MV` / `BAT_PCT`) from the vendor's sample
  firmware, marked there as unfinished. Not calibrated on our unit — serial `v` dumps a discharge log to fit a real one.

## 5. Memory budget

| | Size | Notes |
|---|---|---|
| Internal RAM | see serial `m` | Tight. Starting BLE took ≈ 83 KB of internal RAM on our unit (serial `m` before / after) |
| DMA-capable internal RAM | small | LCD draw buffers: 24 lines × 2 (17 KB each). **Do not enlarge** — BLE start fails or USB serial dies |
| PSRAM (octal) | 8 MB | LVGL pool (`lvgl_config/lv_conf.h`), RAM log 1 MB, Wi-Fi task stacks |
| Flash | 16 MB | `knob/partitions.csv`: NVS 20 KB · one 6 MB app (no OTA) · `ffat` 9.9 MB (unused) · coredump 64 KB |
| App size | 1.4.1: 1.30 MB of 6 MB | `KNOB_WIFI 0` release build. A Wi-Fi build was ≈ 0.65 MB bigger when we measured (1.2.11) |

Serial `m` prints internal / DMA / PSRAM free and the lowest-ever internal free. When something odd happens
(white or green screen, BLE will not start, USB serial vanishes), check the lowest internal / DMA free first.
