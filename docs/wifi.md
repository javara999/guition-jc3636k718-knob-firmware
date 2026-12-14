# Wi-Fi: settings and wire format

[한국어](wifi.ko.md)

Wi-Fi is **off by default** and is only built in when you turn it on. With it on, the knob can do two things,
both **outgoing only** (nothing listens on the knob, there is no OTA and no web page on it):

| Feature | What goes out | What comes back | Needs |
|---|---|---|---|
| **HTTP mode** | `POST HTTP_URL` on every turn / tap | optional number shown on screen | `KNOB_WIFI 1` + `HTTP_URL` |
| **Now playing** | `GET {NP_BASE_URL}/events` (kept open), `GET {NP_BASE_URL}/cover/<id>` | track text + album cover for the idle screen | `KNOB_WIFI 1` + `KNOB_NOW_PLAYING 1` + `NP_BASE_URL` |

What comes back over Wi-Fi only changes what the screen shows. It never becomes USB or Bluetooth input.

Numbers in this page are from firmware 1.4.0 with now playing on (`knob/knob.ino`, `knob/modes.h`). The release build (both switches 0) is 1.30 MB; the app partition is 6 MB.

## 1. Turning it on

### Build switches (`knob/knob.ino`, top)

| Switch | 0 (default) | 1 |
|---|---|---|
| `KNOB_WIFI` | no Wi-Fi code at all, `secrets.h` not read | Wi-Fi + whatever `secrets.h` asks for (app about +0.65 MB) |
| `KNOB_NOW_PLAYING` | no cover screen, no Korean font | cover screen + font (app about +0.43 MB). The source is your server over Wi-Fi |

| `KNOB_WIFI` | `KNOB_NOW_PLAYING` | `HTTP_URL` | `NP_BASE_URL` | Result |
|---|---|---|---|---|
| 0 | 0 | – | – | release build (no Wi-Fi) |
| 1 | 0 | set | – | HTTP mode |
| 1 | 1 | – | set | now playing only (no HTTP mode in the list) |
| 1 | 1 | set | set | both |
| 1 | any | not set | not set (or `KNOB_NOW_PLAYING 0`) | build stops with `#error` - nothing would use Wi-Fi |

### `knob/secrets.h`

Copy `knob/secrets.example.h` to `knob/secrets.h`. It is git-ignored: **never commit it.**

| Define | Required | Example | Notes |
|---|---|---|---|
| `WIFI_SSID` | yes | `"home"` | 2.4 GHz network (the ESP32-S3 has no 5 GHz radio). Tested: WPA2 personal |
| `WIFI_PASSWORD` | yes | `"…"` | |
| `HTTP_URL` | for HTTP mode | `"http://192.0.2.10:8123/api/webhook/knob-xyz"` | Use an IP address: the knob has no mDNS, `*.local` names may not resolve |
| `HTTP_AUTH_HEADER` / `HTTP_AUTH_VALUE` | no | `"Authorization"` / `"Bearer …"` | Sent with every HTTP mode request. Define both or neither |
| `NP_BASE_URL` | for now playing | `"http://192.0.2.10:8080/np"` | **Must start with `http://`** (checked at build time). No trailing `/` |
| `NP_KEY_HEADER` / `NP_KEY` | no | `"X-Api-Key"` / `"…"` | Sent with every now-playing request. The header name is yours to pick, so an existing server's key header fits as is |

## 2. Wi-Fi behaviour

| When | What the knob does | Serial log |
|---|---|---|
| Boot | station mode, host name `knob`, address by DHCP, keeps reconnecting | `[wifi] status n` / `[wifi] 192.0.2.23 rssi -62` |
| On battery (no PC on USB) and 20 s without a connection | Wi-Fi off, stops searching (`WIFI_GIVEUP_MS`) | `[wifi] give up (battery) -> off` |
| PC on USB again | Wi-Fi on, tries again | `[wifi] PC mounted -> retry` |
| Deep sleep (on battery, 3 min idle) | Wi-Fi off first. The event stream drops; the server sees a closed connection | — |

There is no Wi-Fi icon on screen (the bottom shows the battery). HTTP mode shows the state in its label (below).
Give the knob a fixed IP in your router if your server filters by address.

## 3. HTTP mode

A mode **HTTP** appears at the end of the mode list.

### Request

```
POST <HTTP_URL> HTTP/1.1
Content-Type: application/json
<HTTP_AUTH_HEADER>: <HTTP_AUTH_VALUE>        (only if defined)

{"event":"turn","delta":-3}
```

