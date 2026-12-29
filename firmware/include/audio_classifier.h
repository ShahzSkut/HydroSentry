#pragma once

#include <Arduino.h>

struct AudioClassification {
  bool valid;
  float abnormalScore;
  float rms;
  int32_t peak;
  const char* source;
};

bool audioClassifierBegin();
AudioClassification audioClassifierRun();
void audioClassifierSetDebugDiagnostics(bool enabled);
