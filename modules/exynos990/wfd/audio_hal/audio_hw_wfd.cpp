// HyOS990 Wi-Fi Display audio: legacy audio HAL module "wfd" whose only output is the
// AUDIO_DEVICE_OUT_PROXY device that HyperOS's wfdservice64 connects while a cast plays. The PCM
// written to it goes to the HyOS990 Wi-Fi Display session service over a local datagram socket and
// is consumed at real-time pace even when nobody listens. By At30c, GPL-3.0-or-later. Written from
// the hardware/libhardware audio HAL interface (Apache-2.0).
#define LOG_TAG "hyos_wfd_audio"

#include <errno.h>
#include <hardware/audio.h>
#include <hardware/hardware.h>
#include <log/log.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "AudioSocket.h"

namespace {

constexpr uint32_t kRate = HYOS_WFD_AUDIO_RATE;
constexpr size_t kFrameBytes = HYOS_WFD_AUDIO_CHANNELS * sizeof(int16_t);
constexpr size_t kPeriodFrames = 480;  // 10 ms

struct WfdOut {
    audio_stream_out stream;
    int sock = -1;
    bool running = false;
    int64_t startNs = 0;
    uint64_t frames = 0;      // since the last standby, for pacing
    uint64_t written = 0;     // since open, for the positions
    int64_t lastConnectNs = 0;
};

int64_t nowNs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

void connectSocket(WfdOut* out) {
    int64_t now = nowNs();
    if (out->sock >= 0 || now - out->lastConnectNs < 1000000000LL) return;
    out->lastConnectNs = now;
    int s = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s < 0) return;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    strcpy(addr.sun_path + 1, HYOS_WFD_AUDIO_SOCKET);  // abstract name
    socklen_t len = offsetof(sockaddr_un, sun_path) + 1 + strlen(HYOS_WFD_AUDIO_SOCKET);
    if (connect(s, reinterpret_cast<sockaddr*>(&addr), len) < 0) {
        close(s);
        return;
    }
    out->sock = s;
    ALOGI("connected to the session service");
}

WfdOut* self(const audio_stream* s) {
    return reinterpret_cast<WfdOut*>(const_cast<audio_stream*>(s));
}

uint32_t outGetSampleRate(const audio_stream*) { return kRate; }
int outSetSampleRate(audio_stream*, uint32_t) { return -ENOSYS; }
size_t outGetBufferSize(const audio_stream*) { return kPeriodFrames * kFrameBytes; }
audio_channel_mask_t outGetChannels(const audio_stream*) { return AUDIO_CHANNEL_OUT_STEREO; }
audio_format_t outGetFormat(const audio_stream*) { return AUDIO_FORMAT_PCM_16_BIT; }
int outSetFormat(audio_stream*, audio_format_t) { return -ENOSYS; }
int outStandby(audio_stream* s) {
    self(s)->running = false;
    return 0;
}
int outDump(const audio_stream*, int) { return 0; }
int outSetParameters(audio_stream*, const char*) { return 0; }
char* outGetParameters(const audio_stream*, const char*) { return strdup(""); }
int outAddEffect(const audio_stream*, effect_handle_t) { return 0; }
int outRemoveEffect(const audio_stream*, effect_handle_t) { return 0; }
uint32_t outGetLatency(const audio_stream_out*) { return 20; }
int outSetVolume(audio_stream_out*, float, float) { return -ENOSYS; }

ssize_t outWrite(audio_stream_out* stream, const void* buffer, size_t bytes) {
    WfdOut* out = self(&stream->common);
    if (!out->running) {
        out->running = true;
        out->startNs = nowNs();
        out->frames = 0;
    }
    connectSocket(out);
    if (out->sock >= 0 && send(out->sock, buffer, bytes, MSG_DONTWAIT) < 0 &&
        errno != EAGAIN && errno != ENOBUFS) {
        close(out->sock);  // the service went away: reconnect later
        out->sock = -1;
    }
    // Real-time pace: AudioFlinger expects a sink that blocks like hardware does.
    size_t frames = bytes / kFrameBytes;
    out->frames += frames;
    out->written += frames;
    int64_t due = out->startNs + static_cast<int64_t>(out->frames * 1000000000ULL / kRate);
    int64_t now = nowNs();
    if (due > now) {
        timespec ts{static_cast<time_t>(due / 1000000000LL), static_cast<long>(due % 1000000000LL)};
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr);
    } else if (now - due > 100000000LL) {
        out->startNs = now;  // fell behind (paused writer): restart the clock
        out->frames = 0;
    }
    return bytes;
}

int outGetRenderPosition(const audio_stream_out* s, uint32_t* dspFrames) {
    *dspFrames = static_cast<uint32_t>(self(&s->common)->written);
    return 0;
}
int outGetPresentationPosition(const audio_stream_out* s, uint64_t* frames, timespec* ts) {
    *frames = self(&s->common)->written;
    clock_gettime(CLOCK_MONOTONIC, ts);
    return 0;
}
int outGetNextWriteTimestamp(const audio_stream_out*, int64_t*) { return -ENOSYS; }

