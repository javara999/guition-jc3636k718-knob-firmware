/* Desk knob firmware for the Guition JC3636K718 (1.8" ESP32-S3 knob, 360x360 round LCD)
 * https://github.com/leeyj/guition-jc3636k718-knob-firmware  - MIT License
 *
 * NOT for the Waveshare ESP32-S3-Knob-Touch-LCD-1.8: that is a different board (other pins, two chips).
 *
 * What it does
 *   - USB composite device: CDC (log + 1200 bps reset for flashing) + HID Consumer Control + wheel-only mouse
 *     + vendor HID (Radial mode events for the PC agent)
 *   - Bluetooth LE HID: the same Consumer Control + wheel + Radial vendor report when USB is not connected (3 pairing slots)
 *   - Modes (modes.h): PC volume / Scroll (| Media) / Timer / Toy / BT / Radial.
 *     Long-press the screen = mode list (turn or swipe, tap anywhere to pick)
 *       PC volume: detent = volume key, tap = play/pause, speaker icon = mute
 *       Scroll:    detent = wheel notch (high-resolution wheel + acceleration), tap = vertical <-> horizontal,
 *                  bottom button = accel / fine (+ direction button while no PC agent runs).
 *                  Swipe left = Media page: detent = next / previous track
 *       Timer:     turn = minutes, tap = start/pause, LED ring = remaining time
 *       Toy:       nothing is sent - click sounds, flick and let go = spinning top
 *       BT:        turn = browse slots, tap = connect / pair, trash = forget
 *       Radial:    turn / tap / swipe = events for the PC agent (pc_agent/), which draws a radial menu on the PC
 *   - Bottom LED ring (12x WS2812): dim mode colour, brighter while turning
 *   - Haptics: DRV2605L in LRA mode, a tick when a finger lands, per-mode effects and "end stop" bumps
 *   - Idle face: a cat that blinks and looks around (face_cat.c + eyes drawn in code)
 *   - Optional now playing (KNOB_NOW_PLAYING 1, off by default): while a track plays, the idle screen is the
 *     album cover + title + artist instead of the cat. Source = your own server over Wi-Fi (docs/wifi.md)
 *   - Battery: 5-step symbol at the bottom, version + voltage under the mode list. When the PC is not holding
 *     the USB link -> dim after 30 s, idle cat after 60 s, deep sleep after 5 min, knob or touch wakes it. Logs how long the last
 *     battery run lasted ("bat 5h12m", boot log) and a discharge curve (serial 'v')
 *   - RAM log: every log line is also kept in PSRAM (1 MB) - send 'l' over serial to dump it (see README)
 *
 * Pins: verified on real hardware - see README "Pins". Check your board first.
 *
 * Optional Wi-Fi (KNOB_WIFI 1, off by default; settings in secrets.h - copy secrets.example.h). Outgoing connections only:
 *   - HTTP_URL set: an "HTTP" mode - turn / tap send an HTTP POST to it, e.g. a Home Assistant webhook
 *   - NP_BASE_URL set (with KNOB_NOW_PLAYING 1): now-playing events + covers from that server
 *
 * Safety choices (keep them if you fork):
 *   - No OTA, no listening ports. Firmware is flashed over USB only.
 *     Wi-Fi is compiled in only with KNOB_WIFI 1, and then only makes outgoing requests
 *   - Data from the network or the PC never produces input (the HTTP task only updates on-screen values,
 *     the now-playing source only the cover screen;
 *     vendor HID output reports mark "agent alive", and the fixed-format settings report (1.3.0) can change
 *     only the mode order / hidden modes / Scroll direction / Scroll colours - checked, never keys or actions,
 *     and BT cannot be hidden)
 *   - No HID keyboard, on USB or Bluetooth. The mouse only sends wheel / pan (x, y and buttons are always 0)
 *   - Radial sends events, not keys - the PC agent maps them to the shortcuts you configured
 *   - Bluetooth: a new device can pair only inside a 60 s window you open on the knob, with numeric
 *     comparison confirmed on the knob screen. Only the device in the selected slot is accepted
 *
 * Build: see README (Arduino IDE or arduino-cli, ESP32 core 3.3.x, LVGL 9.2.2 with lvgl_config/lv_conf.h)
 */

#define FW_VERSION "1.4.2a5"
#define KNOB_WIFI 0             // 1 = Wi-Fi (needs secrets.h): HTTP mode if HTTP_URL is set, now-playing source if NP_BASE_URL is set
#define KNOB_NOW_PLAYING 0      // 1 = now-playing screen (album cover + title, Korean font). Source: KNOB_WIFI 1 + NP_BASE_URL

#if KNOB_WIFI
#include "secrets.h"            // WIFI_SSID, WIFI_PASSWORD; HTTP_URL (+ HTTP_AUTH_*); NP_BASE_URL (+ NP_KEY_HEADER / NP_KEY)
#endif
#if KNOB_WIFI && defined(HTTP_URL)
#define KNOB_HTTP 1             // "HTTP" mode
#else
#define KNOB_HTTP 0
#endif
#if KNOB_WIFI && KNOB_NOW_PLAYING && defined(NP_BASE_URL)
#define KNOB_NP_WIFI 1          // now-playing source: your server over Wi-Fi
#else
#define KNOB_NP_WIFI 0
#endif
#if KNOB_WIFI && !KNOB_HTTP && !KNOB_NP_WIFI
#error "KNOB_WIFI 1 but nothing uses Wi-Fi: set HTTP_URL, or NP_BASE_URL with KNOB_NOW_PLAYING 1, in secrets.h"
#endif

#include <lvgl.h>
#include <Wire.h>
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_lcd_sh8601.h"
#include "st77916_init.h"
#if ARDUINO_USB_MODE
#error "Build with Tools > USB Mode = USB-OTG (TinyUSB) (fqbn USBMode=default) - HID needs it"
#endif
#include "USB.h"
#include "esp_sleep.h"
#include "esp_core_dump.h"
#include "esp_system.h"
#include "esp_rom_crc.h"
#include "esp_rtc_time.h"
#include "driver/rtc_io.h"
#include "driver/gpio.h"
#include "USBHIDConsumerControl.h"
#include "USBHID.h"
#include "USBHIDVendor.h"
#include "audio_output.h"
#include "pc_volume.h"
#include <Preferences.h>
#include "modes.h"
// Bluetooth LE HID: Arduino core BLE (NimBLE). Consumer Control + wheel only
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEHIDDevice.h>        // HID_MOUSE appearance only (the GATT table is registered by hand, see below)
#include <BLESecurity.h>
#include "host/ble_hs.h"
#include "host/ble_store.h"
#if KNOB_WIFI
#include <WiFi.h>
#include <HTTPClient.h>
#endif

// ---------- RAM log: every log line also goes to a PSRAM ring with boot-relative ms -> serial 'l' dumps it ----------
// Useful on battery / Bluetooth, where there is no serial port: plug USB back in (no reboot) before the next
// deep sleep and send 'l'. Lost on deep sleep or power off (PSRAM is not powered while asleep).
// The per-pulse knob debug line ("[knob] pin ...") stays serial-only. 'l' = last 32 KB, 'L' = everything (slow)
#define DLOG_BYTES (1024 * 1024)
#define DLOG_TAIL (32 * 1024)
class RingLog : public Print {
 public:
  void begin() { if (!buf) buf = (char *)heap_caps_malloc(DLOG_BYTES, MALLOC_CAP_SPIRAM); }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *p, size_t n) override {
    Serial.write(p, n);
    if (!buf || !n) return n;
    char ts[12];
    int k = snprintf(ts, sizeof ts, "%8lu ", (unsigned long)millis());
    portENTER_CRITICAL(&mux);
    for (size_t i = 0; i < n; i++) {
      if (bol) {
        bol = false;
        skip_line = n - i >= 10 && memcmp(p + i, "[knob] pin", 10) == 0;   // serial only
        if (!skip_line) for (int j = 0; j < k; j++) put(ts[j]);
      }
      if (!skip_line) put((char)p[i]);
      if (p[i] == '\n') { bol = true; skip_line = false; }
    }
    portEXIT_CRITICAL(&mux);
    return n;
  }
  void dump(bool all) {                          // copy small chunks under the lock, print outside it
    if (!buf) { Serial.println("[log] no buffer"); return; }
    portENTER_CRITICAL(&mux);
    uint32_t end = w, kept = w > DLOG_BYTES ? DLOG_BYTES : w;
    portEXIT_CRITICAL(&mux);
    uint32_t want = all || kept < DLOG_TAIL ? kept : DLOG_TAIL;
    uint32_t start = end - want;
    Serial.printf("[log] fw %s  up %lums  kept %lu bytes, showing %lu%s%s\n", FW_VERSION, (unsigned long)millis(),
                  (unsigned long)kept, (unsigned long)want, end > DLOG_BYTES ? "  (wrapped, oldest dropped)" : "",
                  want < kept ? "  ('L' = all)" : "");
    bool skip = start != 0;                      // wrapped: start at the next whole line
    char tmp[256];
    while (start < end) {
      uint32_t m = end - start < sizeof tmp ? end - start : sizeof tmp;
      portENTER_CRITICAL(&mux);
      for (uint32_t i = 0; i < m; i++) tmp[i] = buf[(start + i) % DLOG_BYTES];
      portEXIT_CRITICAL(&mux);
      uint32_t off = 0;
      if (skip) { while (off < m && tmp[off] != '\n') off++; if (off < m) { off++; skip = false; } }
      if (off < m) Serial.write((const uint8_t *)tmp + off, m - off);
      start += m;
    }
    Serial.println("[log] end");
  }
 private:
  void put(char c) { buf[w % DLOG_BYTES] = c; w++; }
  char *buf = nullptr;
  uint32_t w = 0;
  bool bol = true, skip_line = false;
  portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
};
static RingLog DLog;

#define LCD_W 360
#define LCD_H 360
// ---- Pins (verified on hardware) ----
#define LCD_CLK  11             // ST77916, QSPI
#define LCD_CS   12
#define LCD_D0   13
#define LCD_D1   14
#define LCD_D2   15
#define LCD_D3   16
#define LCD_RST  17
#define LCD_BL   21             // backlight, LEDC PWM
#define TP_INT   7              // CST816 touch
#define TP_RST   8
#define I2C_SDA  9              // CST816 @0x15, DRV2605L @0x5A
#define I2C_SCL  10
// The knob is NOT a quadrature encoder: it is two direction switches.
// Each detent gives one LOW pulse on one pin only (slow detent ~45-255 ms, light brush 12-33 ms)
#define KNOB_DOWN 2             // counter-clockwise = -1
#define KNOB_UP   1             // clockwise = +1
// Bottom LED ring (the translucent band between knob and base): 12x WS2812, GRB order.
// GPIO 0 is a boot strapping pin - keep it high-impedance/high at reset
#define LED_PIN   0
#define LED_N     12
// Battery voltage: VCC_OUT -> 10k/10k divider -> GPIO 6. Measured: ~4.44 V with USB in (charger output,
// not the cell), ~4.08 V on battery
#define BAT_ADC   6
#define BAT_USB_MV 4300         // above this = USB power (a 1-cell Li-ion never goes over 4.2 V)

#define TP_ADDR  0x15
#define DRV_ADDR 0x5A

#define BL_LEVEL 160            // 0..255
#define KNOB_TICK_MS     3      // knob sampling period
#define KNOB_MIN_LOW_MS  40     // first detent of a turn: shorter LOW pulses are ignored (brushes)
#define KNOB_RUN_LOW_MS  6      // while already turning the same way, accept pulses this short (fast spins)
#define KNOB_RUN_GAP_MS  400    // a pulse within this time of the previous detent = "still turning"
#define KNOB_BACK_MS     250    // 1.3.2: one more pulse on the same pin this soon after a lone slow detent = the knob did
                                // not quite pass the detent and sprang back (the switch closes again) -> ignored
#define KNOB_JITTER_MS   15     // 1.3.2: inside that window, ONE pulse shorter than this is contact bounce: ignored
                                // without using up the spring-back check

LV_FONT_DECLARE(font_clock80);

static esp_lcd_panel_handle_t panel = NULL;
static esp_lcd_panel_io_handle_t lcd_io = NULL;   // kept for the sleep-in command
static lv_display_t *disp = NULL;
static lv_obj_t *arc, *icon, *target, *bat_lbl, *mute_btn, *tlabel, *accel_btn, *accel_lbl, *page_dot[2];
static lv_obj_t *vol_value, *vol_status, *mute_icon;
static lv_obj_t *mode_page = NULL, *slide_cv = NULL, *rotate_cv = NULL;
static uint8_t mode_animation = MODE_ANIM_ROTATE, active_animation = MODE_ANIM_OFF;
static bool mode_sliding = false;
static int8_t mode_swipe_req = 0, slide_dir = 1;
static PcVolumeState pc_volume_usb, pc_volume_ble;
static bool volume_tap_pending = false;
static uint32_t volume_tap_at = 0;
static void volume_tap_cancel() { volume_tap_pending = false; }
static lv_obj_t *dir_btn, *dir_lbl;                // Scroll direction button (only while no PC agent is alive)
static lv_obj_t *bt_status, *forget_btn;          // BT mode: slot status line, forget button
static lv_obj_t *menu = NULL, *menu_items[N_MODES];
static lv_timer_t *menu_timer = NULL;
static int menu_sel = 0;
static USBHIDConsumerControl Consumer;

// Wheel-only mouse with a Resolution Multiplier (the stock USBHIDMouse descriptor has none).
// Buttons and X/Y exist only so Windows treats it as a mouse - they are always 0.
// Feature report: 1 byte, bits 0-1 = vertical multiplier on, bits 2-3 = horizontal
static const uint8_t WHEEL_DESC[] = {
  0x05, 0x01, 0x09, 0x02, 0xA1, 0x01,                  // Generic Desktop / Mouse / Application
  0x85, HID_REPORT_ID_MOUSE,
  0x09, 0x01, 0xA1, 0x00,                              // Pointer / Physical
  0x05, 0x09, 0x19, 0x01, 0x29, 0x05, 0x15, 0x00, 0x25, 0x01, 0x95, 0x05, 0x75, 0x01, 0x81, 0x02,   // 5 buttons (unused)
  0x95, 0x01, 0x75, 0x03, 0x81, 0x03,
  0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,   // X, Y (always 0)
  0xA1, 0x02,                                          // Logical: vertical wheel
  0x09, 0x48, 0x15, 0x00, 0x25, 0x01, 0x35, 0x01, 0x45, WHEEL_HIRES, 0x75, 0x02, 0x95, 0x01, 0xB1, 0x02,   // Resolution Multiplier
  0x35, 0x00, 0x45, 0x00,
  0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06,                         // Wheel
  0xC0,
  0xA1, 0x02,                                          // Logical: horizontal wheel
  0x09, 0x48, 0x15, 0x00, 0x25, 0x01, 0x35, 0x01, 0x45, WHEEL_HIRES, 0x75, 0x02, 0x95, 0x01, 0xB1, 0x02,
  0x35, 0x00, 0x45, 0x00,
  0x75, 0x04, 0x95, 0x01, 0xB1, 0x03,                  // feature padding, 4 bits
  0x05, 0x0C, 0x0A, 0x38, 0x02, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06,       // AC Pan
  0xC0,
  0xC0, 0xC0,
};

class WheelHID : public USBHIDDevice {
public:
  USBHID hid;
  volatile uint8_t feat = 0;                           // multipliers enabled by the host
  WheelHID() { static bool added = false; if (!added) { added = true; USBHID::addDevice(this, sizeof(WHEEL_DESC)); } }
  void begin() { hid.begin(); }
  bool hires(bool horizontal) { return (feat >> (horizontal ? 2 : 0)) & 3; }
  uint16_t _onGetDescriptor(uint8_t *dst) override { memcpy(dst, WHEEL_DESC, sizeof(WHEEL_DESC)); return sizeof(WHEEL_DESC); }
  uint16_t _onGetFeature(uint8_t id, uint8_t *buf, uint16_t len) override {
    if (id != HID_REPORT_ID_MOUSE || !len) return 0;
    buf[0] = feat;
    return 1;
  }
  void _onSetFeature(uint8_t id, const uint8_t *buf, uint16_t len) override {
    if (id == HID_REPORT_ID_MOUSE && len) feat = buf[len - 1];   // last byte, with or without a leading report id
  }
  bool send(int8_t wheel, int8_t pan) {
    uint8_t r[5] = {0, 0, 0, (uint8_t)wheel, (uint8_t)pan};
    return hid.SendReport(HID_REPORT_ID_MOUSE, r, sizeof r);
  }
};
static WheelHID Wheel;
// Radial mode: the core's vendor HID (usage page 0xFF00, report ID 6) - no hand-written descriptor
static USBHIDVendor AgentHID(AGENT_REPORT_SIZE);
static Preferences prefs;

// Current mode (NVS "knob": mode = ModeKind, axis_h, accel, scr_media; 1.3.0: order, rev_v, rev_h, col_v, col_h)
static int cur_mode = 0;                      // index into MODES[]
static void settings_log(const char *what);  // 1.3.0, defined before setup()
static int browser_prev_mode = -1;          // temporary auto mode; never persist the override
static bool browser_prev_media = false;
static bool browser_override = false;
static bool browser_manual = false;
static bool scroll_media = false;             // Scroll mode page: false = scroll, true = Media (track skip)
static ModeKind cur_kind() {                  // what the knob does right now (Scroll has two pages)
  ModeKind k = MODES[cur_mode].kind;
  if (k == MODE_SCROLL && scroll_media) return MODE_MEDIA;
  return k;
}
static bool scroll_h = false;                 // scroll axis: false = vertical, true = horizontal
// 1.3.0 settings (NVS order / rev_v / rev_h / col_v / col_h; the knob is the owner, a PC tool only reads and writes them)
static_assert(N_MODES <= SET_MAX_MODES, "settings report holds 16 modes");
static uint8_t mode_order[N_MODES];           // visible list, top to bottom = MODES[] indexes
static int n_visible = N_MODES;
static bool rev_v = false, rev_h = false;     // Scroll: clockwise = up / left instead of down / right
static uint32_t col_v = RING_SCROLL_V_FLASH, col_h = RING_SCROLL_H_FLASH;
static int mode_pos(int m) {                  // place in the visible list, -1 = hidden
  for (int p = 0; p < n_visible; p++) if (mode_order[p] == m) return p;
  return -1;
}
static uint32_t scroll_main(bool h) {         // dark ring color from the accent (default accents keep their own pair)
  uint32_t c = h ? col_h : col_v;
  if (!h && c == RING_SCROLL_V_FLASH) return RING_SCROLL_V_MAIN;
  if (h && c == RING_SCROLL_H_FLASH) return RING_SCROLL_H_MAIN;
  return ((((c >> 16) & 255) * SCROLL_MAIN_PCT / 100) << 16) | ((((c >> 8) & 255) * SCROLL_MAIN_PCT / 100) << 8) | ((c & 255) * SCROLL_MAIN_PCT / 100);
}
static bool scroll_accel = true;              // scroll acceleration on (bottom button "accel" / "fine")
static bool usb_ok_now = false;
static volatile bool usb_suspended = false;   // USB events (cable out / PC asleep = SUSPEND)
static void usb_event_cb(void *, esp_event_base_t base, int32_t id, void *) {
  if (base != ARDUINO_USB_EVENTS) return;
  if (id == ARDUINO_USB_SUSPEND_EVENT) usb_suspended = true;
  else if (id == ARDUINO_USB_RESUME_EVENT || id == ARDUINO_USB_STARTED_EVENT) usb_suspended = false;
}

// Timer
enum TimerState { T_IDLE, T_RUN, T_PAUSE, T_DONE };
static TimerState timer_st = T_IDLE;
static int timer_set_min = 0;                  // minutes set with the knob (while stopped)
static uint32_t timer_end = 0, timer_left = 0, timer_done_t = 0;
// Idle face
static bool face_on = false;
static uint32_t last_input = 0;
static uint32_t lcd_activity_at = 0;
static bool lcd_off = false;
static void lcd_activity() { lcd_activity_at = millis(); }
static volatile bool face_wake_req = false;
static uint32_t last_knob_t = 0;               // last detent (TAP_AFTER_KNOB_MS)

#if KNOB_NOW_PLAYING
// ---------- Now playing: model (docs/wifi.md) ----------
// A source (Wi-Fi now; a PC agent over HID could be another) calls np_* from its own task and never touches
// LVGL, HID or NVS. Call begin / write / end of one cover from one task. The screen (cover_*) reads the model
// in loop() only. Text = UTF-8 as sent, cut at a character boundary. Cover = COVER_PX x COVER_PX RGB565
// little-endian, exactly COVER_BYTES; the knob masks it to a circle itself
#define COVER_BYTES (COVER_PX * COVER_PX * 2)
#define NP_ID_LEN 20                           // cover id: 19 bytes max
static portMUX_TYPE np_mux = portMUX_INITIALIZER_UNLOCKED;
static char np_title[100], np_artist[72], np_where[16], np_cover[NP_ID_LEN];   // np_mux
static volatile uint32_t np_seq = 0;           // +1 per np_track
static char np_want[NP_ID_LEN] = "";           // cover the screen still needs, for sources that fetch (np_mux; "" = none)
static uint8_t *np_buf[2] = {NULL, NULL};      // PSRAM: one on screen, one being received
static int np_shown = -1;                      // buffer on screen (-1 = placeholder) - a source never writes it (np_mux)
static int np_rx = -1;                         // buffer being received (np_mux)
static char np_rx_id[NP_ID_LEN];
static uint32_t np_rx_got = 0;                 // bytes received (pieces may come in any order)
static int np_ready = -1;                      // fully received, waiting for the screen (np_mux)
static char np_ready_id[NP_ID_LEN];
static bool cover_on = false;                  // cover screen up (loop only)
static volatile bool cover_wake_req = false;   // touch on the cover -> loop takes it down
#else
static const bool cover_on = false;            // no now-playing screen: the hooks compile away
#endif

// A tap during / right after turning is dropped (volume / scroll / media taps only)
static bool tap_during_knob(const char *what) {
  if (last_knob_t == 0 || millis() - last_knob_t >= TAP_AFTER_KNOB_MS) return false;
  DLog.printf("[tap] ignored %s (knob %lums ago)\n", what, (unsigned long)(millis() - last_knob_t));
  return true;
}

// ---------- Display ----------
static bool on_trans_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *e, void *ctx) {
  lv_display_flush_ready((lv_display_t *)ctx);
  return false;
}

// ---------- Screenshot: serial 's' -> the whole screen as base64 RGB565 (tools/screenshot.py makes a PNG) ----------
// A full redraw is forced and every flushed area is copied (before the byte swap) into a PSRAM frame, so layers on
// top (mode list, cat, Bluetooth overlay) are included. Output only: the frame goes to the serial port, nothing else.
static uint16_t *shot_buf = NULL;              // LCD_W x LCD_H RGB565 (little-endian), PSRAM, allocated on first use
static bool shot_on = false;
static uint16_t *slide_buf = NULL;  // separate PSRAM frame for the outgoing page
static uint16_t *rotate_buf = NULL;  // incoming page, PSRAM only
static uint16_t *flip_buf = NULL;
static uint16_t cylinder_y_map[LCD_H];
static bool cylinder_map_ready = false;
static uint8_t *radar_angle_lut = NULL;  // PSRAM 8-bit clockwise angle per pixel
static lv_obj_t *flip_cv = NULL;  // shared output canvas for flip and optimized disc rotation
static uint16_t *transition_capture = NULL;
static bool capture_only = false;
static uint32_t rotate_render_us = 0, rotate_peak_us = 0, rotate_start_ms = 0;
static uint16_t rotate_frame_count = 0;
static int32_t rotate_last_progress = -1;
static uint32_t effect_render_us = 0, effect_peak_us = 0, effect_start_ms = 0;
static uint32_t effect_last_frame_us = 0, effect_max_frame_gap_us = 0;
static uint16_t effect_frame_count = 0;

static void frame_copy(uint16_t *buf, const lv_area_t *a, const uint8_t *px) {
  int w = lv_area_get_width(a);
  if (a->x1 < 0 || a->x2 >= LCD_W) return;
  const uint16_t *src = (const uint16_t *)px;
  for (int y = a->y1; y <= a->y2; y++, src += w)
    if (y >= 0 && y < LCD_H) memcpy(buf + y * LCD_W + a->x1, src, w * 2);
}

static void shot_take() {
  const size_t bytes = LCD_W * LCD_H * 2;
  if (!shot_buf) shot_buf = (uint16_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
  if (!shot_buf || !disp) { Serial.println("[shot] no memory"); return; }
  memset(shot_buf, 0, bytes);
  shot_on = true;
  lv_obj_invalidate(lv_screen_active());       // the whole display area -> all layers are redrawn
  lv_refr_now(disp);                           // same task as lv_timer_handler (loop)
  shot_on = false;
  const uint8_t *p = (const uint8_t *)shot_buf;
  Serial.printf("[shot] begin %d %d rgb565le base64 crc32 %08lx\n", LCD_W, LCD_H,
                (unsigned long)esp_rom_crc32_le(0, p, bytes));
  static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  char line[80];
  for (size_t off = 0; off < bytes; off += 57) {          // 57 bytes -> one 76-character line
    size_t n = bytes - off < 57 ? bytes - off : 57, k = 0;
    for (size_t i = 0; i < n; i += 3) {
      uint32_t v = (uint32_t)p[off + i] << 16 | (i + 1 < n ? p[off + i + 1] << 8 : 0) | (i + 2 < n ? p[off + i + 2] : 0);
      line[k++] = b64[v >> 18 & 63];
      line[k++] = b64[v >> 12 & 63];
      line[k++] = i + 1 < n ? b64[v >> 6 & 63] : '=';
      line[k++] = i + 2 < n ? b64[v & 63] : '=';
    }
    line[k++] = '\n';
    Serial.write((const uint8_t *)line, k);
  }
  Serial.println("[shot] end");
}

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
  if (shot_on) frame_copy(shot_buf, a, px);
  if (transition_capture) {
    frame_copy(transition_capture, a, px);
    if (capture_only) { lv_display_flush_ready(d); return; }
  }
  lv_draw_sw_rgb565_swap(px, lv_area_get_size(a));          // panel wants big-endian RGB565
  esp_lcd_panel_draw_bitmap(panel, a->x1, a->y1, a->x2 + 1, a->y2 + 1, px);
}

// The panel only accepts areas that start on even and end on odd coordinates
static void rounder_cb(lv_event_t *e) {
  lv_area_t *a = (lv_area_t *)lv_event_get_param(e);
  a->x1 &= ~1; a->y1 &= ~1;
  a->x2 |= 1;  a->y2 |= 1;
}

static uint32_t tick_cb(void) { return millis(); }

