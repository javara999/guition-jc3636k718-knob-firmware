/* Knob modes and tuning numbers.
 *
 * Modes live only in the firmware (nothing is downloaded at run time), so the
 * device can never be told over a network to send other USB input.
 *
 * Adding a mode: add a ModeKind value (never renumber - NVS stores the kind) and a MODES[] entry,
 * give it ring colours below, then handle it in knob.ino: mode_color, apply_mode, tap_cb,
 * the knob branch in loop(), led_tick.
 */
#pragma once
#include <stdint.h>
#ifndef KNOB_HTTP
#define KNOB_HTTP 0             // set in knob.ino (KNOB_WIFI + HTTP_URL)
#endif

// The value is stored in NVS ("mode") - keep the numbers
enum ModeKind : uint8_t {
  MODE_PC_VOLUME = 0,   // turn = volume keys (1 key per detent, 2% on Windows), tap = play/pause, double tap = audio output toggle, speaker icon = mute
  MODE_SCROLL    = 1,   // turn = mouse wheel (vertical or horizontal), tap = switch axis, bottom button = accel / fine
  MODE_TIMER     = 2,   // turn = set minutes (while stopped), tap = start/pause. LED ring = remaining time
  MODE_HTTP      = 3,   // KNOB_WIFI + HTTP_URL only: turn / tap = HTTP POST to HTTP_URL (secrets.h). No USB input is sent
  MODE_TOY       = 4,   // fidget toy: slow = two click sounds (haptics), flick and let go = spinning top. Sends nothing
  MODE_BT        = 5,   // pick the Bluetooth (BLE) target: turn = browse slots, tap = use / pair, trash = forget
  MODE_MEDIA     = 6,   // not in the list: second page of Scroll (swipe left). Turn = next / previous track, tap = play/pause
  MODE_AGENT     = 7,   // "Radial": turn / tap / swipe = vendor HID events for the PC agent (pc_agent/). USB or BLE
};

struct ModeDef {
  const char *name;     // shown at the top and in the mode list (Montserrat font -> ASCII)
  ModeKind kind;
};

// List order = order in the long-press mode list. 6 items fit at the normal spacing; with HTTP (7) the list packs closer
static const ModeDef MODES[] = {
  {"Volume",    MODE_PC_VOLUME},
  {"Scroll",    MODE_SCROLL},      // page 1 = scroll, page 2 = Media (swipe)
  {"Timer",     MODE_TIMER},
  {"Toy",       MODE_TOY},
  {"BT",        MODE_BT},
  {"Radial",    MODE_AGENT},
#if KNOB_HTTP
  {"HTTP",      MODE_HTTP},
#endif
};
static const int N_MODES = sizeof(MODES) / sizeof(MODES[0]);

// Cycle only the configured visible modes (Media is a Scroll subpage).
static inline int cycle_mode(const uint8_t *order, int count, int current, int direction) {
  if (count < 2 || (direction != 1 && direction != -1)) return current;
  for (int i = 0; i < count; ++i)
    if (order[i] == current) return order[(i + direction + count) % count];
  return current;
}

// Volume: key presses per detent
#define VOL_KEYS_PER_STEP   1

// Scroll: wheel notches per detent. Clockwise = down (vertical) / right (horizontal)
#define SCROLL_V_PER_STEP   1
#define SCROLL_H_PER_STEP   1

// High-resolution wheel: when the host enables the Resolution Multiplier, one notch = WHEEL_HIRES units.
// A slow single detent is still exactly one notch; the extra resolution is only used for the fractional
// part of the acceleration factor. Set SCROLL_FINE below 1 for finer steps (0.5 = half a notch; app dependent).
// Over Bluetooth there is no high-resolution wheel (whole notches)
#define WHEEL_HIRES         8
#define SCROLL_FINE         1.0f
// Acceleration (scroll only, "accel" button; "fine" = always 1x): speed = detents within ACCEL_WINDOW_MS.
// 1x up to ACCEL_START_SPS detents/s, ACCEL_MAX at ACCEL_FULL_SPS, linear in between
#define ACCEL_WINDOW_MS     250
#define ACCEL_START_SPS     8
#define ACCEL_FULL_SPS      24
#define ACCEL_MAX           4.0f

// Haptics (DRV2605L, LRA library 6 effect numbers):
//   1 Strong Click, 4 Sharp Click, 7 Soft Bump, 13 Soft Fuzz, 24/25/26 Sharp Tick 100/80/60%
// Ticks closer than HAPTIC_MIN_GAP_MS are skipped when spinning fast (end stops and taps always play).
// Every touch gives one HAP_TAP the moment the finger lands (the action itself happens on release)
#define HAP_SCROLL          26          // light tick
#define HAP_VOLUME          7           // Soft Bump
#define HAP_END             1           // "end stop" - timer 0/60 min, first/last item in the mode list
#define HAP_MENU            4           // mode list click
#define HAP_TAP             7
#define HAP_PAGE            1           // page switched (swipe)
#define HAP_PAGE_SAME       24          // swiped towards the page you are already on
#define HAP_MEDIA           4           // track skipped
#define HAP_AGENT           4           // Radial detent
#define HAPTIC_MIN_GAP_MS   45

