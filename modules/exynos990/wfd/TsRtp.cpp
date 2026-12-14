// HyOS990 Wi-Fi Display source session: MPEG-2 TS over RTP. By At30c, GPL-3.0-or-later.
// Written from ISO/IEC 13818-1 (PAT/PMT/PES/PCR), RFC 2250 (MP2T payload type 33) and the
// Wi-Fi Display Technical Specification (H.264 on PID 0x1011, PCR on PID 0x1000).
#include "TsRtp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <random>

#include "Log.h"

namespace hyos::wfd {

namespace {
constexpr uint16_t kPmtPid = 0x100;
constexpr uint16_t kPcrPid = 0x1000;
constexpr uint16_t kVideoPid = 0x1011;
constexpr uint16_t kAudioPid = 0x1100;
constexpr size_t kAudioFramesPerPes = 480;  // 10 ms at 48 kHz
constexpr int kTsPerRtp = 7;
constexpr int64_t kDelayUs = 100000;  // PTS ahead of PCR, the sink's decode margin

uint32_t crc32Mpeg(const uint8_t* p, size_t n) {
    uint32_t crc = 0xffffffff;
    while (n--) {
        crc ^= static_cast<uint32_t>(*p++) << 24;
        for (int i = 0; i < 8; i++) crc = (crc & 0x80000000) ? (crc << 1) ^ 0x04c11db7 : crc << 1;
    }
    return crc;
}

void putTimestamp(uint8_t* p, uint8_t prefix, uint64_t ts) {
    p[0] = prefix | ((ts >> 29) & 0x0e) | 1;
    p[1] = (ts >> 22) & 0xff;
    p[2] = ((ts >> 14) & 0xfe) | 1;
    p[3] = (ts >> 7) & 0xff;
    p[4] = ((ts << 1) & 0xfe) | 1;
}

void putPcr(uint8_t* p, uint64_t base) {
    p[0] = base >> 25;
    p[1] = base >> 17;
    p[2] = base >> 9;
    p[3] = base >> 1;
    p[4] = ((base & 1) << 7) | 0x7e;
    p[5] = 0;
}
}  // namespace

TsRtpSender::~TsRtpSender() {
    mStop = true;
    if (mThread.joinable()) mThread.join();
    if (mSock >= 0) close(mSock);
}

int64_t TsRtpSender::nowUs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

// Sinks treat a stream without packets as stalled and ask for IDRs or give up; the capture only
// delivers frames when the screen changes, so the clock and the tables keep going meanwhile.
void TsRtpSender::keepAlive() {
    while (!mStop) {
        usleep(50000);
        std::lock_guard<std::mutex> lock(mLock);
        int64_t now = nowUs();
        if (mBaseUs < 0 || now - mLastSendUs < 100000) continue;
        uint64_t pcrBase = static_cast<uint64_t>(now - mBaseUs) * 9 / 100;
        mRtpTime = static_cast<uint32_t>(pcrBase);
        writeTables();
        writePcr(pcrBase);
        flush();
        mLastSendUs = now;
    }
}

bool TsRtpSender::open(const std::string& sinkIp, int sinkPort, int localPort) {
    mSock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (mSock < 0) {
        ALOGE("rtp: socket: %s", strerror(errno));
        return false;
    }
    int one = 1;
    setsockopt(mSock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    int sndbuf = 1 << 20;
    setsockopt(mSock, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
    int tos = 0xa0;  // video priority (WMM AC_VI)
    setsockopt(mSock, IPPROTO_IP, IP_TOS, &tos, sizeof(tos));
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(localPort);
    if (bind(mSock, reinterpret_cast<sockaddr*>(&local), sizeof(local)) < 0)
        ALOGW("rtp: bind %d: %s (sending from any port)", localPort, strerror(errno));
    sockaddr_in peer{};
    peer.sin_family = AF_INET;
    peer.sin_port = htons(sinkPort);
    if (inet_pton(AF_INET, sinkIp.c_str(), &peer.sin_addr) != 1 ||
        connect(mSock, reinterpret_cast<sockaddr*>(&peer), sizeof(peer)) < 0) {
        ALOGE("rtp: connect %s:%d: %s", sinkIp.c_str(), sinkPort, strerror(errno));
        return false;
    }
    std::random_device rd;
    mSsrc = rd();
    mSeq = rd() & 0xffff;
    mRtp.reserve(12 + kTsPerRtp * 188);
    mThread = std::thread([this] { keepAlive(); });
    ALOGI("rtp: MP2T to %s:%d from port %d", sinkIp.c_str(), sinkPort, localPort);
    return true;
}

void TsRtpSender::pushPacket(const uint8_t* pkt) {
    if (mTsInRtp == 0) {
        mRtp.assign(12, 0);
        mRtp[0] = 0x80;
        mRtp[1] = 33;  // MP2T
        mRtp[2] = mSeq >> 8;
        mRtp[3] = mSeq & 0xff;
        mSeq++;
        uint32_t t = mRtpTime;
        mRtp[4] = t >> 24;
        mRtp[5] = t >> 16;
        mRtp[6] = t >> 8;
        mRtp[7] = t;
        mRtp[8] = mSsrc >> 24;
        mRtp[9] = mSsrc >> 16;
        mRtp[10] = mSsrc >> 8;
        mRtp[11] = mSsrc;
    }
    mRtp.insert(mRtp.end(), pkt, pkt + 188);
    if (++mTsInRtp == kTsPerRtp) flush();
}

void TsRtpSender::flush() {
    if (!mTsInRtp) return;
    if (send(mSock, mRtp.data(), mRtp.size(), 0) < 0 && errno != ECONNREFUSED) {
        static int errors;
        if (errors++ < 5) ALOGW("rtp: send: %s", strerror(errno));
    }
    mTsInRtp = 0;
}

void TsRtpSender::writePsi(uint16_t pid, const uint8_t* section, size_t len) {
    uint8_t pkt[188];
    memset(pkt, 0xff, sizeof(pkt));
    pkt[0] = 0x47;
    pkt[1] = 0x40 | (pid >> 8);
    pkt[2] = pid & 0xff;
    pkt[3] = 0x10 | (mCc[pid]++ & 0x0f);
    pkt[4] = 0;  // pointer_field
    memcpy(pkt + 5, section, len);
    pushPacket(pkt);
}

void TsRtpSender::writePes(uint16_t pid, uint8_t streamId, const uint8_t* data, size_t size,
                           uint64_t pts, bool pcr, uint64_t pcrBase) {
    uint8_t hdr[14];
    hdr[0] = 0;
    hdr[1] = 0;
    hdr[2] = 1;
    hdr[3] = streamId;
    // Video PES are unbounded (0); audio PES carry their length.
    size_t pesLength = streamId == 0xe0 ? 0 : 3 + 5 + size;
    hdr[4] = pesLength >> 8;
    hdr[5] = pesLength & 0xff;
    hdr[6] = 0x84;  // data_alignment_indicator
    hdr[7] = 0x80;  // PTS only
    hdr[8] = 5;
    putTimestamp(hdr + 9, 0x20, pts);

    size_t hdrLeft = sizeof(hdr), off = 0;
    bool first = true;
    while (hdrLeft || off < size) {
        uint8_t pkt[188];
        pkt[0] = 0x47;
        pkt[1] = (first ? 0x40 : 0) | (pid >> 8);
        pkt[2] = pid & 0xff;
        size_t pos = 4;
        size_t payload = hdrLeft + (size - off);
        size_t adapt = 0;  // bytes of adaptation field including its length byte
        if (first && pcr) adapt = 8;
        size_t room = 184 - adapt;
        if (payload < room) adapt = 184 - payload;  // stuffing
        if (adapt) {
            pkt[3] = 0x30 | (mCc[pid]++ & 0x0f);
            pkt[4] = adapt - 1;
            if (adapt > 1) {
                pkt[5] = (first && pcr) ? 0x10 : 0;
                if (first && pcr && adapt >= 8) {
                    pkt[5] |= first ? 0x40 : 0;  // random access on the PES start
                    putPcr(pkt + 6, pcrBase);
                    memset(pkt + 12, 0xff, adapt - 8);
                } else {
                    memset(pkt + 6, 0xff, adapt - 2);
                }
            }
            pos = 4 + adapt;
        } else {
            pkt[3] = 0x10 | (mCc[pid]++ & 0x0f);
        }
        size_t space = 188 - pos;
        size_t h = hdrLeft < space ? hdrLeft : space;
        memcpy(pkt + pos, hdr + (sizeof(hdr) - hdrLeft), h);
        hdrLeft -= h;
        pos += h;
        space -= h;
        size_t d = (size - off) < space ? (size - off) : space;
        memcpy(pkt + pos, data + off, d);
        off += d;
        first = false;
        pushPacket(pkt);
    }
}

void TsRtpSender::sendVideo(const uint8_t* au, size_t size, int64_t timeUs, bool key) {
    if (mSock < 0) return;
    std::lock_guard<std::mutex> lock(mLock);
    if (mBaseUs < 0) mBaseUs = timeUs;
    int64_t rel = timeUs - mBaseUs;
    // PCR from the send time (monotonic like the keepalive), PTS from the capture time: the PTS
    // stays ahead of the PCR by kDelayUs minus the capture-to-send latency.
    int64_t sendRel = nowUs() - mBaseUs;
    if (sendRel < 0) sendRel = 0;
    uint64_t pcrBase = static_cast<uint64_t>(sendRel) * 9 / 100;
    uint64_t pts = static_cast<uint64_t>(rel + kDelayUs) * 9 / 100;
    mRtpTime = static_cast<uint32_t>(pts);

    if (key || timeUs - mLastPsiUs >= 100000) {
        mLastPsiUs = timeUs;
        writeTables();
    }
    writePcr(pcrBase);

    // Access unit delimiter first, as H.264 in MPEG-2 TS requires.
    std::vector<uint8_t> es;
    es.reserve(size + 6);
    static const uint8_t aud[] = {0, 0, 0, 1, 0x09, 0xf0};
    es.insert(es.end(), aud, aud + sizeof(aud));
    es.insert(es.end(), au, au + size);
    writePes(kVideoPid, 0xe0, es.data(), es.size(), pts, false, 0);
    flush();
    mLastSendUs = nowUs();
}

void TsRtpSender::writeTables() {
    {
        // PAT: program 1 -> PMT PID.
        uint8_t pat[16] = {0x00, 0xb0, 13, 0x00, 0x01, 0xc1, 0x00, 0x00,
                           0x00, 0x01, static_cast<uint8_t>(0xe0 | (kPmtPid >> 8)),
                           static_cast<uint8_t>(kPmtPid & 0xff)};
        uint32_t c = crc32Mpeg(pat, 12);
        pat[12] = c >> 24;
        pat[13] = c >> 16;
        pat[14] = c >> 8;
        pat[15] = c;
        writePsi(0, pat, 16);
        // PMT: PCR PID, H.264 (stream_type 0x1b) on the video PID, LPCM (0x83) on the audio PID.
        uint8_t pmt[26] = {0x02, 0xb0, 23, 0x00, 0x01, 0xc1, 0x00, 0x00,
                           static_cast<uint8_t>(0xe0 | (kPcrPid >> 8)),
                           static_cast<uint8_t>(kPcrPid & 0xff), 0xf0, 0x00, 0x1b,
                           static_cast<uint8_t>(0xe0 | (kVideoPid >> 8)),
                           static_cast<uint8_t>(kVideoPid & 0xff), 0xf0, 0x00, 0x83,
                           static_cast<uint8_t>(0xe0 | (kAudioPid >> 8)),
                           static_cast<uint8_t>(kAudioPid & 0xff), 0xf0, 0x00};
        c = crc32Mpeg(pmt, 22);
        pmt[22] = c >> 24;
        pmt[23] = c >> 16;
        pmt[24] = c >> 8;
        pmt[25] = c;
        writePsi(kPmtPid, pmt, 26);
    }
}

void TsRtpSender::writePcr(uint64_t pcrBase) {
    // PCR on its own PID: adaptation field only.
    uint8_t pkt[188];
    memset(pkt, 0xff, sizeof(pkt));
    pkt[0] = 0x47;
    pkt[1] = kPcrPid >> 8;
    pkt[2] = kPcrPid & 0xff;
    pkt[3] = 0x20 | (mCc[kPcrPid] & 0x0f);  // no payload: counter not incremented
    pkt[4] = 183;
    pkt[5] = 0x10;
    putPcr(pkt + 6, pcrBase);
    pushPacket(pkt);
}

}  // namespace hyos::wfd

namespace hyos::wfd {

// LPCM for Wi-Fi Display as the AOSP wifi-display source packed it (frameworks/av
// media/libstagefright/wifi-display, Converter.cpp, Apache-2.0): private_stream_1 PES whose payload
// starts with a 4-byte LPCM header, then big-endian samples.
void TsRtpSender::sendAudio(const int16_t* pcm, size_t frames, int64_t timeUs) {
    if (mSock < 0) return;
    std::lock_guard<std::mutex> lock(mLock);
    if (mBaseUs < 0) return;  // the video sets the time base
    constexpr int64_t kPesUs = kAudioFramesPerPes * 1000000LL / 48000;
    // Capture time of the first pending sample, resynchronized when it drifts from the arrivals.
    int64_t firstUs = timeUs - static_cast<int64_t>(mAudio.size() / 2 + frames) * 1000000LL / 48000;
    if (mAudioNextUs < 0 || llabs(mAudioNextUs - firstUs) > 40000) mAudioNextUs = firstUs;
    mAudio.insert(mAudio.end(), pcm, pcm + frames * 2);
    size_t chunk = kAudioFramesPerPes * 2;
    size_t done = 0;
    while (mAudio.size() - done >= chunk) {
        std::vector<uint8_t> es(4 + chunk * 2);
        es[0] = 0xa0;  // sub_stream_id
        es[1] = 6;     // number_of_frame_header: 6 audio access units of 80 frames
        es[2] = 0;     // reserved, audio_emphasis_flag 0
        es[3] = (0 << 6) | (2 << 3) | 1;  // 16-bit, 48 kHz, stereo
        for (size_t i = 0; i < chunk; i++) {
            uint16_t v = static_cast<uint16_t>(mAudio[done + i]);
            es[4 + 2 * i] = v >> 8;
            es[5 + 2 * i] = v & 0xff;
        }
        int64_t rel = mAudioNextUs - mBaseUs;
        if (rel < 0) rel = 0;
        uint64_t pts = static_cast<uint64_t>(rel + kDelayUs) * 9 / 100;
        mRtpTime = static_cast<uint32_t>(pts);
        writePes(kAudioPid, 0xbd, es.data(), es.size(), pts, false, 0);
        mAudioNextUs += kPesUs;
        done += chunk;
    }
    mAudio.erase(mAudio.begin(), mAudio.begin() + done);
    if (done) {
        flush();
        mLastSendUs = nowUs();
    }
}

}  // namespace hyos::wfd
