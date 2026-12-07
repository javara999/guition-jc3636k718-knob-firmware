# Experimental USB audio output (1.3.2a1)

This local fork of leeyj/guition-jc3636k718-knob-firmware adds USB Audio Class playback while retaining the existing HID, CDC and BLE interfaces. It is not an official upstream release.

## Hardware and limits

- Target: Guition JC3636K718 family (ESP32-S3, 16 MB flash, 8 MB OPI PSRAM).
- Candidate PCM5100A I2S pins, based on the JC3636K718C reference: BCLK GPIO3, LRCLK GPIO45, DOUT GPIO42, active-high DAC unmute GPIO46. Confirm exact board revision before flashing.
- USB UAC1 playback only: 48 kHz, stereo, 16-bit PCM; no microphone endpoint, no Bluetooth audio.
- Host volume and mute applied in software; unity gain (0 dB fixed attenuation, from 1.3.2a8; a7 used -3 dB, a5/a6 used approximately -12 dB, earlier builds used 1/32). DAC remains muted when the USB link is inactive or PCM is absent. Actual analog output and load rating depend on the hardware.
- PCM5100A is a line-output DAC rated for loads >= 1 kOhm. Use a high-impedance line input or external headphone amplifier for initial tests. Do not attach low-impedance headphones directly until the actual jack and buffer circuit are verified.
- No automatic jack detection is implemented; GPIO46 is a DAC mute signal, not an insertion detector. Select the USB playback device in Windows. The output path and all existing HID/BLE/UI functionality require device testing.
- References: https://github.com/MichalZaniewicz/esphome-guition-jc3636k718c-va and https://www.ti.com/product/PCM5100A

## Build

Arduino CLI 1.5.1, Arduino ESP32 3.3.10, LVGL 9.2.2 with the upstream lv_conf.h.
On mcpderekpc:

```powershell
cd E:\00_AI\guition-jc3636k718-knob-firmware
C:\ESP32-Knob\tools\arduino-cli.exe --config-file C:\ESP32-Knob\arduino-cli.yaml compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default,UploadMode=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=custom,PSRAM=opi --output-dir knob/build knob
```

## Bench test checklist

1. Keep the verified stock 16 MB backup and the known-working v1.3.2 release binaries outside this Git repository.
2. Disconnect headphones before any experimental flash. Check the actual audio-output circuit and pin mapping.
3. Flash only the application at 0x10000 if the existing v1.3.2 partition layout is unchanged; otherwise follow upstream INSTALL.md. Confirm the chip MAC and ROM COM port first.
4. Reboot. Check the serial log for audio initialization, I2C, UI and memory, and Device Manager for both USB audio and HID/CDC.
5. With a high-impedance input, select Desk Knob Audio in Windows and test low-volume stereo playback and mute. Check for glitches, underruns, sleep/resume, hotplug and BLE coexistence.
6. Restore v1.3.2 app.bin at 0x10000 if the test fails (use the original partition layout). The full factory backup is available separately if a complete restoration is needed.

No device flash or headphone compatibility is implied by a successful source build.

## PC volume gauge (1.3.2a2)

The PC Volume mode displays the actual default playback endpoint master volume
(0-100 percent), a persistent 270-degree ring, and mute status. Run the updated
PC Agent in the interactive Windows session. It reads the default endpoint
(eRender/eConsole) via Core Audio every 200 ms, sends changes immediately and
refreshes unchanged values once per second. Both USB and BLE use the existing
vendor HID descriptor and a backward-compatible heartbeat. The numeric gauge
is cleared after 2.5 seconds without valid telemetry. The agent reads volume
only; it does not change the default audio endpoint. Volume keys and play/pause
continue to work without the agent; other modes and the idle face are unchanged.

## PC/3.5mm output switching and UAC1 composite fix (1.3.2a3)

Windows enumerated the original AudioControl and AudioStreaming interfaces as
separate broken devices (Code 10). Arduino-ESP32 3.3.10 UAC1 playback lacks an
Interface Association Descriptor in its composite configuration. See
https://github.com/espressif/arduino-esp32/issues/12996 and Microsoft's USB IAD
documentation. The project now builds with an isolated USB library copy:
the stereo speaker function receives an 8-byte IAD and matching descriptor
length, and its interface name is Desk Knob Audio. The installed core remains
unchanged.

Build this version using the patched library, not the unpatched build command
above. For the existing Windows build environment:

```powershell
cd E:\00_AI\guition-jc3636k718-knob-firmware
C:\ESP32-Knob\.venv\Scripts\python.exe tools\patch_uac1.py C:\ESP32-Knob\arduino\data\packages\esp32\hardware\esp32\3.3.10\libraries\USB C:\ESP32-Knob\patched-libs\USB
C:\ESP32-Knob\tools\arduino-cli.exe --config-file C:\ESP32-Knob\arduino-cli.yaml compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default,UploadMode=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=custom,PSRAM=opi --library C:/ESP32-Knob/patched-libs/USB --output-dir knob/build/a3 knob
```

The PC Volume page now requests a route toggle on a short tap (USB only).
Play/pause remains available on the Media page; rotation and mute stay intact.
The PC Agent selects the unique active Desk Knob Audio render endpoint and
remembers/restores the previous console and multimedia render endpoints.
Communication defaults and app-specific device overrides are not modified.
Windows default switching uses undocumented IPolicyConfig; the Agent checks
the result and refuses to switch to an unavailable or ambiguous endpoint.
The display reflects Windows routing: PC, 3.5mm, USB not ready or Route error.
No switch is made on Agent startup. The last normal output is stored under
the interactive user's LocalAppData/desk_agent/audio-route.json so restarting
the Agent does not lose the original route. No automatic jack detection is
implemented. This build still needs Windows enumeration and actual high-
impedance line-output tests; do not plug in low-impedance headphones until
the hardware has been verified. See version-specific output gain notes below.