// Pages (Scroll | Media): swipe left = second page, swipe right = first page (fixed, like phone home screens)
#define SWIPE_MIN_PX        60          // swipe over the idle face: this far sideways and at least 2x the vertical move
#define PAGE_DOT_ON         0xFFFFFF
#define PAGE_DOT_OFF        0x3A3A3A
// Taps within this time of the last detent are dropped (a finger brushing the screen while scrolling).
// Only for taps on the volume / scroll / media pages and their buttons - list, Timer, Toy, BT and Radial
// are "turn to choose, then tap", so they are not held back
#define TAP_AFTER_KNOB_MS   1000
// Double tap = Scroll/Radial jump or Volume audio route toggle. Two releases within this time.
// On Scroll a single tap (axis switch) waits this long first; on Radial the first tap goes to the agent at once
// (harmless while its menu is closed). Raise it if double taps feel rushed, lower it if the Scroll tap feels slow
#define DOUBLE_TAP_MS       400
#define HAP_MODE_JUMP       1           // mode jump = Strong Click
#define MODE_SLIDE_MS       300         // vertical mode transition
#define MODE_ROTATE_MS      420         // single-pass disc rotation, faster 16 ms refresh
#define MODE_ROTATE_ANGLE   600         // 60 degrees, in LVGL tenths of a degree
#define MODE_RADAR_MS       480         // clockwise/counterclockwise radial sweep
#define MODE_ZOOM_MS        560         // center-depth transition with smooth scaling
#define MODE_CYLINDER_MS    600         // vertical cylindrical roller
enum ModeAnimation : uint8_t {
  MODE_ANIM_OFF=0, MODE_ANIM_SLIDE=1, MODE_ANIM_ROTATE=2,
  MODE_ANIM_FLIP=3, MODE_ANIM_RADAR=4, MODE_ANIM_ZOOM=5,
  MODE_ANIM_CYLINDER=6
};
static inline bool valid_mode_animation(uint8_t v) { return v <= MODE_ANIM_CYLINDER; }
// Media page: one detent = one track; detents within this time after a skip are dropped (no double skips)
#define MEDIA_SKIP_LOCK_MS  400

// Screen ring colours: MAIN = always-on background ring, FLASH = brief highlight when turning
#define RING_PC_MAIN        0x222222
#define RING_PC_FLASH       0xFFFFFF
#define RING_SCROLL_V_MAIN  0x0E3532    // dark teal
#define RING_SCROLL_V_FLASH 0x3FBFB2
#define RING_SCROLL_H_MAIN  0x3A2A0C    // dark amber
#define RING_SCROLL_H_FLASH 0xD9A23A
#define RING_MEDIA_MAIN     0x2E3210    // dark olive
#define RING_MEDIA_FLASH    0xC8D850    // lime
#define RING_TIMER_MAIN     0x2A1A3C    // dark purple
#define RING_TIMER_FLASH    0xB48CF0    // lavender (also the LED colour for remaining time)
#define RING_TOY_MAIN       0x3A1A2C    // dark pink
#define RING_TOY_FLASH      0xE88AB8
#define RING_BT_MAIN        0x0F2E1A    // dark green
#define RING_BT_FLASH       0x5CCB7A
#define RING_AGENT_MAIN     0x08243F    // dark blue - same accent as the PC agent's radial menu (0A84FF)
#define RING_AGENT_FLASH    0x0A84FF
#define RING_HTTP_MAIN      0x141E3A    // dark navy
#define RING_HTTP_FLASH     0x6F8FE8

// Radial (MODE_AGENT): vendor HID report - Arduino USBHIDVendor, report ID 6, 63 bytes (input, output, feature).
// byte0 event, byte1 delta (int8), byte2 seq (wraps), byte3 format version, rest 0. Adding event types does not
// change the descriptor; changing the size does (the PC then sees a new device). pc_agent/ reads these
#define AGENT_REPORT_SIZE   63
#define AGENT_PROTO_VER     1
#define AGENT_EV_TURN       1           // delta = +/- detents (max 10 at once, clockwise = +)
#define AGENT_EV_TAP        2           // delta = 0
#define AGENT_EV_SWIPE      3           // delta = +1 finger moved left (next set), -1 right (previous set). The agent picks the set
#define AGENT_EV_SWIPE_V    4           // vertical swipe: delta = +1 finger moved up, -1 down. Meaning is the agent's (down = one step back, up = close all)
#define AGENT_EV_VOLUME_STEP 7          // signed detents; control the actual default endpoint
#define AGENT_EV_VOLUME_MUTE 8          // toggle mute on that same endpoint
#define AGENT_EV_AUDIO_TOGGLE 6         // Volume double tap (USB only): toggle Windows default playback
#define AGENT_EV_SETTINGS   5           // 1.3.0: settings reply (only after an Out 2/3, so older agents never get it)
// "Agent alive": the PC agent sends an output report every second. Nothing for this long -> grey "Radial (no agent)".
// The knob never looks at the content - it only notes that something arrived (screen colour only, no input is made from it)
// 1.3.0: an Out whose byte0 is 2 or 3 is the settings channel below (order / hide / Scroll direction / colours - never input or actions)
#define AGENT_ALIVE_MS      3000