static void lcd_init() {
  spi_bus_config_t bus = SH8601_PANEL_BUS_QSPI_CONFIG(LCD_CLK, LCD_D0, LCD_D1, LCD_D2, LCD_D3, LCD_W * 40 * 2);
  ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

  lv_init();
  lv_tick_set_cb(tick_cb);
  disp = lv_display_create(LCD_W, LCD_H);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);

  esp_lcd_panel_io_handle_t io = NULL;
  esp_lcd_panel_io_spi_config_t io_cfg = SH8601_PANEL_IO_QSPI_CONFIG(LCD_CS, on_trans_done, disp);
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &io));
  lcd_io = io;

  // The ST77916 is driven through the SH8601 QSPI driver with the ST77916 init table
  sh8601_vendor_config_t vcfg = {};
  vcfg.init_cmds = lcd_init_cmds;
  vcfg.init_cmds_size = sizeof(lcd_init_cmds) / sizeof(lcd_init_cmds[0]);
  vcfg.flags.use_qspi_interface = 1;
  esp_lcd_panel_dev_config_t pcfg = {};
  pcfg.reset_gpio_num = LCD_RST;
  pcfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  pcfg.bits_per_pixel = 16;
  pcfg.vendor_config = &vcfg;
  ESP_ERROR_CHECK(esp_lcd_new_panel_sh8601(io, &pcfg, &panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_lcd_panel_disp_on_off(panel, true));

  const size_t buf_px = LCD_W * 24;            // 2 x 17 KB internal DMA RAM (the BLE stack needs the rest)
  void *b1 = heap_caps_malloc(buf_px * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  void *b2 = heap_caps_malloc(buf_px * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  DLog.printf("[lcd] buf %p %p, dma free %u largest %u\n", b1, b2,
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL),
              (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  lv_display_set_buffers(disp, b1, b2, buf_px * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flush_cb);
  lv_display_add_event_cb(disp, rounder_cb, LV_EVENT_INVALIDATE_AREA, NULL);

  bool bl_ok = ledcAttach(LCD_BL, 20000, 8);
  ledcWrite(LCD_BL, BL_LEVEL);
  DLog.printf("[lcd] backlight %s\n", bl_ok ? "ok" : "FAILED");
}

// ---------- I2C: touch and haptics ----------
static bool i2c_write(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool tp_read(uint16_t *x, uint16_t *y) {
  uint8_t d[7] = {0};
  Wire.beginTransmission(TP_ADDR);
  Wire.write(0x00);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(TP_ADDR, 7) != 7) return false;
  for (int i = 0; i < 7; i++) d[i] = Wire.read();
  if (!d[2]) return false;
  *x = ((d[3] & 0x0F) << 8) | d[4];
  *y = ((d[5] & 0x0F) << 8) | d[6];
  return true;
}

// A touch that wakes the face only wakes the screen; that finger is ignored until it lifts
static bool touch_swallow = false;
static void haptic_tick();

// A swipe over the idle face: that finger never reaches LVGL, so the swipe is measured here from the
// first and last points -> loop() switches the page
static volatile int8_t swipe_req = 0;               // -1 = finger moved left (second page), +1 = right (first page)

static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data) {
  static bool was_down = false;                      // the moment a finger lands = one haptic tick
  static bool sw_track = false;                      // finger that landed on the face = measuring a swipe
  static int16_t sw_x0, sw_y0, sw_x1, sw_y1;
  uint16_t x, y;
  if (tp_read(&x, &y)) {
    if (lcd_off || mode_sliding || mode_swipe_req) {
      // The waking/transition gesture must not reach the active mode.
      touch_swallow = true;
      last_input = millis();
      data->state = LV_INDEV_STATE_RELEASED;
      return;
    }
    if (face_on || cover_on || touch_swallow) {
      last_input = millis();
      if (!touch_swallow && (face_on || cover_on)) { sw_track = true; sw_x0 = x; sw_y0 = y; }
      if (sw_track) { sw_x1 = x; sw_y1 = y; }
      if (face_on) face_wake_req = true;
#if KNOB_NOW_PLAYING
      if (cover_on) cover_wake_req = true;
#endif
      touch_swallow = true;
      data->state = LV_INDEV_STATE_RELEASED;
      return;
    }
    last_input = millis();
    data->point.x = x > LCD_W - 1 ? LCD_W - 1 : x;
    data->point.y = y > LCD_H - 1 ? LCD_H - 1 : y;
    data->state = LV_INDEV_STATE_PRESSED;
    if (!was_down) haptic_tick();                    // tap, long press and swipe all get it on landing (actions run on release)
    was_down = true;
  } else {
    if (sw_track) {
      int dx = sw_x1 - sw_x0, dy = sw_y1 - sw_y0;
      if (abs(dx) >= SWIPE_MIN_PX && abs(dx) >= 2 * abs(dy)) swipe_req = dx < 0 ? -1 : 1;
      sw_track = false;
    }
    touch_swallow = false;
    was_down = false;
    data->state = LV_INDEV_STATE_RELEASED;
  }
}

// Haptics: DRV2605L, LRA mode, library 6 (an ERM / library 1 setup feels weak on this motor)
static bool drv_ok = false;

static void haptic_apply() {
  i2c_write(DRV_ADDR, 0x01, 0x00);                         // MODE: out of standby, internal trigger
  i2c_write(DRV_ADDR, 0x1A, 0xB6);                         // FEEDBACK: bit7 N_ERM_LRA = LRA
  i2c_write(DRV_ADDR, 0x03, 6);                            // LIBRARY 6 (LRA)
  i2c_write(DRV_ADDR, 0x04, 7);                            // one waveform: #7 Soft Bump
  i2c_write(DRV_ADDR, 0x05, 0);
}

// Play one effect (modes.h HAP_*). Skipped if closer than HAPTIC_MIN_GAP_MS unless always
static void haptic_fx(uint8_t fx, bool always = false) {
  if (!drv_ok) return;
  static uint32_t last = 0;
  uint32_t now = millis();
  if (!always && now - last < HAPTIC_MIN_GAP_MS) return;
  last = now;
  i2c_write(DRV_ADDR, 0x04, fx);                           // haptic_pulses may have changed the sequence
  i2c_write(DRV_ADDR, 0x05, 0);
  i2c_write(DRV_ADDR, 0x0C, 1);                            // GO
}

static void haptic_tick() { haptic_fx(HAP_TAP, true); }

// Same effect n times, 250 ms apart (timer done = 3)
static void haptic_pulses(int n) {
  if (!drv_ok || n < 1) return;
  if (n > 4) n = 4;                                        // 8 sequence slots (effect + pause)
  uint8_t reg = 0x04;
  for (int i = 0; i < n; i++) {
    i2c_write(DRV_ADDR, reg++, 7);
    if (i < n - 1) i2c_write(DRV_ADDR, reg++, 0x80 | 25);  // bit7 = pause, 25 x 10 ms
  }
  if (reg <= 0x0B) i2c_write(DRV_ADDR, reg, 0);
  i2c_write(DRV_ADDR, 0x0C, 1);
}

// ---------- Knob (two direction switches) ----------
// Sampled every 3 ms; a detent counts when the pin goes back HIGH after a long enough LOW
static volatile int32_t knob_steps = 0;
static volatile uint16_t knob_log[16];        // pulse lengths for the serial log (0x4000 = UP pin, 0x8000 = ignored, 0x2000 = spring-back, 0x1000 = bounce; length up to 4095 ms)
static volatile uint32_t knob_log_t[16];      // when that pulse ended (ms) - gaps between detents (Toy speed)
static volatile uint8_t knob_log_w = 0;

static void knob_timer_cb(void *) {
  static uint16_t low_ms[2] = {0, 0};
  static uint32_t last_ok[2] = {0, 0};
  static uint32_t pending[2] = {0, 0};          // time of an ignored short pulse - a second one soon after = fast spin
  static uint32_t lone_t[2] = {0, 0};           // 1.3.2: time of a lone slow detent - the next pulse may be its spring-back
  static bool jit_used[2] = {false, false};     // 1.3.2: one bounce pulse already ignored in that window
  const int pins[2] = {KNOB_DOWN, KNOB_UP};
  for (int k = 0; k < 2; k++) {
    if (digitalRead(pins[k]) == LOW) {
      if (low_ms[k] < 60000) low_ms[k] += KNOB_TICK_MS;
    } else if (low_ms[k]) {
      uint32_t now = millis();
      int n = 0;
      bool back = false, jit = false;
      if (low_ms[k] >= KNOB_RUN_LOW_MS) {
        if (last_ok[k] && now - last_ok[k] < KNOB_RUN_GAP_MS) {                    // still turning
          if (lone_t[k] && now - lone_t[k] < KNOB_BACK_MS) {
            if (low_ms[k] < KNOB_JITTER_MS && !jit_used[k]) jit = jit_used[k] = true;  // contact bounce: ignore, keep the check
            else back = true;                                                       // sprang back from a half-turned detent
          }
          else n = 1;                                                               // from the third pulse on: count as before
        }                                                                           // (a fast spin loses at most two pulses)
        else if (pending[k] && now - pending[k] < KNOB_RUN_GAP_MS                    // two short pulses = fast spin started.
                 && low_ms[k] < KNOB_MIN_LOW_MS) n = 2;                             // A long second pulse is one slow detent
                                                                                    // after a brush / contact bounce -> 1 (was 2)
        else if (low_ms[k] >= KNOB_MIN_LOW_MS) n = 1;                               // one slow detent
        else pending[k] = now;                                                      // single brush = hold back
      }
      bool ok = n > 0;
      bool lone = ok && n == 1 && !(last_ok[k] && now - last_ok[k] < KNOB_RUN_GAP_MS);   // one slow detent, not mid-turn
      if (ok) { knob_steps += k ? n : -n; last_ok[k] = now; pending[k] = 0; lone_t[k] = lone ? now : 0; jit_used[k] = false; }
      if (back) { last_ok[k] = now; pending[k] = 0; lone_t[k] = 0; }                // still "turning" for the next pulse
      uint16_t lw = low_ms[k] > 0x0FFF ? 0x0FFF : low_ms[k];
      knob_log[knob_log_w & 15] = lw | (k ? 0x4000 : 0) | (ok ? 0 : 0x8000) | (back ? 0x2000 : 0) | (jit ? 0x1000 : 0);
      knob_log_t[knob_log_w & 15] = now;
      knob_log_w = knob_log_w + 1;
      low_ms[k] = 0;
    }
  }
}

// ---------- Bluetooth LE HID ----------
// The knob = BLE mouse (wheel only) + Consumer Control. Three slots (BT_SLOT_NAMES), one host each; only the
// host in the selected slot (bt_sel) is accepted.
//  - Advertises when a slot is paired and USB is not up (or while a pairing window is open, even with USB)
//  - Pairing: tap an empty slot -> BT_PAIR_WINDOW_MS window + numeric comparison (tap the knob screen = yes).
//    Pairing requests outside the window are rejected
//  - Accepting: only after encryption, and only if the host's identity address (resolved from its RPA)
//    matches the selected slot. Otherwise the link is dropped
//  - Input is sent only from hand actions (knob / tap). With USB up, input goes over USB only (one path per action)
#define BT_RID_CONSUMER 1
#define BT_RID_WHEEL    2
#define BT_RID_AGENT    6     // Radial vendor report = same ID and shape as USB, so the PC agent reads both paths with the same code
static_assert(BT_RID_AGENT == HID_REPORT_ID_VENDOR, "BLE vendor report ID must match the USB one");
static const uint8_t BT_REPORT_MAP[] = {
  0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, BT_RID_CONSUMER,                     // Consumer Control (one 16-bit usage)
  0x15, 0x00, 0x26, 0xFF, 0x03, 0x19, 0x00, 0x2A, 0xFF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00,
  0xC0,
  0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, BT_RID_WHEEL,                        // Mouse - buttons, X, Y always 0
  0x09, 0x01, 0xA1, 0x00,
  0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
  0x95, 0x01, 0x75, 0x05, 0x81, 0x03,
  0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,   // X, Y, Wheel
  0x05, 0x0C, 0x0A, 0x38, 0x02, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06,                     // AC Pan
  0xC0, 0xC0,
  // Radial: byte-for-byte the same 63-byte In / Out / Feature as USB USBHIDVendor(63). Only 4 In bytes and the
  // arrival of Out are used today; the spare room means later additions keep the descriptor (a new descriptor =
  // re-pair on every PC). 63+3 > default MTU 23 -> NimBLE preferred MTU 256, the negotiated value is logged as [bt] mtu
  0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01, 0x85, BT_RID_AGENT,
  0x09, 0x02, 0x15, 0x00, 0x25, 0xFF, 0x75, 0x08, 0x95, AGENT_REPORT_SIZE, 0x81, 0x02,   // Input
  0x09, 0x03, 0x15, 0x00, 0x25, 0xFF, 0x75, 0x08, 0x95, AGENT_REPORT_SIZE, 0x91, 0x02,   // Output ("agent alive")
  0x09, 0x04, 0x15, 0x00, 0x25, 0xFF, 0x75, 0x08, 0x95, AGENT_REPORT_SIZE, 0xB1, 0x02,   // Feature (unused, same as USB)
  0xC0,
};
#define BT_NONE BLE_HS_CONN_HANDLE_NONE
// ESP32 core 3.3.x pitfall: at boot initArduino() asks bleInUse() (weak, default false) and releases the BLE
// memory -> later BLEDevice::init fails and createServer() returns NULL (crash in setCallbacks). Override it.
// Classic BT memory is still released (the S3 has none)
extern "C" bool bleInUse(void) { return true; }
static portMUX_TYPE bt_mux = portMUX_INITIALIZER_UNLOCKED;
static bool bt_up = false;                       // BLE host is up and the GATT table is registered
static bool bt_inited = false;
static volatile uint16_t bt_conn = BT_NONE;      // current link (only one - advertising stops when connected)
static volatile uint32_t bt_conn_t = 0;
static volatile bool bt_ready = false;           // encrypted + selected-slot host confirmed = OK to send
static ble_addr_t bt_addr[BT_SLOTS];             // identity address per slot (type 0xFF = empty), NVS bt0..bt2 (bt_mux)
static bool bt_slot_ok[BT_SLOTS];                // for the screen: slot is paired (NVS + present in the NimBLE bond store)
static volatile int bt_sel = 0;                  // slot to connect to (NVS bt_sel)
static int bt_view = 0;                          // slot shown on the BT mode screen
static volatile int bt_pair_slot = -1;           // slot with an open pairing window (-1 = closed)
static volatile uint32_t bt_pair_until = 0;
static volatile uint32_t bt_pin = 0;             // numeric comparison value (host task -> loop screen)
static volatile int bt_pin_st = 0;               // 0 none, 1 waiting for the knob, 2 yes, 3 no
static volatile bool bt_pin_ok = false;          // this link passed numeric comparison = new pairing in progress
static volatile bool bt_new = false;             // host -> loop: newly paired (bt_new_addr)
static ble_addr_t bt_new_addr;
static volatile uint32_t bt_seq = 0;             // host -> loop: state changed -> refresh the screen
static uint32_t bt_keep_until = 0;               // paired with USB plugged in: delay the drop until then
static bool bt_adv = false;

static bool bt_addr_eq(const ble_addr_t &a, const ble_addr_t &b) { return a.type == b.type && !memcmp(a.val, b.val, 6); }
static const char *bt_addr_str(const ble_addr_t &a) {      // for logs (called from loop and the host task - print right away)
  static char s[2][24];
  static uint8_t w = 0;
  char *o = s[w++ & 1];
  snprintf(o, 24, "%02x:%02x:%02x:%02x:%02x:%02x/%d", a.val[5], a.val[4], a.val[3], a.val[2], a.val[1], a.val[0], a.type);
  return o;
}

// A link we decided to drop: bt_loop asks again every BT_DROP_RETRY_MS until it is gone (1.4.1 - a terminate
// right after an early encryption was sometimes not acted on, and that host then held the only link)
static volatile bool bt_drop_want = false;
#define BT_DROP_RETRY_MS 500
static void bt_drop(const char *why) {           // drop the current link (asks again at most every BT_DROP_RETRY_MS)
  // "Same link" = same handle AND same connect time: NimBLE reuses handle numbers, so a host that reconnects
  // within 3 s gets the same handle - matching the handle alone skipped the drop of that new link (1.4.1)
  static uint16_t sent = BT_NONE;
  static uint32_t sent_t = 0, sent_conn_t = 0;
  uint16_t c = bt_conn;
  if (c == BT_NONE) return;
  bt_ready = false;
  bt_drop_want = true;
  bool again = c == sent && bt_conn_t == sent_conn_t;
  if (again && millis() - sent_t < BT_DROP_RETRY_MS) return;
  sent = c; sent_t = millis(); sent_conn_t = bt_conn_t;
  int rc = ble_gap_terminate(c, BLE_ERR_REM_USER_CONN_TERM);
  if (again) DLog.printf("[bt] drop %u again (%s) rc %d\n", (unsigned)c, why, rc);
  else if (rc) DLog.printf("[bt] drop %u (%s) - terminate rc %d, will retry\n", (unsigned)c, why, rc);
  else       DLog.printf("[bt] drop %u (%s)\n", (unsigned)c, why);
}

// A new link is about to take bt_conn while the tracked one is still being dropped (two hosts reconnecting at
// once - NimBLE accepts more than one link). End the old one now, or it lives on untracked (1.4.1)
static void bt_drop_replaced(uint16_t h) {
  uint16_t old = bt_conn;
  if (old == BT_NONE || old == h || !bt_drop_want) return;
  int rc = ble_gap_terminate(old, BLE_ERR_REM_USER_CONN_TERM);
  DLog.printf("[bt] drop %u (replaced by %u) rc %d\n", (unsigned)old, (unsigned)h, rc);
}

class BtServerCb : public BLEServerCallbacks {
  void onConnect(BLEServer *, ble_gap_conn_desc *d) override {
    // On a bonded reconnect the encryption event often arrives first and already took this handle -
    // then keep its ready/pin state
    bool early = bt_conn == d->conn_handle;
    if (!early) bt_drop_replaced(d->conn_handle);
    bt_conn = d->conn_handle;
    if (!early) {
      bt_conn_t = millis();
      bt_ready = false;
      bt_pin_ok = false;
      bt_drop_want = false;                      // a new link starts clean
    }
    bt_adv = false;                              // advertising stops by itself once connected
    bt_seq = bt_seq + 1;
    DLog.printf("[bt] connect %u from %s\n", (unsigned)d->conn_handle, bt_addr_str(d->peer_ota_addr));
  }
  void onDisconnect(BLEServer *, ble_gap_conn_desc *d) override {
    if (d->conn_handle == bt_conn) { bt_conn = BT_NONE; bt_ready = false; bt_drop_want = false; }
    bt_pin_ok = false;                           // on reconnect the encryption event can arrive before onConnect
    bt_adv = false;
    bt_seq = bt_seq + 1;
    DLog.printf("[bt] disconnect %u\n", (unsigned)d->conn_handle);
  }
};

class BtSecCb : public BLESecurityCallbacks {
  uint32_t onPassKeyRequest() override { return 0; }
  void onPassKeyNotify(uint32_t) override {}
  bool onSecurityRequest() override { return true; }
  // Numeric comparison (runs in the NimBLE host task): only inside the pairing window, waits for a tap
  // on the knob screen (= yes). Outside the window = reject
  bool onConfirmPIN(uint32_t pin) override {
    if (bt_pair_slot < 0 || (int32_t)(bt_pair_until - millis()) <= 0) {
      DLog.println("[bt] pairing request outside window -> reject");
      return false;
    }
    bt_pin = pin;
    bt_pin_st = 1;
    bt_seq = bt_seq + 1;
    DLog.printf("[bt] numeric compare %06lu - waiting for tap\n", (unsigned long)pin);
    for (uint32_t t0 = millis(); bt_pin_st == 1 && millis() - t0 < BT_PIN_WAIT_MS; ) vTaskDelay(pdMS_TO_TICKS(50));
    bool yes = bt_pin_st == 2;
    bt_pin_st = 0;
    bt_seq = bt_seq + 1;
    if (yes) bt_pin_ok = true;
    DLog.printf("[bt] numeric compare %s\n", yes ? "yes" : "no/timeout");
    return yes;
  }
  // Encryption done (new pairing or a bonded host reconnecting). Check the identity address against the slot
  void onAuthenticationComplete(ble_gap_conn_desc *d) override {
    // Encryption before onConnect (bonded reconnect): take the handle now so bt_drop() can act at once
    // (otherwise a wrong-slot host would stay connected until BT_ENC_TIMEOUT_MS, again and again).
    // Only if the link is still alive (a late event for a dead handle would block advertising forever)
    if (bt_conn == BT_NONE) {
      ble_gap_conn_desc cd;
      if (ble_gap_conn_find(d->conn_handle, &cd) == 0) {
        bt_conn = d->conn_handle;
        bt_conn_t = millis();
        bt_ready = false;
        bt_drop_want = false;                    // a new link starts clean
        bt_adv = false;
        DLog.printf("[bt] early encryption on %u - handle taken\n", (unsigned)d->conn_handle);
      }
    }
    if (!d->sec_state.encrypted) { DLog.println("[bt] encryption failed"); bt_drop("not encrypted"); return; }
    ble_addr_t id = d->peer_id_addr;
    DLog.printf("[bt] encrypted %s (ota %s) bonded %d new %d\n", bt_addr_str(id), bt_addr_str(d->peer_ota_addr),
                (int)d->sec_state.bonded, (int)bt_pin_ok);
    if (bt_pin_ok && bt_pair_slot >= 0) {        // just paired via numeric comparison -> loop stores it in the slot
      bt_new_addr = id;
      bt_new = true;
      bt_seq = bt_seq + 1;
      return;
    }
    if (bt_pair_slot >= 0) { bt_drop("pairing window - not the new device"); return; }
    portENTER_CRITICAL(&bt_mux);
    ble_addr_t want = bt_addr[bt_sel];
    portEXIT_CRITICAL(&bt_mux);
    if (want.type != 0xFF && bt_addr_eq(want, id)) {
      bt_ready = true; bt_seq = bt_seq + 1;
      DLog.printf("[bt] ready slot %d (%lums after connect)\n", bt_sel, (unsigned long)(millis() - bt_conn_t));
    }
    else bt_drop("not the selected slot");
  }
};

// ---------- GATT table (HID, battery, device info) - registered with NimBLE directly ----------
// The core's BLEHIDDevice does not work here: the NimBLE BLEService::addCharacteristic silently drops a second
// characteristic with the same UUID (0x2A4D report) -> the wheel report has no handle, the host only subscribes
// to the consumer report, and notifying the wheel asserts. The library only handles connection, security, advertising
enum BtAttr : uintptr_t { A_MAP = 1, A_INFO, A_CTRL, A_PROTO, A_REP_CC, A_REP_WHEEL, A_REF_CC, A_REF_WHEEL, A_BAT, A_MANU, A_PNP,
                          A_REP_AG_IN, A_REP_AG_OUT, A_REP_AG_FEAT, A_REF_AG_IN, A_REF_AG_OUT, A_REF_AG_FEAT };
static uint16_t bt_h_cc = 0, bt_h_wheel = 0, bt_h_bat = 0, bt_h_agent = 0;   // value handles (filled in by ble_gatts_start)
static uint8_t bt_v_cc[2], bt_v_wheel[5];                     // last report sent (what the host reads)
static uint8_t bt_v_agent[AGENT_REPORT_SIZE];                 // Radial In (last event); reading Out / Feature gives zeros
static const uint8_t BT_ZERO63[AGENT_REPORT_SIZE] = {};
// host task -> loop: how many Radial Out reports arrived (content ignored). The loop stamps the time itself -
// passing millis() from the host task could be 1 ms ahead of the loop's millis(), the subtraction wrapped and
// "agent gone" flickered (fixed in 1.2.4)
static volatile uint32_t bt_agent_out_n = 0;
// 1.3.0 settings Out (b0 2/3) over BLE: host copies the report here, loop takes it (a count, not a time stamp)
static portMUX_TYPE bt_set_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t bt_set_buf[AGENT_REPORT_SIZE];
static volatile uint32_t bt_set_n = 0;
static portMUX_TYPE bt_vol_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t bt_vol_buf[AGENT_REPORT_SIZE];
static uint32_t bt_vol_n = 0;
static uint8_t bt_proto = 1;                                  // Protocol Mode: 1 = Report
static uint8_t bt_bat_level = 100;
static const uint8_t BT_HID_INFO[4] = {0x11, 0x01, 0x00, 0x02};   // bcdHID 1.11, country 0, flags NormallyConnectable
static const uint8_t BT_REF_CC[2] = {BT_RID_CONSUMER, 0x01};       // Report Reference: ID, 1 = Input
static const uint8_t BT_REF_WHEEL[2] = {BT_RID_WHEEL, 0x01};
static const uint8_t BT_REF_AG_IN[2] = {BT_RID_AGENT, 0x01}, BT_REF_AG_OUT[2] = {BT_RID_AGENT, 0x02}, BT_REF_AG_FEAT[2] = {BT_RID_AGENT, 0x03};
static const uint8_t BT_PNP[7] = {0x02, 0x3A, 0x30, 0x17, 0x8D, 0x00, 0x01};   // USB-IF source, VID 303A (Espressif), PID 8D17, 1.00 (little endian)
static const char BT_MANU[] = "DIY";

static int bt_gatt_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg) {
  uintptr_t k = (uintptr_t)arg;
  if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR || ctxt->op == BLE_GATT_ACCESS_OP_READ_DSC) {
    const void *p = NULL;
    uint16_t n = 0;
    switch (k) {
      case A_MAP:       p = BT_REPORT_MAP; n = sizeof(BT_REPORT_MAP); break;
      case A_INFO:      p = BT_HID_INFO;   n = sizeof(BT_HID_INFO); break;
      case A_PROTO:     p = &bt_proto;     n = 1; break;
      case A_REP_CC:    p = bt_v_cc;       n = sizeof(bt_v_cc); break;
      case A_REP_WHEEL: p = bt_v_wheel;    n = sizeof(bt_v_wheel); break;
      case A_REF_CC:    p = BT_REF_CC;     n = 2; break;
      case A_REF_WHEEL: p = BT_REF_WHEEL;  n = 2; break;
      case A_BAT:       p = &bt_bat_level; n = 1; break;
      case A_MANU:      p = BT_MANU;       n = sizeof(BT_MANU) - 1; break;
      case A_PNP:       p = BT_PNP;        n = sizeof(BT_PNP); break;
      case A_REP_AG_IN:   p = bt_v_agent; n = sizeof(bt_v_agent); break;
      case A_REP_AG_OUT:
      case A_REP_AG_FEAT: p = BT_ZERO63;  n = sizeof(BT_ZERO63); break;
      case A_REF_AG_IN:   p = BT_REF_AG_IN;   n = 2; break;
      case A_REF_AG_OUT:  p = BT_REF_AG_OUT;  n = 2; break;
      case A_REF_AG_FEAT: p = BT_REF_AG_FEAT; n = 2; break;
      default: return BLE_ATT_ERR_UNLIKELY;
    }
    return os_mbuf_append(ctxt->om, p, n) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
  }
  if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
    if (k == A_PROTO && OS_MBUF_PKTLEN(ctxt->om) >= 1) os_mbuf_copydata(ctxt->om, 0, 1, &bt_proto);
    // Radial Out = "agent alive": counted only from the selected slot's host on the current encrypted link.
    // 1.3.0: byte0 2/3 = settings -> copied for the loop (checked there). Feature writes are accepted and dropped
    if (k == A_REP_AG_OUT && bt_ready && conn == bt_conn) {
      bt_agent_out_n = bt_agent_out_n + 1;                    // only the host task writes it
      uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
      uint8_t b0 = 0;
      if (len >= 1) os_mbuf_copydata(ctxt->om, 0, 1, &b0);
      if (b0 == SET_OUT_READ || b0 == SET_OUT_WRITE) {        // settings: keep a copy, checked in loop (short reports = zero padded -> checksum fails)
        uint8_t tmp[AGENT_REPORT_SIZE] = {};
        os_mbuf_copydata(ctxt->om, 0, len < sizeof tmp ? len : sizeof tmp, tmp);
        portENTER_CRITICAL(&bt_set_mux);
        memcpy(bt_set_buf, tmp, sizeof tmp);
        bt_set_n = bt_set_n + 1;
        portEXIT_CRITICAL(&bt_set_mux);
      } else if (b0 == SET_OUT_ALIVE && len == AGENT_REPORT_SIZE) {
        uint8_t tmp[AGENT_REPORT_SIZE];
        if (os_mbuf_copydata(ctxt->om, 0, sizeof tmp, tmp) == 0 && tmp[1] == 'V' && tmp[2] == 'L') {
          portENTER_CRITICAL(&bt_vol_mux);
          memcpy(bt_vol_buf, tmp, sizeof tmp);
          ++bt_vol_n;
          portEXIT_CRITICAL(&bt_vol_mux);
        }
      }
    }
    return 0;                                    // Control Point (suspend / exit suspend): accepted and ignored
  }
  return BLE_ATT_ERR_UNLIKELY;
}

static const ble_uuid16_t U_HID = BLE_UUID16_INIT(0x1812), U_BAS = BLE_UUID16_INIT(0x180F), U_DIS = BLE_UUID16_INIT(0x180A);
static const ble_uuid16_t U_MAP = BLE_UUID16_INIT(0x2A4B), U_INFO = BLE_UUID16_INIT(0x2A4A), U_CTRL = BLE_UUID16_INIT(0x2A4C),
                          U_PROTO = BLE_UUID16_INIT(0x2A4E), U_REP = BLE_UUID16_INIT(0x2A4D), U_REF = BLE_UUID16_INIT(0x2908),
                          U_BAT = BLE_UUID16_INIT(0x2A19), U_MANU = BLE_UUID16_INIT(0x2A29), U_PNP = BLE_UUID16_INIT(0x2A50);

static ble_gatt_dsc_def bt_dsc_cc[] = {{(ble_uuid_t *)&U_REF, BLE_ATT_F_READ, 0, bt_gatt_access, (void *)A_REF_CC}, {}};
static ble_gatt_dsc_def bt_dsc_wheel[] = {{(ble_uuid_t *)&U_REF, BLE_ATT_F_READ, 0, bt_gatt_access, (void *)A_REF_WHEEL}, {}};
static ble_gatt_dsc_def bt_dsc_ag_in[] = {{(ble_uuid_t *)&U_REF, BLE_ATT_F_READ, 0, bt_gatt_access, (void *)A_REF_AG_IN}, {}};
static ble_gatt_dsc_def bt_dsc_ag_out[] = {{(ble_uuid_t *)&U_REF, BLE_ATT_F_READ, 0, bt_gatt_access, (void *)A_REF_AG_OUT}, {}};
static ble_gatt_dsc_def bt_dsc_ag_feat[] = {{(ble_uuid_t *)&U_REF, BLE_ATT_F_READ, 0, bt_gatt_access, (void *)A_REF_AG_FEAT}, {}};

static ble_gatt_chr_def bt_chr_hid[10];
static ble_gatt_chr_def bt_chr_bas[2];
static ble_gatt_chr_def bt_chr_dis[3];
static ble_gatt_svc_def bt_svcs[4];

static void bt_chr(ble_gatt_chr_def &c, const ble_uuid16_t &u, uintptr_t k, ble_gatt_chr_flags f, uint16_t *vh = NULL, ble_gatt_dsc_def *d = NULL) {
  c = {};
  c.uuid = (const ble_uuid_t *)&u;
  c.access_cb = bt_gatt_access;
  c.arg = (void *)k;
  c.descriptors = d;
  c.flags = f;
  c.val_handle = vh;
}

