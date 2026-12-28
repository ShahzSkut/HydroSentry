#include <Arduino.h>
#include "audio_ai.h"

// Step 1 bench test: INMP441 + Edge Impulse model only, no sensor or siren.

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("HydroSentry model + mic test");
  if (!audioAiBegin()) {
    Serial.println("AUDIO_AI_INIT_FAILED");
  }
}

void loop() {
  AudioAiResult r;
  if (audioAiTakeResult(r)) {
    if (!r.ok) {
      Serial.println("AUDIO_AI_ERROR (no audio from mic or model failed)");
    } else {
      Serial.printf("peak=%ld | dsp=%lums nn=%lums |", (long)r.peak,
                    (unsigned long)r.dspMs, (unsigned long)r.classifyMs);
      for (size_t i = 0; i < audioAiLabelCount(); ++i) {
        Serial.printf(" %s=%.2f", audioAiLabel(i), r.scores[i]);
      }
      Serial.println();
    }
  }
  delay(10);
}
