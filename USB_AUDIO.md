# Experimental USB audio output (1.3.2a1)

This local fork of leeyj/guition-jc3636k718-knob-firmware adds USB Audio Class playback while retaining the existing HID, CDC and BLE interfaces. It is not an official upstream release.

## Hardware and limits

- Target: Guition JC3636K718 family (ESP32-S3, 16 MB flash, 8 MB OPI PSRAM).
- Candidate PCM5100A I2S pins, based on the JC3636K718C reference: BCLK GPIO3, LRCLK GPIO45, DOUT GPIO42, active-high DAC unmute GPIO46. Confirm exact board revision before flashing.
- USB UAC1 playback only: 48 kHz, stereo, 16-bit PCM; no microphone endpoint, no Bluetooth audio.
- Host volume and mute applied in software; experimental fixed 1/32 amplitude ceiling (about -30 dB). DAC remains muted when the USB link is inactive or PCM is absent. This ceiling is not a substitute for hardware load protection.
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
