# PC agent — radial menu for the knob (Windows)

Firmware a13 and later: vertical swipes switch knob modes; leaving Radial closes the PC menu. The vertical-swipe controls below apply to legacy firmware through a12.

**3.5 mm output safety:** When switching from a PC speaker to the knob's headphone/line-out jack, the agent first caps the knob's independent Windows playback level at **25%** (or the current PC level if lower). If it cannot confirm the safe volume, the switch is canceled. PC volume is unchanged. On agent connection or after leaving the jack, the knob endpoint is pre-armed at 25% or below; once you have switched, you can adjust it normally. This safety guard works in the agent and does not require a firmware update.

**Version 0.7.0** · [한국어](README.ko.md)

<img src="../docs/screens/agent-in-use.png" width="640" alt="radial menu over PowerPoint">

Turn the knob in **Radial** mode and a round menu of shortcuts opens on your PC screen.
Turn to choose, tap the knob screen to run, swipe sideways on the knob to switch sets
(e.g. "PowerPoint align" / "Excel"). An **adjust slot** (e.g. zoom) stays open after the tap: every knob step
sends its key, so you can zoom, resize or nudge without reopening the menu. The hotkey (``Alt+` ``) **pins** the menu:
it stays on screen (drag it anywhere) while you pick and run slots with the knob.
Sets can follow the app you are in: click PowerPoint and the knob gets the PowerPoint set
(see [Set per app](#set-per-app-auto-switching)).

```
knob (Radial mode)  --vendor HID over USB or Bluetooth: turn / tap / swipe events-->  pc_agent  --keys from config.json-->  active app
```

- The knob sends **events only**, never keys. Which keys are sent is decided by your `config.json` on the PC.
- Radial works over **USB or Bluetooth** (Bluetooth needs knob firmware 1.2.4). The knob name turns grey,
  `Radial (no agent)`, while the agent is not running; `Radial  BT` = connected over Bluetooth.
- **Already paired before 1.2.4?** Windows keeps the old Bluetooth descriptor: remove **Desk Knob** in Windows
  Bluetooth settings, forget the slot on the knob (BT mode → trash), and pair again. Until then Radial works over USB only.
- English and Korean UI (see [Language](#language)).

## Requirements

- Windows 11 (Windows 10 not tested)
- Python 3.12 (to run from source or to build the exe)
- Knob firmware 1.2.0 or later (the `Radial` mode over USB), 1.2.4 or later for Bluetooth,
  1.2.9 or later for vertical swipes (back / close). Older firmware just does not send them; everything else works
- Settings window: Microsoft Edge WebView2 runtime (preinstalled on Windows 11)

## Run from source

```
cd pc_agent
py -3.12 -m pip install -r requirements.txt
pythonw agent.py          # normal use: no console, tray icon. Output goes to agent.log (rotated at 1 MB)
python agent.py           # debugging: output in the console, Ctrl+C to quit
python config_editor.py   # settings window. Saving makes a running agent reload within 1 s
python hid_log.py         # print knob events only (sends no keys). --list = list the HID collections
```

- First start: if there is no `config.json`, it is copied from the sample for your Windows language
  (`config.ko.json.sample` for Korean, otherwise `config.json.sample`; example sets for PowerPoint and Excel
  plus a common set for every other app).
- Tray icon: left click = settings, right click = menu (current set, hotkey, knob connected or not,
  open settings, reload settings, quit). Windows 11 hides new icons under `^` — drag it onto the taskbar.
- Tray tooltip: current set · knob state · **knob battery %** when the knob is paired over Bluetooth
  (`(last seen)` while it is away). At 15 % or less a Windows notification appears once; it re-arms above 20 %.
  The value is what Windows already reads from the knob's Bluetooth battery service — nothing is shown over USB only.
- Only one agent at a time (a second one shows "already running" and exits).
- `t0_mouse.py` is the menu without the knob (for testing: it can open, pin and choose, but not run). Do not run it
  together with `agent.py` (same hotkey).

### Using it

| Input | Menu closed | Menu open |
|---|---|---|
| knob turn | open | move selection (clockwise = next) |
| knob tap | nothing | run the selected slot |
| knob swipe sideways | open with the next / previous set | switch set |
| knob swipe down | — | close (in adjust mode: back to the menu) |
| knob swipe up | — | close |
| ``Alt+` `` | open **pinned** | pin it (if pinned: unpin and close) |
| mouse wheel | — | move selection |
| `Esc` / `idle_close_s` without input | — | close |

On start the first set is used (with auto switching: the set for the app in front); the current set is not saved.
Swipe: finger left = next set, right = previous (wraps).

**Adjust mode** (running an adjust slot — the menu shows only that slot, with ‹ › on the sides):

| Input | Adjust mode |
|---|---|
| knob turn | clockwise = `cw` keys, counter-clockwise = `ccw` keys, one step = one key press |
| knob tap / swipe sideways | done (close) |
| knob swipe down | back to the menu, same slot selected |
| knob swipe up | close |
| mouse wheel | down = `cw`, up = `ccw` |
| ``Alt+` `` | pin (stays in adjust mode) |
| `Esc` / `close_s` without input | close |

Turning fast queues at most 8 steps (sent 20 ms apart); turning the other way drops the steps still queued.

**Pinned menu** (``Alt+` ``) — for work where you keep coming back to the menu (e.g. align, zoom, align again):