// Settings channel (1.3.0). Same 63-byte report ID 6, USB and BLE.
// What a PC program can change = mode order / hidden modes / Scroll direction / Scroll colors. Never keys or actions; BT can't be hidden.
//   Out b0: 1 = agent alive (content ignored, as before) . 2 = read settings . 3 = write settings
//   Out 2/3: b1 b2 = 'K' 'S' . b3 0 . b4.. body (Out 3 only) . b62 = sum of b0..b61 (low 8 bits)
//   body (b4..b28): fmt ver . rev bits (bit0 vertical, bit1 horizontal) . n . kinds[16] (ModeKind, first n used) . RGB vertical . RGB horizontal
//   In reply: b0 5 . b1 result . b2 seq . b3 AGENT_PROTO_VER . b4.. body (current values) . b29 n_all . b30.. kinds of this firmware [16]
//             . b46.. fw version text [12, NUL padded] . b62 checksum (same rule)
#define SET_MAGIC0          'K'
#define SET_MAGIC1          'S'
#define SET_FMT_VER         1
#define SET_OUT_ALIVE       1
#define SET_OUT_READ        2
#define SET_OUT_WRITE       3
#define SET_MAX_MODES       16
#define SET_OFF_BODY        4           // fmt ver
#define SET_OFF_REV         5
#define SET_OFF_N           6
#define SET_OFF_KINDS       7
#define SET_OFF_COL_V       (SET_OFF_KINDS + SET_MAX_MODES)   // 23
#define SET_OFF_COL_H       (SET_OFF_COL_V + 3)               // 26
#define SET_OFF_NALL        29
#define SET_OFF_ALL         30
#define SET_OFF_FW          (SET_OFF_ALL + SET_MAX_MODES)     // 46
#define SET_FW_LEN          12
// Optional extension in formerly reserved bytes. Old clients leave them zero.
#define SET_OFF_ANIM_TAG    58
#define SET_OFF_ANIM        59
#define SET_ANIM_TAG        0x41
#define SET_OFF_SUM         62
#define SET_REV_V           1
#define SET_REV_H           2
// result codes (b1). On anything but 0 nothing is changed and the reply carries the current values
#define SET_OK              0
#define SET_E_FMT           1           // unknown body format version
#define SET_E_COUNT         2           // n = 0 or more than this firmware has
#define SET_E_KIND          3           // kind not in this firmware
#define SET_E_DUP           4           // same kind twice
#define SET_E_BT            5           // BT left out (could never pair again)
#define SET_E_BITS          6           // unused rev bits set
#define SET_E_HEADER        7           // magic or checksum wrong
#define SET_E_ANIM          8           // unknown transition animation
#define SCROLL_MAIN_PCT     24          // dark ring color = accent x this % (default pairs keep their hand-picked MAIN)

// Bluetooth (BLE HID): same input as USB - Consumer Control + wheel only (no keyboard, no pointer movement).
// Slots = fixed names chosen when pairing (names are not read from the host). Max = CONFIG_BT_NIMBLE_MAX_BONDS (3).
// Stored by slot number in NVS (bt0..bt2) - do not reorder
#define BT_SLOTS            3
static const char *const BT_SLOT_NAMES[BT_SLOTS] = {"Main PC", "Laptop", "Etc"};
#define BT_NAME             "Desk Knob"          // name shown in the host's Bluetooth list (same as the USB product name)
#define BT_START_MS         1500                 // after boot, advertise only if USB is still not up by then (USB is usually up within 1 s)
#define BT_PAIR_WINDOW_MS   60000                // tap an empty slot -> pairing window. New devices are accepted only inside it, after numeric comparison
#define BT_PIN_WAIT_MS      25000                // how long the numeric comparison screen waits (inside the 30 s SMP timeout)
#define BT_ENC_TIMEOUT_MS   5000                 // connected but not encrypted / not the selected slot after this long -> drop
#define BT_AFTER_PAIR_MS    15000                // paired while USB is plugged in: keep the link this long so Windows can finish setup

