# Notes for AI coding agents

Firmware for the Guition JC3636K718 knob (ESP32-S3, Arduino core 3.3.x, LVGL 9.2.2) plus a Windows PC agent
(`pc_agent/`, Python). Not the Waveshare knob — different pins.

Read first: [docs/code-map.md](docs/code-map.md) (map of `knob/knob.ino`, safety rules, traps),
[docs/hardware.md](docs/hardware.md) (pins, memory). Build: README → Build. Sharing a .bin: [docs/release-build.md](docs/release-build.md).

Do not break these without the user saying so:

- **No keyboard HID.** The device sends volume / media keys, wheel and vendor events only. Shortcuts are done by
  the PC agent (Radial mode).
- **PC input only from a hand action** (knob, tap, swipe). Network data and PC → knob reports never cause input.
- **No OTA, no listening ports.** Wi-Fi (off by default) only makes outgoing requests.
- **Never renumber `ModeKind`** — NVS stores the kind. A stored mode order in NVS overrides `MODES[]`.
- **Internal / DMA RAM is nearly full** because of BLE. Do not enlarge the LCD draw buffers; put big buffers in PSRAM.
  Keep BLE init before the display in `setup()`, keep `bleInUse()` and the USB CDC wait.
- Changing the HID report descriptor or the GATT table makes every paired PC re-pair — say so in the change notes.
- Handle a new mode explicitly in the `loop()` knob branch, `tap_cb` and `apply_mode` (unhandled kinds behave like
  Scroll). On a knob with a stored mode order a new mode starts hidden — see code-map.md §4.

## Dual-remote synchronization (project policy)

- **Every knob firmware, PC agent, test, documentation or build-tool change MUST be pushed to both remotes** after checks: GitHub `https://github.com/javara999/guition-jc3636k718-knob-firmware.git` and Gitea `https://gitea.derekkoo.win/javara999/guition-jc3636k718-knob-usb-audio.git`.
- Use `github` and `gitea` remote names; preserve the upstream `origin` (leeyj) without pushing there. Keep both `main` branches on the **exact same commit SHA**. Use `tools/push-both.ps1` on the configured Windows PC, or the equivalent verified sequence. Never force-push or overwrite a remote's independent work.
- Always fetch and check both remotes before integrating changes. If they diverge, merge first and resolve conflicts while keeping functionality on both sides. Run tests and build, commit, push both, then compare `refs/heads/main` from both remotes and report any failure/partial push. Do not claim both are synchronized until hashes match.
- The currently flashed physical knob may run a different firmware version from the merged source. Do not flash merely to synchronize source repos; flash only when requested and after building and validating the image.

Checks after a change: build (no new warnings), the symbol check in code-map.md §7, then on a real knob:
turn / tap / long press / swipe, sleep and wake, USB and Bluetooth.
