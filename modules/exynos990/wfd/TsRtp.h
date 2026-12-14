// HyOS990 Wi-Fi Display source session: MPEG-2 transport stream over RTP/UDP to the sink
// (Wi-Fi Display Technical Specification, ISO/IEC 13818-1, RFC 2250). By At30c,
// GPL-3.0-or-later.
#pragma once

#include <cstddef>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hyos::wfd {

class TsRtpSender {
  public:
    ~TsRtpSender();
    bool open(const std::string& sinkIp, int sinkPort, int localPort);
    // One H.264 access unit (Annex B) captured at timeUs (monotonic).
    void sendVideo(const uint8_t* au, size_t size, int64_t timeUs, bool key);
    // Interleaved stereo 16-bit 48 kHz PCM that arrived at timeUs, sent as LPCM in 10 ms PES.
    void sendAudio(const int16_t* pcm, size_t frames, int64_t timeUs);
    // Times are CLOCK_MONOTONIC microseconds, the clock of the capture timestamps.
    static int64_t nowUs();

  private:
    void keepAlive();
    void writeTables();
    void writePcr(uint64_t pcrBase);
    void writePsi(uint16_t pid, const uint8_t* section, size_t len);
    void writePes(uint16_t pid, uint8_t streamId, const uint8_t* data, size_t size, uint64_t pts,
                  bool pcr, uint64_t pcrBase);
    void pushPacket(const uint8_t* pkt);
    void flush();

    int mSock = -1;
    uint8_t mCc[0x2000] = {};
    std::vector<uint8_t> mRtp;  // header + up to 7 TS packets
    int mTsInRtp = 0;
    uint16_t mSeq = 0;
    uint32_t mSsrc = 0;
    uint32_t mRtpTime = 0;
    int64_t mBaseUs = -1;
    int64_t mLastPsiUs = 0;
    int64_t mLastSendUs = 0;
    std::vector<int16_t> mAudio;  // pending interleaved samples
    int64_t mAudioNextUs = -1;    // capture time of the first pending sample
    std::mutex mLock;
    std::atomic<bool> mStop{false};
    std::thread mThread;
};

}  // namespace hyos::wfd
