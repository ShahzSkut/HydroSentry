#pragma once
#include <Arduino.h>

constexpr size_t AUDIO_AI_MAX_LABELS = 8;

struct AudioAiResult {
  bool ok;              // false if recording or the model failed
  float abnormalScore;  // model confidence for "abnormal_water", 0..1
  float scores[AUDIO_AI_MAX_LABELS];
  int32_t peak;         // loudest sample in the window; near 0 means the mic is silent
  uint32_t dspMs;
  uint32_t classifyMs;
};

// Starts the INMP441 and a background task that classifies 1 s audio windows.
bool audioAiBegin();
// Returns true once per finished window, with the newest result.
bool audioAiTakeResult(AudioAiResult& out);
size_t audioAiLabelCount();
const char* audioAiLabel(size_t index);