static int bt_gatt_register() {
  bt_chr(bt_chr_hid[0], U_MAP, A_MAP, BLE_GATT_CHR_F_READ);
  bt_chr(bt_chr_hid[1], U_INFO, A_INFO, BLE_GATT_CHR_F_READ);
  bt_chr(bt_chr_hid[2], U_CTRL, A_CTRL, BLE_GATT_CHR_F_WRITE_NO_RSP);
  bt_chr(bt_chr_hid[3], U_PROTO, A_PROTO, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE_NO_RSP);
  bt_chr(bt_chr_hid[4], U_REP, A_REP_CC, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, &bt_h_cc, bt_dsc_cc);
  bt_chr(bt_chr_hid[5], U_REP, A_REP_WHEEL, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, &bt_h_wheel, bt_dsc_wheel);
  bt_chr(bt_chr_hid[6], U_REP, A_REP_AG_IN, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, &bt_h_agent, bt_dsc_ag_in);
  bt_chr(bt_chr_hid[7], U_REP, A_REP_AG_OUT, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP, NULL, bt_dsc_ag_out);
  bt_chr(bt_chr_hid[8], U_REP, A_REP_AG_FEAT, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE, NULL, bt_dsc_ag_feat);
  bt_chr_hid[9] = {};
  bt_chr(bt_chr_bas[0], U_BAT, A_BAT, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, &bt_h_bat);
  bt_chr_bas[1] = {};
  bt_chr(bt_chr_dis[0], U_MANU, A_MANU, BLE_GATT_CHR_F_READ);
  bt_chr(bt_chr_dis[1], U_PNP, A_PNP, BLE_GATT_CHR_F_READ);
  bt_chr_dis[2] = {};
  bt_svcs[0] = {}; bt_svcs[0].type = BLE_GATT_SVC_TYPE_PRIMARY; bt_svcs[0].uuid = (const ble_uuid_t *)&U_DIS; bt_svcs[0].characteristics = bt_chr_dis;
  bt_svcs[1] = {}; bt_svcs[1].type = BLE_GATT_SVC_TYPE_PRIMARY; bt_svcs[1].uuid = (const ble_uuid_t *)&U_BAS; bt_svcs[1].characteristics = bt_chr_bas;
  bt_svcs[2] = {}; bt_svcs[2].type = BLE_GATT_SVC_TYPE_PRIMARY; bt_svcs[2].uuid = (const ble_uuid_t *)&U_HID; bt_svcs[2].characteristics = bt_chr_hid;
  bt_svcs[3] = {};
  int rc = ble_gatts_count_cfg(bt_svcs);
  if (rc == 0) rc = ble_gatts_add_svcs(bt_svcs);
  return rc;
}

// Subscriptions (CCCD) - did the host turn on report notifications (GAP event listener, separate from the library)
static volatile uint16_t bt_sub_cc = 0, bt_sub_wheel = 0, bt_sub_agent = 0;
static struct ble_gap_event_listener bt_gap_listener;
static int bt_gap_event(struct ble_gap_event *ev, void *) {
  if (ev->type == BLE_GAP_EVENT_SUBSCRIBE) {
    uint16_t h = ev->subscribe.attr_handle, v = ev->subscribe.cur_notify;
    if (h == bt_h_cc) bt_sub_cc = v;
    else if (h == bt_h_wheel) bt_sub_wheel = v;
    else if (h == bt_h_agent) bt_sub_agent = v;
    DLog.printf("[bt] subscribe handle %u = %u (%s)\n", (unsigned)h, (unsigned)v,
                h == bt_h_cc ? "consumer" : h == bt_h_wheel ? "wheel" : h == bt_h_agent ? "agent" : h == bt_h_bat ? "battery" : "other");
  } else if (ev->type == BLE_GAP_EVENT_DISCONNECT) {
    // The library's onDisconnect is not called for a link it never saw in onConnect (encryption came first and
    // bt_drop ended it) -> bt_conn stayed set, the next link on the same handle looked like that old one and was
    // never dropped (1.4.1). NimBLE reports every disconnect here
    uint16_t h = ev->disconnect.conn.conn_handle;
    if (h == bt_conn) { bt_conn = BT_NONE; bt_ready = false; bt_pin_ok = false; bt_adv = false; bt_drop_want = false; bt_seq = bt_seq + 1; }
    DLog.printf("[bt] link down %u (reason 0x%x)\n", (unsigned)h, (unsigned)ev->disconnect.reason);
  } else if (ev->type == BLE_GAP_EVENT_MTU) {   // the 63-byte Radial In needs MTU >= 66 to go in one notification
    DLog.printf("[bt] mtu %u (conn %u)%s\n", (unsigned)ev->mtu.value, (unsigned)ev->mtu.conn_handle,
                ev->mtu.value < AGENT_REPORT_SIZE + 3 ? " - too small for Radial report" : "");
  }
  return 0;
}

// Is this address in the NimBLE bond store (only valid once the host is up)
static bool bt_bonded(const ble_addr_t &a) {
  ble_addr_t peers[8];
  int n = 0;
  if (ble_store_util_bonded_peers(peers, &n, 8)) return false;
  for (int i = 0; i < n; i++) if (bt_addr_eq(peers[i], a)) return true;
  return false;
}

static void bt_slot_save(int s) {
  char k[4] = {'b', 't', (char)('0' + s), 0};
  if (bt_addr[s].type == 0xFF) prefs.remove(k);
  else prefs.putBytes(k, &bt_addr[s], sizeof(ble_addr_t));
}

static void bt_slots_load() {
  for (int s = 0; s < BT_SLOTS; s++) {
    char k[4] = {'b', 't', (char)('0' + s), 0};
    if (prefs.getBytes(k, &bt_addr[s], sizeof(ble_addr_t)) != sizeof(ble_addr_t)) bt_addr[s].type = 0xFF;
    bt_slot_ok[s] = bt_addr[s].type != 0xFF;
  }
  int sel = prefs.getUChar("bt_sel", 0);
  bt_sel = sel < BT_SLOTS ? sel : 0;
}

// Re-check slot state for the screen. Once the host is up, match the real bond store
// (e.g. the host re-paired and the old bond was deleted -> empty slot)
static void bt_slots_refresh() {
  for (int s = 0; s < BT_SLOTS; s++) {
    bool used = bt_addr[s].type != 0xFF;
    if (used && bt_up && !bt_bonded(bt_addr[s])) {
      DLog.printf("[bt] slot %d %s has no bond -> empty\n", s, bt_addr_str(bt_addr[s]));
      portENTER_CRITICAL(&bt_mux);
      bt_addr[s].type = 0xFF;
      portEXIT_CRITICAL(&bt_mux);
      bt_slot_save(s);
      used = false;
    }
    bt_slot_ok[s] = used;
  }
}

// ---------- Store full (1.2.10): never drop a slot's bond ----------
// Library default onStoreStatus = ble_store_util_status_rr: on overflow it unpairs the OLDEST peer (bond + CCCDs).
// Store is MAX_BONDS 3 / MAX_CCCDS 8 (prebuilt, fixed). Each PC subscribes ~4-5 notify chars, so the CCCD table
// overflows on the 2nd/3rd PC and the library silently unpaired Main PC.
// Ours: CCCD overflow -> delete another peer's CCCD records only (bond kept; our reports use notify_custom, which
// ignores subscriptions — only the battery notify needs them).
// Bond overflow -> unpair only a bond no slot holds; if none, refuse (pairing fails) rather than drop a slot.
static bool bt_in_slot(const ble_addr_t &a) {
  bool in = false;
  portENTER_CRITICAL(&bt_mux);
  for (int s = 0; s < BT_SLOTS; s++) if (bt_addr[s].type != 0xFF && bt_addr_eq(bt_addr[s], a)) in = true;
  portEXIT_CRITICAL(&bt_mux);
  return in;
}

struct BtCccdTally { ble_addr_t peer[8]; uint8_t cnt[8]; int n; };
static int bt_cccd_tally_cb(int, union ble_store_value *v, void *c) {
  BtCccdTally *t = (BtCccdTally *)c;
  for (int i = 0; i < t->n; i++) if (bt_addr_eq(t->peer[i], v->cccd.peer_addr)) { t->cnt[i]++; return 0; }
  if (t->n < 8) { t->peer[t->n] = v->cccd.peer_addr; t->cnt[t->n] = 1; t->n++; }
  return 0;
}

class BtDevCb : public BLEDeviceCallbacks {
  int onStoreStatus(struct ble_store_status_event *ev, void *arg) override {
    if (ev->event_code != BLE_STORE_EVENT_OVERFLOW) return 0;   // FULL = just proceed (same as the default)
    int t = ev->overflow.obj_type;
    ble_addr_t writer = {};
    bool has_writer = true;
    if (t == BLE_STORE_OBJ_TYPE_OUR_SEC || t == BLE_STORE_OBJ_TYPE_PEER_SEC) writer = ev->overflow.value->sec.peer_addr;
    else if (t == BLE_STORE_OBJ_TYPE_CCCD) writer = ev->overflow.value->cccd.peer_addr;
    else {                                       // other per-peer records: protect whoever is connected now
      ble_gap_conn_desc d;
      has_writer = bt_conn != BT_NONE && ble_gap_conn_find(bt_conn, &d) == 0;
      if (has_writer) writer = d.peer_id_addr;
    }

    if (t == BLE_STORE_OBJ_TYPE_CCCD) {
      BtCccdTally tl = {};
      ble_store_iterate(BLE_STORE_OBJ_TYPE_CCCD, bt_cccd_tally_cb, &tl);
      int v = -1;                                // prefer a peer no slot holds, else any other peer
      for (int i = 0; i < tl.n && v < 0; i++) if (!bt_addr_eq(tl.peer[i], writer) && !bt_in_slot(tl.peer[i])) v = i;
      for (int i = 0; i < tl.n && v < 0; i++) if (!bt_addr_eq(tl.peer[i], writer)) v = i;
      if (v < 0) { DLog.printf("[bt] store: cccd full, nothing to free for %s\n", bt_addr_str(writer)); return BLE_HS_ESTORE_CAP; }
      union ble_store_key k = {};
      k.cccd.peer_addr = tl.peer[v];
      int rc = ble_store_util_delete_all(BLE_STORE_OBJ_TYPE_CCCD, &k);
      DLog.printf("[bt] store: cccd full -> dropped %u cccd of %s (bond kept, rc %d) for %s\n",
                  (unsigned)tl.cnt[v], bt_addr_str(tl.peer[v]), rc, bt_addr_str(writer));
      return rc;
    }

    ble_addr_t peers[8];
    int n = 0;
    if (ble_store_util_bonded_peers(peers, &n, 8)) n = 0;
    for (int i = 0; i < n; i++) {
      if (has_writer && bt_addr_eq(peers[i], writer)) continue;
      if (bt_in_slot(peers[i])) continue;
      int rc = ble_gap_unpair(&peers[i]);
      DLog.printf("[bt] store: full (type %d) -> unpaired stray bond %s (rc %d)\n", t, bt_addr_str(peers[i]), rc);
      return rc;
    }
    DLog.printf("[bt] store: full (type %d), only slot bonds -> refuse, slots kept\n", t);
    return BLE_HS_ESTORE_CAP;
  }
};

// Serial 'k': bonds in the store (+ which slot) and CCCD records per peer
static void bt_store_dump() {
  if (!bt_up) { DLog.println("[bt] store: BLE not up (send 'b' first)"); return; }
  ble_addr_t peers[8];
  int n = 0;
  int rc = ble_store_util_bonded_peers(peers, &n, 8);
  BtCccdTally tl = {};
  ble_store_iterate(BLE_STORE_OBJ_TYPE_CCCD, bt_cccd_tally_cb, &tl);
  int total = 0;
  for (int i = 0; i < tl.n; i++) total += tl.cnt[i];
  DLog.printf("[bt] store: %d bonds (rc %d, max %d), %d cccd (max %d)\n", n, rc, (int)CONFIG_BT_NIMBLE_MAX_BONDS, total, (int)CONFIG_BT_NIMBLE_MAX_CCCDS);
  for (int i = 0; i < n; i++) {
    int slot = -1, cc = 0;
    for (int s = 0; s < BT_SLOTS; s++) if (bt_addr[s].type != 0xFF && bt_addr_eq(bt_addr[s], peers[i])) slot = s;
    for (int j = 0; j < tl.n; j++) if (bt_addr_eq(tl.peer[j], peers[i])) cc = tl.cnt[j];
    DLog.printf("[bt]   %s  %s  cccd %d\n", bt_addr_str(peers[i]), slot >= 0 ? BT_SLOT_NAMES[slot] : "(no slot)", cc);
  }
  for (int j = 0; j < tl.n; j++) {
    bool bonded = false;
    for (int i = 0; i < n; i++) if (bt_addr_eq(tl.peer[j], peers[i])) bonded = true;
    if (!bonded) DLog.printf("[bt]   %s  (no bond)  cccd %d\n", bt_addr_str(tl.peer[j]), (int)tl.cnt[j]);
  }
}

