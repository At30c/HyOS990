// HyOS990 Wi-Fi Display source session: H.264 encoder on the Exynos MFC through its V4L2 node
// (our own client of the kernel ioctls; RGBA input imported as DMA-BUF, bitstream in ION buffers).
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

namespace hyos::wfd {

class MfcEncoder {
  public:
    struct Config {
        int width = 1920;
        int height = 1080;
        int stride = 1920;  // pixels
        int fps = 30;
        int bitrate = 6000000;
        int gop = 30;         // frames between IDRs
        int levelV4l2 = 11;   // V4L2_MPEG_VIDEO_H264_LEVEL_4_0
        bool high = false;    // constrained high (CABAC, 8x8 transform) instead of baseline
    };
    // One encoded access unit (Annex B), valid only during the callback.
    using Sink = std::function<void(const uint8_t* data, size_t size, int64_t timeUs, bool key)>;

    ~MfcEncoder();
    bool open(const Config& config);
    void close();
    // Encodes one RGBA frame held by the DMA-BUF fd (not taken over). Blocks until the MFC has
    // released the input, so the caller may hand the buffer back right after.
    bool encode(int dmabufFd, size_t dmabufSize, int64_t timeUs, bool forceIdr, const Sink& sink);
    void requestIdr() { mIdrPending = true; }

  private:
    struct OutBuf {
        int fd = -1;
        void* map = nullptr;
        size_t size = 0;
    };
    bool setControls();
    bool queueOut(int index);
    int allocIon(size_t size);

    std::mutex mLock;
    Config mConfig;
    int mFd = -1;
    int mIon = -1;
    unsigned mIonHeapMask = 0;
    std::vector<OutBuf> mOut;
    int mNextIn = 0;
    int mInCount = 1;
    bool mIdrPending = true;
    uint64_t mFrames = 0;
};

}  // namespace hyos::wfd