| Event | Body | Notes |
|---|---|---|
| Turn | `{"event":"turn","delta":n}` | `n` = detents, clockwise `+`, counter-clockwise `-`. Detents turned while a request is in flight are added into the next one; one request carries at most ±50 (`HTTP_DELTA_MAX`) |
| Tap | `{"event":"tap"}` | Sent before a pending turn if both are waiting |

- Timeouts: connect 1.5 s, whole request 2 s (`HTTP_TIMEOUT_MS`).
- **No retry.** A request that fails is dropped (the turn it carried is lost); the next turn sends a new one.
- One request at a time, from its own task, so the knob never waits for the network.

### Reply

- Any `2xx` is success. The body is optional.
- If the body contains `"value": <integer>`, the number is shown next to the mode name (e.g. the light level after the change).
  The knob looks for the text `"value"` and reads the integer after the next `:` - keep it a plain integer, at the top level.

### Screen label

| Label | Meaning |
|---|---|
| `HTTP` | ready (no value received yet) |
| `HTTP  42` | last reply was 2xx with `"value": 42` |
| `HTTP (Wi-Fi off)` | not connected to Wi-Fi |
| `HTTP (no server)` | connection failed or timed out |
| `HTTP (HTTP 404)` | the server answered with a non-2xx status |

Grey = cannot send now, white = will be sent. Serial log: `[http] {"event":"turn","delta":-3} -> 200`.

### Example: Home Assistant

