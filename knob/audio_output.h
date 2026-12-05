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
static constexpr int32_t AUDIO_GAIN_Q15 = 23198; // -3 dB ceiling (0.70795 amplitude)
static USBAudioCard audio_card(AUDIO_RATE, UAC_BPS_16, UAC_SPK_STEREO, UAC_MIC_NONE);
static I2SClass audio_i2s;
static std::atomic<uint32_t> audio_last_pcm{0};
static std::atomic<bool> audio_ready{false};
static bool audio_enabled = false;

static void audio_pcm(void *data, uint16_t len) {
  if (!audio_ready || len == 0 || (len % 4) != 0) return;
  // Host volume and mute, plus a fixed output amplitude ceiling.
  audio_card.applyVolume(data, len);
  auto *samples = static_cast<int16_t *>(data);
  for (size_t i = 0; i < len / sizeof(int16_t); ++i) {
    samples[i] = static_cast<int16_t>((static_cast<int32_t>(samples[i]) * AUDIO_GAIN_Q15) / 32768);
  }
  if (audio_i2s.write(static_cast<const uint8_t *>(data), len) == len) {
    audio_last_pcm.store(millis() | 1U, std::memory_order_relaxed);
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
static void audio_poll(bool usb_active) {
  const uint32_t last = audio_last_pcm.load(std::memory_order_relaxed);
  const bool enable = audio_ready && usb_active && last != 0 &&
    static_cast<uint32_t>((millis() | 1U) - last) < 150;
  if (enable != audio_enabled) {
    digitalWrite(AUDIO_ENABLE, enable ? HIGH : LOW);
    audio_enabled = enable;
  }
}
