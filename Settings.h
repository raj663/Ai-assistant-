#pragma once
// These values are compiled into the device. Keep this file and your flashed
// board private. Leave all three blank for the offline bench tests.
#define J_WIFI_NAME "Hello"   // your 2.4 GHz Wi-Fi name
#define J_WIFI_PASS "123456789"   // your Wi-Fi password
#define J_GEMINI_KEY "AQ.Ab8RN6KPAuFVdU_A_0yfcsf1D4BU_mS20auuRLUxcZag86nr4w"  // from https://aistudio.google.com/apikey

// Live session stays open briefly after an answer for follow-up context.
// Say Jarvis again to speak. Set to zero for a fresh session on every question.
constexpr unsigned FOLLOW_UP_SECONDS = 35;
constexpr int END_PAUSE_MS = 720;
constexpr int FACE_FPS = 12;
static_assert(FOLLOW_UP_SECONDS <= 75 && END_PAUSE_MS >= 400 && END_PAUSE_MS <= 1800 &&
                  FACE_FPS >= 10 && FACE_FPS <= 24,
              "Check timing settings");

// GPIO numbers, not positions on the headers.
#define I2S_BCLK        14   // MAX98357A BCLK
#define I2S_LRC         33   // MAX98357A LRC
#define I2S_SPEAKER_DIN 27   // MAX98357A DIN
#define I2S_MIC_SCK     26   // INMP441 SCK
#define I2S_MIC_WS      25   // INMP441 WS
#define I2S_MIC_SD      32   // INMP441 SD

constexpr int MIC_CLK = I2S_MIC_SCK, MIC_WS = I2S_MIC_WS, MIC_DATA = I2S_MIC_SD;
constexpr int AMP_CLK = I2S_BCLK, AMP_WS = I2S_LRC, AMP_DATA = I2S_SPEAKER_DIN;
constexpr int OLED_SDA = 4, OLED_SCL = 15, LED_PIN = 2, LED_PIN_18 = 18, BUTTON_PIN = 0;
constexpr int OLED_ADDRESS = 0x3C;    // 128x64 SSD1306
constexpr int VOLUME_PERCENT = 50;    // Start low
constexpr int MIC_SHIFT = 13;         // 12 louder, 14 quieter
constexpr float MATCH_LIMIT = 0.48f;  // Template mode: lower is stricter
constexpr int QUESTION_SECONDS = 7;   // Upper limit, a natural pause ends the question
#define J_MODEL "gemini-3.8-live"
#define J_VOICE "Charon"
// 0 = three local examples + BOOT. 1 = your exported Edge Impulse model + BOOT.
// 2 = BOOT/serial only. Training via 't' is only available in mode 0.
#define WAKE_MODE 0
#if WAKE_MODE == 1
#include <Jarvis_inferencing.h>  // replace with the installed model's header
#include "JarvisWake.h"
static_assert(EI_CLASSIFIER_FREQUENCY == 16000, "Export a 16 kHz microphone model.");
#endif
