# Step by step: install the firmware on the knob (Windows)

[한국어](INSTALL.ko.md) · [README](README.md)

No command-line knowledge needed. Follow the steps in order: **copy → paste → check the result**.
When you see the ✅ text at the end of a step, go on. If you see something else, look at [If something goes wrong](#if-something-goes-wrong).

- Device: **Guition JC3636K718** (1.8" round-screen knob). It looks like the Waveshare knob but is a different board.
- Time: 30 minutes to 1 hour (mostly the backup).
- This guide is for Windows 10/11. On macOS/Linux, use the commands in the [README](README.md#flash).

## 0. What you need

- [ ] **USB-C data cable** — a charge-only cable will not work. A cable that can move files between a phone and a PC is fine.
- [ ] **A pin** — a SIM-eject pin or an unfolded paper clip.
- [ ] **About 20 MB free** on the PC (the backup is 16 MB).

## 1. Make a work folder and collect the files

1. In File Explorer open the **C: drive** and make a new folder named **`knob`** → `C:\knob`
2. **Get the firmware**: on the [latest release page](https://github.com/leeyj/guition-jc3636k718-knob-firmware/releases/latest), under *Assets*,
   download these two files into `C:\knob`:
   - `knob-1.4.1-full.bin` (first install)
   - `knob-1.4.1-app.bin` (later updates)
3. **Get the flashing tool (esptool)**: on the [esptool release page](https://github.com/espressif/esptool/releases/latest), under *Assets*,
   download **`esptool-v5.…-windows-amd64.zip`** (the one with `windows-amd64` in its name).
   - Open the zip. Inside the `esptool-windows-amd64` folder, copy **only `esptool.exe`** into `C:\knob`.

✅ `C:\knob` should now hold these 3 files:

```
esptool.exe
knob-1.4.1-app.bin
knob-1.4.1-full.bin
```

> If you cannot see the endings (`.bin`, `.exe`): in Explorer turn on *View → Show → File name extensions*.

## 2. Open a PowerShell window (where you paste the commands)

1. With `C:\knob` open in Explorer, click the **address bar** at the top (where it says `C:\knob`).
2. Type `powershell` there and press **Enter**.
3. A dark (or blue) window opens. Its last line looks like this:

```
PS C:\knob>
```

✅ If you see `PS C:\knob>`, you are ready. **Keep this window open** until you are done.

> **How to paste:** copy a command from a grey box below, then **right-click** inside the PowerShell window — that pastes it. Then press **Enter**.
> Paste **one box at a time**.

## 3. Start the knob in "download mode"

Download mode = the state in which the firmware can be read and written. The screen may be off or frozen — that is normal.

1. Plug the knob into the PC with the USB-C cable.
2. Switch the **power switch (PWR)** on the side **off**.
3. Put the pin into the **small hole just left of the USB-C port** and **keep pressing** the button inside,
4. **switch the power on**, then take the pin out.

<img src="docs/install/buttons.png" width="420" alt="side view: button hole left of the USB-C port (Reset button), power switch (PWR) on the right">

> The hole marked **Reset button** in the photo is that button (people call it reset, but it is really the BOOT button for download mode).
> Photo source: [Guition product page](https://www.guition.com/ko/esp32-display-module/1-8-inch-knob-display), edited (markings added). The colour may differ from yours.

Now see which port number it got:

1. Press **Windows key + X** → **Device Manager**.
2. Open **Ports (COM & LPT)**.
3. Find the new line like **`USB Serial Device (COM5)`**. Remember the **number after COM**.

> Not sure which line? Unplug the cable and plug it back in. The line that disappears and comes back is the knob.
> No **Ports (COM & LPT)** at all, or no new line → [If something goes wrong](#if-something-goes-wrong), item 1.

Paste this into PowerShell, but **change the number in `COM5` to the number you saw**, then Enter:

```
$port = "COM5"
```

(Nothing is printed — that is normal.) Now check the connection:

```
.\esptool.exe --port $port chip-id
```

✅ You should see lines like:

```
Connected to ESP32-S3 on COM5:
Chip type:          ESP32-S3 (QFN56) (revision v0.2)
```

> A line `Warning: ESP32-S3 has no chip ID. Reading MAC address instead.` further down is normal.
> The first run can take a few seconds while antivirus / Windows checks `esptool.exe`.

## 4. Back up the original firmware (do not skip)

**This backup is the only way back to the original state.**

```
.\esptool.exe --port $port read-flash 0 0x1000000 stock_16MB.bin
```

A percentage counts up for a few minutes. **Do not unplug the cable or switch the power off until it finishes.**

✅ Near the end you should see:

```
Read 16777216 bytes from 0x00000000 ...
```

> If it stops with `Packet content transfer stopped` or `The chip stopped responding`:
> do step 3, items 1–4 again, then paste the **slow method** below. It takes 15–20 minutes.
>
> ```
> .\esptool.exe --port $port --no-stub read-flash 0 0x1000000 stock_16MB.bin
> ```

Now check that the backup is good:

```
.\esptool.exe --port $port verify-flash 0 stock_16MB.bin
```

✅ You must see:

```
Verification successful (digest matched).
```

> **If you do not see this line, do not go on to step 5.** Do step 4 again from the start.

Finally, **also copy `C:\knob\stock_16MB.bin`** (16,384 KB) to a USB stick or cloud storage.

## 5. Install the new firmware

```
.\esptool.exe --port $port write-flash 0 knob-1.4.1-full.bin
```

Takes 10 seconds to 1 minute. Do not unplug the cable until it finishes.

✅ When you see:

```
Hash of data verified.
Hard resetting via RTS pin...
```

and the knob restarts by itself and shows the **PC volume screen**, it worked.

<img src="docs/screens/pc-volume.png" width="200" alt="screen right after install: PC volume">

- If the screen does not change, switch the power off and on.
- **Long-press** the screen for the mode list. How to use it: see the [README](README.md).
- It is normal that the COM number in Device Manager changes (the new firmware shows up under another number).

You can close the PowerShell window now. 🎉

## Later: update to a new version

Your settings (mode, Bluetooth pairings) are kept.

1. Download the new **`knob-…-app.bin`** from the release page into `C:\knob`.
2. Open PowerShell in `C:\knob` as in step 2.
3. Start download mode as in step 3, check the number in Device Manager again and paste `$port = "COM…"` (the number may have changed).
4. Paste this, **with the file name changed to the file you downloaded**:

```
.\esptool.exe --port $port write-flash 0x10000 knob-1.4.1-app.bin
```

✅ `Hash of data verified.` and the knob restarts — done.

> Note: updates use the **`-app.bin`** file at address **`0x10000`**. Using `-full.bin` instead clears your settings (nothing breaks).

## Go back to the original firmware

1. Open PowerShell in `C:\knob` as in step 2 (`stock_16MB.bin` must be in this folder).
2. Start download mode as in step 3 and paste `$port = "COM…"`.
3. Paste:

```
.\esptool.exe --port $port write-flash 0 stock_16MB.bin
```

✅ After `Hash of data verified.`, **switch the power off and on.** The original screen comes back.
(The original firmware does not show up under Ports in Device Manager — that is normal.)

## If something goes wrong

| What you see | What to do |
|---|---|
| 1. No new `USB Serial Device` in Device Manager | Try another (data) cable or another USB port on the PC. Do step 3 again from the start: power off → hold the button in the hole next to USB-C → power on |
| 2. `'.\esptool.exe' is not recognized …` | `esptool.exe` is not in `C:\knob`, or PowerShell was opened in another folder. Check that the window line starts with `PS C:\knob>` |
| 3. `could not open port` / `Access is denied` | Wrong number in `$port`, or another program (Arduino IDE, a serial monitor …) is using the port. Close it and check the number again |
| 4. `Failed to connect` / `No serial data received` | The knob is not in download mode. Do step 3, items 1–4 again |
| 5. Strange errors on every command after opening a new PowerShell window | A new window needs `$port = "COM…"` pasted again |
| 6. Cable came out / error while writing | Don't panic. Start download mode as in step 3 and paste **the same command again** |
| 7. Black screen after installing | Switch the power off and on. If that does not help, do step 5 again |
| 8. Any other error | Copy all the text in the PowerShell window and send it as an [issue](https://github.com/leeyj/guition-jc3636k718-knob-firmware/issues) |

### (Optional) Check that the downloaded file is correct

Open `SHA256SUMS.txt` from the release page, then in PowerShell:

```
Get-FileHash knob-1.4.1-full.bin
```

The long text (Hash) must match the line for the same file in `SHA256SUMS.txt` (upper/lower case does not matter).
