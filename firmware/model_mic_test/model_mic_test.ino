#include <Arduino.h>
#include <string.h>
#include "audio_ai.h"

// Step 1 bench test: INMP441 + Edge Impulse model only, no sensor or siren.
// Prints every ~1 s window; windows where debris reaches DEBRIS_HEARD_SCORE are
// marked, so you can throw rocks in water and watch what the model hears.

constexpr float DEBRIS_HEARD_SCORE = 0.70f;  // same as AUDIO_AI_HEARD_SCORE in integration_test

int debrisIndex = -1;
uint32_t windowCount = 0;
uint32_t debrisCount = 0;

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("HydroSentry model + mic test");
  if (!audioAiBegin()) {
    Serial.println("AUDIO_AI_INIT_FAILED");
  }
  for (size_t i = 0; i < audioAiLabelCount(); ++i) {
    if (strcmp(audioAiLabel(i), "debris") == 0) debrisIndex = (int)i;
  }
  if (debrisIndex < 0) Serial.println("NOTE: this model has no debris label");
}

void loop() {
  AudioAiResult r;
  if (audioAiTakeResult(r)) {
    if (!r.ok) {
      Serial.println("AUDIO_AI_ERROR (no audio from mic or model failed)");
    } else {
      ++windowCount;
      size_t top = 0;
      Serial.printf("peak=%ld | dsp=%lums nn=%lums |", (long)r.peak,
                    (unsigned long)r.dspMs, (unsigned long)r.classifyMs);
      for (size_t i = 0; i < audioAiLabelCount(); ++i) {
        Serial.printf(" %s=%.2f", audioAiLabel(i), r.scores[i]);
        if (r.scores[i] > r.scores[top]) top = i;
      }
      Serial.printf(" | top=%s", audioAiLabel(top));
      if (debrisIndex >= 0 && r.scores[debrisIndex] >= DEBRIS_HEARD_SCORE) {
        ++debrisCount;
        Serial.printf("  <<< DEBRIS HEARD (%lu of %lu windows)", (unsigned long)debrisCount,
                      (unsigned long)windowCount);
      }
      Serial.println();
    }
  }
  delay(10);
}
