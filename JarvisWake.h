#pragma once
// Include the Edge Impulse project's *_inferencing.h BEFORE this file.
// Use an audio classification model with a lowercase "jarvis" label.
// This helper does not supply a model, configure a microphone, or record audio.
//
// In setup(), call JarvisWake::begin() and check the return value.
// While idle, pass consecutive signed mono PCM samples to JarvisWake::feed()
// at EI_CLASSIFIER_FREQUENCY Hz. Counts are samples, not bytes. Use one task.
// On Detected, stop feeding the detector, signal the user, and record a fresh
// question. When playback has finished, discard stale mic data and call
// JarvisWake::begin() again. Avoid feeding the speaker's own audio.
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#ifndef EI_CLASSIFIER_SLICE_SIZE
#error "Include your Edge Impulse audio project's inferencing header first."
#endif

namespace JarvisWake {
enum Status { Listening, Detected, Error };
static constexpr float threshold = 0.85f;  // Starting point. Tune using real audio.
static int16_t pcm[EI_CLASSIFIER_SLICE_SIZE];
static size_t used = 0;
static int labelIndex = -1;
static bool armed = false;
static float score = 0.0f;
static ei_impulse_result_t result = {};

static int readPcm(size_t offset, size_t length, float *out) {
  if (offset > EI_CLASSIFIER_SLICE_SIZE || length > EI_CLASSIFIER_SLICE_SIZE - offset) return -1;
  for (size_t i = 0; i < length; ++i) out[i] = (float)pcm[offset + i];
  return 0;
}

static bool begin() {
  used = 0;
  score = 0.0f;
  armed = false;
  labelIndex = -1;
  for (int i = 0; i < EI_CLASSIFIER_LABEL_COUNT; ++i) {
    if (strcmp(ei_classifier_inferencing_categories[i], "jarvis") == 0) labelIndex = i;
  }
  if (labelIndex < 0) return false;
  run_classifier_init();
  armed = true;
  return true;
}

static Status feed(const int16_t *samples, size_t count) {
  if (!armed || (!samples && count)) return Error;
  while (count) {
    const size_t room = EI_CLASSIFIER_SLICE_SIZE - used;
    const size_t n = count < room ? count : room;
    memcpy(pcm + used, samples, n * sizeof(int16_t));
    samples += n;
    count -= n;
    used += n;
    if (used != EI_CLASSIFIER_SLICE_SIZE) continue;
    used = 0;
    signal_t signal = {};
    signal.total_length = EI_CLASSIFIER_SLICE_SIZE;
    signal.get_data = readPcm;
    if (run_classifier_continuous(&signal, &result, false) != EI_IMPULSE_OK) {
      armed = false;
      return Error;
    }
    score = result.classification[labelIndex].value;
    if (score >= threshold) {
      armed = false;  // Intentional: discard any remaining samples.
      return Detected;
    }
  }
  return Listening;
}
}  // namespace JarvisWake
