#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <Adafruit_SSD1306.h>
#include <ESP_I2S.h>
#include <Preferences.h>
#include <esp_log.h>
#include <esp_crt_bundle.h>
#include <mbedtls/base64.h>
#include "Settings.h"
// Two independent I2S peripherals. The microphone uses 32-bit stereo frames
// (left slot only), and the amplifier gets duplicated 16-bit samples.

#if WAKE_MODE == 0
#include "Templates.h"
static Templates::Detector wake;
static bool trained = false;
static int training = -1;
static Templates::Take take;
static int retries = 0;
#endif
static_assert(WAKE_MODE >= 0 && WAKE_MODE <= 2 && QUESTION_SECONDS >= 2 && QUESTION_SECONDS <= 12,
              "Check settings");
static_assert(VOLUME_PERCENT > 0 && VOLUME_PERCENT <= 100 && MIC_SHIFT >= 9 && MIC_SHIFT <= 20,
              "Check audio settings");
static I2SClass mic(I2S_NUM_0), amp(I2S_NUM_1);
static Adafruit_SSD1306 panel(128, 64, &Wire, -1);
static bool displayOK = false, hardware = false, meter = false;
static int16_t frame[256];
static int32_t rx[512];
static int16_t tx[1024];
static uint32_t lastLog = 0;
static bool asleep = false;
static float dc = 0;
static bool cloudConfigured() {
  return J_WIFI_NAME[0] && J_GEMINI_KEY[0];
}
static void blinkLed(int pin = LED_PIN, int times = 2, int intervalMs = 120) {
  for (int i = 0; i < times; i++) {
    digitalWrite(pin, HIGH);
    delay(intervalMs);
    digitalWrite(pin, LOW);
    delay(intervalMs);
  }
}
static void setLed18(bool state) {
  digitalWrite(LED_PIN_18, state ? HIGH : LOW);
}
#include "Display.h"
static bool capture(int16_t *out, size_t count) {
  while (count) {
    size_t n = count > 256 ? 256 : count;
    size_t need = n * 8;
    if (mic.readBytes((char *)rx, need) != need) return false;
    for (size_t i = 0; i < n; i++) {
      int32_t x = rx[i * 2] >> MIC_SHIFT;
      dc += (x - dc) / 128.0f;
      *out++ = int16_t(constrain(x - dc, -32768.f, 32767.f));
    }
    count -= n;
  }
  return true;
}
static float rms(const int16_t *p, size_t n) {
  float s = 0;
  for (size_t i = 0; i < n; i++) s += float(p[i]) * p[i];
  return sqrtf(s / n);
}
static void drainMic() {
  for (int i = 0; i < 8; i++)
    if (!capture(frame, 256)) break;
}
static bool play(const int16_t *p, size_t n, uint32_t rate) {
  if (amp.txSampleRate() != rate &&
      !amp.configureTX(rate, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO))
    return false;
  while (n) {
    size_t a = n > 512 ? 512 : n;
    Screen::level(rms(p, a));
    for (size_t i = 0; i < a; i++)
      tx[2 * i] = tx[2 * i + 1] = int32_t(p[i]) * VOLUME_PERCENT / 100;
    if (amp.write((uint8_t *)tx, a * 4) != a * 4) return false;
    n -= a;
    p += a;
  }
  return true;
}
static void chime() {
  int16_t part[160];
  // Gentle two-note confirmation with tapered edges.
  for (int f : {660, 990}) {
    for (int k = 0; k < 6; k++) {
      for (int i = 0; i < 160; i++) {
        int t = k * 160 + i;
        part[i] = int16_t(8500 * sinf(6.2831853f * f * t / 16000) * sinf(3.14159265f * t / 960));
      }
      play(part, 160, 16000);
    }
  }
  delay(114);
}
static void echoTest() {
  constexpr int n = 24000;
  auto *clip = (int16_t *)malloc(n * 2);
  if (!clip) {
    show("LOW MEMORY");
    delay(1200);
    return;
  }
  drainMic();
  show("SPEAK 1.5s", true);
  bool ok = true;
  for (int i = 0; i < n; i += 480) {
    if (!capture(clip + i, 480)) {
      ok = false;
      break;
    }
    Screen::level(rms(clip + i, 480));
  }
  if (ok) {
    Serial.printf("Mic RMS %.1f\n", rms(clip, n));
    show("PLAYBACK");
    ok = play(clip, n, 16000);
    delay(160);
  }
  if (!ok) {
    show("AUDIO ERROR");
    delay(1400);
  }
  free(clip);
}
#include "GeminiLive.h"
#if WAKE_MODE == 0
static bool measureRoom() {
  show("QUIET 1 SEC");
  drainMic();
  float levels[64];
  for (float &v : levels) {
    if (!capture(frame, 256)) {
      show("MIC READ ERROR");
      return false;
    }
    v = rms(frame, 256);
  }
  wake.calibrate(levels);
  Serial.printf("Room RMS %.1f | wake gate %.1f\n", wake.floor, wake.trigger());
  return true;
}
#endif
// Discard stale microphone samples after playback before arming the wake detector.
static void idle() {
  digitalWrite(LED_PIN, LOW);
  setLed18(false);
  drainMic();
#if WAKE_MODE == 0
  wake.reset();
  if (training >= 0) {
    show(training == 0   ? "1/3 SAY JARVIS"
         : training == 1 ? "2/3 SAY JARVIS"
                         : "3/3 SAY JARVIS",
         true);
    take.clear();
    return;
  }
  show(Cloud::paused ? "PAUSED / BOOT" : (trained ? "SAY JARVIS" : "BOOT / t TO TRAIN"));
#elif WAKE_MODE == 1
  if (!JarvisWake::begin())
    show("CHECK MODEL LABEL");
  else
    show(Cloud::paused ? "PAUSED / BOOT" : "SAY JARVIS");
#else
  show("PRESS BOOT");
#endif
}
// A local match or a manual request starts a question. Keep tests available offline.
static void ask(bool manual = false) {
  if (!Cloud::allowed(manual)) {
    if (manual) idle();
    return;
  }
  if (!cloudConfigured()) {
    show("LOCAL TEST");
    chime();
    echoTest();
    idle();
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.reconnect();
    blinkLed(LED_PIN, 2, 100);
    show("CHECK WI-FI");
    delay(1300);
    idle();
    return;
  }
  if (time(nullptr) < 1700000000) {
    show("WAIT FOR CLOCK");
    delay(1800);
    idle();
    return;
  }
  setLed18(true);
  bool ok = Cloud::question();
  setLed18(false);
  if (!ok) delay(2300);
  idle();
}
static void startJarvis() {
  Serial.begin(115200);
  delay(400);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_PIN, OUTPUT);
  pinMode(LED_PIN_18, OUTPUT);
  setLed18(false);
  blinkLed(LED_PIN, 2, 120);
  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.beginTransmission(OLED_ADDRESS);
  if (Wire.endTransmission() == 0)
    displayOK = panel.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS, false, false);
  if (!displayOK) Serial.println("OLED unavailable. Continuing without display.");
  // Never print a URL or credential. Keep transport diagnostics numeric.
  esp_log_level_set("TRANSPORT_WS", ESP_LOG_NONE);
  if (displayOK) {
  panel.ssd1306_command(SSD1306_SETCONTRAST);
  panel.ssd1306_command(0x8F);
}
  Screen::begin();
  show("JARVIS V4");
  delay(860);
  mic.setPins(MIC_CLK, MIC_WS, -1, MIC_DATA);
  amp.setPins(AMP_CLK, AMP_WS, AMP_DATA, -1);
  mic.setTimeout(600);
  hardware = mic.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO) &&
             amp.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  if (!hardware) {
    show("I2S SETUP ERROR");
    return;
  }
