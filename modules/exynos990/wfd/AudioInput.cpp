// HyOS990 Wi-Fi Display audio: receives the PCM of the "wfd" audio HAL module. By At30c,
// GPL-3.0-or-later.
#include "AudioInput.h"

#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <cstring>
#include <mutex>
#include <thread>

#include "AudioSocket.h"
#include "Log.h"

namespace hyos::wfd {

void startAudioInput(AudioSink sink) {
    static std::once_flag once;
    std::call_once(once, [sink] {
        int s = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        strcpy(addr.sun_path + 1, HYOS_WFD_AUDIO_SOCKET);  // abstract name
        socklen_t len = offsetof(sockaddr_un, sun_path) + 1 + strlen(HYOS_WFD_AUDIO_SOCKET);
        if (s < 0 || bind(s, reinterpret_cast<sockaddr*>(&addr), len) < 0) {
            ALOGE("audio: socket %s: %s", HYOS_WFD_AUDIO_SOCKET, strerror(errno));
            if (s >= 0) close(s);
            return;
        }
        int rcvbuf = 256 * 1024;
        setsockopt(s, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
        ALOGI("audio: listening on @%s", HYOS_WFD_AUDIO_SOCKET);
        std::thread([s, sink] {
            static int16_t buf[16384];
            uint64_t total = 0;
            for (;;) {
                ssize_t n = recv(s, buf, sizeof(buf), 0);
                if (n < 0) {
                    if (errno == EINTR) continue;
                    ALOGE("audio: recv: %s", strerror(errno));
                    return;
                }
                timespec ts;
                clock_gettime(CLOCK_MONOTONIC, &ts);
                size_t frames = static_cast<size_t>(n) / (HYOS_WFD_AUDIO_CHANNELS * sizeof(int16_t));
                if (total == 0) ALOGI("audio: first PCM from the HAL (%zu frames)", frames);
                total += frames;
                sink(buf, frames, ts.tv_sec * 1000000LL + ts.tv_nsec / 1000);
            }
        }).detach();
    });
}

}  // namespace hyos::wfd