Make an automation with a [webhook trigger](https://www.home-assistant.io/docs/automation/trigger/#webhook-trigger)
(method POST, local only) and set `HTTP_URL` to `http://<HA IP>:8123/api/webhook/<id>`. In the automation,
`trigger.json.event` is `turn` or `tap` and `trigger.json.delta` is the number. A webhook trigger replies with no
`value`, so the label stays `HTTP`. (Not yet tested with Home Assistant itself - the HTTP side was tested with my own server.)

## 4. Now playing source

The knob keeps one event stream open and fetches each new cover once. You run the server; the knob does not know
any music service, and no example server is included.

### 4.1 Event stream

```
GET <NP_BASE_URL>/events HTTP/1.0
Accept: text/event-stream
<NP_KEY_HEADER>: <NP_KEY>                    (only if defined)
```

- The request is **HTTP/1.0**: answer without chunked encoding, then keep the connection open and write lines as they happen.
- Answer `200`. Any other status counts as refused (see reconnect timing).
- **On every new connection, send the current track at once** (also `"title":""` when nothing plays). The knob forgets the
  track when the link drops, so this is how it catches up.
- Send a comment line (`: ping`) at least every 30 s while nothing changes. After **40 s of silence** (`NP_QUIET_MS`)
  the knob closes the stream and connects again.

Lines (end each with `\n`; `\r` is ignored):

| Line | Meaning |
|---|---|
| `: anything` | comment / keep-alive, ignored |
| `data: {"op":"track", …}` | a track update (below) |
| `data: {"op":"<other>", …}` | ignored - room for your own events |
| anything else (`event:`, `id:`, blank) | ignored |

Track event, on one line, UTF-8:

```
data: {"op":"track","title":"Song","artist":"Artist","where":"Kitchen","cover":"a1b2c3"}
```

| Field | Max bytes | Meaning |
|---|---|---|
| `title` | 99 | `""` = nothing playing: the cover screen goes away |
| `artist` | 71 | shown under the title |
| `where` | 15 | shown after the artist (`Artist · Kitchen`), e.g. the room or player. Optional |
| `cover` | 19 | id of the cover image. `""` = no cover (a dark disc is shown). Keep ids to URL-safe ASCII (`[A-Za-z0-9_-]`) |

- Longer text is cut at a UTF-8 character boundary. A whole `data:` line over 700 bytes is cut too - stay well under.
- The knob's JSON reading is minimal: it finds each `"key"` and reads the string after it. Key order is free.
  `\"` and `\\` work, `\n` `\t` `\r` become spaces, **`\uXXXX` escapes are dropped** - send characters as raw UTF-8
  (e.g. Python `json.dumps(..., ensure_ascii=False)`).
- Send an event only when something changed. Same cover id as the one on screen = no new download.
- Text shown: ASCII and the 2,350 common Hangul syllables (NanumGothic subset). Other characters show as blanks.

### 4.2 Cover

```
GET <NP_BASE_URL>/cover/<id> HTTP/1.1
<NP_KEY_HEADER>: <NP_KEY>                    (only if defined)
```

| | |
|---|---|
| Body | exactly **64,800 bytes**: 180 × 180 pixels, RGB565, **little-endian** (low byte first), row by row from the top left |
| Headers | `200` with `Content-Length: 64800` - a body of any other length (or no length) is refused |
| Shape | square. The knob masks it to a circle itself (a server may mask too: same result) |
| Unknown id | `404` |
| Timing | connect 1.5 s, the whole body within 6 s |
| Failure | a placeholder disc is shown; the same id is tried again after 30 s (`COVER_RETRY_MS`) |

The cover is fetched between events while the stream stays open, so serve covers from a second connection
(any normal HTTP server does). Resizing and colour conversion are the server's job. One way in Python (Pillow):

```python
img = img.convert("RGB").resize((180, 180))
out = bytearray()
for r, g, b in img.getdata():
    v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
    out += bytes((v & 0xFF, v >> 8))          # little-endian
assert len(out) == 64800
```

### 4.3 Reconnect timing

| Situation | Next try after | Serial log |
|---|---|---|
| No Wi-Fi | checks every 2 s | — |
| Connection failed (no server, timeout) | 10 s | `[np] events -> -1` (any negative number) |
| Server answered non-200 (wrong key, wrong path) | 60 s | `[np] events -> 401` |
| Stream ended or 40 s of silence | 5 s | `[np] events closed (200)` |

When the stream ends while a track was showing, the knob clears it and waits for the server's first event on the next connection.

### 4.4 A full exchange

```
knob → GET /np/events HTTP/1.0            Accept: text/event-stream   X-Api-Key: …
srv  ← HTTP/1.0 200 OK
       Content-Type: text/event-stream

       : hello
       data: {"op":"track","title":"Song","artist":"Artist","where":"Kitchen","cover":"a1b2c3"}

knob → GET /np/cover/a1b2c3 HTTP/1.1      X-Api-Key: …       (second connection)
srv  ← 200, Content-Length: 64800, <64,800 bytes>

srv  ← : ping                              (every 10-30 s)
srv  ← data: {"op":"track","title":"","artist":"","where":"","cover":""}    (playback stopped)
```

## 5. Security and privacy

- **Secrets are in the binary.** Wi-Fi password, URLs and keys are compiled into the firmware and stored on the knob's
  flash, readable over USB. Never share a binary built with your `secrets.h`. If the knob is lost: change the Wi-Fi
  password and revoke the webhook / key.
- **Plain HTTP.** Now playing accepts only `http://`. HTTP mode does not set a CA certificate, so an `https://` URL
  is not certificate-checked. Keys and tokens travel in clear text on your network: keep both servers on the home
  network, and give the knob a key that can only do what it needs (read-only for now playing).
- **Do not expose your server to the internet for the knob.** The knob never needs an incoming connection, and nothing
  it does needs a cloud service.
- **What the knob sends**: HTTP mode - only `turn` / `tap` and the delta. Now playing - only GET requests, no data
  about you or the PC. The DHCP host name is `knob`.
- **What the network can do to the knob**: change the text, cover and the HTTP mode number on screen. Nothing else.

## 6. Troubleshooting

Open the serial port (115200) with USB connected and send `l` for the log.

| Log | Look at |
|---|---|
| `[wifi] status 1` / `4` / `6` repeating | 1 = SSID not found, 4 = connect failed, 6 = disconnected: check SSID, password, 2.4 GHz |
| `[wifi] give up (battery) -> off` | normal on battery away from the network; plug USB in to retry |
| `[http] … -> -1` (negative) | server not reachable: IP, port, firewall on the server |
| `[http] … -> 4xx` | path or auth header |
| `[np] events -> 404` / `401` / `403` | path in `NP_BASE_URL` / key header name or value |
| `[np] events closed` every ~40 s | the server is not sending `: ping` |
| `[np] track '' / '' @ cover -` right after connect | nothing playing on the server side - expected |
| `[np] cover <id> -> 200, -1 bytes` | no `Content-Length` (chunked reply) |
| `[np] cover <id> -> 200, 129600 bytes` | wrong size: 180×180×2 = 64,800 |
| cover colours wrong (purple / noisy) | byte order: send little-endian |

## 7. Reserved

Vendor HID output report byte0 **4** (track text) and **5** (cover piece) are reserved for a possible PC-agent
source of now playing (no Wi-Fi needed). The knob does not handle them yet.
