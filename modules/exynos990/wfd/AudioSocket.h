// HyOS990 Wi-Fi Display audio: the local socket between the "wfd" audio HAL module and the session
// service. By At30c, GPL-3.0-or-later.
#pragma once

// Abstract datagram socket (no file, so no path to label); each datagram is interleaved stereo
// 16-bit PCM at 48 kHz in host byte order.
#define HYOS_WFD_AUDIO_SOCKET "hyos_wfd_audio"
#define HYOS_WFD_AUDIO_RATE 48000
#define HYOS_WFD_AUDIO_CHANNELS 2