| Input | Pinned |
|---|---|
| knob turn / tap | choose / run — the menu stays open after running |
| knob swipe sideways | switch set |
| knob swipe up | unpin and close (also from adjust mode) |
| knob swipe down | nothing (in adjust mode: back to the menu) |
| knob tap / swipe sideways in adjust mode | back to the menu |
| mouse: drag the circle | move it; the place is remembered (`state.json`) for the next pin |
| mouse wheel over the circle | choose (in adjust mode: adjust) |
| ``Alt+` `` | unpin and close |

While pinned there is no auto close, `Esc` is left to your apps, and the mouse wheel elsewhere is not taken.
Dragging the circle can take the focus or selection away from the app — select again after moving it.

### Set per app (auto switching)

Give a set the apps it is for, and the agent switches to it when you click such an app:

```json
{"name": "PowerPoint align", "apps": ["POWERPNT.EXE"], "slots": [...]}
{"name": "Common", "apps": ["*"], "slots": [...]}
```

- An app no set lists gets the `"*"` set (the common set; at most one). No common set = the current set stays.
- A set you switched to by hand (swipe) stays **until you go to another app** — going through the taskbar or
  Alt+Tab and back to the same app keeps it.
- Ignored (no switch): taskbar, desktop, Start, search, Alt+Tab, notifications, Snipping Tool, lock / UAC screens,
  the agent and its settings window. Of `explorer.exe` only File Explorer windows count. Store apps count as the app
  inside the frame, not `ApplicationFrameHost.exe`.
- **The menu belongs to the app it was opened for** (0.7.0, like a Windows popup menu): going to another app closes
  a menu the knob opened (adjust mode included). A pinned menu leaves adjust mode and redraws with the new set in
  place. Only dragging the pinned menu makes the switch wait until you drop it.
- A taskbar click can report the old foreground window a few ms late; the agent asks Windows for the real foreground
  window each time (0.7.0 — before, Chrome tab switches could be missed until the next app change). `agent.log`
  notes `foreground event X is stale, now Y` when that happens.
- Foreground changes come from `SetWinEventHook` (no polling). `agent.log` notes `[auto] set -> <set> (<exe>)`.
- No set has `apps` / `titles` = auto switching is off (configs from 0.4.0 work as before).

### Knob settings (firmware 1.3.0+)

- **Mode transition (a14+)**: choose disc rotation (default), vertical slide, or off; click Apply to knob to save it on the device.

The settings window's **Knob** button opens the settings kept on the knob itself (not in `config.json`):

- **Mode list**: order (▲▼) and which modes show. BT always stays (pairing needs it).
- **Scroll**: reverse vertical (clockwise = up) / horizontal (clockwise = left), and the two ring colours.
- **Apply to knob** writes them; the knob checks them and answers with what it now has. It is read again
  each time the window opens (another PC, or the knob's own button, may have changed it).
- While this agent runs, the knob hides its own direction button on the Scroll screen — this window is then
  the only place to change the direction.
- Older firmware does not answer: the window says so and stays locked.

## Build an exe (PCs without Python)

```
build_exe.bat            # dist\desk_agent\desk_agent.exe  (folder, ~20 MB) - recommended
build_exe.bat onefile    # dist\desk_agent.exe               (single file, ~10 MB)
```

- Installs pinned versions into a temporary venv, builds with `desk_agent.spec`, deletes the venv.
- Rebuilding keeps your `config.json`, `usage_log.csv`, `agent.log` and `state.json` in `dist\desk_agent`
  (0.7.0 — before, a rebuild deleted them).
- One exe does both: `desk_agent.exe` = agent (tray), `desk_agent.exe --settings` = settings window.
- Files it writes live **next to the exe**: `config.json`, `usage_log.csv`, `agent.log`.
  If that folder is not writable (e.g. Program Files): `%LOCALAPPDATA%\desk_agent`.
- Start at login: put a shortcut in `shell:startup`.
- The exe is **not signed**. SmartScreen may warn about a downloaded copy, and security software (EDR etc.)
  may block it. Building it yourself from this source is the intended way; no prebuilt exe is published (yet).
- The folder build does not unpack to `%TEMP%` at start, which security software tends to like better.

## config.json

**Any key or key sequence can go on a slot** — that is the point of the agent. Record it in the settings window
(press the keys) or type it; the preview on the right shows the menu as it will look.

<img src="../docs/screens/agent-settings.png" width="760" alt="settings window: sets, slots with icon, name and keys, live preview">

Edit with the settings window, or by hand (a running agent reloads within 1 s; on an error the previous settings stay).

```json
{"label": "Screenshot", "icon": "E722", "keys": "win+shift+s"}
```

An **adjust slot** has `cw` + `ccw` instead of `keys` (in the settings window: the slot's **Shortcut / Adjust** choice):

```json
{"label": "Zoom", "icon": "E8A3", "cw": "ctrl+=", "ccw": "ctrl+-", "close_s": 5}
```

- `cw` / `ccw` — keys for one clockwise / counter-clockwise step (same syntax as `keys`). A slot has either `keys` or both.
- `close_s` — adjust mode closes after this many seconds without input (0.5..60). Leave it out = `idle_close_s`.
- A set can mix shortcut and adjust slots.

- `label` — shown in the middle. Long labels get a smaller font (keep it short).
- `keys` — `+` = together, `,` = one after another. E.g. `ctrl+shift+l`, `alt,h,o,i` (Office ribbon keys)
  - modifiers: `ctrl` `shift` `alt` `win`
  - named keys: `space enter tab esc backspace delete insert home end pgup pgdn left up right down f1`..`f24` `apps`
  - numeric keypad: `num0`..`num9`, `numplus` `numminus` `numstar` `numslash` `numdot` (also `numadd` `numsub`
    `nummul` `numdiv` `numdec`). Some apps only take these, e.g. Paint brush size = `ctrl+numplus` / `ctrl+numminus`.
    The settings window records them when you press the keypad keys
  - mouse wheel: `wheelup` `wheeldown` `wheelleft` `wheelright` — one notch, sent to the window **under the mouse
    pointer** (not the focused one). E.g. PowerPoint zoom only works with Ctrl + wheel:
    `"cw": "ctrl+wheelup", "ccw": "ctrl+wheeldown"`; Excel sideways = `wheelright` / `wheelleft`. Not allowed in `hotkey`
  - symbols: `=` `-` `.` `/` `;` `'` `[` `]` `\` `` ` ``, comma = `comma`, the `+` key = `plus`
  - an unknown name is reported at start (the agent does not run with a broken file)