int devInitCheck(const audio_hw_device*) { return 0; }
int devSetVoiceVolume(audio_hw_device*, float) { return -ENOSYS; }
int devSetMasterVolume(audio_hw_device*, float) { return -ENOSYS; }
int devSetMode(audio_hw_device*, audio_mode_t) { return 0; }
int devSetMicMute(audio_hw_device*, bool) { return -ENOSYS; }
int devGetMicMute(const audio_hw_device*, bool* state) {
    *state = false;
    return 0;
}
int devSetParameters(audio_hw_device*, const char*) { return 0; }
char* devGetParameters(const audio_hw_device*, const char*) { return strdup(""); }
size_t devGetInputBufferSize(const audio_hw_device*, const audio_config*) { return 0; }
int devDump(const audio_hw_device*, int) { return 0; }

int devOpenOutputStream(audio_hw_device*, audio_io_handle_t, audio_devices_t devices,
                        audio_output_flags_t, audio_config* config, audio_stream_out** streamOut,
                        const char*) {
    if (config->sample_rate != kRate || config->channel_mask != AUDIO_CHANNEL_OUT_STEREO ||
        config->format != AUDIO_FORMAT_PCM_16_BIT) {
        // Tell AudioFlinger the one configuration this sink takes; it retries with it.
        config->sample_rate = kRate;
        config->channel_mask = AUDIO_CHANNEL_OUT_STEREO;
        config->format = AUDIO_FORMAT_PCM_16_BIT;
        return -EINVAL;
    }
    // calloc/free: the module links no C++ runtime.
    auto* out = static_cast<WfdOut*>(calloc(1, sizeof(WfdOut)));
    if (!out) return -ENOMEM;
    out->sock = -1;
    audio_stream& c = out->stream.common;
    c.get_sample_rate = outGetSampleRate;
    c.set_sample_rate = outSetSampleRate;
    c.get_buffer_size = outGetBufferSize;
    c.get_channels = outGetChannels;
    c.get_format = outGetFormat;
    c.set_format = outSetFormat;
    c.standby = outStandby;
    c.dump = outDump;
    c.set_parameters = outSetParameters;
    c.get_parameters = outGetParameters;
    c.add_audio_effect = outAddEffect;
    c.remove_audio_effect = outRemoveEffect;
    out->stream.get_latency = outGetLatency;
    out->stream.set_volume = outSetVolume;
    out->stream.write = outWrite;
    out->stream.get_render_position = outGetRenderPosition;
    out->stream.get_next_write_timestamp = outGetNextWriteTimestamp;
    out->stream.get_presentation_position = outGetPresentationPosition;
    *streamOut = &out->stream;
    ALOGI("output opened (devices 0x%x)", devices);
    return 0;
}

void devCloseOutputStream(audio_hw_device*, audio_stream_out* stream) {
    WfdOut* out = self(&stream->common);
    if (out->sock >= 0) close(out->sock);
    free(out);
    ALOGI("output closed");
}

int devOpenInputStream(audio_hw_device*, audio_io_handle_t, audio_devices_t, audio_config*,
                       audio_stream_in**, audio_input_flags_t, const char*, audio_source_t) {
    return -ENOSYS;
}
void devCloseInputStream(audio_hw_device*, audio_stream_in*) {}

int devClose(hw_device_t* device) {
    free(device);
    return 0;
}

int moduleOpen(const hw_module_t* module, const char* name, hw_device_t** device) {
    if (strcmp(name, AUDIO_HARDWARE_INTERFACE) != 0) return -EINVAL;
    auto* dev = static_cast<audio_hw_device*>(calloc(1, sizeof(audio_hw_device)));
    if (!dev) return -ENOMEM;
    dev->common.tag = HARDWARE_DEVICE_TAG;
    dev->common.version = AUDIO_DEVICE_API_VERSION_2_0;
    dev->common.module = const_cast<hw_module_t*>(module);
    dev->common.close = devClose;
    dev->init_check = devInitCheck;
    dev->set_voice_volume = devSetVoiceVolume;
    dev->set_master_volume = devSetMasterVolume;
    dev->set_mode = devSetMode;
    dev->set_mic_mute = devSetMicMute;
    dev->get_mic_mute = devGetMicMute;
    dev->set_parameters = devSetParameters;
    dev->get_parameters = devGetParameters;
    dev->get_input_buffer_size = devGetInputBufferSize;
    dev->open_output_stream = devOpenOutputStream;
    dev->close_output_stream = devCloseOutputStream;
    dev->open_input_stream = devOpenInputStream;
    dev->close_input_stream = devCloseInputStream;
    dev->dump = devDump;
    *device = &dev->common;
    return 0;
}

hw_module_methods_t gMethods = {.open = moduleOpen};

}  // namespace

extern "C" __attribute__((visibility("default"))) audio_module HAL_MODULE_INFO_SYM = {
        .common =
                {
                        .tag = HARDWARE_MODULE_TAG,
                        .module_api_version = AUDIO_MODULE_API_VERSION_0_1,
                        .hal_api_version = HARDWARE_HAL_API_VERSION,
                        .id = AUDIO_HARDWARE_MODULE_ID,
                        .name = "HyOS990 Wi-Fi Display audio",
                        .author = "At30c",
                        .methods = &gMethods,
                },
};
