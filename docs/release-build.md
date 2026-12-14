# Building a .bin to share

How the official release files are made, so your own shared builds are clean and reproducible.
Installing a release: [INSTALL.md](../INSTALL.md). Normal build and flash: [README → Build](../README.md#build).

## 1. Why a special build

A normal build puts **your own file paths** into the binary: `assert` messages carry `__FILE__`, so the .bin
contains strings like `C:\Users\<your name>\AppData\Local\Arduino15\...`. Share that and you share your user name.
`-fmacro-prefix-map` rewrites those paths at compile time.

Also: with `KNOB_WIFI 1` your Wi-Fi name and password from `secrets.h` are **inside the binary**. Never share a
Wi-Fi build.

## 2. Steps

Commands are bash (Git Bash on Windows works). Sizes for reference: 1.4.1 app.bin 1,297,072 B, full.bin 1,362,608 B.

1. **Clean copy of the source** — not your working folder (no stray `secrets.h`, no uncommitted edits):
   ```
   git archive --format=tar -o src.tar HEAD
   mkdir src && tar -xf src.tar -C src
   ```
2. **Check** in `src/knob/knob.ino`: `KNOB_WIFI 0`, `KNOB_NOW_PLAYING 0`, and `FW_VERSION` set
   (at most 12 characters — `SET_FW_LEN` in `modes.h`).
3. **USB Audio IAD patch (required):** Stage the ESP32 3.3.10 USB library and apply the repository patch before building. The stock USB library can cause Windows Code 10 on the stereo playback interface:
   ```
   python src/tools/patch_uac1.py "<esp32 3.3.10 core>/libraries/USB" libs/USB
   ```
   Alternatively, on the configured Windows PC use `tools/build-knob.ps1` (already applies the patch and verifies the staged library).

3a. **Libraries:** LVGL **9.2.2** in a folder of its own (`libs/lvgl`), and `src/lvgl_config/lv_conf.h` copied to
   `libs/lv_conf.h`.
4. **Compile** with the prefix maps (forward slashes in the paths; same flags for C and C++):
   ```
   MAP="-fmacro-prefix-map=<Arduino15 folder>=arduino15 -fmacro-prefix-map=<src folder>=src -fmacro-prefix-map=<libs folder>=libs"
   arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default,UploadMode=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=custom,PSRAM=opi \
     --library libs/lvgl --library libs/USB \
     --build-property "compiler.c.extra_flags=$MAP" --build-property "compiler.cpp.extra_flags=$MAP" \
     --warnings default --output-dir build src/knob
   ```
   The Arduino15 folder is `%LOCALAPPDATA%\Arduino15` on Windows, `~/.arduino15` on Linux,
   `~/Library/Arduino15` on macOS. With `--warnings default` the build prints no warnings for `knob/`.
5. **Check the binary for paths and names** — nothing personal may show up:
   ```
   strings build/knob.ino.bin build/knob.ino.bootloader.bin | grep -i -E "users|home/|<your name>|<your wifi name>"
   ```
   One hit for `users` inside an ESP-IDF task message is normal; a path is not.
6. **Symbol check** — see [code-map.md → Safety rules](code-map.md#7-safety-rules).
7. **Make the files.** The app alone, and a full image for first installs:
   ```
   cp build/knob.ino.bin knob-<ver>-app.bin
   esptool --chip esp32s3 merge-bin -o knob-<ver>-full.bin \
     0x0 build/knob.ino.bootloader.bin 0x8000 build/knob.ino.partitions.bin \
     0xe000 <esp32 core>/tools/partitions/boot_app0.bin 0x10000 build/knob.ino.bin
   ```
   No extra `merge-bin` options: the image header then keeps the bootloader's own flash settings (header bytes
   `e9 03 02`). `boot_app0.bin` at 0xe000 matches what the Arduino IDE writes; in our partition table that slot is
   `phy_init`, which the core does not read (`CONFIG_ESP_PHY_INIT_DATA_IN_PARTITION` is not set in its `sdkconfig`).
   Note: `full.bin` also covers the NVS area, so flashing it resets settings and Bluetooth pairings.
8. **Checksums with LF line endings** (`sha256sum -c` fails on CRLF; PowerShell `Set-Content` writes CRLF):
   ```
   sha256sum knob-<ver>-app.bin knob-<ver>-full.bin > SHA256SUMS.txt
   ```
9. **Flash the app.bin you are about to share** onto a knob and boot it once.

## 3. Version bump checklist

`FW_VERSION` in `knob.ino` · `CHANGELOG.md` · the "Changes" list in `README.md` and `README.ko.md` ·
file names in `INSTALL.md` and `INSTALL.ko.md`. The PC agent is versioned separately, in `CHANGELOG.md` only (no version constant in the code).

If the HID descriptor or the GATT table changed, say **"remove and re-pair the knob on every PC"** at the top of the
release notes.
