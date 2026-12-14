// HyOS990 Wi-Fi Display audio: receives the PCM of the "wfd" audio HAL module. By At30c,
// GPL-3.0-or-later.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace hyos::wfd {

// Starts the receiver once per process; sink gets interleaved stereo 16-bit 48 kHz PCM and the
// CLOCK_MONOTONIC arrival time in microseconds.
using AudioSink = std::function<void(const int16_t* pcm, size_t frames, int64_t timeUs)>;
void startAudioInput(AudioSink sink);

}  // namespace hyos::wfd
