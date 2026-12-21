// JARVIS • ESP32 voice assistant (Gemini Live).
// Fill in Settings.h first. Full build guide: README.md in the project folder.
#include "App.h"
SET_LOOP_TASK_STACK_SIZE(16384);
void setup() {
  startJarvis();
}
void loop() {
  runJarvis();
}