Agent tests: python -m unittest discover -s pc_agent/tests -v

## Volume gestures (1.3.2a4)

The mode label is now Volume (mode ID 0 unchanged). A single screen tap sends
play/pause after the existing 400 ms double-tap window. Two taps within that
window send only the audio route toggle, never play/pause. The USB connection
and current PC Agent route telemetry are required for switching; the standard
play/pause HID key also works on BLE and without the agent. Knob movement,
mute, swipes, menu entry, and link/mode changes cancel a pending single tap.
All earlier a3 USB descriptor fixes and route-state feedback are retained.
Build with the same patched USB library as a3, using output-dir knob/build/a4.

### Windows endpoint identification fix (PC Agent only)

Windows can retain the old TinyUSB UAC1 adapter name. Identify the physical
USB composite device via its PnP parent chain and match the serial number
reported by HID. The preferred display name is Desk Knob Audio, but cached
or user-edited audio endpoint names no longer prevent switching. If HID does
not report a serial, require an unambiguous ESP32 USB endpoint with a known
audio name. Windows playback-device names can be edited via Sound settings
or the General tab of the endpoint properties in mmsys.cpl.

### Output level adjustment (1.3.2a5)

The initial bench build divided all PCM samples by 32 after applying the
host volume and mute. Reduce this divisor to 4, increasing the digital
output amplitude by 8x (approximately +18 dB) while retaining 12 dB
of digital attenuation. Windows volume/mute controls still apply.
This is not a headphone current limit; the actual analog jack and load
capability remain to be verified. Disconnect headphones for the flash,
set the knob playback endpoint to a low volume, and test with a suitable
high-impedance line input or external headphone amplifier first.
Build with the existing patched USB library into knob/build/a5.

### Default playback endpoint volume control (1.3.2a6)

For USB with a compatible PC Agent, rotary steps and the mute button send
explicit endpoint commands rather than Consumer Control volume keys.
The agent resolves the current default eConsole render endpoint for both
control and telemetry. Each detent changes its master scalar by 2 percentage
points, clamped to 0..100. Mute is handled on the same endpoint; adjusting
volume does not explicitly unmute. The LCD uses confirmed read-back.
Communication and application-specific endpoint routes are not altered.
The Windows hardware-key volume overlay is not guaranteed for direct
endpoint adjustment. Older agents, BLE and disconnected-agent operation
retain ordinary HID volume/mute keys. Capability is negotiated using byte 8
of the existing heartbeat; event kinds 7 and 8 carry volume step and mute.
This build includes the a5 output level adjustment.
Build with the same patched USB library into knob/build/a6.

### Output level adjustment (1.3.2a7)

Per user request, increase the PCM ceiling to -3 dB using a Q15 gain
of 23198/32768. This is approximately 70.8% of the original amplitude,
2.832 times the a6 level (+9.04 dB). Host volume and mute remain applied.
Use 32-bit intermediate multiplication and signed division for both
channels; no digital clipping occurs from the attenuation.
The actual analog jack load rating is still unverified. Disconnect
headphones before flashing; test at low volume with a verified suitable
load or an external headphone amplifier. This is not a hardware current limit.
Build with the same patched USB library into knob/build/a7.

### Output level adjustment (1.3.2a8)

Remove the additional fixed PCM attenuation entirely (0 dB unity gain).
The output is approximately 1.413 times the a7 amplitude (+3 dB) at the
same host volume setting. Host volume and mute continue to be applied via
USBAudioCard::applyVolume; no amplification or additional PCM scaling is used.
Existing USB routing, volume control, and LCD synchronization are unchanged.
The analog jack load rating remains unverified. Disconnect headphones before
flashing; start at a low volume into a suitable line input or headphone
amplifier. Unity digital gain does not imply headphone drive capability.
Build with the same patched USB library into knob/build/a8.

### Browser auto scroll (1.3.2a9)

PC Agent settings > Auto Scroll enables a local list of DNS domains
(including subdomains). The foreground Chromium window's native address
bar is read using Windows UI Automation. No browser extension, network
request, keystroke injection or history collection is needed. If the
address cannot be read, the match is false. Only the match bit (byte 9
of the existing heartbeat) is sent over USB. The private domain list
lives in browser-scroll.local.json, excluded from Git.
The temporary Scroll mode restores the previous mode/page on leaving
the matching site or loss of the agent; selecting a mode manually or
changing the Scroll/Media page overrides automation until leaving the
matching site. Timer, Toy, BT, pairing and open mode menus are protected.
Firmware 1.3.2a9 and the updated PC Agent are both required.

### LCD idle cat and blanking (1.3.2a11)

After 60 seconds without meaningful activity, show the animated cat.
After 180 seconds total, turn off the LCD backlight on USB or battery. The LCD
controller and touch remain active; USB/BLE are not disconnected by
backlight blanking. The first touch or turn wakes the screen only.
Actual nonzero USB PCM after volume/mute scaling, host volume/mute/route
changes, automatic mode changes, settings requests and link changes
count as activity. Repeated identical heartbeats and silent PCM do not.
Running/ringing timers, open menus and pairing keep the display awake.
Battery-only dimming at 30 seconds and deep sleep at 3 minutes remain.