- Timing (ms, 0..1000): `hold_ms` = how long each key is held, `gap_ms` = pause between `,` steps.
  Set per slot, per set (`"key_timing": {...}`) or at the top; the closest one wins. Default 0 / 30.
  If ribbon keys (`alt,h,...`) get cut off, raise `gap_ms` first.
- `icon` — a Segoe Fluent Icons code point (4 hex digits), e.g. `E7A7` undo, `E8C8` copy, `E77F` paste,
  `E74E` save, `E722` camera, `E721` search, `E710` add, `E74D` delete, `E71C` filter, `E713` settings.
  Full list: Microsoft Learn, "Segoe Fluent Icons font". The settings window has a picker (`editor/glyphs.json`).
- Slots per set: up to 12, 4–8 look best.
- Set `apps` — exe names (any case) the set is for, `["*"]` = common set. See [Set per app](#set-per-app-auto-switching).
- Set `titles` — text in the window title (any case). With `apps`: that exe **and** the title; alone: any app with
  that title. A title match beats an exe-only match, so two sets can share `chrome.exe` (a web app by title, the
  browser by exe). Titles are only compared, never logged or saved.
- Top level `ignore_apps` — more exe names to pass over (e.g. an overlay that grabs the foreground for a moment).
- The settings window has **Apps (auto switch)** and **Text in the window title** per set (comma separated).
- Top level: `hotkey` (menu key), `idle_close_s` (auto close, seconds), `size_px` (diameter at 100 % scaling).
- Top level `language`: `"auto"` (default) or a language file code, see below.
- Top level `sel_arc_color` / `sel_fill_color` (0.7.0): the selected slot's rim arc (also the adjust-mode arc) and
  its lighter wedge, as `"#RRGGBB"`. Defaults `#0A84FF` / `#1E2C42`. Also in the settings window (**General**).
  Pick what stands out on your usual app background — the same menu reads differently over a white sheet and a
  dark editor.
- Preview without the agent: `python draw.py 2` → `preview.png` (2 = selected slot, from 0).

## Language

The tray, message boxes and settings window take their text from `lang/<code>.json` (`en.json`, `ko.json` shipped).

- `"language": "auto"` follows the Windows display language; no matching file → English. Or set a code (`"en"`, `"ko"`).
  The settings window has it under **General → Language**: the window switches at once, the agent after you save.
- **Add a language:** copy `lang/en.json` to `lang/<code>.json` (e.g. `de.json`, `pt-BR.json`) **next to the exe**
  (or in `pc_agent/lang/` when running from source), change `"name"` and the strings. No rebuild needed.
  A file with the same code as a shipped one is laid on top of it, so it can fix just a few strings.
- Missing keys fall back to English. Keep `{words}` in braces as they are — they are filled in by the program;
  a string whose `{word}` does not match English falls back to English (noted once in `agent.log`).
- Language files are treated as plain data: strings only, size-limited, shown as text (never HTML).
- Not supported: right-to-left layout. The menu drawing uses the Malgun Gothic font, so letters outside
  Korean / Latin may show as boxes.
- Validation messages for `config.json` (unknown key names etc.) stay in English.

## What it does and does not do

- Sends keys with `SendInput`, only the ones written in `config.json`, only when you run a slot.
- Reads only vendor HID reports from the knob (VID `303A`, usage page `FF00`, report ID 6, 63 bytes; the same over
  USB and Bluetooth). Once a second it writes an output report so the knob can show "agent alive"; the knob does not
  read its content.
- The settings window's **Knob** button sends the knob one settings report (read, or write on **Apply to knob**):
  mode order, hidden modes, Scroll direction, colours and mode animation only — never keys or actions.
- With knob firmware **1.4.2a6+**, the animation menu offers **Zoom Tunnel** and Radar Sweep (available since 1.4.2a3), alongside Rotate, Flip, Slide and Off. Cylinder Roll has been removed; an old saved Cylinder Roll setting (6) automatically becomes Zoom Tunnel (5). Zoom Tunnel's existing directions and timing remain unchanged. Older firmware has unsupported options disabled. Existing saved modes and USB audio safety are unchanged.
- Reads the foreground window's exe name (and, only if a set uses `titles`, its title) to pick the set.
  Titles are compared in memory and never written anywhere.
- Reads the knob's battery % from the Windows Bluetooth device properties (SetupAPI), not from the knob directly.
- No network use. The exe is built without OpenSSL.
- Does not start programs or open files (except its own settings window), and needs no administrator rights.
- `usage_log.csv` (local only): time, event (open / run / adjust / done / back / close / timeout ...), slot label, the foreground app's exe name
  (no window titles). Delete it whenever you like; it is in `.gitignore`.
- Keys do not reach apps running as administrator. The menu does not appear over the lock / UAC screen or
  exclusive full-screen games.