static void bt_init() {
  if (bt_inited) return;
  bt_inited = true;
  DLog.printf("[bt] init (internal free %u largest %u, psram free %u)\n",
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  Serial.flush();
  if (!BLEDevice::init(BT_NAME) || !BLEDevice::getInitialized()) {   // on failure carry on without BLE (no reboot loop)
    DLog.printf("[bt] init FAILED - BLE off (mem released %d, ctrl status %d, internal free %u largest %u)\n",
                (int)btMemReleased(BT_MODE_BLE), (int)esp_bt_controller_get_status(),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    bt_pair_slot = -1;
    return;                                      // bt_inited stays true (no retry), bt_up false = nothing is sent
  }
  BLEDevice::setDeviceCallbacks(new BtDevCb());         // store full: keep slot bonds (1.2.10)
  BLESecurity *sec = new BLESecurity();
  sec->setCapability(ESP_IO_CAP_IO);                     // DisplayYesNo -> numeric comparison (no Just Works: MITM required)
  sec->setAuthenticationMode(true, true, true);          // bonding, MITM, Secure Connections
  sec->setInitEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
  sec->setRespEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);   // get the host's IRK -> RPA resolves to its identity address
  BLESecurity::setForceAuthentication(true);             // request security right after connecting
  BLEDevice::setSecurityCallbacks(new BtSecCb());
  BLEServer *srv = BLEDevice::createServer();
  srv->setCallbacks(new BtServerCb());
  srv->advertiseOnDisconnect(false);                     // bt_loop decides when to advertise
  int rc = bt_gatt_register();                           // after createServer reset the GATT table, before start
  if (rc) { DLog.printf("[bt] gatt register FAILED rc %d - BLE off\n", rc); bt_pair_slot = -1; return; }
  srv->start();                                          // ble_gatts_start -> handles filled in
  ble_gap_event_listener_register(&bt_gap_listener, bt_gap_event, NULL);
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->setAppearance(HID_MOUSE);
  adv->addServiceUUID(BLEUUID((uint16_t)0x1812));
  adv->setScanResponse(true);
  DLog.printf("[bt] report handles cc %u wheel %u bat %u\n", (unsigned)bt_h_cc, (unsigned)bt_h_wheel, (unsigned)bt_h_bat);
  bt_up = bt_h_cc && bt_h_wheel;
  if (!bt_up) { DLog.println("[bt] report handles missing - BLE off"); bt_pair_slot = -1; return; }
  bt_slots_refresh();
  bt_seq = bt_seq + 1;
}

static void bt_adv_set(bool on) {
  if (on == bt_adv || !bt_up) return;
  bt_adv = on;
  if (on) BLEDevice::startAdvertising();
  else BLEDevice::stopAdvertising();
  DLog.printf("[bt] advertising %s\n", on ? "on" : "off");
}

// Send: update the report value and notify through NimBLE (only when bt_ready = encrypted link to the selected slot)
static bool bt_notify(uint16_t h, uint8_t *v, const uint8_t *r, uint16_t n) {
  uint16_t conn = bt_conn;
  if (!bt_ready || !bt_up || !h || conn == BT_NONE) return false;
  memcpy(v, r, n);
  struct os_mbuf *om = ble_hs_mbuf_from_flat(r, n);
  if (!om) return false;
  int rc = ble_gatts_notify_custom(conn, h, om);  // NimBLE takes om on success and failure
  if (rc) DLog.printf("[bt] notify rc %d\n", rc);
  return rc == 0;
}

static bool bt_send_cc(uint16_t usage) {
  uint8_t r[2] = {(uint8_t)usage, (uint8_t)(usage >> 8)};
  return bt_notify(bt_h_cc, bt_v_cc, r, sizeof r);
}

static bool bt_send_wheel(int8_t wheel, int8_t pan) {
  uint8_t r[5] = {0, 0, 0, (uint8_t)wheel, (uint8_t)pan};
  return bt_notify(bt_h_wheel, bt_v_wheel, r, sizeof r);
}

// Battery % guess. Provisional curve = the table in the board vendor's sample firmware (marked there as
// unfinished, to be tuned per device). Once bat_curve_log() has a full discharge, this table can be replaced
static const int16_t BAT_MV[]  = {3200, 3250, 3390, 3570, 3740, 3840, 4100};
static const int8_t  BAT_PCT[] = {   0,    4,   20,   40,   60,   80,  100};
static int bat_pct(int32_t mv) {
  const int n = sizeof BAT_MV / sizeof BAT_MV[0];
  if (mv <= BAT_MV[0]) return 0;
  if (mv >= BAT_MV[n - 1]) return 100;
  for (int i = 1; i < n; i++)
    if (mv < BAT_MV[i]) return BAT_PCT[i - 1] + (int)((mv - BAT_MV[i - 1]) * (BAT_PCT[i] - BAT_PCT[i - 1]) / (BAT_MV[i] - BAT_MV[i - 1]));
  return 100;
}

// Battery level (HOGP battery service - Windows shows it as % in the Bluetooth list). From the curve above,
// 100 on USB power. There is no fuel gauge chip, so it is rough - the knob screen shows a 5-step symbol, not a %
static void bt_battery(int32_t mv, bool usb_power) {
  static int last = -1;
  if (!bt_up) return;
  int pct = usb_power ? 100 : bat_pct(mv);
  if (pct == last) return;
  last = pct;
  bt_bat_level = (uint8_t)pct;
  ble_gatts_chr_updated(bt_h_bat);              // notifies subscribed hosts only (NimBLE checks the CCCD)
}

// ---------- USB HID ----------
// Nothing is sent over USB while the PC is not holding the link (SendReport would block the UI) -> then over
// BLE if the selected host is connected
static bool usb_fake_off = false;                // test (serial 'u'): act as if USB were unplugged, to try the BLE path with a log
static bool usb_live() { return (bool)USB && !usb_suspended && !usb_fake_off; }
static bool hid_send(uint16_t key, int times = 1) {
  if (usb_live()) {
    for (int i = 0; i < times; i++) {
      Consumer.press(key);
      Consumer.release();
    }
    return true;
  }
  if (!bt_ready) return false;
  for (int i = 0; i < times; i++) { bt_send_cc(key); bt_send_cc(0); }
  return true;
}

// PC agent alive: when the last output report arrived (loop reads and writes it). The content is ignored
static uint32_t agent_seen_t = 0;
static bool agent_alive() { return agent_seen_t && millis() - agent_seen_t < AGENT_ALIVE_MS; }

// Radial events: over USB when USB is up, otherwise to the selected slot's BLE host (one path per action).
// Called from hand actions only
static uint8_t agent_seq = 0;
static bool agent_send(uint8_t ev, int8_t delta) {
  uint8_t r[AGENT_REPORT_SIZE] = {ev, (uint8_t)delta, (uint8_t)(agent_seq + 1), AGENT_PROTO_VER};   // rest is 0
  bool ok;
  if (usb_live()) ok = AgentHID.write(r, 4) == 4;   // the core pads it to one 63-byte report
  else ok = bt_notify(bt_h_agent, bt_v_agent, r, sizeof r);
  if (ok) agent_seq++;
  return ok;
}

// ---------- HTTP mode (KNOB_WIFI + HTTP_URL) ----------
// Rule: data from the network never creates USB input. This task only touches http_* values, never HID.
// Detents pile up in http_pending; the task sends one request at a time (detents turned meanwhile go in the next)
#if KNOB_HTTP
static portMUX_TYPE http_mux = portMUX_INITIALIZER_UNLOCKED;
static int32_t http_pending = 0;
static bool http_tap_req = false;
static volatile uint32_t http_seq = 0;         // +1 per finished request
static volatile int http_code = 0;             // last HTTP status (<= 0 = connection error)
static volatile int http_value = INT32_MIN;    // "value" from the last reply, if any

static bool http_post(const String &body) {
  if (WiFi.status() != WL_CONNECTED) { http_code = -1; return false; }
  HTTPClient http;
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setConnectTimeout(1500);
  if (!http.begin(HTTP_URL)) { http_code = -1; return false; }
  http.addHeader("Content-Type", "application/json");
#ifdef HTTP_AUTH_HEADER
  http.addHeader(HTTP_AUTH_HEADER, HTTP_AUTH_VALUE);
#endif
  int code = http.POST(body);
  if (code >= 200 && code < 300) {
    String r = http.getString();
    int i = r.indexOf("\"value\"");
    if (i >= 0) http_value = r.substring(r.indexOf(':', i) + 1).toInt();
  }
  http.end();
  http_code = code;
  DLog.printf("[http] %s -> %d\n", body.c_str(), code);
  return code >= 200 && code < 300;
}

static void http_task(void *) {
  for (;;) {
    int32_t d;
    bool tap;
    portENTER_CRITICAL(&http_mux);
    d = http_pending; http_pending = 0;
    tap = http_tap_req; http_tap_req = false;
    portEXIT_CRITICAL(&http_mux);
    if (tap) { http_post("{\"event\":\"tap\"}"); http_seq = http_seq + 1; }
    if (d) {
      if (d > HTTP_DELTA_MAX) d = HTTP_DELTA_MAX;
      if (d < -HTTP_DELTA_MAX) d = -HTTP_DELTA_MAX;
      http_post("{\"event\":\"turn\",\"delta\":" + String(d) + "}");
      http_seq = http_seq + 1;
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}
#endif

#if KNOB_NOW_PLAYING
static void utf8_copy(char *dst, const char *src, size_t size) {   // strlcpy that never cuts a character in half
  size_t n = strlen(src);
  if (n >= size) {
    n = size - 1;
    while (n > 0 && ((uint8_t)src[n] & 0xC0) == 0x80) n--;   // src[n] continues a character = the cut is inside it
  }
  memcpy(dst, src, n);
  dst[n] = 0;
}

// np_* = the source API. [[maybe_unused]]: a build with the screen but no source compiled in (KNOB_NP_WIFI 0) has no caller
// "" title = nothing playing (same as np_clear). where = shown after the artist (e.g. "Kitchen", "PC")
[[maybe_unused]] static void np_track(const char *title, const char *artist, const char *where, const char *cover_id) {
  portENTER_CRITICAL(&np_mux);
  utf8_copy(np_title, title, sizeof np_title);
  utf8_copy(np_artist, artist, sizeof np_artist);
  utf8_copy(np_where, where, sizeof np_where);
  utf8_copy(np_cover, cover_id, sizeof np_cover);
  np_seq = np_seq + 1;
  portEXIT_CRITICAL(&np_mux);
  DLog.printf("[np] track '%s' / '%s' @%s cover %s\n", title, artist, where, cover_id[0] ? cover_id : "-");
}

[[maybe_unused]] static void np_clear() { np_track("", "", "", ""); }

// For sources that fetch covers: the id the screen still needs (false = none, or it is already waiting)
[[maybe_unused]] static bool np_cover_wanted(char *out) {
  portENTER_CRITICAL(&np_mux);
  strlcpy(out, np_want, NP_ID_LEN);
  bool w = out[0] && !(np_ready >= 0 && !strcmp(np_ready_id, out));
  portEXIT_CRITICAL(&np_mux);
  return w;
}

[[maybe_unused]] static bool np_cover_begin(const char *id) {   // false = no PSRAM buffers
  if (!np_buf[0]) return false;
  portENTER_CRITICAL(&np_mux);
  np_rx = np_shown == 0 ? 1 : 0;               // never the buffer on screen
  if (np_ready == np_rx) np_ready = -1;        // an older finished cover the screen has not taken
  utf8_copy(np_rx_id, id, sizeof np_rx_id);
  np_rx_got = 0;
  portEXIT_CRITICAL(&np_mux);
  return true;
}

[[maybe_unused]] static void np_cover_write(uint32_t offset, const uint8_t *data, size_t len) {   // pieces in any order
  portENTER_CRITICAL(&np_mux);
  int b = np_rx;
  portEXIT_CRITICAL(&np_mux);
  if (b < 0 || offset > COVER_BYTES || len > COVER_BYTES - offset) return;
  memcpy(np_buf[b] + offset, data, len);
  portENTER_CRITICAL(&np_mux);
  if (np_rx == b) np_rx_got += len;
  portEXIT_CRITICAL(&np_mux);
}

// Outside the circle -> black, with a soft 1 px edge (a server may have done it already: same result)
static void np_mask_circle(uint8_t *p) {
  const float c = (COVER_PX - 1) / 2.0f, r = COVER_PX / 2.0f, in2 = (r - 0.5f) * (r - 0.5f);
  for (int y = 0; y < COVER_PX; y++) {
    for (int x = 0; x < COVER_PX; x++) {
      float d2 = (x - c) * (x - c) + (y - c) * (y - c);
      if (d2 <= in2) continue;
      float a = r - sqrtf(d2) + 0.5f;           // pixel coverage
      uint8_t *q = p + 2 * (y * COVER_PX + x);
      uint16_t v = 0;
      if (a > 0) {
        uint16_t o = q[0] | (q[1] << 8);
        v = ((int)((o >> 11) * a) << 11) | ((int)(((o >> 5) & 63) * a) << 5) | (int)((o & 31) * a);
      }
      q[0] = v & 0xFF;
      q[1] = v >> 8;
    }
  }
}

// ok = the source got it all. Shown only if every byte arrived for the same id
[[maybe_unused]] static void np_cover_end(const char *id, bool ok) {
  char t[NP_ID_LEN];
  utf8_copy(t, id, sizeof t);
  portENTER_CRITICAL(&np_mux);
  int b = np_rx;
  bool done = ok && b >= 0 && !strcmp(t, np_rx_id) && np_rx_got == COVER_BYTES;
  np_rx = -1;
  portEXIT_CRITICAL(&np_mux);
  if (!done) { DLog.printf("[np] cover %s failed\n", t); return; }
  np_mask_circle(np_buf[b]);                   // buffer b is neither on screen nor ready yet: ours alone
  portENTER_CRITICAL(&np_mux);
  strlcpy(np_ready_id, t, sizeof np_ready_id);
  np_ready = b;
  portEXIT_CRITICAL(&np_mux);
}
#endif

#if KNOB_NP_WIFI
// ---------- Now playing source: your server over Wi-Fi (docs/wifi.md) ----------
// The knob connects out, nothing listens: GET {NP_BASE_URL}/events = a server-sent event stream kept open,
// GET {NP_BASE_URL}/cover/<id> for each new cover. Unknown ops are ignored. What arrives only changes the
// cover screen (np_*), never USB / Bluetooth input
static_assert(NP_BASE_URL[0] == 'h' && NP_BASE_URL[1] == 't' && NP_BASE_URL[2] == 't' && NP_BASE_URL[3] == 'p' &&
              NP_BASE_URL[4] == ':', "NP_BASE_URL must start with http://");

static String np_json_str(const String &j, const char *key) {   // "key": "value" - \" \\ unescaped, \uXXXX dropped
  int i = j.indexOf(String("\"") + key + "\"");
  if (i < 0) return "";
  i = j.indexOf('"', j.indexOf(':', i) + 1);
  if (i < 0) return "";
  String out;
  for (int k = i + 1; k < (int)j.length(); k++) {
    char ch = j[k];
    if (ch == '"') return out;
    if (ch == '\\' && k + 1 < (int)j.length()) {
      char n = j[++k];
      if (n == 'u') { k += 4; continue; }
      out += n == 'n' || n == 't' || n == 'r' ? ' ' : n;
      continue;
    }
    out += ch;
  }
  return "";
}

static void np_add_key(HTTPClient &http) {
#ifdef NP_KEY_HEADER
  http.addHeader(NP_KEY_HEADER, NP_KEY);
#endif
}

static bool np_fetch_cover(const char *id) {
  HTTPClient http;
  http.setTimeout(4000);
  http.setConnectTimeout(1500);
  if (!http.begin(String(NP_BASE_URL) + "/cover/" + id)) return false;
  np_add_key(http);
  int code = http.GET();
  int size = code == 200 ? http.getSize() : -1;
  uint32_t got = 0;
  static uint8_t *chunk = (uint8_t *)heap_caps_malloc(1024, MALLOC_CAP_SPIRAM);   // this task only (internal RAM is tight)
  if (size == COVER_BYTES && chunk && np_cover_begin(id)) {
    WiFiClient *s = http.getStreamPtr();
    for (uint32_t t0 = millis(); got < COVER_BYTES && millis() - t0 < 6000; ) {
      size_t want = COVER_BYTES - got < 1024 ? COVER_BYTES - got : 1024;
      int n = s->read(chunk, want);
      if (n > 0) { np_cover_write(got, chunk, n); got += n; }
      else vTaskDelay(pdMS_TO_TICKS(5));
    }
    np_cover_end(id, got == COVER_BYTES);
  }
  http.end();
  DLog.printf("[np] cover %s -> %d, %d bytes (got %u)\n", id, code, size, (unsigned)got);
  return got == COVER_BYTES;
}

static void np_wifi_task(void *) {
  char failed[NP_ID_LEN] = "";
  uint32_t failed_t = 0;
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) { vTaskDelay(pdMS_TO_TICKS(2000)); continue; }
    HTTPClient http;
    http.useHTTP10(true);                      // no chunked encoding: read the stream as it comes
    http.setConnectTimeout(3000);
    http.setTimeout(5000);
    int status = -1;
    bool got_track = false;
    if (http.begin(String(NP_BASE_URL) + "/events")) {
      np_add_key(http);
      http.addHeader("Accept", "text/event-stream");
      status = http.GET();
    }
    DLog.printf("[np] events -> %d\n", status);
    if (status == 200) {
      WiFiClient *c = http.getStreamPtr();
      uint32_t last = millis();
      String line;
      while (c->connected() && millis() - last < NP_QUIET_MS) {   // the server pings: silence = dead link
        while (c->available()) {
          char ch = c->read();
          last = millis();
          if (ch == '\r') continue;
          if (ch != '\n') { if (line.length() < 700) line += ch; continue; }   // 3 bytes per Korean character
          if (line.startsWith("data:")) {      // lines starting with ':' (comments, pings) are ignored
            String j = line.substring(line[5] == ' ' ? 6 : 5);
            if (np_json_str(j, "op") == "track") {
              String t = np_json_str(j, "title");
              np_track(t.c_str(), np_json_str(j, "artist").c_str(), np_json_str(j, "where").c_str(), np_json_str(j, "cover").c_str());
              got_track = t.length() > 0;
            }
          }
          line = "";
        }
        // a cover the screen needs: fetched between events (the stream waits in the socket meanwhile)
        char want[NP_ID_LEN];
        if (np_cover_wanted(want) && !(!strcmp(want, failed) && millis() - failed_t < COVER_RETRY_MS)) {
          if (!np_fetch_cover(want)) { strlcpy(failed, want, sizeof failed); failed_t = millis(); }
        }
        vTaskDelay(pdMS_TO_TICKS(50));
      }
    }
    http.end();
    DLog.printf("[np] events closed (%d)\n", status);
    if (got_track) np_clear();                 // what played while we were away is unknown; the server sends it on reconnect
    vTaskDelay(pdMS_TO_TICKS(status == 200 ? 5000 : status < 0 ? 10000 : 60000));   // refused (bad key...) = slowly
  }
}
#endif

// Acceleration: detents within ACCEL_WINDOW_MS -> detents/s -> factor. Slow = 1x
static float accel_factor(int n) {
  static uint32_t t_ring[16];
  static uint8_t c_ring[16], w = 0;
  uint32_t now = millis();
  t_ring[w & 15] = now; c_ring[w & 15] = n; w++;
  int sum = 0;
  for (int i = 0; i < 16; i++) if (c_ring[i] && now - t_ring[i] < ACCEL_WINDOW_MS) sum += c_ring[i];
  float sps = sum * 1000.0f / ACCEL_WINDOW_MS;
  if (sps <= ACCEL_START_SPS) return 1.0f;
  if (sps >= ACCEL_FULL_SPS) return ACCEL_MAX;
  return 1.0f + (ACCEL_MAX - 1.0f) * (sps - ACCEL_START_SPS) / (ACCEL_FULL_SPS - ACCEL_START_SPS);
}

// Wheel only: x, y = 0, no buttons. Clockwise (+) = down (vertical) / right (horizontal).
// With the host's Resolution Multiplier on, one notch = WHEEL_HIRES units (keeps the fraction of the
// acceleration factor); otherwise whole notches and the fraction carries over to the next detent.
// Over BLE: no high resolution (whole notches)
static bool scroll_send(int steps) {
  bool usb = usb_live();
  if (!usb && !bt_ready) return false;
  static float frac = 0;
  static int last_dir = 0;
  if (scroll_h ? rev_h : rev_v) steps = -steps;        // 1.3.0 user direction (the ring flash keeps the hand's side)
  int dir = steps > 0 ? 1 : -1, n = steps * dir;
  if (dir != last_dir) { frac = 0; last_dir = dir; }
  bool hi = usb && Wheel.hires(scroll_h);
  float af = accel_factor(n);                          // always record history so turning accel back on starts clean
  if (!scroll_accel) af = 1.0f;
  float units = n * af * SCROLL_FINE * (scroll_h ? SCROLL_H_PER_STEP : SCROLL_V_PER_STEP) * (hi ? WHEEL_HIRES : 1) + frac;
  int u = (int)units;
  frac = units - u;
  bool ok = true;
  while (u > 0) {                                      // max 127 per report
    int c = u > 127 ? 127 : u;
    u -= c;
    int8_t v = (int8_t)(c * dir);
    if (usb) ok &= scroll_h ? Wheel.send(0, v) : Wheel.send(-v, 0);   // HID wheel + = up, AC Pan + = right
    else     ok &= scroll_h ? bt_send_wheel(0, v) : bt_send_wheel(-v, 0);
  }
  return ok;
}

// ---------- Bottom LED ring (WS2812 via RMT at 10 MHz = 0.1 us ticks) ----------
// Priority: Toy spin (moving dot) > turn flash (mode colour) > timer done (blink) > timer remaining > dim mode colour
static rmt_data_t led_buf[LED_N * 24];
static bool led_ok = false;
static uint32_t led_flash_t0 = 0;
static bool led_anim = false;
static uint32_t led_cols[LED_N], led_prev[LED_N];
static bool led_prev_ok = false;

// ---------- Toy ----------
// Sends nothing. Slow = counter-clockwise / clockwise clicks (effect and ring/LED colour per direction).
// Flick and let go = spinning top: a "virtual knob" keeps going at the release speed with a tick and a moving LED
// dot per detent, slowing down steadily. Tap = stop at once. Speed = detents in the last 250 ms (very fast turns
// give pulses too short to count, so ignored pulses count too). A serial summary line after each run (tuning)
static int32_t toy_count = 0;
static uint32_t toy_run_t0 = 0, toy_run_last = 0;
static int toy_run_steps = 0, toy_run_ign = 0, toy_run_minlow = 9999, toy_run_mingap = 9999;
static float toy_run_peak = 0;                  // highest detents/s in a 250 ms window
static uint32_t toy_win_t[32]; static uint8_t toy_win_n[32]; static uint8_t toy_win_w = 0;
static uint32_t toy_last_step = 0;              // last detent (ignored pulses too), 0 = release already handled
static float toy_last_sps = 0;
static int toy_last_dir = 1;
// spinning top
static bool spin_on = false;
static float spin_w = 0, spin_pos = 0, spin_decel = 0;   // detents/s, detents passed (fraction), detents/s^2
static int spin_dir = 1, spin_tick = 0;
static uint32_t spin_t0 = 0, spin_t_last = 0, spin_end_t = 0;
static float spin_end_pos = 0;

static void toy_mark(int n, uint32_t t, int dir) {   // add n detents to the speed window (loop only)
  toy_win_t[toy_win_w & 31] = t; toy_win_n[toy_win_w & 31] = (uint8_t)n; toy_win_w++;
  int win = 0;
  for (int i = 0; i < 32; i++) if (toy_win_n[i] && t - toy_win_t[i] < 250) win += toy_win_n[i];
  toy_last_sps = win * 4.0f;
  toy_last_step = t ? t : 1;
  toy_last_dir = dir;
  if (toy_last_sps > toy_run_peak) toy_run_peak = toy_last_sps;
}

// Length cap: from now (start or last push) the top stops within the cap - slow down faster if needed
static void spin_set_decel(uint32_t now) {
  bool batt = !usb_ok_now && now > USB_GRACE_MS;
  uint32_t cap = batt ? TOY_SPIN_BATT_MS : TOY_SPIN_MAX_MS;
  spin_decel = TOY_SPIN_DECEL;
  if (spin_w / spin_decel * 1000.0f > cap) spin_decel = spin_w * 1000.0f / cap;
}

static void toy_spin_stop(const char *why) {
  if (!spin_on) return;
  spin_on = false;
  spin_end_t = millis(); spin_end_pos = spin_pos;
  DLog.printf("[toy] spin end (%s) %lums %d ticks\n", why, (unsigned long)(spin_end_t - spin_t0), spin_tick);
}

static uint32_t mode_color(int m) {
  ModeKind k = MODES[m].kind;
  if (k == MODE_PC_VOLUME) return RING_PC_FLASH;
  if (k == MODE_TIMER) return RING_TIMER_FLASH;
  if (k == MODE_TOY) return RING_TOY_FLASH;
  if (k == MODE_BT) return RING_BT_FLASH;
  if (k == MODE_AGENT) return RING_AGENT_FLASH;
  if (k == MODE_HTTP) return RING_HTTP_FLASH;
  if (scroll_media) return RING_MEDIA_FLASH;
  return scroll_h ? col_h : col_v;
}

static uint32_t scale_rgb(uint32_t rgb, int pct) {
  if (pct <= 0) return 0;
  return ((((rgb >> 16) & 255) * pct / 100) << 16) | ((((rgb >> 8) & 255) * pct / 100) << 8) | ((rgb & 255) * pct / 100);
}

static void led_push() {
  if (!led_ok || (led_prev_ok && !memcmp(led_cols, led_prev, sizeof(led_cols)))) return;
  memcpy(led_prev, led_cols, sizeof(led_cols));
  led_prev_ok = true;
  int k = 0;
  for (int i = 0; i < LED_N; i++) {
    const uint8_t grb[3] = {(uint8_t)(led_cols[i] >> 8), (uint8_t)(led_cols[i] >> 16), (uint8_t)led_cols[i]};
    for (int c = 0; c < 3; c++)
      for (int bit = 7; bit >= 0; bit--) {
        bool one = (grb[c] >> bit) & 1;
        led_buf[k].level0 = 1; led_buf[k].duration0 = one ? 8 : 4;    // 1 = 0.8 us high, 0 = 0.4 us high
        led_buf[k].level1 = 0; led_buf[k].duration1 = one ? 4 : 8;
        k++;
      }
  }
  rmtWrite(LED_PIN, led_buf, LED_N * 24, 5);                         // ~0.35 ms, line stays low after = reset
}

static void led_fill(uint32_t rgb) { for (int i = 0; i < LED_N; i++) led_cols[i] = rgb; }

static void led_flash() { led_flash_t0 = millis(); led_anim = true; }

static uint32_t timer_left_ms() {
  if (timer_st == T_RUN) { uint32_t n = millis(); return (int32_t)(timer_end - n) > 0 ? timer_end - n : 0; }
  if (timer_st == T_PAUSE) return timer_left;
  if (timer_st == T_IDLE) return (uint32_t)timer_set_min * 60000UL;
  return 0;
}

static void led_tick() {
  static uint32_t last = 0;
  uint32_t now = millis();
  if (now - last < 10) return;
  last = now;
  bool timer_mode = !menu && cur_kind() == MODE_TIMER;
  bool toy_mode = !menu && cur_kind() == MODE_TOY;
  if (led_anim && now - led_flash_t0 >= LED_FADE_MS) led_anim = false;
  bool spin_fading = toy_mode && !spin_on && spin_end_t && now - spin_end_t < LED_FADE_MS;
  if (toy_mode && (spin_on || spin_fading)) {                        // spinning top: a dot + tail goes round, fades where it stops
    float pos = spin_on ? spin_pos : spin_end_pos;
    float f = spin_on ? 1.0f : 1.0f - (float)(now - spin_end_t) / LED_FADE_MS;
    uint32_t col = spin_dir < 0 ? TOY_LEFT_COL : TOY_RIGHT_COL;
    int head = ((int)(pos * LED_N / TOY_STEPS_PER_REV) % LED_N) * spin_dir;   // flip the sign if it runs the wrong way on yours
    head = ((head % LED_N) + LED_N) % LED_N;
    led_fill(scale_rgb(TOY_RIGHT_COL, spin_on ? LED_DIM_PCT / 2 : (int)(LED_DIM_PCT * (1 - f))));
    for (int k = 0; k < 3; k++) {
      int i = ((head - k * spin_dir) % LED_N + LED_N) % LED_N;
      led_cols[i] = scale_rgb(col, (int)((TOY_SPIN_LED_PCT >> k) * f));
    }
  } else if (led_anim && !timer_mode) {                              // turn flash (timer mode shows remaining LEDs instead)
    float f = 1.0f - (float)(now - led_flash_t0) / LED_FADE_MS;      // ease-out
    uint32_t c = toy_mode ? (toy_last_dir < 0 ? TOY_LEFT_COL : TOY_RIGHT_COL) : mode_color(menu ? mode_order[menu_sel] : cur_mode);
    led_fill(scale_rgb(c, LED_DIM_PCT + (int)((LED_FLASH_PCT - LED_DIM_PCT) * f * f)));
  } else if (timer_st == T_DONE) {                                   // timer done: blink
    led_fill((now / 400) % 2 ? scale_rgb(RING_TIMER_FLASH, LED_FLASH_PCT) : 0);
  } else if (timer_st == T_RUN || timer_st == T_PAUSE || (timer_mode && timer_set_min > 0)) {
    uint32_t left = timer_left_ms();                                 // remaining LEDs (one = 5 min, rounded up)
    int lit = (int)((left + TIMER_LED_MIN * 60000UL - 1) / (TIMER_LED_MIN * 60000UL));
    int pct = timer_st == T_RUN ? TIMER_LED_PCT : TIMER_LED_PCT / 2;
    for (int i = 0; i < LED_N; i++) led_cols[i] = i < lit ? scale_rgb(RING_TIMER_FLASH, pct) : 0;
  } else {
    led_fill(scale_rgb(mode_color(menu ? mode_order[menu_sel] : cur_mode), LED_DIM_PCT));
  }
  led_push();
}

// ---------- Screen ----------
// The ring is a "sent" cue, not a value: the half you turned towards lights up and fades
static void ring_fade_cb(void *o, int32_t v) {
  lv_obj_set_style_arc_opa((lv_obj_t *)o, (lv_opa_t)v, LV_PART_INDICATOR);
}

// Volume is the host endpoint value, not an estimate based on detents.
static const PcVolumeState *volume_live_state() {
  const PcVolumeState &state = usb_live() ? pc_volume_usb : pc_volume_ble;
  return (usb_live() || bt_ready) && pc_volume_fresh(state, millis()) ? &state : nullptr;
}
static bool volume_agent_control() {
  const PcVolumeState *state = volume_live_state();
  return usb_live() && state && state->direct_control;
}
static bool volume_send_steps(int8_t steps) {
  // Never send both paths for one detent. Legacy/no-agent/BT retains HID.
  if (volume_agent_control()) return agent_send(AGENT_EV_VOLUME_STEP, steps);
  return hid_send(steps > 0 ? CONSUMER_CONTROL_VOLUME_INCREMENT :
                  CONSUMER_CONTROL_VOLUME_DECREMENT, abs((int)steps) * VOL_KEYS_PER_STEP);
}
static void volume_draw() {
  const PcVolumeState *state = volume_live_state();
  lv_anim_delete(arc, ring_fade_cb);
  lv_obj_set_style_arc_width(arc, 14, LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, 14, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
  lv_obj_remove_flag(vol_status, LV_OBJ_FLAG_HIDDEN);
  if (state) {
    lv_obj_add_flag(icon, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(vol_value, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text_fmt(vol_value, "%u", (unsigned)state->level);
    lv_obj_set_style_text_color(vol_value, lv_color_hex(state->muted ? 0x969696 : 0xFFFFFF), 0);
    const char *route = !usb_live() ? "BT / USB only" :
                        !state->route_supported ? "Update Agent" :
                        state->route == 2 ? "3.5mm" : state->route == 1 ? "PC" :
                        state->route == 3 ? "Route error" : "USB not ready";
    lv_label_set_text_fmt(vol_status, "%s | %s", state->muted ? "MUTE" : "%", route);
    lv_arc_set_angles(arc, 0, (state->level * 270U + 50U) / 100U);
    lv_obj_set_style_arc_color(arc, lv_color_hex(state->muted ? 0x6B6B6B :
                              usb_live() && state->route_supported && state->route == 2 ? 0x3FBFB2 : RING_PC_FLASH), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(arc, state->level ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_text_color(mute_icon, lv_color_hex(state->muted ? 0xFFFFFF : 0x8a8a8a), 0);
  } else {
    lv_obj_remove_flag(icon, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(vol_value, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(vol_status, agent_alive() ? "No volume data" : "PC Agent required");
    lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_text_color(mute_icon, lv_color_hex(0x8a8a8a), 0);
  }
}
static void volume_tick() {
  if (!usb_live()) pc_volume_usb.valid = false;
  if (!bt_ready) pc_volume_ble.valid = false;
  const PcVolumeState *state = volume_live_state();
  const int sig = state ? (int)state->level + (state->muted ? 128 : 0) +
                  (state->route_supported ? 256 : 0) + 512 * state->route +
                  (usb_live() ? 2048 : 0) : (agent_alive() ? -2 : -1);
  static int last = -3;
  if (sig != last) {
    last = sig;
    lcd_activity();  // level, mute, route or link validity changed; not heartbeat arrival
    if (cur_kind() == MODE_PC_VOLUME) volume_draw();
  }
}

static void ring_flash(int dir) {        // +1 clockwise (right half), -1 counter-clockwise (left half), 0 whole ring
  if (cur_kind() == MODE_PC_VOLUME) { led_flash(); return; }
  // arc is rotated 135 deg: 0 = bottom left, 135 = top, 270 = bottom right
  if (dir > 0)      lv_arc_set_angles(arc, 135, 270);
  else if (dir < 0) lv_arc_set_angles(arc, 0, 135);
  else              lv_arc_set_angles(arc, 0, 270);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, arc);
  lv_anim_set_exec_cb(&a, ring_fade_cb);
  lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_TRANSP);
  lv_anim_set_duration(&a, 450);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_delete(arc, ring_fade_cb);
  lv_anim_start(&a);
  led_flash();                               // bottom LED ring flashes too
}

// Show the current mode: name at the top, centre icon, ring colours, buttons
static void apply_mode() {
  ModeKind kind = cur_kind();
  bool scr_mode = MODES[cur_mode].kind == MODE_SCROLL;   // Scroll mode (scroll | media pages)
  bool pc = kind == MODE_PC_VOLUME, timer = kind == MODE_TIMER, net = kind == MODE_HTTP, toy = kind == MODE_TOY;
  bool bt = kind == MODE_BT, media = kind == MODE_MEDIA, agent = kind == MODE_AGENT;
  static bool was_pc = false;
  if (!pc) volume_tap_cancel();
  if (was_pc && !pc) {
    lv_anim_delete(arc, ring_fade_cb);
    lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(arc, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, false, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(arc, false, LV_PART_INDICATOR);
  }
  was_pc = pc;
  uint32_t mc = pc ? RING_PC_MAIN  : timer ? RING_TIMER_MAIN  : net ? RING_HTTP_MAIN  : toy ? RING_TOY_MAIN  : bt ? RING_BT_MAIN
              : media ? RING_MEDIA_MAIN  : agent ? RING_AGENT_MAIN  : scroll_main(scroll_h);
  uint32_t fc = pc ? RING_PC_FLASH : timer ? RING_TIMER_FLASH : net ? RING_HTTP_FLASH : toy ? RING_TOY_FLASH : bt ? RING_BT_FLASH
              : media ? RING_MEDIA_FLASH : agent ? RING_AGENT_FLASH : scroll_h ? col_h : col_v;
  lv_obj_set_style_arc_color(arc, lv_color_hex(mc), LV_PART_MAIN);
  lv_obj_set_style_arc_color(arc, lv_color_hex(fc), LV_PART_INDICATOR);

  const char *axis = scroll_h ? LV_SYMBOL_LEFT LV_SYMBOL_RIGHT : LV_SYMBOL_UP LV_SYMBOL_DOWN;
  bool live;                                  // white = will be sent, grey = cannot send
  if (net) {
#if KNOB_HTTP
    bool wifi = WiFi.status() == WL_CONNECTED;
    int code = http_code, v = http_value;
    live = wifi && code >= 0 && !(code > 0 && (code < 200 || code >= 300));
    if (!wifi)                        lv_label_set_text_fmt(target, "%s (Wi-Fi off)", MODES[cur_mode].name);
    else if (code < 0)                lv_label_set_text_fmt(target, "%s (no server)", MODES[cur_mode].name);
    else if (code && (code < 200 || code >= 300)) lv_label_set_text_fmt(target, "%s (HTTP %d)", MODES[cur_mode].name, code);
    else if (v != INT32_MIN)          lv_label_set_text_fmt(target, "%s  %d", MODES[cur_mode].name, v);
    else                              lv_label_set_text(target, MODES[cur_mode].name);
#else
    live = false;
#endif
  } else if (timer) {
    live = true;
    lv_label_set_text_fmt(target, "%s%s", MODES[cur_mode].name,
                          timer_st == T_PAUSE ? " (paused)" : timer_st == T_DONE ? " (done)" : "");
  } else if (toy) {                           // quiet screen - name and icon only
    live = true;
    lv_label_set_text(target, MODES[cur_mode].name);
  } else if (bt) {                            // top = slot being viewed (white if paired), status line below
    live = bt_slot_ok[bt_view];
    lv_label_set_text(target, BT_SLOT_NAMES[bt_view]);
  } else if (agent) {                         // USB or BLE. Grey while the PC agent is not listening
    bool alive = agent_alive(), link = usb_ok_now || bt_ready;
    live = link && alive;
    lv_label_set_text_fmt(target, "%s%s", MODES[cur_mode].name,
                          !link ? (bt_slot_ok[bt_sel] ? " (BT ...)" : " (USB off)") : !alive ? " (no agent)" : usb_ok_now ? "" : "  BT");
  } else {
    // USB first, otherwise the selected BLE host ("BT" when connected, grey "(BT ...)" while waiting for it)
    live = usb_ok_now || bt_ready;
    const char *via = usb_ok_now ? "" : bt_ready ? "  BT" : bt_slot_ok[bt_sel] ? " (BT ...)" : " (USB off)";
    if (pc)         lv_label_set_text_fmt(target, "%s%s", MODES[cur_mode].name, via);
    else if (media) lv_label_set_text_fmt(target, "Media%s", via);
    else            lv_label_set_text_fmt(target, "%s %s%s", MODES[cur_mode].name, axis, via);
  }
  lv_obj_set_style_text_color(target, live ? lv_color_white() : lv_color_hex(0x5a5a5a), 0);

  if (bt) {
    const char *s;
    if (bt_pair_slot == bt_view)       s = "pairing...  tap = cancel\nadd \"" BT_NAME "\" on the device";
    else if (!bt_slot_ok[bt_view])     s = "empty  -  tap = pair";
    else if (bt_view != (int)bt_sel)   s = "tap = use this";
    else if (bt_ready)                 s = "connected";
    else if (usb_ok_now)               s = "selected (USB on)";
    else                               s = "selected - waiting";
    lv_label_set_text_fmt(bt_status, "%d / %d   %s", bt_view + 1, BT_SLOTS, s);
    lv_obj_remove_flag(bt_status, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(bt_status, LV_OBJ_FLAG_HIDDEN);
  }
  if (bt && bt_slot_ok[bt_view] && bt_pair_slot != bt_view) lv_obj_remove_flag(forget_btn, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(forget_btn, LV_OBJ_FLAG_HIDDEN);

  // Timer mode shows the remaining time instead of an icon (timer_show refreshes it)
  if (timer) { lv_obj_add_flag(icon, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(tlabel, LV_OBJ_FLAG_HIDDEN); }
  else       { lv_obj_remove_flag(icon, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(tlabel, LV_OBJ_FLAG_HIDDEN); }
  lv_label_set_text(icon, pc ? LV_SYMBOL_VOLUME_MAX : net ? LV_SYMBOL_WIFI : toy ? LV_SYMBOL_LOOP : bt ? LV_SYMBOL_BLUETOOTH
                          : media ? LV_SYMBOL_PREV LV_SYMBOL_NEXT : agent ? LV_SYMBOL_LIST : axis);
  lv_obj_set_style_text_color(icon, lv_color_hex(pc ? 0xFFFFFF : fc), 0);
  lv_obj_update_layout(icon);
  lv_obj_set_style_transform_pivot_x(icon, lv_obj_get_width(icon) / 2, 0);
  lv_obj_set_style_transform_pivot_y(icon, lv_obj_get_height(icon) / 2, 0);

  if (pc) {
    lv_obj_remove_flag(mute_btn, LV_OBJ_FLAG_HIDDEN);
    volume_draw();
  } else {
    lv_obj_add_flag(mute_btn, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(vol_value, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(vol_status, LV_OBJ_FLAG_HIDDEN);
  }
  // Page dots (left = scroll, right = media)
  if (scr_mode) {
    lv_obj_set_style_bg_color(page_dot[0], lv_color_hex(!scroll_media ? PAGE_DOT_ON : PAGE_DOT_OFF), 0);
    lv_obj_set_style_bg_color(page_dot[1], lv_color_hex(scroll_media ? PAGE_DOT_ON : PAGE_DOT_OFF), 0);
    lv_obj_remove_flag(page_dot[0], LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(page_dot[1], LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(page_dot[0], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(page_dot[1], LV_OBJ_FLAG_HIDDEN);
  }
  // Accel button (scroll page only): on = mode colour, off = grey
  if (kind == MODE_SCROLL) {
    lv_obj_set_style_text_color(accel_lbl, lv_color_hex(scroll_accel ? fc : 0x5a5a5a), 0);
    lv_label_set_text(accel_lbl, scroll_accel ? "accel" : "fine");
    lv_obj_remove_flag(accel_btn, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(accel_btn, LV_OBJ_FLAG_HIDDEN);
  }
  // 1.3.0 direction button: only while no PC agent is alive (the loop redraws when that changes)
  bool show_dir = kind == MODE_SCROLL && !agent_alive();
  lv_obj_align(accel_btn, LV_ALIGN_CENTER, show_dir ? -50 : 0, 95);
  if (show_dir) {
    bool r = scroll_h ? rev_h : rev_v;
    lv_label_set_text(dir_lbl, scroll_h ? (r ? LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT) : (r ? LV_SYMBOL_UP : LV_SYMBOL_DOWN));
    lv_obj_set_style_text_color(dir_lbl, lv_color_hex(fc), 0);
    lv_obj_remove_flag(dir_btn, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(dir_btn, LV_OBJ_FLAG_HIDDEN);
  }
}

// Timer remaining mm:ss (dim when paused)
static void timer_show() {
  uint32_t left = timer_left_ms();
  uint32_t sec = (left + 999) / 1000;
  lv_label_set_text_fmt(tlabel, "%02u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
  lv_obj_set_style_text_color(tlabel, timer_st == T_PAUSE ? lv_color_hex(0x6a6a6a)
                              : timer_st == T_DONE ? lv_color_hex(RING_TIMER_FLASH) : lv_color_white(), 0);
}

// A tap first stops a finished (ringing) timer. Returns true if it did - that tap does nothing else
static bool tap_clears_alert() {
  if (timer_st == T_DONE) {
    timer_st = T_IDLE;
    apply_mode();
    timer_show();
    DLog.println("[timer] done -> stop");
    return true;
  }
  return false;
}

static void browser_manual_mode() {
  // User choice wins until the browser leaves the matching domain.
  browser_override = false;
  browser_prev_mode = -1;
  browser_manual = true;
}
static void save_mode() {
  prefs.putUChar("mode", (uint8_t)MODES[browser_override ? browser_prev_mode : cur_mode].kind);   // the kind, not the list index (the list can change)
  prefs.putBool("axis_h", scroll_h);
}

// ---------- Mode list (long press) ----------
// 1.3.0: menu_sel / menu_items = place in the visible list (mode_order), cur_mode stays a MODES[] index
static void menu_render() {
  for (int i = 0; i < n_visible; i++) {
    bool s = i == menu_sel;
    lv_obj_set_style_text_color(menu_items[i], s ? lv_color_white() : lv_color_hex(0x5a5a5a), 0);
    lv_obj_set_style_bg_opa(menu_items[i], s ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  }
}

static void menu_close(bool apply) {
  if (!menu) return;
  if (menu_timer) { lv_timer_delete(menu_timer); menu_timer = NULL; }
  lv_obj_delete_async(menu);                 // may be called from the menu's own event
  menu = NULL;
  if (apply) {
    browser_manual_mode();
    cur_mode = mode_order[menu_sel];
    save_mode();
  }
  apply_mode();
  DLog.printf("[mode] %s -> %s\n", apply ? "pick" : "timeout", MODES[cur_mode].name);
}

static void menu_timeout_cb(lv_timer_t *t) {
  menu_timer = NULL;                         // repeat count 1 -> LVGL deletes it after this
  menu_close(false);
}

// Move the highlight (knob and swipe). Tap confirms
static void menu_move(int delta) {
  int s = menu_sel + delta;
  int was = menu_sel;
  menu_sel = s < 0 ? 0 : s >= n_visible ? n_visible - 1 : s;
  menu_render();
  if (menu_timer) lv_timer_reset(menu_timer);
  if (menu_sel == was && delta) haptic_fx(HAP_END, true);   // past the first/last item = end-stop bump
  else haptic_fx(HAP_MENU);
  DLog.printf("[mode] select %s\n", MODES[mode_order[menu_sel]].name);
}

// Swipe up = next item, swipe down = previous item
static void menu_gesture_cb(lv_event_t *e) {
  lv_indev_wait_release(lv_indev_active());   // a swipe must not also confirm on release
  lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_active());
  if (d == LV_DIR_TOP) menu_move(1);
  else if (d == LV_DIR_BOTTOM) menu_move(-1);
}

// A tap anywhere = confirm the highlighted item. Items cannot be tapped directly: after choosing with the knob,
// a tap in the middle used to land on the neighbouring item and pick the wrong one. Choose with knob / swipe only
static void menu_tap_cb(lv_event_t *e) {
  menu_close(true);
}

static char volt_note[12] = "";               // battery voltage text (filled by bat_poll, shown under the mode list)

static void menu_open() {
  volume_tap_cancel();
  if (menu) return;
  menu = lv_obj_create(lv_screen_active());
  lv_obj_remove_style_all(menu);
  lv_obj_set_size(menu, LCD_W, LCD_H);
  lv_obj_set_style_bg_color(menu, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(menu, LV_OPA_COVER, 0);
  lv_obj_add_flag(menu, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(menu, menu_tap_cb, LV_EVENT_SHORT_CLICKED, NULL);
  lv_obj_add_event_cb(menu, menu_gesture_cb, LV_EVENT_GESTURE, NULL);

  lv_obj_t *t = lv_label_create(menu);
  lv_obj_set_style_text_color(t, lv_color_hex(0x5a5a5a), 0);
  lv_label_set_text(t, "MODE");
  lv_obj_align(t, LV_ALIGN_CENTER, 0, -140);

  // Spacing: 42 px for up to 6 items (+-105 px); 7 items (HTTP on) pack to 36 px (+-108 px)
  const int half = n_visible <= 6 ? 21 : 18;
  for (int i = 0; i < n_visible; i++) {
    lv_obj_t *l = lv_label_create(menu);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
    lv_obj_set_style_bg_color(l, lv_color_hex(0x262626), 0);
    lv_obj_set_style_radius(l, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(l, 22, 0);
    lv_obj_set_style_pad_ver(l, n_visible <= 6 ? 7 : 5, 0);
    lv_label_set_text(l, MODES[mode_order[i]].name);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, (int32_t)((i * 2 - (n_visible - 1)) * half));
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);   // display only - taps go to menu_tap_cb (confirm)
    menu_items[i] = l;
  }

  lv_obj_t *h = lv_label_create(menu);
  lv_obj_set_style_text_color(h, lv_color_hex(0x3a3a3a), 0);
  lv_label_set_text(h, "turn / swipe  -  tap");
  lv_obj_align(h, LV_ALIGN_CENTER, 0, 134);

  // Version and voltage live here (the main screen is small - it shows only the battery symbol).
  // The round screen is ~150 px wide this low, so the run time (batt_note) stays in the boot log
  lv_obj_t *v = lv_label_create(menu);
  lv_obj_set_style_text_color(v, lv_color_hex(0x3a3a3a), 0);
  lv_label_set_text_fmt(v, "v" FW_VERSION "  %s", volt_note);
  lv_obj_align(v, LV_ALIGN_CENTER, 0, 154);

  menu_sel = mode_pos(cur_mode);
  if (menu_sel < 0) menu_sel = 0;
  menu_render();
  menu_timer = lv_timer_create(menu_timeout_cb, MODE_MENU_IDLE_MS, NULL);
  lv_timer_set_repeat_count(menu_timer, 1);
  // Ignore the finger that opened the list until it lifts - otherwise lifting it confirms right away
  touch_swallow = true;
  haptic_tick();                             // long press worked (one tick on landing + one on opening)
  DLog.println("[mode] menu open");
}

static void long_cb(lv_event_t *e) { if (!mode_sliding && !mode_swipe_req) menu_open(); }

// ---------- BT mode: browse / connect / pair / forget slots, confirm screen ----------
static void face_show(bool on);
#if KNOB_NOW_PLAYING
static void cover_show(bool on);
#else
static inline void cover_show(bool) {}
#endif
// Confirm screen = top layer (above the face). Tap = yes, knob = no / cancel
static lv_obj_t *bt_ov = NULL;
static int bt_ov_kind = 0;                       // 1 numeric comparison, 2 forget
static int bt_ov_slot = -1;

static void bt_ov_close() {
  if (!bt_ov) return;
  lv_obj_delete_async(bt_ov);
  bt_ov = NULL;
  bt_ov_kind = 0;
}

static void bt_forget(int s) {
  if (s < 0 || s >= BT_SLOTS || bt_addr[s].type == 0xFF) return;
  bt_init();                                     // the bond store can only be edited with the host up
  if (!bt_up) { DLog.println("[bt] forget: BLE not up"); return; }
  if (s == bt_sel) bt_drop("forget");
  ble_addr_t a = bt_addr[s];
  int rc = ble_store_util_delete_peer(&a);
  portENTER_CRITICAL(&bt_mux);
  bt_addr[s].type = 0xFF;
  portEXIT_CRITICAL(&bt_mux);
  bt_slot_save(s);
  bt_slots_refresh();
  DLog.printf("[bt] forget slot %d %s (rc %d)\n", s, bt_addr_str(a), rc);
}

static void bt_ov_tap_cb(lv_event_t *e) {
  lv_event_stop_bubbling(e);
  if (bt_ov_kind == 1) bt_pin_st = 2;            // numbers match -> the host task answers yes
  else if (bt_ov_kind == 2) bt_forget(bt_ov_slot);
  bt_ov_close();
  haptic_tick();
  apply_mode();
}

static void bt_ov_cancel() {                     // knob = no / cancel
  if (bt_ov_kind == 1) bt_pin_st = 3;
  DLog.printf("[bt] %s cancelled\n", bt_ov_kind == 1 ? "numeric compare" : "forget");
  bt_ov_close();
  haptic_fx(HAP_MENU, true);
  apply_mode();
}

static void bt_ov_open(int kind, int slot) {
  bt_ov_close();
  bt_ov_kind = kind;
  bt_ov_slot = slot;
  bt_ov = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(bt_ov);
  lv_obj_set_size(bt_ov, LCD_W, LCD_H);
  lv_obj_set_style_bg_color(bt_ov, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(bt_ov, LV_OPA_COVER, 0);
  lv_obj_add_flag(bt_ov, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(bt_ov, bt_ov_tap_cb, LV_EVENT_SHORT_CLICKED, NULL);
  const char *name = slot >= 0 && slot < BT_SLOTS ? BT_SLOT_NAMES[slot] : "?";

  lv_obj_t *t = lv_label_create(bt_ov);
  lv_obj_set_style_text_font(t, &lv_font_montserrat_24, 0);
  lv_obj_set_style_text_color(t, lv_color_white(), 0);
  lv_label_set_text_fmt(t, kind == 1 ? "Pair %s?" : "Forget %s?", name);
  lv_obj_align(t, LV_ALIGN_CENTER, 0, -80);

  lv_obj_t *big = lv_label_create(bt_ov);
  if (kind == 1) {
    lv_obj_set_style_text_font(big, &font_clock80, 0);
    lv_obj_set_style_text_color(big, lv_color_hex(RING_BT_FLASH), 0);
    lv_label_set_text_fmt(big, "%06lu", (unsigned long)bt_pin);
  } else {
    lv_obj_set_style_text_font(big, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(big, lv_color_hex(0xFF5A4F), 0);
    lv_obj_set_style_transform_scale(big, 512, 0);
    lv_label_set_text(big, LV_SYMBOL_TRASH);
  }
  lv_obj_align(big, LV_ALIGN_CENTER, 0, 0);

  lv_obj_t *h = lv_label_create(bt_ov);
  lv_obj_set_style_text_color(h, lv_color_hex(0x8a8a8a), 0);
  lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(h, kind == 1 ? "same number on the device?\ntap = yes     turn = no"
                                 : "tap = yes     turn = cancel\nalso remove \"" BT_NAME "\"\non the device");
  lv_obj_align(h, LV_ALIGN_CENTER, 0, 92);
  DLog.printf("[bt] confirm screen %d (%s)\n", kind, name);
}

// Tap: paired slot = connect to it (select), empty slot = open a pairing window, slot being paired = cancel
static void bt_tap() {
  int s = bt_view;
  if (bt_pair_slot == s) {
    bt_pair_slot = -1;
    if (!bt_ready) bt_drop("pairing cancelled");
    DLog.printf("[bt] pairing slot %d cancelled\n", s);
  } else if (bt_slot_ok[s]) {
    if (bt_sel != s) {
      bt_sel = s;
      prefs.putUChar("bt_sel", (uint8_t)s);
      bt_drop("switch slot");                    // drop a host from another slot and wait for this one
    }
    DLog.printf("[bt] select slot %d %s\n", s, BT_SLOT_NAMES[s]);
  } else {
    bt_init();
    if (!bt_up) { DLog.println("[bt] pairing: BLE not up"); apply_mode(); return; }
    bt_pair_slot = s;
    bt_pair_until = millis() + BT_PAIR_WINDOW_MS;
    bt_drop("pairing");                          // only one link - make room for the new host
    DLog.printf("[bt] pairing window slot %d %s (%lus)\n", s, BT_SLOT_NAMES[s], (unsigned long)(BT_PAIR_WINDOW_MS / 1000));
  }
  apply_mode();
}

static void bt_turn(int delta) {
  int v = bt_view + delta;
  v = v < 0 ? 0 : v >= BT_SLOTS ? BT_SLOTS - 1 : v;
  if (v == bt_view && delta) haptic_fx(HAP_END, true);
  else haptic_fx(HAP_MENU);
  bt_view = v;
  apply_mode();
}

static void forget_cb(lv_event_t *e) {
  lv_event_stop_bubbling(e);                     // do not also trigger the screen tap (connect)
  if (tap_clears_alert()) return;
  if (bt_slot_ok[bt_view]) bt_ov_open(2, bt_view);
}

// From loop: store new bonds, close windows / links, numeric comparison screen, advertising on/off
static void bt_loop() {
  uint32_t now = millis();
  bool any = false;
  for (int s = 0; s < BT_SLOTS; s++) any |= bt_slot_ok[s];
  if (!bt_inited) {
    // a slot is paired and USB is not up -> start (never paired = BLE never starts)
    if (any && !usb_ok_now && now > BT_START_MS) bt_init();
    else return;
  }

  if (bt_new) {                                  // just paired via numeric comparison -> store in the slot and select it
    bt_new = false;
    int s = bt_pair_slot;
    if (s >= 0) {
      portENTER_CRITICAL(&bt_mux);
      for (int o = 0; o < BT_SLOTS; o++) if (o != s && bt_addr[o].type != 0xFF && bt_addr_eq(bt_addr[o], bt_new_addr)) bt_addr[o].type = 0xFF;
      bt_addr[s] = bt_new_addr;
      portEXIT_CRITICAL(&bt_mux);
      for (int o = 0; o < BT_SLOTS; o++) bt_slot_save(o);
      bt_sel = s;
      prefs.putUChar("bt_sel", (uint8_t)s);
      bt_pair_slot = -1;
      bt_ready = true;
      bt_keep_until = now + BT_AFTER_PAIR_MS;
      bt_slots_refresh();
      haptic_pulses(1);
      DLog.printf("[bt] paired slot %d %s = %s\n", s, BT_SLOT_NAMES[s], bt_addr_str(bt_new_addr));
      bt_seq = bt_seq + 1;
    }
  }

  // Numeric comparison screen (while the host task waits). Close the face and the mode list (touches there are swallowed)
  if (bt_pin_st == 1 && bt_ov_kind != 1) {
    if (menu) menu_close(false);
    face_show(false);
    cover_show(false);
    bt_ov_open(1, bt_pair_slot);
    haptic_pulses(2);
    last_input = now;
  } else if (bt_pin_st != 1 && bt_ov_kind == 1) {
    bt_ov_close();                               // timed out / cancelled by the host
    apply_mode();
  }

  // pairing window over
  if (bt_pair_slot >= 0 && bt_pin_st == 0 && (int32_t)(bt_pair_until - now) <= 0) {
    DLog.printf("[bt] pairing window slot %d closed\n", (int)bt_pair_slot);
    bt_pair_slot = -1;
    if (!bt_ready) bt_drop("pairing window closed");
    bt_seq = bt_seq + 1;
  }
  // connected but not encrypted / not the selected host -> drop (not while pairing)
  if (bt_conn != BT_NONE && !bt_ready && bt_pin_st == 0 && bt_pair_slot < 0 && now - bt_conn_t > BT_ENC_TIMEOUT_MS)
    bt_drop("no encryption / not selected");
  // a link we already decided to drop is still there -> ask again (bt_drop paces itself)
  if (bt_drop_want && bt_conn != BT_NONE) bt_drop("retry");
  // USB came up -> drop BLE (right after pairing, give Windows a moment to finish setup)
  if (usb_ok_now && bt_pair_slot < 0 && bt_conn != BT_NONE && bt_ready && (int32_t)(bt_keep_until - now) <= 0)
    bt_drop("USB mounted");

  bool want = bt_conn == BT_NONE && (bt_pair_slot >= 0 || (!usb_ok_now && bt_slot_ok[bt_sel]));
  bt_adv_set(want);
}

// ---------- Timer ----------
static void timer_tap() {                    // start / pause / resume
  uint32_t now = millis();
  if (timer_st == T_IDLE && timer_set_min > 0) { timer_end = now + (uint32_t)timer_set_min * 60000UL; timer_st = T_RUN; }
  else if (timer_st == T_RUN)                  { timer_left = timer_left_ms(); timer_st = T_PAUSE; }
  else if (timer_st == T_PAUSE && timer_left)  { timer_end = now + timer_left; timer_st = T_RUN; }
  DLog.printf("[timer] tap -> %d (set %d min)\n", (int)timer_st, timer_set_min);
  apply_mode();
  timer_show();
}

static void timer_turn(int delta) {          // set minutes only while stopped (ignored while running)
  if (timer_st == T_RUN) return;
  int cur = timer_st == T_PAUSE ? (int)((timer_left + 59999) / 60000) : timer_set_min;
  int m = cur + delta;
  m = m < 0 ? 0 : m > TIMER_MAX_MIN ? TIMER_MAX_MIN : m;
  if (m == cur && delta) haptic_fx(HAP_END, true);       // past 0 / 60 min = end-stop bump
  else haptic_fx(HAP_VOLUME);
  timer_set_min = m;
  if (timer_st == T_PAUSE) {
    if (m == 0) timer_st = T_IDLE;           // turned all the way down = cancel
    else timer_left = (uint32_t)m * 60000UL;
  }
  apply_mode();
  timer_show();
}

static void timer_loop() {                   // detect end, auto stop after TIMER_RING_MS, refresh seconds
  uint32_t now = millis();
  if (timer_st == T_RUN && (int32_t)(timer_end - now) <= 0) {
    timer_st = T_DONE;
    timer_done_t = now;
    haptic_pulses(3);
    apply_mode();
    DLog.println("[timer] done");
  } else if (timer_st == T_DONE && now - timer_done_t >= TIMER_RING_MS) {
    timer_st = T_IDLE;
    apply_mode();
    DLog.println("[timer] done -> auto stop");
  }
  static uint32_t last = 0;
  if (now - last >= 250 && cur_kind() == MODE_TIMER) { last = now; timer_show(); }
}

// ---------- Pages (swipe) ----------
// From the LVGL gesture on the mode screen, or from touch_read_cb for a swipe over the face (via loop).
// Scroll = scroll | media. Fixed direction: finger left = second page, right = first page.
// Already there = stay + short tick. Radial = swipe event for the agent. Other modes: nothing
static void page_switch(bool second) {
  cover_show(false);
  ModeKind k = MODES[cur_mode].kind;
  if (k == MODE_AGENT && !menu && !bt_ov) {     // Radial: swipe = "next / previous set" event (the knob does not know the sets)
    bool ok = agent_send(AGENT_EV_SWIPE, second ? 1 : -1);
    ring_flash(0);
    haptic_fx(HAP_PAGE, true);
    DLog.printf("[agent] ev swipe %+d seq %u %s\n", second ? 1 : -1, agent_seq, ok ? "sent" : "no usb");
    return;
  }
  if (k != MODE_SCROLL || menu || bt_ov) return;
  if (second == scroll_media) { haptic_fx(HAP_PAGE_SAME, true); return; }
  browser_manual_mode();
  scroll_media = second;
  prefs.putBool("scr_media", scroll_media);
  save_mode();
  apply_mode();
  ring_flash(0);
  haptic_fx(HAP_PAGE, true);
  DLog.printf("[mode] page %s\n", scroll_media ? "Media" : "Scroll");
}

// Vertical swipes navigate the visible mode list, including Radial.
static void queue_mode_swipe(int8_t direction);

static void scr_gesture_cb(lv_event_t *e) {
  volume_tap_cancel();
  lv_indev_t *in = lv_indev_active();
  if (!in) return;
  lv_dir_t d = lv_indev_get_gesture_dir(in);
  lv_indev_wait_release(in);                  // never interpret a swipe as a tap
  if (mode_sliding || mode_swipe_req) return;
  if (d == LV_DIR_LEFT) page_switch(true);
  else if (d == LV_DIR_RIGHT) page_switch(false);
  else if (d == LV_DIR_TOP) queue_mode_swipe(1);
  else if (d == LV_DIR_BOTTOM) queue_mode_swipe(-1);
}

// ---------- Double tap: Scroll (first page) <-> Radial ----------
// Found by kind, not by list position, so the list order does not matter. A hidden mode counts as missing (1.3.0)
static int mode_index(ModeKind k) {
  for (int i = 0; i < N_MODES; i++) if (MODES[i].kind == k) return mode_pos(i) >= 0 ? i : -1;
  return -1;
}
static void mode_jump(ModeKind to) {
  int i = mode_index(to);
  if (i < 0 || i == cur_mode) return;
  const char *from = MODES[cur_mode].name;
  browser_manual_mode();
  cur_mode = i;
  save_mode();
  apply_mode();
  ring_flash(0);
  haptic_fx(HAP_MODE_JUMP, true);
  DLog.printf("[mode] double tap %s -> %s\n", from, MODES[cur_mode].name);
}
static uint32_t dtap_t = 0;                    // first tap (release) time, 0 = none
static int dtap_mode = -1;                     // list index at the first tap - a mode change in between is not a double tap
static lv_timer_t *dtap_timer = NULL;          // Scroll: the single tap waiting to happen
// True on the second tap (and forgets it). Otherwise remembers this tap as a first tap.
// Turning the knob between the two taps cancels the double tap
static bool dtap_second() {
  uint32_t now = millis();
  bool second = dtap_t && dtap_mode == cur_mode && now - dtap_t < DOUBLE_TAP_MS && last_knob_t < dtap_t;
  dtap_t = second ? 0 : (now | 1);
  dtap_mode = cur_mode;
  return second;
}
static void queue_mode_swipe(int8_t direction) {
  touch_swallow = true;
  if (menu || bt_ov || bt_pair_slot >= 0 || face_on || lcd_off ||
      mode_sliding || mode_swipe_req) return;
  volume_tap_cancel();
  dtap_t = 0;
  dtap_mode = -1;
  if (dtap_timer) { lv_timer_delete(dtap_timer); dtap_timer = NULL; }
  last_input = millis();
  lcd_activity();
  mode_swipe_req = direction;                 // defer redraw until outside LVGL's input callback
}

static void flip_frame(int32_t progress) {
  const float angle = 3.14159265f * progress / LCD_H;
  const bool incoming = progress * 2 >= LCD_H;
  const float c = fabsf(cosf(angle));
  // Up swipe: outgoing top edge recedes and bottom edge approaches; down swipe reverses it.
  const float k = -slide_dir * (incoming ? -1.0f : 1.0f) * 0.22f * sinf(angle) / (LCD_H / 2.0f);
  const uint16_t *src = incoming ? rotate_buf : slide_buf;
  const int cx = LCD_W / 2, cy = LCD_H / 2;
  memset(flip_buf, 0, LCD_W * LCD_H * 2);
  if (c < 0.015f) {
    memcpy(flip_buf + cy * LCD_W, src + cy * LCD_W, LCD_W * 2);
  } else {
    for (int y = 0; y < LCD_H; ++y) {
      const float v = y - cy, den = c - k * v;
      if (den <= 0.0f) continue;
      const float sy = v / den, scale = 1.0f + k * sy;
      const int iy = (int)roundf(sy) + cy;
      if (iy < 0 || iy >= LCD_H) continue;
      const int step = (int)(scale * 65536.0f);
      int32_t sx = (cx << 16) - cx * step + 32768;
      uint16_t *dst = flip_buf + y * LCD_W;
      const uint16_t *row = src + iy * LCD_W;
      for (int x = 0; x < LCD_W; ++x, sx += step) {
        const int ix = sx >> 16;
        if (ix >= 0 && ix < LCD_W) dst[x] = row[ix];
      }
    }
  }
  lv_image_cache_drop(lv_image_get_src(flip_cv));
  lv_obj_invalidate(flip_cv);
}

// Precompute a compact polar-angle map just once, avoiding trig or division
// during the radar animation. 0 is the top of the display, then clockwise to 255.
// Integer ray interpolation keeps all pixels on each sweep boundary collinear.
static bool prepare_radar_lut() {
  if (radar_angle_lut) return true;
  uint8_t *lut = (uint8_t *)heap_caps_malloc(LCD_W * LCD_H, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!lut) return false;
  const int cx = LCD_W / 2, cy = LCD_H / 2;
  for (int y = 0; y < LCD_H; ++y) {
    const int up = cy - y;
    const int ay = abs(up);
    for (int x = 0; x < LCD_W; ++x) {
      const int right = x - cx;
      const int ax = abs(right);
      const int sum = ax + ay;
      const int part = sum ? (ax * 64 + sum / 2) / sum : 0;
      const int angle = right >= 0
                        ? (up >= 0 ? part : 128 - part)
                        : (up >= 0 ? 256 - part : 128 + part);
      lut[y * LCD_W + x] = (uint8_t)angle;
    }
  }
  radar_angle_lut = lut;
  return true;
}

// Linear crossfade just at the 3-6 pixel/angle-unit boundary.
// Both 5-bit red/blue and 6-bit green channels keep their native RGB565 layout.
static inline uint16_t transition_mix565(uint16_t old_pixel, uint16_t new_pixel, uint32_t new_alpha) {
  const uint32_t old_alpha = 256 - new_alpha;
  const uint32_t rb = (((old_pixel & 0xf81fu) * old_alpha +
                         (new_pixel & 0xf81fu) * new_alpha) >> 8) & 0xf81fu;
  const uint32_t g  = (((old_pixel & 0x07e0u) * old_alpha +
                         (new_pixel & 0x07e0u) * new_alpha) >> 8) & 0x07e0u;
  return (uint16_t)(rb | g);
}

static void radar_frame(int32_t progress) {
  if (!flip_buf || !flip_cv || !slide_buf || !rotate_buf || !radar_angle_lut) return;
  const int n = LCD_W * LCD_H;
  if (progress <= 0 || progress >= LCD_H) {
    memcpy(flip_buf, progress <= 0 ? slide_buf : rotate_buf, n * sizeof(uint16_t));
  } else {
    const int threshold = (progress * 256 + LCD_H / 2) / LCD_H;
    const bool clockwise = slide_dir > 0;
    for (int i = 0; i < n; ++i) {
      const int a = clockwise ? radar_angle_lut[i] : ((256 - radar_angle_lut[i]) & 255);
      const int diff = threshold - a;
      if (diff <= -3) flip_buf[i] = slide_buf[i];
      else if (diff >= 3) flip_buf[i] = rotate_buf[i];
      else flip_buf[i] = transition_mix565(slide_buf[i], rotate_buf[i],
                                           (uint32_t)(diff + 3) * 256 / 6);
    }
  }
  lv_image_cache_drop(lv_image_get_src(flip_cv));
  lv_obj_invalidate(flip_cv);
}

// Fast RGB565 shading for the curved surface. PSRAM reads are scanline-local.
static inline uint16_t shade_pixel565(uint16_t c, uint32_t light) {
  const uint32_t rb = (((c & 0xf81fu) * light) >> 8) & 0xf81fu;
  const uint32_t g = (((c & 0x07e0u) * light) >> 8) & 0x07e0u;
  return (uint16_t)(rb | g);
}

static void effect_frame_finish(uint32_t started) {
  lv_image_cache_drop(lv_image_get_src(flip_cv));
  lv_obj_invalidate(flip_cv);
  const uint32_t cost = micros() - started;
  effect_render_us += cost;
  if (cost > effect_peak_us) effect_peak_us = cost;
  if (effect_last_frame_us) {
    const uint32_t gap = started - effect_last_frame_us;
    if (gap > effect_max_frame_gap_us) effect_max_frame_gap_us = gap;
  }
  effect_last_frame_us = started;
  effect_frame_count++;
}

// Zoom tunnel: upward gesture shrinks the outgoing page through a dark tunnel
// and enlarges the incoming page. Downward gesture zooms through both pages.
// Only the short central crossover blends both textures to keep frames fast.
static void zoom_tunnel_frame(int32_t progress) {
  if (!flip_buf || !flip_cv || !slide_buf || !rotate_buf) return;
  const uint32_t t0 = micros();
  const int n = LCD_W * LCD_H;
  if (progress <= 0 || progress >= LCD_H) {
    memcpy(flip_buf, progress <= 0 ? slide_buf : rotate_buf, n * 2);
  } else {
    // Smoothstep prevents zoom velocity from jumping at the switch.
    const int phase = progress <= LCD_H / 2 ? progress : LCD_H - progress;
    const int u = phase * 256 / (LCD_H / 2);
    const int smooth = (int)((int64_t)u * u * (768 - 2 * u) / (256 * 256));
    const int scale_q16 = slide_dir > 0 ? 65536 - smooth * 176
                                       : 65536 + smooth * 192;
    const int inv_scale = (int)((1ULL << 32) / scale_q16);
    const int span = (LCD_W * scale_q16 + 32768) >> 16;
    const int left = max(0, (LCD_W - span) / 2);
    const int right = min(LCD_W, (LCD_W + span + 1) / 2);
    const int top = max(0, (LCD_H - span) / 2);
    const int bottom = min(LCD_H, (LCD_H + span + 1) / 2);
    const int fade_start = LCD_H * 44 / 100;
    const int fade_end = LCD_H * 56 / 100;
    const int alpha = progress <= fade_start ? 0 :
                      progress >= fade_end ? 256 :
                      (progress - fade_start) * 256 / (fade_end - fade_start);
    const uint16_t *base = alpha == 256 ? rotate_buf : slide_buf;
    const int cx = LCD_W / 2, cy = LCD_H / 2;
    memset(flip_buf, 0, n * 2);
    for (int y = top; y < bottom; ++y) {
      const int sy = max(0, min(LCD_H - 1,
                        cy + (int)(((int64_t)(y - cy) * inv_scale + 32768) >> 16)));
      const uint16_t *row = base + sy * LCD_W;
      const uint16_t *next_row = rotate_buf + sy * LCD_W;
      int32_t sx = (cx << 16) + (int64_t)(left - cx) * inv_scale + 32768;
      uint16_t *dst = flip_buf + y * LCD_W;
      for (int x = left; x < right; ++x, sx += inv_scale) {
        const int ix = max(0, min(LCD_W - 1, (int)(sx >> 16)));
        const uint16_t a = row[ix];
        dst[x] = alpha == 0 || alpha == 256 ? a :
                 transition_mix565(a, next_row[ix], (uint32_t)alpha);
      }
    }
  }
  effect_frame_finish(t0);
}

// Compact lookup of a horizontal-axis cylinder's near/far curvature.
// Middle rows are foreshortened, with no trig inside the scanline loop.
static void cylinder_map_prepare() {
  if (cylinder_map_ready) return;
  const int cy = LCD_H / 2;
  for (int y = 0; y < LCD_H; ++y) {
    const int d = y - cy, ad = abs(d);
    const int scale = 176 + 80 * ad * ad / (cy * cy);
    cylinder_y_map[y] = (uint16_t)max(0, min(LCD_H - 1, cy + d * scale / 256));
  }
  cylinder_map_ready = true;
}

// Roll outgoing/incoming menu textures continuously over a curved drum.
// Each output scanline reads only one input row, with fixed-point x sampling.
// Vertical warp, edge compression and soft shading convey barrel depth.
static void cylinder_roll_frame(int32_t progress) {
  if (!flip_buf || !flip_cv || !slide_buf || !rotate_buf) return;
  const uint32_t t0 = micros();
  const int n = LCD_W * LCD_H;
  if (progress <= 0 || progress >= LCD_H) {
    memcpy(flip_buf, progress <= 0 ? slide_buf : rotate_buf, n * 2);
  } else {
    const int cy = LCD_H / 2, cx = LCD_W / 2;
    const int depth = (int)lroundf(sinf(3.14159265f * progress / LCD_H) * 256.0f);
    const int travel = slide_dir > 0 ? progress : -progress;
    for (int y = 0; y < LCD_H; ++y) {
      const int bend = ((int)cylinder_y_map[y] - y) * depth / 256;
      int tex_y = y + bend + travel;
      if (tex_y < 0) tex_y += LCD_H * 2;
      if (tex_y >= LCD_H * 2) tex_y -= LCD_H * 2;
      const uint16_t *src = (tex_y >= LCD_H ? rotate_buf : slide_buf) +
                            (tex_y % LCD_H) * LCD_W;
      const int edge = abs(y - cy);
      const int step = 65536 + depth * edge * 8192 / (256 * cy);
      int32_t sx = (cx << 16) - cx * step + 32768;
      uint16_t *dst = flip_buf + y * LCD_W;
      uint32_t light = 256 - depth * edge * 54 / (256 * cy);
      if (abs(tex_y - LCD_H) < 3) light = min(light, (uint32_t)224);
      for (int x = 0; x < LCD_W; ++x, sx += step) {
        const int ix = sx >> 16;
        dst[x] = (unsigned)ix < LCD_W ? shade_pixel565(src[ix], light) : 0;
      }
    }
  }
  effect_frame_finish(t0);
}

// Draw one RGB565 canvas instead of asking LVGL to rotate and alpha-blend two
// full-size PSRAM canvases. Inverse mapping uses 16.16 fixed-point steps.
static inline uint16_t rotate_sample565(const uint16_t *src, int32_t u, int32_t v) {
  const int32_t x = (u + 0x8000) >> 16;
  const int32_t y = (v + 0x8000) >> 16;
  return ((uint32_t)x < LCD_W && (uint32_t)y < LCD_H) ? src[y * LCD_W + x] : 0;
}

static void rotate_fast_frame(int32_t progress) {
  if (!flip_buf || !flip_cv || !slide_buf || !rotate_buf || progress == rotate_last_progress) return;
  rotate_last_progress = progress;
  const uint32_t t0 = micros();
  const int32_t turn = slide_dir * MODE_ROTATE_ANGLE;
  const float factor = 0.001745329252f;
  const float old_angle = turn * (float)progress / LCD_H * factor;
  const float new_angle = turn * (float)(progress - LCD_H) / LCD_H * factor;
  const int32_t oc = (int32_t)lroundf(cosf(old_angle) * 65536.0f);
  const int32_t os = (int32_t)lroundf(sinf(old_angle) * 65536.0f);
  const int32_t nc = (int32_t)lroundf(cosf(new_angle) * 65536.0f);
  const int32_t ns = (int32_t)lroundf(sinf(new_angle) * 65536.0f);
  int32_t new_opa = (progress - LCD_H / 4) * 256 / (LCD_H / 2);
  if (new_opa < 0) new_opa = 0;
  if (new_opa > 256) new_opa = 256;
  const int32_t old_opa = 256 - new_opa;
  const int32_t cx = LCD_W / 2, cy = LCD_H / 2;
  if (progress == 0 || progress == LCD_H) {
    memcpy(flip_buf, progress == 0 ? slide_buf : rotate_buf, LCD_W * LCD_H * 2);
  } else {
    for (int y = 0; y < LCD_H; ++y) {
      const int32_t dy = y - cy;
      int32_t ou = (cx << 16) - cx * oc + dy * os;
      int32_t ov = (cy << 16) + cx * os + dy * oc;
      int32_t nu = (cx << 16) - cx * nc + dy * ns;
      int32_t nv = (cy << 16) + cx * ns + dy * nc;
      uint16_t *dst = flip_buf + y * LCD_W;
      if (new_opa == 0) {
        for (int x = 0; x < LCD_W; ++x, ou += oc, ov -= os)
          dst[x] = rotate_sample565(slide_buf, ou, ov);
      } else if (new_opa == 256) {
        for (int x = 0; x < LCD_W; ++x, nu += nc, nv -= ns)
          dst[x] = rotate_sample565(rotate_buf, nu, nv);
      } else {
        for (int x = 0; x < LCD_W; ++x, ou += oc, ov -= os, nu += nc, nv -= ns) {
          const uint32_t a = rotate_sample565(slide_buf, ou, ov);
          const uint32_t b = rotate_sample565(rotate_buf, nu, nv);
          const uint32_t rb = (((a & 0xf81fu) * old_opa + (b & 0xf81fu) * new_opa) >> 8) & 0xf81fu;
          const uint32_t g = (((a & 0x07e0u) * old_opa + (b & 0x07e0u) * new_opa) >> 8) & 0x07e0u;
          dst[x] = (uint16_t)(rb | g);
        }
      }
    }
  }
  lv_image_cache_drop(lv_image_get_src(flip_cv));
  lv_obj_invalidate(flip_cv);
  const uint32_t cost = micros() - t0;
  rotate_render_us += cost;
  if (cost > rotate_peak_us) rotate_peak_us = cost;
  rotate_frame_count++;
}

static void mode_slide_frame(void *obj, int32_t progress) {
  if (active_animation == MODE_ANIM_FLIP) {
    flip_frame(progress);
    return;
  }
  if (active_animation == MODE_ANIM_ROTATE) {
    rotate_fast_frame(progress);
    return;
  }
  if (active_animation == MODE_ANIM_RADAR) {
    radar_frame(progress);
    return;
  }
  if (active_animation == MODE_ANIM_ZOOM) {
    zoom_tunnel_frame(progress);
    return;
  }
  if (active_animation == MODE_ANIM_CYLINDER) {
    cylinder_roll_frame(progress);
    return;
  }
  lv_obj_set_y((lv_obj_t *)obj, slide_dir * (LCD_H - progress));
  if (slide_cv && !lv_obj_has_flag(slide_cv, LV_OBJ_FLAG_HIDDEN))
    lv_obj_set_y(slide_cv, -slide_dir * progress);
}

static void mode_slide_done(lv_anim_t *a) {
  if (active_animation == MODE_ANIM_ROTATE || active_animation == MODE_ANIM_RADAR ||
      active_animation == MODE_ANIM_ZOOM || active_animation == MODE_ANIM_CYLINDER) {
    if (lv_anim_get_timer()) lv_timer_set_period(lv_anim_get_timer(), LV_DEF_REFR_PERIOD);
    if (disp) lv_timer_set_period(lv_display_get_refr_timer(disp), LV_DEF_REFR_PERIOD);
  }
  if (active_animation == MODE_ANIM_ZOOM || active_animation == MODE_ANIM_CYLINDER) {
    const uint32_t elapsed = millis() - effect_start_ms;
    DLog.printf("[%s] %u frames / %lums, avg %luus peak %luus gap %luus\n",
                active_animation == MODE_ANIM_ZOOM ? "zoom" : "cylinder",
                effect_frame_count, (unsigned long)elapsed,
                (unsigned long)(effect_frame_count ? effect_render_us / effect_frame_count : 0),
                (unsigned long)effect_peak_us, (unsigned long)effect_max_frame_gap_us);
  }
  if (active_animation == MODE_ANIM_ROTATE) {
    const uint32_t elapsed = millis() - rotate_start_ms;
    DLog.printf("[rotate] %u frames / %lums, compose avg %luus peak %luus\n",
                rotate_frame_count, (unsigned long)elapsed,
                (unsigned long)(rotate_frame_count ? rotate_render_us / rotate_frame_count : 0),
                (unsigned long)rotate_peak_us);
  }
  if (slide_cv) lv_obj_add_flag(slide_cv, LV_OBJ_FLAG_HIDDEN);
  if (rotate_cv) lv_obj_add_flag(rotate_cv, LV_OBJ_FLAG_HIDDEN);
  if (flip_cv) lv_obj_add_flag(flip_cv, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_y(mode_page, 0);
  lv_obj_remove_flag(mode_page, LV_OBJ_FLAG_HIDDEN);
  active_animation = MODE_ANIM_OFF;
  mode_sliding = false;
  lv_obj_invalidate(lv_screen_active());
}

static bool prepare_frame(lv_obj_t **cv, uint16_t **buf) {
  if (!*buf) *buf = (uint16_t *)heap_caps_malloc(LCD_W * LCD_H * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!*buf || !disp) return false;
  if (!*cv) {
    *cv = lv_canvas_create(lv_screen_active());
    if (!*cv) return false;
    lv_canvas_set_buffer(*cv, *buf, LCD_W, LCD_H, LV_COLOR_FORMAT_RGB565);
    lv_obj_remove_flag(*cv, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(*cv, LV_OBJ_FLAG_SCROLLABLE);
    lv_image_set_pivot(*cv, LCD_W / 2, LCD_H / 2);
    lv_image_set_antialias(*cv, false);         // short rotation; save software rendering time
  }
  lv_obj_add_flag(*cv, LV_OBJ_FLAG_HIDDEN);
  lv_image_set_rotation(*cv, 0);
  lv_obj_set_style_image_opa(*cv, LV_OPA_COVER, 0);
  lv_obj_set_pos(*cv, 0, 0);
  return true;
}

static void capture_frame(lv_obj_t *cv, uint16_t *buf, bool only) {
  memset(buf, 0, LCD_W * LCD_H * 2);
  transition_capture = buf;
  capture_only = only;
  lv_obj_invalidate(lv_screen_active());
  lv_refr_now(disp);                           // flush_cb copies before the LCD's byte swap
  transition_capture = NULL;
  capture_only = false;
  lv_image_cache_drop(lv_image_get_src(cv));
  lv_obj_invalidate(cv);
}

static void mode_swipe_tick() {
  int8_t direction = mode_swipe_req;
  if (!direction) return;
  mode_swipe_req = 0;
  if (menu || bt_ov || bt_pair_slot >= 0 || face_on || lcd_off || mode_sliding) return;
  int next = cycle_mode(mode_order, n_visible, cur_mode, direction);
  if (next == cur_mode) return;
  const char *from = MODES[cur_mode].name;
  mode_sliding = true;
  slide_dir = direction;
  active_animation = mode_animation;
  bool captured = false;
  if (active_animation != MODE_ANIM_OFF) {
    captured = prepare_frame(&slide_cv, &slide_buf);
    if (captured) capture_frame(slide_cv, slide_buf, false);
    const bool composited = active_animation == MODE_ANIM_ROTATE ||
                            active_animation == MODE_ANIM_FLIP ||
                            active_animation == MODE_ANIM_RADAR ||
                            active_animation == MODE_ANIM_ZOOM ||
                            active_animation == MODE_ANIM_CYLINDER;
    if (composited && (!captured || !prepare_frame(&rotate_cv, &rotate_buf) ||
                       !prepare_frame(&flip_cv, &flip_buf) ||
                       (active_animation == MODE_ANIM_RADAR && !prepare_radar_lut())))
      active_animation = MODE_ANIM_SLIDE;
  }
  if (MODES[cur_mode].kind == MODE_AGENT)
    agent_send(AGENT_EV_SWIPE_V, 1);            // close/unpin the PC menu when leaving Radial
  browser_manual_mode();
  cur_mode = next;
  if (MODES[cur_mode].kind == MODE_SCROLL && scroll_media) {
    scroll_media = false;                      // Media remains a horizontal subpage
    prefs.putBool("scr_media", false);
  }
  save_mode();
  apply_mode();
  if (cur_kind() == MODE_TIMER) timer_show();
  last_input = millis();
  lcd_activity();
  led_flash();
  haptic_fx(HAP_MODE_JUMP, true);
  DLog.printf("[mode] swipe %s %s -> %s\n", direction > 0 ? "up" : "down", from, MODES[cur_mode].name);

  if (active_animation == MODE_ANIM_OFF) {
    mode_slide_done(NULL);
    return;
  }
  if (active_animation == MODE_ANIM_FLIP) {
    capture_frame(rotate_cv, rotate_buf, true);
    lv_obj_add_flag(mode_page, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(flip_cv);
    flip_frame(0);
    lv_obj_remove_flag(flip_cv, LV_OBJ_FLAG_HIDDEN);
  } else if (active_animation == MODE_ANIM_ROTATE || active_animation == MODE_ANIM_RADAR ||
             active_animation == MODE_ANIM_ZOOM || active_animation == MODE_ANIM_CYLINDER) {
    capture_frame(rotate_cv, rotate_buf, true);
    lv_obj_add_flag(mode_page, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(flip_cv);
    if (active_animation == MODE_ANIM_ROTATE) {
      rotate_render_us = rotate_peak_us = 0;
      rotate_frame_count = 0;
      rotate_last_progress = -1;
      rotate_start_ms = millis();
    } else if (active_animation == MODE_ANIM_ZOOM ||
               active_animation == MODE_ANIM_CYLINDER) {
      effect_render_us = effect_peak_us = effect_max_frame_gap_us = effect_last_frame_us = 0;
      effect_frame_count = 0;
      effect_start_ms = millis();
      if (active_animation == MODE_ANIM_CYLINDER) cylinder_map_prepare();
    }
    mode_slide_frame(mode_page, 0);
    lv_obj_remove_flag(flip_cv, LV_OBJ_FLAG_HIDDEN);
    // Fast single-canvas effects use temporary ~60Hz refresh.
    if (lv_anim_get_timer()) lv_timer_set_period(lv_anim_get_timer(), 16);
    if (disp) lv_timer_set_period(lv_display_get_refr_timer(disp), 16);
  } else {
    // Low-memory fallback: slide the live incoming page, optionally with the old snapshot.
    lv_obj_set_y(mode_page, slide_dir * LCD_H);
    if (captured) {
      lv_obj_move_foreground(slide_cv);
      lv_obj_remove_flag(slide_cv, LV_OBJ_FLAG_HIDDEN);
    }
  }
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, mode_page);
  lv_anim_set_exec_cb(&a, mode_slide_frame);
  lv_anim_set_values(&a, 0, LCD_H);
  lv_anim_set_duration(&a, active_animation == MODE_ANIM_FLIP ? 400 :
                          active_animation == MODE_ANIM_ROTATE ? MODE_ROTATE_MS :
                          active_animation == MODE_ANIM_RADAR ? MODE_RADAR_MS :
                          active_animation == MODE_ANIM_ZOOM ? MODE_ZOOM_MS :
                          active_animation == MODE_ANIM_CYLINDER ? MODE_CYLINDER_MS : MODE_SLIDE_MS);
  // New effects apply their own scaling/easing; keep regular time intervals.
  lv_anim_set_path_cb(&a, active_animation == MODE_ANIM_ZOOM ||
                          active_animation == MODE_ANIM_CYLINDER ?
                          lv_anim_path_linear : lv_anim_path_ease_in_out);
  lv_anim_set_completed_cb(&a, mode_slide_done);
  if (!lv_anim_start(&a)) mode_slide_done(NULL);
}

static void scroll_axis_toggle() {
  scroll_h = !scroll_h;
  save_mode();
  apply_mode();
  DLog.printf("[mode] scroll axis %s\n", scroll_h ? "H" : "V");
  ring_flash(0);
}
static void dtap_timeout_cb(lv_timer_t *t) {
  dtap_timer = NULL;                           // repeat count 1 -> LVGL deletes it
  if (cur_kind() == MODE_SCROLL && dtap_mode == cur_mode) scroll_axis_toggle();   // dropped if mode / page changed meanwhile
}

static void browser_scroll_tick() {
  // Match telemetry is independent of the endpoint volume validity bit.
  const bool matched = usb_live() && pc_volume_usb.browser_scroll &&
      (uint32_t)(millis() - pc_volume_usb.stamp) < PC_VOLUME_TIMEOUT_MS;
  if (!matched) browser_manual = false;
  if (menu || bt_ov || mode_sliding || mode_swipe_req || timer_st != T_IDLE ||
      (uint32_t)(millis() - last_input) < 350U) return;
  const int scroll = mode_index(MODE_SCROLL);
  if (browser_override && (!matched || scroll < 0)) {
    const int previous = browser_prev_mode;
    browser_override = false;
    browser_prev_mode = -1;
    if (previous >= 0 && mode_pos(previous) >= 0) {
      cur_mode = previous;
      scroll_media = browser_prev_media;
    } else if (mode_pos(cur_mode) < 0) {
      cur_mode = mode_order[0];
    }
    volume_tap_cancel();
    dtap_t = 0;
    if (dtap_timer) { lv_timer_delete(dtap_timer); dtap_timer = NULL; }
    apply_mode();
    lcd_activity();
    DLog.println("[browser] restored previous mode");
    return;
  }
  if (!matched || browser_override || browser_manual || scroll < 0) return;
  // Leave explicitly selected non-PC modes and pairing screens alone.
  ModeKind k = cur_kind();
  if (k != MODE_PC_VOLUME && k != MODE_SCROLL && k != MODE_MEDIA && k != MODE_AGENT) return;
  if (k == MODE_SCROLL) return;  // already scrolling; no temporary override necessary
  browser_prev_mode = cur_mode;
  browser_prev_media = scroll_media;
  browser_override = true;
  cur_mode = scroll;
  scroll_media = false;
  volume_tap_cancel();
  dtap_t = 0;
  if (dtap_timer) { lv_timer_delete(dtap_timer); dtap_timer = NULL; }
  apply_mode();
  lcd_activity();
  DLog.println("[browser] automatic Scroll mode");
}
static void volume_play_pause() {
  bool ok = hid_send(CONSUMER_CONTROL_PLAY_PAUSE);
  DLog.printf("[hid] play/pause %s\n", ok ? "sent" : "no usb/bt");
  led_flash();
}

static void volume_tap_tick() {
  if (!volume_tap_pending) return;
  if (cur_kind() != MODE_PC_VOLUME || menu || bt_ov || face_on) {
    volume_tap_cancel();
    return;
  }
  if (uint32_t(millis() - volume_tap_at) >= DOUBLE_TAP_MS) {
    volume_tap_cancel();
    volume_play_pause();
  }
}

// Screen tap (SHORT_CLICKED - not sent after a long press). The haptic tick comes from touch_read_cb on landing
static void tap_cb(lv_event_t *e) {
  if (mode_sliding || mode_swipe_req) return;
  {
    ModeKind k = MODES[cur_mode].kind;          // volume / scroll pages only (list, Timer, Toy, BT: tap right after turning is normal)
    if ((k == MODE_PC_VOLUME || k == MODE_SCROLL) && tap_during_knob("screen")) return;
  }
  if (tap_clears_alert()) return;
  ModeKind kind = cur_kind();
  if (kind == MODE_TIMER) {
    timer_tap();
  } else if (kind == MODE_TOY) {                // tap = stop the top (nothing sent)
    toy_spin_stop("tap");
    return;                                     // no flash - stopping is the cue
  } else if (kind == MODE_BT) {
    bt_tap();
  } else if (kind == MODE_AGENT) {             // "turn to choose, then tap", so no tap_during_knob here
    if (mode_index(MODE_SCROLL) >= 0 && dtap_second()) {   // double tap = go to Scroll (not sent). Scroll hidden: every tap goes to the agent
      mode_jump(MODE_SCROLL);
      return;
    }
    bool ok = agent_send(AGENT_EV_TAP, 0);
    DLog.printf("[agent] ev tap seq %u %s\n", agent_seq, ok ? "sent" : "no usb");
    // LED only, no ring flash: the ring fade redraws the screen for 450 ms, right when the second tap of a double
    // tap comes, and a short tap during the redraw was never seen (Radial -> Scroll failed about half the time)
    led_flash();
    return;
  } else if (kind == MODE_PC_VOLUME) {
    const uint32_t now = millis();
    if (volume_tap_pending && uint32_t(now - volume_tap_at) < DOUBLE_TAP_MS) {
      volume_tap_cancel();
      const PcVolumeState *state = volume_live_state();
      if (usb_live() && state && state->route_supported) {
        bool ok = agent_send(AGENT_EV_AUDIO_TOGGLE, 0);
        DLog.printf("[audio] route double tap %s\n", ok ? "sent" : "failed");
      } else {
        DLog.println("[audio] route double tap unavailable");
      }
      led_flash();
    } else {
      // A delayed single tap never runs before a possible second tap.
      if (volume_tap_pending) volume_play_pause();
      volume_tap_pending = true;
      volume_tap_at = now;
    }
    return;
  } else if (kind == MODE_MEDIA) {
    bool ok = hid_send(CONSUMER_CONTROL_PLAY_PAUSE);
    DLog.printf("[hid] play/pause %s\n", ok ? "sent" : "no usb/bt");
  } else if (kind == MODE_HTTP) {
#if KNOB_HTTP
    portENTER_CRITICAL(&http_mux);
    http_tap_req = true;                     // sent by http_task
    portEXIT_CRITICAL(&http_mux);
#endif
  } else {                                     // Scroll first page: single tap = axis switch (after DOUBLE_TAP_MS), double = Radial
    if (mode_index(MODE_AGENT) < 0) {          // Radial hidden: no double tap, switch the axis at once
      scroll_axis_toggle();
      return;
    }
    if (dtap_second()) {
      if (dtap_timer) { lv_timer_delete(dtap_timer); dtap_timer = NULL; }
      mode_jump(MODE_AGENT);
      return;
    }
    if (dtap_timer) lv_timer_delete(dtap_timer);
    dtap_timer = lv_timer_create(dtap_timeout_cb, DOUBLE_TAP_MS, NULL);
    lv_timer_set_repeat_count(dtap_timer, 1);
    return;                                    // the flash comes when the axis actually switches
  }
  ring_flash(0);
}

static void mute_cb(lv_event_t *e) {
  volume_tap_cancel();
  lv_event_stop_bubbling(e);                 // do not also trigger the screen tap (play/pause)
  if (tap_during_knob("mute")) return;
  if (tap_clears_alert()) return;
  bool ok = volume_agent_control() ? agent_send(AGENT_EV_VOLUME_MUTE, 0) : hid_send(CONSUMER_CONTROL_MUTE);
  ring_flash(0);
  DLog.printf("[hid] mute %s\n", ok ? "sent" : "no usb/bt");
}

static void accel_cb(lv_event_t *e) {
  lv_event_stop_bubbling(e);                 // do not also trigger the screen tap (axis)
  if (tap_during_knob("accel")) return;
  if (tap_clears_alert()) return;
  scroll_accel = !scroll_accel;
  prefs.putBool("accel", scroll_accel);
  apply_mode();
  ring_flash(0);
  DLog.printf("[mode] scroll accel %s\n", scroll_accel ? "on" : "off");
}

// 1.3.0 Scroll direction button (shown only while no PC agent is alive; with the agent, the pc_agent settings window ('Knob') edits the same NVS value)
static void dir_cb(lv_event_t *e) {
  lv_event_stop_bubbling(e);                 // not the screen tap (axis switch)
  if (tap_during_knob("dir")) return;
  if (tap_clears_alert()) return;
  bool &r = scroll_h ? rev_h : rev_v;
  r = !r;
  prefs.putBool(scroll_h ? "rev_h" : "rev_v", r);
  apply_mode();
  ring_flash(0);
  DLog.printf("[mode] scroll %s direction %s\n", scroll_h ? "H" : "V", r ? "reversed" : "normal");
}

// ---------- Idle face: the cat ----------
// Head, ears, whiskers, nose and mouth = face_cat.c (360x360 RGB565, made by tools/face/make_face.py
// from tools/face/cat.html). The eyes are drawn here so they can blink and look around.
// The drawing was designed on a 466 px canvas, hence FACE_K.
#include "face_cat.h"
#define FACE_FRAME_MS 80
#define FACE_K       (360.0f / 466.0f)
#define CAT_EYE_LX   (183 * FACE_K)
#define CAT_EYE_RX   (283 * FACE_K)
#define CAT_EYE_Y    (222 * FACE_K)
#define CAT_EYE_W    (16 * FACE_K)              // ellipse radius x
#define CAT_EYE_H    (21 * FACE_K)              // ellipse radius y
#define CAT_LOOK_PX  5                          // sideways glance (stays inside the head)
#define CAT_EYE_RGB  0xFFF4DC
static uint16_t *face_buf;
static lv_obj_t *face_cv;
static uint32_t face_sig = 0;

static inline void px_blend(int x, int y, uint32_t rgb, float a) {
  if (a <= 0.004f || x < 0 || y < 0 || x >= LCD_W || y >= LCD_H) return;
  if (a > 1) a = 1;
  uint16_t &d = face_buf[y * LCD_W + x];
  int dr = (d >> 11) << 3, dg = ((d >> 5) & 63) << 2, db = (d & 31) << 3;
  int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
  d = lv_color_to_u16(lv_color_make(dr + (int)((r - dr) * a), dg + (int)((g - dg) * a), db + (int)((b - db) * a)));
}

static void face_init() {
  face_buf = (uint16_t *)heap_caps_malloc(LCD_W * LCD_H * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!face_buf) { DLog.println("[face] no psram"); return; }
  memset(face_buf, 0, LCD_W * LCD_H * 2);
  face_cv = lv_canvas_create(lv_layer_top());                     // covers the mode list too
  lv_canvas_set_buffer(face_cv, face_buf, LCD_W, LCD_H, LV_COLOR_FORMAT_RGB565);
  lv_obj_center(face_cv);
  lv_obj_add_flag(face_cv, LV_OBJ_FLAG_HIDDEN);
}

static void face_show(bool on) {
  if (!face_buf || on == face_on) return;
  face_on = on;
  face_sig = 0;
  if (on) {
    volume_tap_cancel();
    if (menu) menu_close(false);
    lv_obj_remove_flag(face_cv, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(face_cv, LV_OBJ_FLAG_HIDDEN);
  }
  DLog.printf("[face] %s\n", on ? "on" : "off");
}

#if KNOB_NOW_PLAYING
// ---------- Now playing: screen ----------
// While a track plays: COVER_IDLE_MS after the last touch / turn the idle screen is the cover + title + artist
// (instead of the cat, and it stays). A touch only takes it down; a turn takes it down and acts at once;
// the mode list, a page swipe and the Bluetooth confirm screen take it down too.
// No cover / not here yet / failed = a dark disc with a note (the last track's cover is never left up)
LV_FONT_DECLARE(font_kr20);
static lv_obj_t *cov, *cov_img, *cov_disc, *cov_title, *cov_artist;
static lv_image_dsc_t cov_dsc[2];
static char cov_shown_id[NP_ID_LEN] = "";
static bool cov_playing = false;
#define COV_Y -28                              // cover centre, from the screen centre

static void cover_init() {
  for (int i = 0; i < 2; i++) np_buf[i] = (uint8_t *)heap_caps_malloc(COVER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!np_buf[0] || !np_buf[1]) { DLog.println("[cover] no psram"); free(np_buf[0]); free(np_buf[1]); np_buf[0] = np_buf[1] = NULL; }
  for (int i = 0; i < 2; i++) {
    memset(&cov_dsc[i], 0, sizeof cov_dsc[i]);
    cov_dsc[i].header.magic = LV_IMAGE_HEADER_MAGIC;
    cov_dsc[i].header.cf = LV_COLOR_FORMAT_RGB565;
    cov_dsc[i].header.w = COVER_PX;
    cov_dsc[i].header.h = COVER_PX;
    cov_dsc[i].header.stride = COVER_PX * 2;
    cov_dsc[i].data_size = COVER_BYTES;
    cov_dsc[i].data = np_buf[i];
  }
  cov = lv_obj_create(lv_layer_top());          // above the mode screen, below the face (made before face_init)
  lv_obj_remove_style_all(cov);
  lv_obj_set_size(cov, LCD_W, LCD_H);
  lv_obj_set_style_bg_color(cov, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(cov, LV_OPA_COVER, 0);
  lv_obj_remove_flag(cov, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(cov, LV_OBJ_FLAG_HIDDEN);

  cov_disc = lv_obj_create(cov);                // placeholder: a dark disc with a note
  lv_obj_remove_style_all(cov_disc);
  lv_obj_set_size(cov_disc, COVER_PX, COVER_PX);
  lv_obj_set_style_radius(cov_disc, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(cov_disc, lv_color_hex(0x161616), 0);
  lv_obj_set_style_bg_opa(cov_disc, LV_OPA_COVER, 0);
  lv_obj_align(cov_disc, LV_ALIGN_CENTER, 0, COV_Y);
  lv_obj_t *note = lv_label_create(cov_disc);
  lv_obj_set_style_text_font(note, &lv_font_montserrat_24, 0);
  lv_obj_set_style_text_color(note, lv_color_hex(0x4a4a4a), 0);
  lv_label_set_text(note, LV_SYMBOL_AUDIO);
  lv_obj_center(note);

  cov_img = lv_image_create(cov);
  lv_obj_align(cov_img, LV_ALIGN_CENTER, 0, COV_Y);
  lv_obj_add_flag(cov_img, LV_OBJ_FLAG_HIDDEN);

  cov_title = lv_label_create(cov);
  lv_obj_set_style_text_font(cov_title, &font_kr20, 0);
  lv_obj_set_style_text_color(cov_title, lv_color_white(), 0);
  lv_obj_set_style_text_align(cov_title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(cov_title, 250);
  lv_label_set_long_mode(cov_title, LV_LABEL_LONG_DOT);
  lv_obj_align(cov_title, LV_ALIGN_CENTER, 0, 86);
  lv_label_set_text(cov_title, "");

  cov_artist = lv_label_create(cov);
  lv_obj_set_style_text_font(cov_artist, &font_kr20, 0);
  lv_obj_set_style_text_color(cov_artist, lv_color_hex(0x8a8a8a), 0);
  lv_obj_set_style_text_align(cov_artist, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(cov_artist, 210);
  lv_label_set_long_mode(cov_artist, LV_LABEL_LONG_DOT);
  lv_obj_align(cov_artist, LV_ALIGN_CENTER, 0, 114);
  lv_label_set_text(cov_artist, "");
}

static void cover_show(bool on) {
  if (!cov || on == cover_on) return;
  cover_on = on;
  if (on) {
    if (menu) menu_close(false);
    lv_obj_remove_flag(cov, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(cov, LV_OBJ_FLAG_HIDDEN);
  }
  DLog.printf("[cover] %s\n", on ? "on" : "off");
}

static void cover_placeholder() {
  lv_obj_add_flag(cov_img, LV_OBJ_FLAG_HIDDEN);
  lv_obj_remove_flag(cov_disc, LV_OBJ_FLAG_HIDDEN);
  portENTER_CRITICAL(&np_mux);
  np_shown = -1;
  portEXIT_CRITICAL(&np_mux);
  cov_shown_id[0] = 0;
}

static void cover_apply_track() {               // loop, when np_seq changed
  if (!cov) return;
  char t[sizeof np_title], a[sizeof np_artist], w[sizeof np_where], c[sizeof np_cover];
  portENTER_CRITICAL(&np_mux);
  strlcpy(t, np_title, sizeof t); strlcpy(a, np_artist, sizeof a);
  strlcpy(w, np_where, sizeof w); strlcpy(c, np_cover, sizeof c);
  bool need = c[0] && strcmp(c, cov_shown_id);  // the cover on screen already = keep it
  strlcpy(np_want, need ? c : "", sizeof np_want);
  portEXIT_CRITICAL(&np_mux);
  cov_playing = t[0] != 0;
  lv_label_set_text(cov_title, t);
  if (a[0] && w[0]) lv_label_set_text_fmt(cov_artist, "%s · %s", a, w);
  else lv_label_set_text(cov_artist, a[0] ? a : w);
  if (!c[0] || need) cover_placeholder();       // a new cover: placeholder until it is all here
}

static void cover_take_ready() {                // a fully received cover -> screen (loop)
  portENTER_CRITICAL(&np_mux);
  int b = np_ready;
  bool cur = b >= 0 && !strcmp(np_ready_id, np_want);
  char id[NP_ID_LEN];
  strlcpy(id, np_ready_id, sizeof id);
  if (cur) { np_want[0] = 0; np_shown = b; }
  if (b >= 0) np_ready = -1;
  portEXIT_CRITICAL(&np_mux);
  if (!cur) return;                              // none, or the track changed meanwhile
  lv_image_cache_drop(&cov_dsc[b]);
  lv_image_set_src(cov_img, &cov_dsc[b]);
  lv_obj_remove_flag(cov_img, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(cov_disc, LV_OBJ_FLAG_HIDDEN);
  strlcpy(cov_shown_id, id, sizeof cov_shown_id);
  DLog.printf("[cover] show %s (buf %d)\n", id, b);
}

// loop: track changes, a finished cover, idle screen (cover while playing, else the cat). Touch = wake only
static void cover_loop() {
  static uint32_t seen = 0;
  if (np_seq != seen) { seen = np_seq; cover_apply_track(); }
  cover_take_ready();
  if (cover_wake_req) { cover_wake_req = false; cover_show(false); last_input = millis(); }
  uint32_t idle = millis() - last_input;
  if (cover_on && !cov_playing) cover_show(false);
  if (!cover_on && cov_playing && !menu && !bt_ov && idle >= COVER_IDLE_MS) { face_show(false); cover_show(true); }
}
#endif

// Eyelid line: nothing above this y is drawn (the head shows through). cover 0 = open, 1 = shut
static float cat_lid(float cx, float cy, float cover) {
  return cy - CAT_EYE_H + 2 * CAT_EYE_H * cover;
}

static void cat_disc(float cx, float cy, float r, uint32_t rgb, float opa, float ecy, float lid) {
  for (int y = (int)(cy - r - 1); y <= (int)(cy + r + 1); y++)
    for (int x = (int)(cx - r - 1); x <= (int)(cx + r + 1); x++) {
      float px = x + 0.5f, py = y + 0.5f;
      if (py < lid) continue;
      float e = r - hypotf(px - cx, py - cy);
      px_blend(x, y, rgb, opa * fminf(fmaxf(e + 0.5f, 0), 1));
    }
}

// One cat eye: ellipse + soft glow + two highlights
static void cat_eye(float cx, float cy, float cover, uint32_t rgb) {
  const float G = 0.6f;                                        // glow width (fraction of the radius)
  float lid = cat_lid(cx, cy, cover);
  for (int y = (int)(cy - CAT_EYE_H * (1 + G)) - 1; y <= (int)(cy + CAT_EYE_H * (1 + G)) + 1; y++)
    for (int x = (int)(cx - CAT_EYE_W * (1 + G)) - 1; x <= (int)(cx + CAT_EYE_W * (1 + G)) + 1; x++) {
      float px = x + 0.5f, py = y + 0.5f;
      if (py < lid) continue;
      float dx = (px - cx) / CAT_EYE_W, dy = (py - cy) / CAT_EYE_H, d = sqrtf(dx * dx + dy * dy);
      float edge = (1 - d) * CAT_EYE_W;                        // ~px to the edge
      float a = fminf(fmaxf(edge + 0.5f, 0), 1);
      if (d > 1 && d < 1 + G) { float g = 1 - (d - 1) / G; a = fmaxf(a, 0.28f * g * g); }
      px_blend(x, y, rgb, a);
    }
  cat_disc(cx + 5 * FACE_K, cy - 8 * FACE_K, 5.5f * FACE_K, 0xFFFFFF, 1.0f, cy, lid);
  cat_disc(cx - 5 * FACE_K, cy + 7 * FACE_K, 2.4f * FACE_K + 0.4f, 0xFFFFFF, 0.7f, cy, lid);
}

static void face_tick() {
  if (!face_on) return;
  static uint32_t last = 0, blink_at = 0, blink_until = 0, look_next = 0;
  static float look = 0, look_to = 0;
  const int blink_len = 150;
  uint32_t t = millis();
  if (t - last < FACE_FRAME_MS) return;
  last = t;
  if (t > blink_at) { blink_until = t + blink_len; blink_at = t + 3400 + esp_random() % 2600; }
  float blink = t < blink_until ? sinf(PI * (1.0f - (float)(blink_until - t) / blink_len)) : 0;
  if (t > look_next) {                                        // glance sideways now and then
    uint32_t r = esp_random() % 100;
    look_to = r < 55 ? 0 : (r < 78 ? -CAT_LOOK_PX : CAT_LOOK_PX);
    look_next = t + 2500 + esp_random() % 4000;
  }
  look += (look_to - look) * 0.25f;

  int lk = (int)lroundf(look);
  uint32_t sig = ((uint32_t)(lk + 16) << 20) ^ ((uint32_t)lroundf(blink * 40) << 25) ^ 0x80000000u;
  if (sig == face_sig) return;                               // redraw only when something changed
  face_sig = sig;

  memcpy(face_buf, face_cat_base, sizeof(face_cat_base));
  cat_eye(CAT_EYE_LX + lk, CAT_EYE_Y, blink, CAT_EYE_RGB);
  cat_eye(CAT_EYE_RX + lk, CAT_EYE_Y, blink, CAT_EYE_RGB);
  lv_obj_invalidate(face_cv);
}

// ---------- Power: dim, deep sleep, battery ----------
// Wake pins: knob 1, 2 and touch INT 7 - all idle high, low when turned/touched (ext1 ANY_LOW)
static const gpio_num_t WAKE_PINS[] = {(gpio_num_t)KNOB_UP, (gpio_num_t)KNOB_DOWN, (gpio_num_t)TP_INT};
// Pins held during deep sleep: LED data 0 = high (strapping pin, so never held low; a steady level is not
// data for WS2812), backlight 21 = low (off), touch RST 8 = high (touch must stay alive to wake us via INT)
static const struct { int pin; int level; } HOLD_PINS[] = {{LED_PIN, 1}, {LCD_BL, 0}, {TP_RST, 1}, {AUDIO_ENABLE, 0}};

// Battery run log (NVS "knob": b_on = on battery, b_t0 = start, b_tl = last seen alive; RTC seconds survive deep sleep)
static char batt_note[24] = "";
static uint64_t rtc_s() { return esp_rtc_get_time_us() / 1000000ULL; }

static void batlog_touch() {
  if (prefs.getBool("b_on", false)) prefs.putULong64("b_tl", rtc_s());
}

static void batlog_boot() {
  esp_reset_reason_t r = esp_reset_reason();
  if ((r == ESP_RST_POWERON || r == ESP_RST_BROWNOUT) && prefs.getBool("b_on", false)) {
    // Power was lost during a battery run = battery ran flat. Run time = until the last log entry
    // (may read up to BATLOG_WAKE_MIN short)
    uint64_t t0 = prefs.getULong64("b_t0", 0), tl = prefs.getULong64("b_tl", 0);
    uint32_t min = tl > t0 ? (uint32_t)((tl - t0) / 60) : 0;
    prefs.putUInt("b_run", min);
    prefs.putBool("b_on", false);
    DLog.printf("[batt] last battery run %lu min (reset %d)\n", (unsigned long)min, (int)r);
  }
  uint32_t m = prefs.getUInt("b_run", 0);
  if (m) snprintf(batt_note, sizeof batt_note, "  bat %luh%02lum", (unsigned long)(m / 60), (unsigned long)(m % 60));
}

// Discharge curve log: NVS "bcurve" ring buffer, one voltage point every 30 min (on the sleep timer wake and
// while awake). After one full charge -> flat run, dump it with serial 'v' and tune the BAT_MV table.
// t = RTC seconds (restarts at 0 if power is fully lost), flags bit0 = awake (under load), bit1 = USB / PC power
struct BatPt { uint32_t t; uint16_t mv; uint8_t flags; uint8_t _pad; };
#define BAT_CURVE_N 144                           // 30 min x 144 = 3 days
static int32_t bat_read_mv() {
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(BAT_ADC);
  return (int32_t)(sum / 16) * 2;
}
static void bat_curve_log(int32_t mv, uint8_t flags) {
  static BatPt buf[BAT_CURVE_N];
  size_t got = prefs.getBytes("bcurve", buf, sizeof buf);
  if (got != sizeof buf) memset(buf, 0, sizeof buf);
  uint32_t i = prefs.getUInt("bc_i", 0) % BAT_CURVE_N;
  buf[i] = {(uint32_t)rtc_s(), (uint16_t)mv, flags, 0};
  prefs.putBytes("bcurve", buf, sizeof buf);
  prefs.putUInt("bc_i", i + 1);
}
static void bat_curve_dump() {
  static BatPt buf[BAT_CURVE_N];
  if (prefs.getBytes("bcurve", buf, sizeof buf) != sizeof buf) { DLog.println("[bcurve] empty"); return; }
  uint32_t n = prefs.getUInt("bc_i", 0);
  uint32_t start = n > BAT_CURVE_N ? n - BAT_CURVE_N : 0;
  DLog.println("[bcurve] seq,t_s,mv,awake,usb");
  for (uint32_t k = start; k < n; k++) {
    const BatPt &p = buf[k % BAT_CURVE_N];
    DLog.printf("%lu,%lu,%u,%u,%u\n", (unsigned long)k, (unsigned long)p.t, (unsigned)p.mv, (unsigned)(p.flags & 1), (unsigned)((p.flags >> 1) & 1));
  }
  DLog.println("[bcurve] end");
}

// Bottom of the main screen = one battery symbol (version and voltage are under the mode list)
static const char *bat_icon = "";
static bool bat_low = false;                     // battery side, 1 bar or less
static void info_refresh() {
  if (!bat_lbl) return;
  lv_label_set_text(bat_lbl, bat_icon);
  lv_obj_set_style_text_color(bat_lbl, lv_color_hex(bat_low ? BAT_LOW_COL : 0x3a3a3a), 0);   // 1 bar or less = red
}

// Battery voltage: every 10 s, 16 samples, smoothed. "USB" on USB power (the reading is then not the battery).
// Symbol: PC holds USB or voltage >= 4.3 V = charging symbol (a low battery reads below 4.3 V even while charging).
// On battery: 5 steps that only go down while awake (screen on / off load would make it bounce)
static void bat_poll(bool force) {
  static uint32_t last = 0, last_curve = 0;
  static int32_t ema = -1;
  static int level = 99;                          // battery bars (0-4), 99 = none yet
  if (!force && last && millis() - last < 10000) return;   // first call reads at once
  last = millis();
  int32_t mv = bat_read_mv();
  if (ema < 0 || abs(mv - ema) > 150) ema = mv;   // first reading, or USB plugged / unplugged: jump
  else ema = (ema * 3 + mv) / 4;
  bool charging = usb_ok_now || ema >= BAT_USB_MV;
  bt_battery(ema, charging);
  if (charging) last_curve = millis();            // not logged while charging (keeps the ring for the discharge)
  else if (millis() - last_curve >= (uint32_t)BATLOG_WAKE_MIN * 60000UL && millis() > 60000) {   // skip the first minute (not smoothed yet)
    last_curve = millis();
    bat_curve_log(ema, 1);
  }
  const char *icon;
  if (charging) { icon = LV_SYMBOL_CHARGE; level = 99; bat_low = false; }
  else {
    int p = bat_pct(ema);
    int lv = p >= 80 ? 4 : p >= 55 ? 3 : p >= 30 ? 2 : p >= 10 ? 1 : 0;
    if (lv < level) level = lv;
    static const char *const ICONS[] = {LV_SYMBOL_BATTERY_EMPTY, LV_SYMBOL_BATTERY_1, LV_SYMBOL_BATTERY_2, LV_SYMBOL_BATTERY_3, LV_SYMBOL_BATTERY_FULL};
    icon = ICONS[level];
    bat_low = level <= 1;
  }
  char buf[sizeof volt_note];
  if (ema >= BAT_USB_MV) snprintf(buf, sizeof buf, "USB");
  else snprintf(buf, sizeof buf, "%ld.%02ldV", (long)(ema / 1000), (long)((ema % 1000) / 10));
  if (strcmp(buf, volt_note) || icon != bat_icon) {
    strcpy(volt_note, buf);
    bat_icon = icon;
    info_refresh();
    DLog.printf("[batt] %ld mV -> %s (%d%%, %s)\n", (long)mv, volt_note, bat_pct(ema), charging ? "charge" : "battery");
  }
}

static void sleep_arm_and_go() {
  uint64_t mask = 0;
  for (gpio_num_t p : WAKE_PINS) {
    mask |= 1ULL << p;
    rtc_gpio_pullup_en(p);
    rtc_gpio_pulldown_dis(p);
  }
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);   // keep RTC pull-ups
  esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  esp_sleep_enable_timer_wakeup((uint64_t)BATLOG_WAKE_MIN * 60ULL * 1000000ULL);
  gpio_deep_sleep_hold_en();
  esp_deep_sleep_start();
}

// Timer wake while asleep: log only and go straight back to sleep (no screen, no USB; pin holds stay)
static void sleep_timer_wake_path() {
  prefs.begin("knob", false);
  batlog_touch();
  bat_curve_log(bat_read_mv(), 0);               // asleep = voltage with almost no load
  prefs.end();
  sleep_arm_and_go();
}

static bool wake_pin_low() {
  for (gpio_num_t p : WAKE_PINS) if (digitalRead(p) == LOW) return true;
  return false;
}

static void deep_sleep_now() {
  audio_poll(false);
  DLog.printf("[sleep] deep sleep (idle %lus, usb %d)\n", (unsigned long)((millis() - last_input) / 1000), (int)usb_ok_now);
  Serial.flush();
  batlog_touch();
  ledcWrite(LCD_BL, 0);
  if (lcd_io) {
    esp_lcd_panel_io_tx_param(lcd_io, (0x02 << 24) | (0x28 << 8), NULL, 0);   // display off
    esp_lcd_panel_io_tx_param(lcd_io, (0x02 << 24) | (0x10 << 8), NULL, 0);   // sleep in
  }
  led_fill(0); led_prev_ok = false; led_push(); delay(2);
  if (drv_ok) i2c_write(DRV_ADDR, 0x01, 0x40);                                 // DRV2605 standby
#if KNOB_WIFI
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
#endif
  if (led_ok) rmtDeinit(LED_PIN);
  ledcDetach(LCD_BL);
  for (auto &h : HOLD_PINS) {
    pinMode(h.pin, OUTPUT);
    digitalWrite(h.pin, h.level);
    gpio_hold_en((gpio_num_t)h.pin);
  }
  sleep_arm_and_go();
}

// Called from loop: when the PC is not holding the link -> dim, then deep sleep; log battery time; serial commands
static void power_loop() {
  uint32_t now = millis();
  bool batt = !usb_ok_now && now > USB_GRACE_MS;   // "battery side" = PC not enumerating us
  static uint32_t seen_input = 0;
  if (seen_input != last_input) {
    seen_input = last_input;
    lcd_activity_at = now;
  }
  const bool busy = timer_st == T_RUN || timer_st == T_DONE ||
                    bt_pair_slot >= 0 || bt_ov || menu ||
                    audio_activity_recent(usb_live());
  if (busy) lcd_activity_at = now;
  uint32_t idle = now - lcd_activity_at;

  // battery run start / end, "alive" entry every minute
  static bool b_on = prefs.getBool("b_on", false);
  static uint32_t b_last = 0;
  if (batt && !b_on) {
    b_on = true;
    prefs.putULong64("b_t0", rtc_s()); prefs.putULong64("b_tl", rtc_s()); prefs.putBool("b_on", true);
    b_last = now;
    DLog.println("[batt] PC not mounted -> battery run start");
  } else if (!batt && b_on && usb_ok_now) {
    b_on = false;
    prefs.putBool("b_on", false);
    DLog.println("[batt] PC mounted -> battery run cleared");
  }
  if (b_on && now - b_last >= 60000) { b_last = now; batlog_touch(); }

  // Backlight only: keep the LCD controller, touch, USB and BLE alive.
  // Do not send sleep-in/display-off commands here (those are for deep sleep).
  const bool want_off = idle >= LCD_OFF_IDLE_MS;
  // Same idle clock for both stages: the cat does not restart the timeout.
  // Hide the face when the screen blanks or meaningful activity resumes.
#if KNOB_NOW_PLAYING
  // While music is playing, the album cover replaces the idle cat.
  face_show(!want_off && !cov_playing && idle >= FACE_IDLE_MS);
#else
  face_show(!want_off && idle >= FACE_IDLE_MS);
#endif
  const uint8_t brightness = want_off ? 0 : (batt && idle >= DIM_IDLE_MS ? BL_DIM_LEVEL : BL_LEVEL);
  static uint8_t applied = BL_LEVEL;
  lcd_off = want_off;
  if (brightness != applied) {
    applied = brightness;
    if (lcd_off) volume_tap_cancel();
    ledcWrite(LCD_BL, brightness);
    DLog.printf("[lcd] %s\n", lcd_off ? "idle off" : brightness == BL_LEVEL ? "awake" : "dim");
  }

#if KNOB_WIFI
  // Wi-Fi: on battery, give up after WIFI_GIVEUP_MS without a connection (stop searching when away); retry when the PC is back
  static uint32_t wifi_ok_t = 0;
  static bool wifi_off = false;
  if (WiFi.status() == WL_CONNECTED) wifi_ok_t = now;
  if (batt && !wifi_off && now - wifi_ok_t > WIFI_GIVEUP_MS && now > WIFI_GIVEUP_MS) {
    wifi_off = true;
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    DLog.println("[wifi] give up (battery) -> off");
  } else if (wifi_off && usb_ok_now) {
    wifi_off = false;
    wifi_ok_t = now;
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    DLog.println("[wifi] PC mounted -> retry");
  }
#endif

  // Serial commands (README "Serial commands"): z = sleep now, l / L = RAM log (last 32 KB / all), o = settings,
  // u = pretend USB is off (try the BLE path), b = start BLE now, m = memory, h = BLE report handles,
  // k = BLE bond store, v = battery discharge CSV, s = screenshot (tools/screenshot.py)
  bool force = false;
  while (Serial.available()) {
    int c = Serial.read();
    if (c == 'z') force = true;
    else if (c == 's') shot_take();
    else if (c == 'v') bat_curve_dump();        // discharge curve log as CSV
    else if (c == 'b') { if (!bt_up) bt_inited = false; bt_init(); }   // retry if it failed
    else if (c == 'k') bt_store_dump();         // BLE bond / CCCD store (1.2.10)
    else if (c == 'o') settings_log("now");     // order / direction / colours (1.3.0)
    else if (c == 'l') DLog.dump(false);
    else if (c == 'L') DLog.dump(true);
    else if (c == 'u') { usb_fake_off = !usb_fake_off; DLog.printf("[usb] fake off %d\n", (int)usb_fake_off); }
    else if (c == 'm') DLog.printf("[mem] internal free %u largest %u min-ever %u, dma free %u, psram free %u, bt conn %u ready %d adv %d\n",
                                   (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                                   (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
                                   (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)bt_conn, (int)bt_ready, (int)bt_adv);
    else if (c == 'h') DLog.printf("[bt] handles cc %u (sub %u) wheel %u (sub %u) bat %u\n", (unsigned)bt_h_cc, (unsigned)bt_sub_cc,
                                   (unsigned)bt_h_wheel, (unsigned)bt_sub_wheel, (unsigned)bt_h_bat);
  }
  // deep sleep (not while the timer runs or rings, or while pairing; if a wake pin is already low, try again later)
  if (force || (batt && idle >= SLEEP_IDLE_MS && timer_st != T_RUN && timer_st != T_DONE && bt_pair_slot < 0 && !bt_ov)) {
    if (!wake_pin_low()) deep_sleep_now();
  }
}

// ---------- UI ----------
static void ui_build() {
  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_add_event_cb(scr, tap_cb, LV_EVENT_SHORT_CLICKED, NULL);
  lv_obj_add_event_cb(scr, long_cb, LV_EVENT_LONG_PRESSED, NULL);
  lv_obj_add_event_cb(scr, scr_gesture_cb, LV_EVENT_GESTURE, NULL);   // page / mode swipe
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  mode_page = lv_obj_create(scr);
  lv_obj_remove_style_all(mode_page);
  lv_obj_set_size(mode_page, LCD_W, LCD_H);
  lv_obj_set_pos(mode_page, 0, 0);
  lv_obj_set_style_bg_color(mode_page, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(mode_page, LV_OPA_COVER, 0);
  lv_obj_remove_flag(mode_page, LV_OBJ_FLAG_CLICKABLE); lv_obj_remove_flag(mode_page, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(mode_page, LV_OBJ_FLAG_GESTURE_BUBBLE);

  arc = lv_arc_create(mode_page);
  lv_obj_set_size(arc, 330, 330);
  lv_obj_center(arc);
  lv_arc_set_rotation(arc, 135);
  lv_arc_set_bg_angles(arc, 0, 270);
  lv_arc_set_mode(arc, LV_ARC_MODE_NORMAL);
  lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
  lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(arc, 10, LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, 10, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(arc, lv_color_hex(0x222222), LV_PART_MAIN);
  lv_obj_set_style_arc_color(arc, lv_color_white(), LV_PART_INDICATOR);
  lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_INDICATOR);

  // Current mode name - always visible, so you never turn the wrong thing
  target = lv_label_create(mode_page);
  lv_obj_set_style_text_font(target, &lv_font_montserrat_24, 0);
  lv_obj_align(target, LV_ALIGN_CENTER, 0, -70);

  icon = lv_label_create(mode_page);
  lv_obj_set_style_text_font(icon, &lv_font_montserrat_24, 0);
  lv_obj_set_style_text_color(icon, lv_color_white(), 0);
  lv_obj_set_style_transform_scale(icon, 512, 0);        // 2x
  lv_label_set_text(icon, LV_SYMBOL_VOLUME_MAX);
  lv_obj_align(icon, LV_ALIGN_CENTER, 0, 0);
  lv_obj_update_layout(icon);
  lv_obj_set_style_transform_pivot_x(icon, lv_obj_get_width(icon) / 2, 0);
  lv_obj_set_style_transform_pivot_y(icon, lv_obj_get_height(icon) / 2, 0);

  // Mute: speaker icon at the bottom (finger-sized hit area)
  mute_btn = lv_obj_create(mode_page);
  lv_obj_remove_style_all(mute_btn);
  lv_obj_set_size(mute_btn, 90, 70);
  lv_obj_align(mute_btn, LV_ALIGN_CENTER, 0, 95);
  lv_obj_add_flag(mute_btn, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(mute_btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(mute_btn, mute_cb, LV_EVENT_SHORT_CLICKED, NULL);
  lv_obj_add_event_cb(mute_btn, long_cb, LV_EVENT_LONG_PRESSED, NULL);
  lv_obj_t *mi = mute_icon = lv_label_create(mute_btn);
  lv_obj_set_style_text_font(mi, &lv_font_montserrat_24, 0);
  lv_obj_set_style_text_color(mi, lv_color_hex(0x8a8a8a), 0);
  lv_label_set_text(mi, LV_SYMBOL_MUTE);
  lv_obj_center(mi);

  // Page dots (Scroll mode) - above the mode name
  for (int i = 0; i < 2; i++) {
    page_dot[i] = lv_obj_create(mode_page);
    lv_obj_remove_style_all(page_dot[i]);
    lv_obj_set_size(page_dot[i], 8, 8);
    lv_obj_set_style_radius(page_dot[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(page_dot[i], LV_OPA_COVER, 0);
    lv_obj_align(page_dot[i], LV_ALIGN_CENTER, i ? 8 : -8, -104);
    lv_obj_remove_flag(page_dot[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(page_dot[i], LV_OBJ_FLAG_HIDDEN);
  }

  // Scroll acceleration on/off: in the mute button's place (scroll page only)
  accel_btn = lv_obj_create(mode_page);
  lv_obj_remove_style_all(accel_btn);
  lv_obj_set_size(accel_btn, 110, 70);
  lv_obj_align(accel_btn, LV_ALIGN_CENTER, 0, 95);
  lv_obj_add_flag(accel_btn, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(accel_btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(accel_btn, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(accel_btn, accel_cb, LV_EVENT_SHORT_CLICKED, NULL);
  lv_obj_add_event_cb(accel_btn, long_cb, LV_EVENT_LONG_PRESSED, NULL);
  accel_lbl = lv_label_create(accel_btn);
  lv_obj_set_style_text_font(accel_lbl, &lv_font_montserrat_24, 0);
  lv_label_set_text(accel_lbl, "accel");
  lv_obj_center(accel_lbl);
  // Direction button (1.3.0): right of accel (accel moves left while it shows). Label = where clockwise goes
  dir_btn = lv_obj_create(mode_page);
  lv_obj_remove_style_all(dir_btn);
  lv_obj_set_size(dir_btn, 90, 70);
  lv_obj_align(dir_btn, LV_ALIGN_CENTER, 50, 95);
  lv_obj_add_flag(dir_btn, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(dir_btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(dir_btn, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(dir_btn, dir_cb, LV_EVENT_SHORT_CLICKED, NULL);
  lv_obj_add_event_cb(dir_btn, long_cb, LV_EVENT_LONG_PRESSED, NULL);
  dir_lbl = lv_label_create(dir_btn);
  lv_obj_set_style_text_font(dir_lbl, &lv_font_montserrat_24, 0);
  lv_label_set_text(dir_lbl, LV_SYMBOL_DOWN);
  lv_obj_center(dir_lbl);

  // BT mode: slot status line (below the icon), forget button (mute button's place, paired slots only)
  bt_status = lv_label_create(mode_page);
  lv_obj_set_style_text_color(bt_status, lv_color_hex(0x9a9a9a), 0);
  lv_obj_set_style_text_align(bt_status, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(bt_status, LV_ALIGN_CENTER, 0, 48);
  lv_obj_add_flag(bt_status, LV_OBJ_FLAG_HIDDEN);
  forget_btn = lv_obj_create(mode_page);
  lv_obj_remove_style_all(forget_btn);
  lv_obj_set_size(forget_btn, 90, 60);
  lv_obj_align(forget_btn, LV_ALIGN_CENTER, 0, 100);
  lv_obj_add_flag(forget_btn, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(forget_btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(forget_btn, forget_cb, LV_EVENT_SHORT_CLICKED, NULL);
  lv_obj_add_event_cb(forget_btn, long_cb, LV_EVENT_LONG_PRESSED, NULL);
  lv_obj_t *fi = lv_label_create(forget_btn);
  lv_obj_set_style_text_font(fi, &lv_font_montserrat_24, 0);
  lv_obj_set_style_text_color(fi, lv_color_hex(0x8a8a8a), 0);
  lv_label_set_text(fi, LV_SYMBOL_TRASH);
  lv_obj_center(fi);
  lv_obj_add_flag(forget_btn, LV_OBJ_FLAG_HIDDEN);

  // Bottom = one battery symbol (the screen is small: version and voltage are under the mode list)
  bat_lbl = lv_label_create(mode_page);
  lv_obj_set_style_text_color(bat_lbl, lv_color_hex(0x3a3a3a), 0);
  lv_obj_align(bat_lbl, LV_ALIGN_CENTER, 0, 140);
  lv_label_set_text(bat_lbl, "");
  info_refresh();

  // Timer remaining time (timer mode only) - large digit font (digits and ':' only)
  tlabel = lv_label_create(mode_page);
  lv_obj_set_style_text_font(tlabel, &font_clock80, 0);
  lv_obj_set_style_text_color(tlabel, lv_color_white(), 0);
  lv_obj_align(tlabel, LV_ALIGN_CENTER, 0, 5);
  lv_obj_add_flag(tlabel, LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text(tlabel, "00:00");

  vol_value = lv_label_create(mode_page);
  lv_obj_set_style_text_font(vol_value, &font_clock80, 0);
  lv_obj_set_style_text_color(vol_value, lv_color_white(), 0);
  lv_obj_align(vol_value, LV_ALIGN_CENTER, 0, -8);
  lv_obj_add_flag(vol_value, LV_OBJ_FLAG_HIDDEN);
  vol_status = lv_label_create(mode_page);
  lv_obj_set_style_text_font(vol_status, &lv_font_montserrat_24, 0);
  lv_obj_set_style_text_color(vol_status, lv_color_hex(0x909090), 0);
  lv_obj_align(vol_status, LV_ALIGN_CENTER, 0, 53);
  lv_obj_add_flag(vol_status, LV_OBJ_FLAG_HIDDEN);

  apply_mode();
}

// ---------- 1.3.0 settings channel (PC -> knob: order / hide / Scroll direction / Scroll colors) ----------
// The knob's NVS is the owner. A PC tool reads (Out 2) and writes (Out 3); everything is checked here, loop task only.
// Never touches keys or actions, and BT can't be hidden (it is the only way to pair again).
static uint8_t set_sum(const uint8_t *r) {
  uint8_t s = 0;
  for (int i = 0; i < SET_OFF_SUM; i++) s += r[i];
  return s;
}

static int set_mode_of_kind(uint8_t k) {
  for (int i = 0; i < N_MODES; i++) if (MODES[i].kind == k) return i;
  return -1;
}

// kinds[n] -> MODES[] indexes. Returns SET_OK or the reason
static int set_check_order(const uint8_t *kinds, int n, uint8_t *out) {
  if (n < 1 || n > N_MODES) return SET_E_COUNT;
  bool seen[N_MODES] = {}, bt = false;
  for (int p = 0; p < n; p++) {
    int m = set_mode_of_kind(kinds[p]);
    if (m < 0) return SET_E_KIND;
    if (seen[m]) return SET_E_DUP;
    seen[m] = true;
    if (MODES[m].kind == MODE_BT) bt = true;
    out[p] = (uint8_t)m;
  }
  return bt ? SET_OK : SET_E_BT;
}

static void set_put_rgb(uint8_t *p, uint32_t c) { p[0] = c >> 16; p[1] = c >> 8; p[2] = c; }
static uint32_t set_get_rgb(const uint8_t *p) { return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }

static void settings_log(const char *what) {
  char s[80] = "";
  for (int p = 0; p < n_visible; p++) { strlcat(s, MODES[mode_order[p]].name, sizeof s); if (p + 1 < n_visible) strlcat(s, ",", sizeof s); }
  DLog.printf("[set] %s: order %s  rev V %d H %d  col V %06lx H %06lx\n", what, s, (int)rev_v, (int)rev_h,
              (unsigned long)col_v, (unsigned long)col_h);
}

// setup: NVS -> state (a bad stored list falls back to all modes in MODES[] order)
static void settings_load() {
  for (int i = 0; i < N_MODES; i++) mode_order[i] = i;
  n_visible = N_MODES;
  if (prefs.isKey("order")) {
    uint8_t kinds[SET_MAX_MODES], ord[N_MODES];
    size_t n = prefs.getBytes("order", kinds, sizeof kinds);
    int rc = set_check_order(kinds, (int)n, ord);
    if (rc == SET_OK) { memcpy(mode_order, ord, n); n_visible = (int)n; }
    else DLog.printf("[set] stored order rejected (%d) -> all modes\n", rc);
  }
  mode_animation = prefs.getUChar("mode_anim", MODE_ANIM_ROTATE);
  if (!valid_mode_animation(mode_animation)) mode_animation = MODE_ANIM_ROTATE;
  rev_v = prefs.getBool("rev_v", false);
  rev_h = prefs.getBool("rev_h", false);
  col_v = prefs.getUInt("col_v", RING_SCROLL_V_FLASH) & 0xFFFFFF;
  col_h = prefs.getUInt("col_h", RING_SCROLL_H_FLASH) & 0xFFFFFF;
  if (mode_pos(cur_mode) < 0) cur_mode = mode_order[0];   // remembered mode was hidden
  settings_log("load");
}

// reply = current values (after a write: the new ones). Sent back on the path the request came in
static void settings_reply(uint8_t result, bool ble) {
  uint8_t r[AGENT_REPORT_SIZE] = {AGENT_EV_SETTINGS, result, (uint8_t)(agent_seq + 1), AGENT_PROTO_VER};
  r[SET_OFF_BODY] = SET_FMT_VER;
  r[SET_OFF_REV] = (rev_v ? SET_REV_V : 0) | (rev_h ? SET_REV_H : 0);
  r[SET_OFF_N] = (uint8_t)n_visible;
  for (int p = 0; p < n_visible; p++) r[SET_OFF_KINDS + p] = MODES[mode_order[p]].kind;
  set_put_rgb(r + SET_OFF_COL_V, col_v);
  set_put_rgb(r + SET_OFF_COL_H, col_h);
  r[SET_OFF_NALL] = N_MODES;
  for (int i = 0; i < N_MODES; i++) r[SET_OFF_ALL + i] = MODES[i].kind;
  strncpy((char *)r + SET_OFF_FW, FW_VERSION, SET_FW_LEN);
  r[SET_OFF_ANIM_TAG] = SET_ANIM_TAG;
  r[SET_OFF_ANIM] = mode_animation;
  r[SET_OFF_SUM] = set_sum(r);
  bool ok = ble ? bt_notify(bt_h_agent, bt_v_agent, r, sizeof r) : (usb_live() && AgentHID.write(r, sizeof r) == sizeof r);
  if (ok) agent_seq++;
  DLog.printf("[set] reply %u via %s %s\n", result, ble ? "ble" : "usb", ok ? "sent" : "failed");
}

// one Out 2/3 report. false = header wrong (USB: the caller drops the rest of the queue to find the next report start)
static bool settings_handle(const uint8_t *r, bool ble) {
  if (r[1] != SET_MAGIC0 || r[2] != SET_MAGIC1 || set_sum(r) != r[SET_OFF_SUM]) {
    DLog.printf("[set] bad header via %s (%02x %02x %02x sum %02x/%02x)\n", ble ? "ble" : "usb", r[0], r[1], r[2], r[SET_OFF_SUM], set_sum(r));
    settings_reply(SET_E_HEADER, ble);
    return false;
  }
  if (r[0] == SET_OUT_READ) {
    lcd_activity();
    DLog.printf("[set] read via %s\n", ble ? "ble" : "usb");
    settings_reply(SET_OK, ble);
    return true;
  }
  int rc = SET_OK;
  uint8_t ord[N_MODES];
  uint8_t rev = r[SET_OFF_REV];
  if (r[SET_OFF_BODY] != SET_FMT_VER) rc = SET_E_FMT;
  else if (rev & ~(SET_REV_V | SET_REV_H)) rc = SET_E_BITS;
  else if (r[SET_OFF_ANIM_TAG] == SET_ANIM_TAG && !valid_mode_animation(r[SET_OFF_ANIM])) rc = SET_E_ANIM;
  else rc = set_check_order(r + SET_OFF_KINDS, r[SET_OFF_N], ord);
  if (rc != SET_OK) {
    DLog.printf("[set] write rejected (%d) via %s - nothing changed\n", rc, ble ? "ble" : "usb");
    settings_reply((uint8_t)rc, ble);
    return true;
  }
  int n = r[SET_OFF_N];
  bool nv = (rev & SET_REV_V) != 0, nh = (rev & SET_REV_H) != 0;
  uint32_t cv = set_get_rgb(r + SET_OFF_COL_V), ch = set_get_rgb(r + SET_OFF_COL_H);
  bool order_changed = n != n_visible || memcmp(ord, mode_order, n);
  int writes = 0;                                   // NVS only for values that really change
  if (order_changed) {
    uint8_t kinds[SET_MAX_MODES];
    for (int p = 0; p < n; p++) kinds[p] = MODES[ord[p]].kind;
    prefs.putBytes("order", kinds, n);
    memcpy(mode_order, ord, n);
    n_visible = n;
    writes++;
  }
  if (r[SET_OFF_ANIM_TAG] == SET_ANIM_TAG && mode_animation != r[SET_OFF_ANIM]) {
    mode_animation = r[SET_OFF_ANIM];
    prefs.putUChar("mode_anim", mode_animation);
    writes++;
  }
  if (nv != rev_v) { rev_v = nv; prefs.putBool("rev_v", nv); writes++; }
  if (nh != rev_h) { rev_h = nh; prefs.putBool("rev_h", nh); writes++; }
  if (cv != col_v) { col_v = cv; prefs.putUInt("col_v", cv); writes++; }
  if (ch != col_h) { col_h = ch; prefs.putUInt("col_h", ch); writes++; }
  if (writes) {
    lcd_activity();
    if (menu) menu_close(false);                    // the open list was built from the old order
    if (browser_override && mode_pos(browser_prev_mode) < 0) {
      browser_manual_mode();
    }
    if (mode_pos(cur_mode) < 0) {                   // current mode hidden -> first visible
      browser_manual_mode();
      cur_mode = mode_order[0];
      save_mode();
    }
    apply_mode();
    led_flash();
  }
  settings_log(writes ? "write" : "write (no change)");
  settings_reply(SET_OK, ble);
  return true;
}

void setup() {
  DLog.begin();                                  // RAM log first (every later line is kept)
  esp_sleep_wakeup_cause_t wake = esp_sleep_get_wakeup_cause();
  if (wake == ESP_SLEEP_WAKEUP_TIMER) sleep_timer_wake_path();   // back to sleep with pin holds intact (never returns)
  for (auto &h : HOLD_PINS) gpio_hold_dis((gpio_num_t)h.pin);
  bool woke_by_hand = wake == ESP_SLEEP_WAKEUP_EXT1;
  prefs.begin("knob", false);
  uint8_t saved = prefs.getUChar("mode", MODE_PC_VOLUME);       // a ModeKind (1.1.0 stored the list index - same numbers then)
  cur_mode = 0;
  for (int i = 0; i < N_MODES; i++) if (MODES[i].kind == saved) cur_mode = i;
  settings_load();                               // 1.3.0 order / direction / colours (a hidden mode falls to the first visible)
  scroll_h = prefs.getBool("axis_h", false);
  scroll_accel = prefs.getBool("accel", true);
  scroll_media = prefs.getBool("scr_media", false);
  bt_slots_load();                               // BLE does not advertise here - bt_loop decides from the USB state
  bt_view = bt_sel;

  Consumer.begin();
  Wheel.begin();
  // Out arrives as a byte queue (core USBHIDVendor::_onOutput, no report borders) -> room for 8 reports, read 63 at a time
  AgentHID.setRxBufferSize(AGENT_REPORT_SIZE * 8);   // before begin() (begin only sets 256 when none is set)
  AgentHID.begin();
  USB.onEvent(usb_event_cb);
  USB.productName("Desk Knob Audio");
  USB.firmwareVersion(0x0104);  // UAC1 IAD groups AudioControl and AudioStreaming on Windows
  bool audio_ok = audio_start();
  USB.begin();
  Serial.begin(115200);
  // Wait a little for the CDC port (boot log). Do NOT remove: a build without this wait gave a blank
  // screen (backlight and flush were fine; cause unknown - probably the panel init ran too early).
  // After a hand wake from deep sleep wait only 0.6 s so waking feels quick. Blank screen? Check this first.
  for (uint32_t t0 = millis(); !Serial && millis() - t0 < (woke_by_hand ? 600 : 4000); ) delay(10);
  delay(100);
  DLog.printf("\n[knob] fw %s  wake %d  reset %d\n", FW_VERSION, (int)wake, (int)esp_reset_reason());
  {                                              // last crash (coredump partition): print a summary, then erase it
    esp_core_dump_summary_t cd;
    if (esp_core_dump_get_summary(&cd) == ESP_OK) {
      DLog.printf("[crash] task %s pc 0x%08lx cause %lu vaddr 0x%08lx\n[crash] bt", cd.exc_task, (unsigned long)cd.exc_pc,
                  (unsigned long)cd.ex_info.exc_cause, (unsigned long)cd.ex_info.exc_vaddr);
      for (int i = 0; i < (int)cd.exc_bt_info.depth && i < 16; i++) DLog.printf(" 0x%08lx", (unsigned long)cd.exc_bt_info.bt[i]);
      DLog.println(cd.exc_bt_info.corrupted ? " (corrupted)" : "");
      esp_core_dump_image_erase();
    }
  }
  DLog.printf("[audio] USB stereo 48kHz/16bit I2S %s (unity 0dB)\n", audio_ok ? "ok" : "FAILED");
  batlog_boot();
  if (woke_by_hand) touch_swallow = true;        // the waking finger only wakes

  // Start the BLE stack at boot, before the display (and Wi-Fi): started later, internal RAM is too
  // fragmented and the controller fails to start. Advertising / connections are decided by bt_loop
  bt_init();
  DLog.printf("[mem] after bt: internal free %u largest %u\n",
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));

  // touch reset
  pinMode(TP_RST, OUTPUT);
  digitalWrite(TP_RST, LOW);  delay(10);
  digitalWrite(TP_RST, HIGH); delay(50);
  pinMode(TP_INT, INPUT_PULLUP);

  Wire.begin(I2C_SDA, I2C_SCL, 100000);
  Wire.beginTransmission(DRV_ADDR);
  drv_ok = Wire.endTransmission() == 0;
  Wire.beginTransmission(TP_ADDR);
  bool tp_ok = Wire.endTransmission() == 0;
  DLog.printf("[i2c] DRV2605 %s, CST816 %s\n", drv_ok ? "ok" : "MISSING", tp_ok ? "ok" : "MISSING");
  if (!drv_ok && !tp_ok) DLog.println("[i2c] nothing on SDA 9 / SCL 10 - your board revision may use other pins (see README)");
  if (drv_ok) haptic_apply();

  lcd_init();
  lv_indev_t *tp = lv_indev_create();
  lv_indev_set_type(tp, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(tp, touch_read_cb);
  // Read touch every 10 ms (LVGL default 30). tp_read only sees the state at that moment, so a tap shorter than the
  // period, or a lift between two fast taps shorter than it, was never seen. One read = 7 bytes I2C, ~0.3 ms.
  lv_timer_set_period(lv_indev_get_read_timer(tp), 10);
  lv_indev_set_long_press_time(tp, MODE_LONG_PRESS_MS);
  ui_build();
#if KNOB_NOW_PLAYING
  cover_init();                                  // before face_init: same lv_layer_top, the face on top
#endif
  face_init();
  last_input = millis();
  lcd_activity_at = last_input;
  DLog.println("[boot] ui ok");

  pinMode(KNOB_DOWN, INPUT_PULLUP);
  pinMode(KNOB_UP, INPUT_PULLUP);
  esp_timer_create_args_t ta = {};
  ta.callback = knob_timer_cb;
  ta.name = "knob";
  esp_timer_handle_t th;
  esp_timer_create(&ta, &th);
  esp_timer_start_periodic(th, KNOB_TICK_MS * 1000);

  led_ok = rmtInit(LED_PIN, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 10000000);
  DLog.printf("[led] rmt %s\n", led_ok ? "ok" : "FAILED");

#if KNOB_WIFI
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("knob");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  // Task stacks in PSRAM (internal RAM is tight with BLE). These tasks never write flash (NVS) - move them back to internal RAM if they ever do
#if KNOB_HTTP
  xTaskCreatePinnedToCoreWithCaps(http_task, "http", 6144, NULL, 1, NULL, 0, MALLOC_CAP_SPIRAM);   // outgoing HTTP only, nothing listens
#endif
#if KNOB_NP_WIFI
  xTaskCreatePinnedToCoreWithCaps(np_wifi_task, "np", 8192, NULL, 1, NULL, 0, MALLOC_CAP_SPIRAM);  // outgoing only: events + covers
#endif
#endif
}

void loop() {
  audio_poll(usb_live());
  mode_swipe_tick();
  static uint8_t log_r = 0;
  static uint32_t log_prev_t = 0;
  bool toy_now = !menu && cur_kind() == MODE_TOY;
  while (log_r != knob_log_w) {
    uint16_t e = knob_log[log_r & 15];
    uint32_t t = knob_log_t[log_r & 15];
    log_r++;
    uint32_t gap = log_prev_t ? t - log_prev_t : 0;
    log_prev_t = t;
    unsigned low = e & 0x0FFF;
    bool ign = e & 0x8000;
    DLog.printf("[knob] pin %d low %ums gap %lums%s\n", (e & 0x4000) ? KNOB_UP : KNOB_DOWN, low, (unsigned long)gap, (e & 0x2000) ? " (ignored, back)" : (e & 0x1000) ? " (ignored, bounce)" : ign ? " (ignored)" : "");
    if (toy_now) {                             // Toy: ignored pulses count towards speed (very fast turns give short pulses)
      if (ign) { toy_run_ign++; toy_mark(1, t, (e & 0x4000) ? 1 : -1); }
      else if ((int)low < toy_run_minlow) toy_run_minlow = low;
      if (gap && gap < 2000 && (int)gap < toy_run_mingap) toy_run_mingap = gap;
    }
  }

  if (swipe_req) {                               // swipe over the face (touch_read_cb)
    int8_t s = swipe_req;
    swipe_req = 0;
    page_switch(s < 0);
  }

  // knob -> confirm screen / mode list / mode action
  static int32_t used_steps = 0;
  int32_t ks = knob_steps;
  int32_t steps = ks - used_steps;
  if (steps != 0 && (face_on || lcd_off || mode_sliding || mode_swipe_req)) { // wake / transition only
    used_steps = ks;
    face_show(false);
    last_input = millis();
  } else if (steps != 0) {
    used_steps = ks;
    cover_show(false);                         // on the cover, the turn acts at once
    last_input = millis();
    last_knob_t = last_input;
    volume_tap_cancel();
    int n = steps > 0 ? steps : -steps;
    if (n > 10) n = 10;                        // cap a burst at 10 detents
    int dir = steps > 0 ? 1 : -1;
    ModeKind kind = cur_kind();
    if (bt_ov) {
      bt_ov_cancel();                          // turning on the confirm screen = no / cancel
    } else if (menu) {
      menu_move(dir);                          // one item per step: a bounce read as 2 detents must not skip one
    } else if (kind == MODE_BT) {
      bt_turn(dir);                            // one slot at a time (even for a burst)
      ring_flash(dir);
    } else if (kind == MODE_AGENT) {
      bool ok = agent_send(AGENT_EV_TURN, (int8_t)(dir * n));   // USB, or BLE when USB is not up
      ring_flash(dir);
      haptic_fx(HAP_AGENT);
      DLog.printf("[agent] ev turn %+d seq %u %s\n", dir * n, agent_seq, ok ? "sent" : "no usb");
    } else if (kind == MODE_TIMER) {
      timer_turn(dir * n);                     // LEDs show remaining time instead of a flash
      DLog.printf("[knob] %+ld timer %d min\n", (long)steps, timer_set_min);
    } else if (kind == MODE_TOY) {
      // nothing is sent (no hid_send / scroll_send). Uses the uncapped detent count
      uint32_t now = millis();
      if (!toy_run_steps) { toy_run_t0 = now; toy_run_peak = 0; }
      int an = steps > 0 ? steps : -steps;
      toy_count += steps;
      toy_run_steps += an;
      toy_run_last = now;
      toy_mark(an > 255 ? 255 : an, now, dir);
      if (spin_on) {
        // knob while the top spins: same direction = push (faster, length cap restarts), opposite = brake per detent.
        // Only a tap stops it. Detents during a spin do not count towards "let go -> new spin"
        toy_last_step = 0;
        if (dir == spin_dir) {
          spin_w += an * TOY_PUSH_SPS;
          if (spin_w > TOY_SPIN_MAX_SPS) spin_w = TOY_SPIN_MAX_SPS;
          spin_set_decel(now);
          DLog.printf("[toy] push %d -> %.0f/s\n", an, spin_w);
        } else {
          spin_w -= an * TOY_BRAKE_SPS;
          haptic_fx(dir < 0 ? TOY_FX_LEFT : TOY_FX_RIGHT);
          DLog.printf("[toy] brake %d -> %.0f/s\n", an, spin_w);
          if (spin_w <= 1.0f) toy_spin_stop("brake");
        }
      } else {
        bool fast = toy_last_sps >= TOY_SPIN_SPS;
        uint32_t col = dir < 0 ? TOY_LEFT_COL : TOY_RIGHT_COL;
        lv_obj_set_style_arc_color(arc, lv_color_hex(col), LV_PART_INDICATOR);
        ring_flash(dir);
        haptic_fx(fast ? TOY_SPIN_FX : dir < 0 ? TOY_FX_LEFT : TOY_FX_RIGHT);   // fast = spin tick (continues after letting go)
        DLog.printf("[knob] %+ld toy %s (%.0f/s)\n", (long)steps, fast ? "fast" : dir < 0 ? "left" : "right", toy_last_sps);
      }
    } else if (kind == MODE_MEDIA) {
      // One detent = one track; detents within MEDIA_SKIP_LOCK_MS after a skip are dropped (no double skips).
      // (Consumer fast-forward / rewind were left out: browsers ignore them, and there is no keyboard HID)
      static uint32_t skip_t = 0;
      uint32_t now = millis();
      if (now - skip_t >= MEDIA_SKIP_LOCK_MS) {
        skip_t = now;
        bool ok = hid_send(dir > 0 ? CONSUMER_CONTROL_SCAN_NEXT : CONSUMER_CONTROL_SCAN_PREVIOUS);
        ring_flash(dir);
        haptic_fx(HAP_MEDIA);
        DLog.printf("[knob] %+ld media %s %s\n", (long)steps, dir > 0 ? "next" : "prev",
                    !ok ? "no usb/bt" : usb_live() ? "sent usb" : "sent bt");
      } else {
        skip_t = now;                          // keep the lock while the hand is still turning
      }
    } else {
      bool ok = true;
      if (kind == MODE_PC_VOLUME)
        ok = volume_send_steps((int8_t)(dir * n));
      else if (kind == MODE_HTTP) {
#if KNOB_HTTP
        portENTER_CRITICAL(&http_mux);
        http_pending += dir * n * HTTP_DELTA_PER_STEP;   // sent by http_task
        portEXIT_CRITICAL(&http_mux);
#endif
      } else
        ok = scroll_send(dir * n);
      ring_flash(dir);
      haptic_fx(kind == MODE_SCROLL ? HAP_SCROLL : HAP_VOLUME);
      DLog.printf("[knob] %+ld %s %s\n", (long)steps,
                  kind == MODE_PC_VOLUME ? "vol" : kind == MODE_HTTP ? "http" : scroll_h ? "panH" : "wheelV",
                  kind == MODE_HTTP ? "queued" : !ok ? (bt_conn != BT_NONE ? "not sent (bt not ready)" : "no usb/bt")
                  : usb_live() ? "sent usb" : "sent bt");
    }
  }

  // Toy: let go after a fast turn -> start the top. The top = a virtual knob that slows down steadily, a tick per detent
  {
    uint32_t now = millis();
    bool toy_here = !menu && cur_kind() == MODE_TOY;
    if (!toy_here) { toy_spin_stop("leave"); toy_last_step = 0; }
    // A pin still LOW = the hand holds the knob between detents -> wait until it rests;
    // held longer than TOY_HOLD_GIVEUP_MS = no spin
    bool knob_rest = digitalRead(KNOB_UP) == HIGH && digitalRead(KNOB_DOWN) == HIGH;
    if (toy_here && !spin_on && toy_last_step && now - toy_last_step >= TOY_HOLD_GIVEUP_MS) toy_last_step = 0;
    if (toy_here && !spin_on && toy_last_step && now - toy_last_step >= TOY_RELEASE_MS && knob_rest) {
      if (toy_last_sps >= TOY_SPIN_SPS && !face_on) {
        spin_on = true;
        spin_w = toy_last_sps > TOY_SPIN_MAX_SPS ? TOY_SPIN_MAX_SPS : toy_last_sps;
        spin_dir = toy_last_dir; spin_pos = 0; spin_tick = 0;
        spin_t0 = spin_t_last = now;
        spin_set_decel(now);
        DLog.printf("[toy] spin start %.0f/s dir %+d  ~%.0fms\n", spin_w, spin_dir, spin_w / spin_decel * 1000.0f);
      }
      toy_last_step = 0;
    }
    if (spin_on) {
      float dt = (now - spin_t_last) / 1000.0f;
      spin_t_last = now;
      spin_w -= spin_decel * dt;
      if (spin_w <= 1.0f) toy_spin_stop("end");
      else {
        spin_pos += spin_w * dt;
        if ((int)spin_pos != spin_tick) { spin_tick = (int)spin_pos; haptic_fx(TOY_SPIN_FX); }   // thinned to 45 ms when fast
        last_input = now;                      // spinning counts as "in use" (no face / dim)
      }
    }
  }

  // Toy: one run ended -> one summary line (for tuning the numbers in modes.h)
  if (toy_run_steps && millis() - toy_run_last >= TOY_RUN_END_MS) {
    uint32_t dur = toy_run_last - toy_run_t0;
    DLog.printf("[toy] run %d steps in %lums  avg %.1f/s  peak %.0f/s  min low %dms  min gap %dms  ignored %d  count %ld\n",
                toy_run_steps, (unsigned long)dur, dur ? toy_run_steps * 1000.0f / dur : 0.0f, toy_run_peak,
                toy_run_minlow, toy_run_mingap, toy_run_ign, (long)toy_count);
    toy_run_steps = 0; toy_run_ign = 0; toy_run_minlow = 9999; toy_run_mingap = 9999;
    memset(toy_win_n, 0, sizeof(toy_win_n));
  }

#if KNOB_WIFI
  // HTTP result -> mode label; Wi-Fi state -> log (once a second)
#if KNOB_HTTP
  static uint32_t seen_http = 0;
  if (http_seq != seen_http) { seen_http = http_seq; apply_mode(); }
#endif
  static uint32_t last_wifi = 0;
  static wl_status_t last_st = WL_IDLE_STATUS;
  if (millis() - last_wifi > 1000) {
    last_wifi = millis();
    wl_status_t st = WiFi.status();
    if (st != last_st) {
      last_st = st;
      apply_mode();
      // Wi-Fi state is in the log only (the screen bottom now shows the battery symbol)
      if (st == WL_CONNECTED) DLog.printf("[wifi] %s rssi %d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
      else DLog.printf("[wifi] status %d\n", (int)st);
    }
  }
#endif

  // high-resolution wheel: did the host enable the Resolution Multiplier? (Windows does on enumeration)
  static int last_feat = -1;
  if (Wheel.feat != last_feat) { last_feat = Wheel.feat; DLog.printf("[wheel] hires feature 0x%02x (V %d, H %d)\n", last_feat, Wheel.hires(false), Wheel.hires(true)); }

  // Radial: any output report from the PC = "agent alive" (only the arrival time is kept; effect = mode name colour).
  // 1.3.0: byte0 2/3 = settings channel (settings_handle checks everything). USB Out is a byte queue: take whole
  // 63-byte reports; a first byte that is none of 1/2/3 (or a bad settings header) = out of step after an overflow
  // -> drop the queue, the next report starts clean.
  // byte0 4 (track text) and 5 (cover piece) are reserved for a possible PC now-playing source - not handled yet
  {
    uint8_t r[AGENT_REPORT_SIZE];
    bool got_any = false;
    while (AgentHID.available() >= AGENT_REPORT_SIZE) {
      AgentHID.read(r, sizeof r);
      got_any = true;
      bool in_step = r[0] == SET_OUT_ALIVE;
      if (in_step && usb_live()) pc_volume_decode(r, millis(), pc_volume_usb);
      if (r[0] == SET_OUT_READ || r[0] == SET_OUT_WRITE) in_step = settings_handle(r, false);
      if (!in_step) {
        int dropped = 0;
        while (AgentHID.read() >= 0) dropped++;
        DLog.printf("[set] usb out out of step (b0 %02x) - dropped %d bytes\n", r[0], dropped);
      }
    }
    if (got_any) agent_seen_t = millis();
    static uint32_t bt_out_seen = 0;            // Out over BLE means the same
    uint32_t bo = bt_agent_out_n;
    if (bo != bt_out_seen) { bt_out_seen = bo; agent_seen_t = millis(); }
    static uint32_t bt_set_seen = 0;            // 1.3.0 settings over BLE (copied by the host task)
    uint32_t bs = bt_set_n;
    if (bs != bt_set_seen) {
      bt_set_seen = bs;
      portENTER_CRITICAL(&bt_set_mux);
      memcpy(r, bt_set_buf, sizeof r);
      portEXIT_CRITICAL(&bt_set_mux);
      settings_handle(r, true);
    }
    static uint32_t bt_vol_seen = 0;
    bool got_volume = false;
    portENTER_CRITICAL(&bt_vol_mux);
    if (bt_vol_n != bt_vol_seen) {
      bt_vol_seen = bt_vol_n;
      memcpy(r, bt_vol_buf, sizeof r);
      got_volume = true;
    }
    portEXIT_CRITICAL(&bt_vol_mux);
    if (got_volume && bt_ready) pc_volume_decode(r, millis(), pc_volume_ble);
    static bool was_alive = false;
    bool alive = agent_alive();
    if (alive != was_alive) {
      was_alive = alive;
      apply_mode();
      DLog.printf("[agent] pc agent %s\n", alive ? "alive" : "gone");
    }
  }

  // USB link state (grey labels while the PC is off / asleep)
  // This board does not sense VBUS: pulling the cable leaves "mounted" set and only a bus SUSPEND arrives,
  // so suspended counts as not mounted
  static int8_t last_usb = -1;
  bool usb_ok = usb_live();
  if (usb_ok != last_usb) {
    volume_tap_cancel();
    if (!usb_ok) pc_volume_usb.browser_scroll = false;
    last_usb = usb_ok;
    usb_ok_now = usb_ok;
    lcd_activity();
    apply_mode();
    DLog.printf("[usb] %s\n", usb_ok ? "mounted" : "not mounted");
  }

  bat_poll(false);                             // battery voltage and symbol (every 10 s)

  // Waking touch is swallowed by touch_read_cb; reset the idle clock.
  if (face_wake_req) { face_wake_req = false; face_show(false); last_input = millis(); }
#if KNOB_NOW_PLAYING
  cover_loop();
#endif

  // BLE: pairing, link checks, advertising. Refresh the screen when the host task changed something
  bt_loop();
  static uint32_t seen_bt = 0;
  if (bt_seq != seen_bt) { seen_bt = bt_seq; volume_tap_cancel(); if (bt_inited) bt_slots_refresh(); apply_mode(); }

  static bool was_bt_ready = false;
  if (was_bt_ready != bt_ready) {
    was_bt_ready = bt_ready;
    lcd_activity();
  }
  browser_scroll_tick();
  volume_tick();
  volume_tap_tick();
  power_loop();
  timer_loop();
  face_tick();
  led_tick();
  lv_timer_handler();
  delay(2);
}