#if WAKE_MODE == 0
  Templates::init();
  Preferences pref;
  if (pref.begin("jarvis", true)) {
    trained = pref.getBytesLength("v1") == sizeof wake.bank &&
              pref.getBytes("v1", &wake.bank, sizeof wake.bank) == sizeof wake.bank;
    pref.end();
  }
#endif
  if (cloudConfigured()) {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(J_WIFI_NAME, J_WIFI_PASS);
    show("JOINING WI-FI");
    for (int i = 0; i < 48 && WiFi.status() != WL_CONNECTED; i++) delay(250);
    WiFi.setSleep(false);
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    if (WiFi.status() != WL_CONNECTED)
      Serial.println("Wi-Fi offline. Check credentials, then reset.");
  } else
    Serial.println("Local only. BOOT/g performs a mic loopback.");
  Serial.println(
      "g talk | p sleep | d eye demo | s tone | m mic meter | e echo | t train | x erase | i "
      "info | c close session");
#if WAKE_MODE == 0
  if (trained) measureRoom();
#endif
  idle();
}
static void runJarvis() {
  if (!hardware) {
    delay(1000);
    return;
  }
  int cmd = Serial.read();
  Cloud::idlePoll();
  if (cmd == 'i') {
    Serial.printf(
        "Gemini key configured=%d WiFi=%d clock=%d session=%d free=%u largest=%u last=%s\n",
        cloudConfigured(), WiFi.status() == WL_CONNECTED, time(nullptr) > 1700000000,
        Cloud::connected, ESP.getFreeHeap(), ESP.getMaxAllocHeap(), Cloud::lastError);
  }
  if (cmd == 'c') {
    Cloud::closeSession();
    Serial.println("Session closed.");
  }
  bool button = !digitalRead(BUTTON_PIN);
  bool hold = false;
  if (button) {
    uint32_t start = millis();
    while (!digitalRead(BUTTON_PIN)) {
      delay(12);
    }
    hold = millis() - start >= 850;
  }
  if (cmd == 'p' || hold || (asleep && button)) {
    asleep = !asleep;
    meter = false;
    Cloud::closeSession();
#if WAKE_MODE == 0
    training = -1;
#endif
    if (asleep) {
      setLed18(false);
      statusFace("PAUSED", Face::Sleep);
    } else {
      blinkLed(LED_PIN, 2, 100);
      statusFace("HELLO", Face::Smile);
      delay(550);
      idle();
    }
    return;
  }
  if (asleep) {
    delay(24);
    return;
  }
  if (cmd == 'd') {
#if WAKE_MODE == 0
    training = -1;
#endif
    Cloud::closeSession();
    demo();
    idle();
    return;
  }
  if (cmd == 'm') meter = !meter;
  if (cmd == 'e' || cmd == 't' || cmd == 'x') Cloud::closeSession();
  if (cmd == 's') {
    chime();
    idle();
    return;
  }
  if (cmd == 'e') {
    echoTest();
    idle();
    return;
  }
#if WAKE_MODE == 0
  if (cmd == 'x' || cmd == 't') {
    if (cmd == 'x') {
      Preferences p;
      if (p.begin("jarvis", false)) {
        p.remove("v1");
        p.end();
      }
      memset(&wake.bank, 0, sizeof wake.bank);
    }
    training = -1;
    retries = 0;
    if (cmd == 'x')
      trained = false;
    else {
      meter = false;
      if (measureRoom()) training = 0;
    }
    idle();
    return;
  }
#endif
  if (cmd == 'g' || button) {
#if WAKE_MODE == 0
    if (training >= 0) {
      training = -1;
      idle();
      return;
    }
#endif
    ask(true);
    return;
  }
  if (!capture(frame, 256)) {
    show("MIC READ ERROR");
    delay(1000);
    return;
  }
  float level = rms(frame, 256);
  if (meter && millis() - lastLog > 250) {
    Serial.printf("RMS %.1f\n", level);
    lastLog = millis();
  }
#if WAKE_MODE == 0
  if ((!trained || Cloud::paused) && training < 0) return;
  if (training >= 0) {
    Screen::level(level);
    if (!take.add(frame, level)) return;
    bool accepted = take.finish(wake);
    Serial.printf("Take %d | room %.0f | peak %.0f | %s\n", training + 1, wake.floor, wake.peak,
                  accepted ? "accepted" : "retry, speak closer after the green light");
    if (!accepted) {
      show(wake.peak < 4 ? "NO MIC SIGNAL" : "RETRY CLOSER");
      delay(1400);
      if (++retries >= 3) {
        training = -1;
        show("SEND t TO RETRY");
        delay(1500);
      }
      idle();
      return;
    }
    retries = 0;
    show("GOT IT");
    delay(800);
    // Only save after all three examples are complete. A cancelled training
    // session must not replace the user's previous templates.
    static Templates::Bank pending;
    pending.clips[training++] = wake.cur;
    if (training == 3) {
      wake.bank = pending;
      Preferences p;
      bool saved = false;
      if (p.begin("jarvis", false)) {
        saved = p.putBytes("v1", &wake.bank, sizeof wake.bank) == sizeof wake.bank;
        p.end();
      }
      trained = true;
      training = -1;
      show(saved ? "TRAINED" : "RAM ONLY");
      delay(800);
    }
    idle();
    return;
  }
  if (!wake.feed(frame, level)) return;
  float score = wake.score();
  wake.reset();
  Serial.printf("Wake distance %.3f, limit %.3f\n", score, MATCH_LIMIT);
  if (score <= MATCH_LIMIT) ask();
#elif WAKE_MODE == 1
  if (Cloud::paused) return;
  auto status = JarvisWake::feed(frame, 256);
  if (status == JarvisWake::Detected) ask();
  if (status == JarvisWake::Error) {
    show("MODEL ERROR");
    delay(1200);
    idle();
  }
#endif
}
