#pragma once
#include <Arduino.h>
#include <ESP_I2S.h>
#include <USBAudioCard.h>
#include <atomic>

// Experimental JC3636K718 USB playback only. No microphone interface.
// GPIO46 enables the board's audio output stage; it is NOT jack detection.
static constexpr int AUDIO_BCLK = 3;
static constexpr int AUDIO_LRCLK = 45;
static constexpr int AUDIO_DOUT = 42;
static constexpr int AUDIO_ENABLE = 46;
static constexpr uint32_t AUDIO_RATE = 48000;
static USBAudioCard audio_card(AUDIO_RATE, UAC_BPS_16, UAC_SPK_STEREO, UAC_MIC_NONE);
static I2SClass audio_i2s;
static std::atomic<uint32_t> audio_last_pcm{0};
static std::atomic<uint32_t> audio_last_audible{0};
static std::atomic<bool> audio_ready{false};
static bool audio_enabled = false;

static void audio_pcm(void *data, uint16_t len) {
  if (!audio_ready || len == 0 || (len % 4) != 0) return;
  // Host volume and mute only; unity gain (0 dB) with no fixed attenuation.
  audio_card.applyVolume(data, len);
  const auto *pcm = static_cast<const uint8_t *>(data);
  // Silent USB packets (including software mute) are not display activity.
  bool audible = false;
  for (uint16_t i = 0; i < len && !audible; ++i) audible = pcm[i] != 0;
  if (audio_i2s.write(pcm, len) == len) {
    const uint32_t now = millis() | 1U;
    audio_last_pcm.store(now, std::memory_order_relaxed);
    if (audible) audio_last_audible.store(now, std::memory_order_relaxed);
  }
}
static bool audio_start() {
  pinMode(AUDIO_ENABLE, OUTPUT);
  digitalWrite(AUDIO_ENABLE, LOW);
  audio_i2s.setPins(AUDIO_BCLK, AUDIO_LRCLK, AUDIO_DOUT);
  audio_i2s.setTimeout(30);
  if (!audio_i2s.begin(I2S_MODE_STD, AUDIO_RATE, I2S_DATA_BIT_WIDTH_16BIT,
                       I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) return false;
  audio_card.onData(audio_pcm);
  audio_ready = true;
  if (!audio_card.begin()) {
    audio_ready = false;
    audio_i2s.end();
    return false;
  }
  return true;
}
static bool audio_activity_recent(bool usb_active) {
  const uint32_t last = audio_last_audible.load(std::memory_order_relaxed);
  return audio_ready && usb_active && last != 0 &&
      static_cast<uint32_t>((millis() | 1U) - last) < 250U;
}

static void audio_poll(bool usb_active) {
  const uint32_t last = audio_last_pcm.load(std::memory_order_relaxed);
  const bool enable = audio_ready && usb_active && last != 0 &&
    static_cast<uint32_t>((millis() | 1U) - last) < 150;
  if (enable != audio_enabled) {
    digitalWrite(AUDIO_ENABLE, enable ? HIGH : LOW);
    audio_enabled = enable;
  }
}
