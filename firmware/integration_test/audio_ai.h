#pragma once
#include <Arduino.h>

constexpr size_t AUDIO_AI_MAX_LABELS = 8;

struct AudioAiResult {
  bool ok;              // false if recording or the model failed
  float debrisScore;    // model confidence for "debris", 0..1
  float rainScore;      // model confidence for "rain", 0..1
  float scores[AUDIO_AI_MAX_LABELS];
  int32_t peak;         // loudest sample in the window; near 0 means the mic is silent
  int32_t rms;          // average loudness of the window
  uint32_t dspMs;
  uint32_t classifyMs;
};

// Starts the INMP441 and a background task that classifies 1 s audio windows.
bool audioAiBegin();
// Returns true once per finished window, with the newest result.
bool audioAiTakeResult(AudioAiResult& out);
// A window counts as "heard" when its debris or rain score reaches this.
constexpr float AUDIO_AI_HEARD_SCORE = 0.70f;
// Rain only counts as heard when at least AUDIO_AI_RAIN_MIN_WINDOWS of the last
// AUDIO_AI_RAIN_WINDOWS windows (~1 s each) score rain. On the bench, played
// rain scored in nearly every window and a quiet room in about 1 of 27.
constexpr uint8_t AUDIO_AI_RAIN_WINDOWS = 5;
constexpr uint8_t AUDIO_AI_RAIN_MIN_WINDOWS = 3;
// millis() of the last window that heard debris / rain; 0 = not yet. Every
// window is checked here, including ones audioAiTakeResult() never returned.
void audioAiLastHeard(uint32_t& debrisMs, uint32_t& rainMs);
// Forgets any debris / rain heard so far (used when demo mode is switched off).
void audioAiClearHeard();
size_t audioAiLabelCount();
const char* audioAiLabel(size_t index);