// Toy: sends nothing over USB. Slow turns = two click sounds (counter-clockwise / clockwise), ring + LEDs in two colours.
// Flick and let go = spinning top: if the release speed (last 250 ms, short ignored pulses included) is high enough,
// a "virtual knob" keeps spinning at that speed and slows down steadily, with a tick + a moving LED dot per detent.
// Tap = stop. While it spins: same direction = push (faster), opposite = brake
#define TOY_FX_LEFT         1           // counter-clockwise = Strong Click
#define TOY_FX_RIGHT        13          // clockwise = Soft Fuzz
#define TOY_LEFT_COL        0xF6E7B0    // warm ivory
#define TOY_RIGHT_COL       0xE88AB8    // pink (mode colour)
#define TOY_STEPS_PER_REV   31          // measured: detents per full turn
#define TOY_SPIN_SPS        25          // release speed (detents/s) that starts the top. Up to ~36/s almost no detents are missed
#define TOY_SPIN_MAX_SPS    60          // start speed cap
#define TOY_SPIN_DECEL      14.0f       // slow-down (detents/s per second) - 36/s lasts about 2.6 s
#define TOY_SPIN_MAX_MS     4000        // spin length cap (USB power)
#define TOY_SPIN_BATT_MS    2500        // spin length cap on battery
#define TOY_SPIN_FX         24          // spin tick = Sharp Tick (thinned by HAPTIC_MIN_GAP_MS when fast)
#define TOY_SPIN_LED_PCT    40          // moving LED dot brightness (tail = 1/2, 1/4)
#define TOY_RELEASE_MS      90          // no detent for this long and both pins high (resting on a detent) = "let go"
#define TOY_HOLD_GIVEUP_MS  300         // held between detents longer than this = no spin
#define TOY_PUSH_SPS        3.0f        // per detent in the spin direction
#define TOY_BRAKE_SPS       6.0f        // per detent against it
#define TOY_RUN_END_MS      600         // no detent for this long = one "run" ended -> one summary line on serial (tuning)

// HTTP mode (KNOB_WIFI 1 + HTTP_URL): detents are summed while a request is in flight and sent together.
// Body: {"event":"turn","delta":-3} or {"event":"tap"}. If the reply JSON has "value": <int>, it is shown
#define HTTP_DELTA_PER_STEP 1
#define HTTP_DELTA_MAX      50          // clamp per request
#define HTTP_TIMEOUT_MS     2000
#define WIFI_GIVEUP_MS      (20UL * 1000)   // on battery: give up Wi-Fi after this long without a connection

// Timer: 1 detent = 1 minute, max 60, one LED = 5 minutes.
// When done: 3 buzzes + blinking LEDs; tap or TIMER_RING_MS stops it
#define TIMER_MAX_MIN       60
#define TIMER_LED_MIN       5
#define TIMER_RING_MS       60000
#define TIMER_LED_PCT       22          // LED brightness while running (half when paused)

// Idle face after 1 minute; backlight off after 5 minutes total on USB or battery.
#define FACE_IDLE_MS        (60UL * 1000)
#define LCD_OFF_IDLE_MS     (5UL * 60 * 1000)

// Now playing (KNOB_NOW_PLAYING): while a track plays, the cover screen comes COVER_IDLE_MS after the last input
#define COVER_IDLE_MS       4000
#define COVER_PX            180                  // the server sends COVER_PX x COVER_PX RGB565 = 64,800 bytes
#define COVER_RETRY_MS      30000                // a cover that failed is tried again after this long
#define NP_QUIET_MS         40000                // nothing on the event stream this long -> reconnect (servers ping)

// Bottom LED ring (12x WS2812): colour = the mode FLASH colour, brightness in %.
// Dim at rest, brighter while turning/tapping, then fades back
#define LED_DIM_PCT         6
#define LED_FLASH_PCT       45
#define LED_FADE_MS         450        // same length as the on-screen ring flash

// Mode list: long-press time, auto-close time
#define MODE_LONG_PRESS_MS  600
#define MODE_MENU_IDLE_MS   5000

// Battery-only dim/deep sleep. Idle face at 60 s and LCD off at 300 s also apply on USB.
// Deep-sleep wake = knob or touch -> reboot.
#define DIM_IDLE_MS         (30UL * 1000)        // idle -> dim the backlight
#define SLEEP_IDLE_MS       LCD_OFF_IDLE_MS    // idle -> deep sleep (not while the timer runs or rings, or while pairing)
#define BL_DIM_LEVEL        20                   // 0..255 (normal BL_LEVEL is 160)
#define BAT_LOW_COL         0xFF5A4F             // battery symbol colour at 1 bar or less
#define USB_GRACE_MS        5000                 // after boot, give the PC this long to enumerate us
#define BATLOG_WAKE_MIN     30                   // while asleep, wake this often just to log "still alive" (battery run time)
