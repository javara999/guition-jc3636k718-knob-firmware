// Copy to secrets.h (git-ignored - never commit it) and set KNOB_WIFI 1 in knob.ino.
// Set HTTP_URL, NP_BASE_URL or both - leave out what you do not use.
#pragma once
#define WIFI_SSID      "your-ssid"
#define WIFI_PASSWORD  "your-password"
// POST target. Body: {"event":"turn","delta":-3} or {"event":"tap"}. Optional reply {"value": 42} is shown on screen.
// Example: Home Assistant webhook trigger -> "http://homeassistant.local:8123/api/webhook/knob-xyz"
#define HTTP_URL       "http://192.0.2.10:8080/knob"     // HTTP mode (leave out = no HTTP mode)
// Optional auth header, e.g. a bearer token
// #define HTTP_AUTH_HEADER "Authorization"
// #define HTTP_AUTH_VALUE  "Bearer your-token"

// Now playing (also needs KNOB_NOW_PLAYING 1): your server, docs/wifi.md. http:// only
// #define NP_BASE_URL    "http://192.0.2.10:8080/np"      // knob GETs {NP_BASE_URL}/events and {NP_BASE_URL}/cover/<id>
// #define NP_KEY_HEADER  "X-Api-Key"                       // optional: header sent with every request
// #define NP_KEY         "your-key"
