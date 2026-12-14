// HyOS990 Wi-Fi Display source session: RTSP source (M1-M8, keep-alive). By At30c,
// GPL-3.0-or-later. Written from the Wi-Fi Display Technical Specification message flow.
#include "Rtsp.h"

#include <sys/system_properties.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>

#include "Log.h"

namespace hyos::wfd {

namespace {
constexpr int kKeepAliveMs = 25000;
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
// Value of "name: value" inside a text/parameters body.
std::string param(const std::string& body, const std::string& name) {
    std::istringstream in(body);
    std::string line;
    while (std::getline(in, line)) {
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        if (lower(trim(line.substr(0, colon))) == name) return trim(line.substr(colon + 1));
    }
    return "";
}
struct Cea {
    int width, height, fps, levelBit;
};
// CEA resolution/refresh table of wfd_video_formats (bit index -> mode); progressive modes only,
// with the H.264 level each needs.
int propertyInt(const char* name, int fallback) {
    char value[PROP_VALUE_MAX] = {};
    if (__system_property_get(name, value) <= 0) return fallback;
    return atoi(value);
}

const std::map<int, Cea> kCea = {
        {0, {640, 480, 60, 1}},    {5, {1280, 720, 30, 1}}, {6, {1280, 720, 60, 2}},
        {7, {1920, 1080, 30, 4}},  {8, {1920, 1080, 60, 16}},
};
}  // namespace

int RtspSource::Message::cseq() const {
    auto it = headers.find("cseq");
    return it == headers.end() ? -1 : atoi(it->second.c_str());
}
int RtspSource::Message::status() const {
    // "RTSP/1.0 200 OK"
    size_t sp = startLine.find(' ');
    return sp == std::string::npos ? -1 : atoi(startLine.c_str() + sp + 1);
}

RtspSource::RtspSource(int port, Listener listener) : mPort(port), mListener(std::move(listener)) {
    mSessionId = std::to_string(10000000 + (rand() % 89999999));
}

RtspSource::~RtspSource() { stop(); }

bool RtspSource::start() {
    mListenFd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (mListenFd < 0) {
        ALOGE("rtsp: socket: %s", strerror(errno));
        return false;
    }
    int on = 1;
    setsockopt(mListenFd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(mPort);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(mListenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 ||
        listen(mListenFd, 1) < 0) {
        ALOGE("rtsp: bind/listen %d: %s", mPort, strerror(errno));
        close(mListenFd);
        mListenFd = -1;
        return false;
    }
    ALOGI("rtsp: listening on port %d", mPort);
    mThread = std::thread([this] { run(); });
    return true;
}

void RtspSource::stop() {
    mStop = true;
    int fd = mFd.exchange(-1);
    if (fd >= 0) shutdown(fd, SHUT_RDWR), close(fd);
    if (mListenFd >= 0) shutdown(mListenFd, SHUT_RDWR), close(mListenFd), mListenFd = -1;
    if (mThread.joinable() && mThread.get_id() != std::this_thread::get_id()) mThread.join();
}

bool RtspSource::send(const std::string& text) {
    std::lock_guard<std::mutex> lock(mSendLock);
    int fd = mFd;
    if (fd < 0) return false;
    ALOGD("rtsp >>\n%s", text.c_str());
    size_t off = 0;
    while (off < text.size()) {
        ssize_t n = ::send(fd, text.data() + off, text.size() - off, MSG_NOSIGNAL);
        if (n <= 0) return false;
        off += n;
    }
    return true;
}

bool RtspSource::readMessage(Message* m) {
    for (;;) {
        size_t end = mBuffer.find("\r\n\r\n");
        if (end != std::string::npos) {
            std::istringstream in(mBuffer.substr(0, end));
            std::string line;
            *m = Message();
            std::getline(in, line);
            m->startLine = trim(line);
            while (std::getline(in, line)) {
                size_t colon = line.find(':');
                if (colon == std::string::npos) continue;
                m->headers[lower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
            }
            size_t length = 0;
            auto it = m->headers.find("content-length");
            if (it != m->headers.end()) length = strtoul(it->second.c_str(), nullptr, 10);
            if (mBuffer.size() >= end + 4 + length) {
                m->body = mBuffer.substr(end + 4, length);
                mBuffer.erase(0, end + 4 + length);
                ALOGD("rtsp <<\n%s\n%s", m->startLine.c_str(), m->body.c_str());
                return true;
            }
        }
        int fd = mFd;
        if (fd < 0 || mStop) return false;
        pollfd p{fd, POLLIN, 0};
        int r = poll(&p, 1, mPlaying ? kKeepAliveMs : 60000);
        if (r == 0) {
            if (!mPlaying) return false;
            // M16 keep-alive: GET_PARAMETER without a body; the reply comes back through here.
            std::string req = "GET_PARAMETER rtsp://localhost/wfd1.0 RTSP/1.0\r\nCSeq: " +
                              std::to_string(mCseq++) + "\r\nSession: " + mSessionId + "\r\n\r\n";
            if (!send(req)) return false;
            continue;
        }
        if (r < 0) return false;
        char buf[4096];
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) return false;
        mBuffer.append(buf, n);
    }
}

bool RtspSource::request(const std::string& method, const std::string& uri,
                         const std::string& extraHeaders, const std::string& body, Message* reply) {
    int cseq = mCseq++;
    std::string text = method + " " + uri + " RTSP/1.0\r\nCSeq: " + std::to_string(cseq) + "\r\n" +
                       extraHeaders;
    if (!body.empty())
        text += "Content-Type: text/parameters\r\nContent-Length: " + std::to_string(body.size()) +
                "\r\n";
    text += "\r\n" + body;
    if (!send(text)) return false;
    // Requests from the sink may interleave with the reply we wait for.
    for (;;) {
        if (!readMessage(reply)) return false;
        if (reply->isResponse() && reply->cseq() == cseq) return reply->status() == 200;
        if (!reply->isResponse() && !handleRequest(*reply)) return false;
    }
}

bool RtspSource::reply(const Message& req, int code, const std::string& extraHeaders,
                       const std::string& body) {
    std::string text = "RTSP/1.0 " + std::to_string(code) + (code == 200 ? " OK" : " Error") +
                       "\r\nCSeq: " + std::to_string(req.cseq()) + "\r\n" + extraHeaders;
    if (!body.empty())
        text += "Content-Type: text/parameters\r\nContent-Length: " + std::to_string(body.size()) +
                "\r\n";
    return send(text + "\r\n" + body);
}

VideoMode RtspSource::chooseMode(const std::string& formats) {
    VideoMode best;  // 640x480p60, mandatory for every sink
    // "<native> <preferred> <entry>[, <entry>...]", each entry "<profile> <level> <CEA> <VESA>
    // <HH> <latency> <min-slice> <slice-enc> <frame-rate-control> <max-hres> <max-vres>".
    std::istringstream in(formats);
    std::string native, preferred;
    if (!(in >> native >> preferred)) return best;
    std::string rest;
    std::getline(in, rest);
    int maxFps = propertyInt("persist.vendor.hyos.wfd.max_fps", 60);
    bool allowHigh = propertyInt("persist.vendor.hyos.wfd.high_profile", 1) != 0;
    int bestRank = -1;
    std::istringstream entries(rest);
    std::string entry;
    while (std::getline(entries, entry, ',')) {
        std::istringstream e(entry);
        std::string profile, level, cea;
        if (!(e >> profile >> level >> cea)) continue;
        unsigned long profiles = strtoul(profile.c_str(), nullptr, 16);
        unsigned long levels = strtoul(level.c_str(), nullptr, 16);
        unsigned long mask = strtoul(cea.c_str(), nullptr, 16);
        int profileBit = (allowHigh && (profiles & 2)) ? 2 : (profiles & 1) ? 1 : 0;
        if (!profileBit) continue;
        // Preference: 1080p60, 1080p30, 720p60, 720p30, 480p60.
        int order[] = {8, 7, 6, 5, 0};
        for (int i = 0; i < 5; i++) {
            int bit = order[i];
            auto it = kCea.find(bit);
            if (!(mask & (1ul << bit)) || it->second.fps > maxFps) continue;
            // The sink must decode the level the mode needs (bitmap: highest bit it supports).
            if (it->second.levelBit > 1 && levels < static_cast<unsigned long>(it->second.levelBit))
                continue;
            int rank = (5 - i) * 4 + profileBit;
            if (rank > bestRank) {
                bestRank = rank;
                best.width = it->second.width;
                best.height = it->second.height;
                best.fps = it->second.fps;
                best.ceaIndex = bit;
                best.levelBit = it->second.levelBit;
                best.profileBit = profileBit;
            }
            break;
        }
    }
    return best;
}


bool RtspSource::handleRequest(const Message& req) {
    std::string method = req.startLine.substr(0, req.startLine.find(' '));
    if (method == "OPTIONS") {  // M2
        return reply(req, 200,
                     "Public: org.wfa.wfd1.0, SETUP, TEARDOWN, PLAY, PAUSE, GET_PARAMETER, "
                     "SET_PARAMETER\r\n");
    }
    if (method == "SETUP") {  // M6
        std::string transport = req.headers.count("transport") ? req.headers.at("transport") : "";
        size_t cp = transport.find("client_port=");
        if (cp != std::string::npos) mRtpPort = atoi(transport.c_str() + cp + 12);
        std::string t = "RTP/AVP/UDP;unicast;client_port=" + std::to_string(mRtpPort) +
                        ";server_port=" + std::to_string(mRtpPort + 1);
        bool ok = reply(req, 200, "Session: " + mSessionId + ";timeout=30\r\nTransport: " + t + "\r\n");
        if (ok && mListener.onEstablished) mListener.onEstablished(mMode, mSinkIp, mRtpPort);
        return ok;
    }
    if (method == "PLAY") {  // M7
        bool ok = reply(req, 200, "Session: " + mSessionId + "\r\nRange: npt=now-\r\n");
        mPlaying = true;
        if (ok && mListener.onPlay) mListener.onPlay();
        return ok;
    }
    if (method == "PAUSE") {
        bool ok = reply(req, 200, "Session: " + mSessionId + "\r\n");
        mPlaying = false;
        if (mListener.onPause) mListener.onPause();
        return ok;
    }
    if (method == "TEARDOWN") {  // M8
        reply(req, 200, "Session: " + mSessionId + "\r\n");
        if (mListener.onTeardown) mListener.onTeardown(true);
        return false;
    }
    if (method == "SET_PARAMETER") {
        if (req.body.find("wfd_idr_request") != std::string::npos && mListener.onIdrRequest)
            mListener.onIdrRequest();
        return reply(req, 200);
    }
    if (method == "GET_PARAMETER") return reply(req, 200);
    return reply(req, 501);
}

void RtspSource::run() {
    sockaddr_in peer{};
    socklen_t len = sizeof(peer);
    int fd = accept4(mListenFd, reinterpret_cast<sockaddr*>(&peer), &len, SOCK_CLOEXEC);
    if (fd < 0) {
        if (!mStop) ALOGE("rtsp: accept: %s", strerror(errno));
        return;
    }
    int on = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
    mFd = fd;
    char ip[INET_ADDRSTRLEN];
    mSinkIp = inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof(ip));
    sockaddr_in self{};
    len = sizeof(self);
    getsockname(fd, reinterpret_cast<sockaddr*>(&self), &len);
    mLocalIp = inet_ntop(AF_INET, &self.sin_addr, ip, sizeof(ip));
    ALOGI("rtsp: sink %s connected (source %s)", mSinkIp.c_str(), mLocalIp.c_str());

    Message m;
    bool ok =
            // M1: the source asks the sink for its methods.
            request("OPTIONS", "*", "Require: org.wfa.wfd1.0\r\n", "", &m) &&
            // M3: sink capabilities.
            request("GET_PARAMETER", "rtsp://localhost/wfd1.0", "",
                    "wfd_video_formats\r\nwfd_audio_codecs\r\nwfd_client_rtp_ports\r\n", &m);
    if (ok) {
        std::string formats = param(m.body, "wfd_video_formats");
        std::string ports = param(m.body, "wfd_client_rtp_ports");
        ALOGI("rtsp: sink video formats '%s', audio '%s', ports '%s'", formats.c_str(),
              param(m.body, "wfd_audio_codecs").c_str(), ports.c_str());
        mMode = chooseMode(formats);
        // "RTP/AVP/UDP;unicast 19000 0 mode=play"
        size_t sp = ports.find(' ');
        if (sp != std::string::npos) mRtpPort = atoi(ports.c_str() + sp + 1);
        if (mRtpPort <= 0) mRtpPort = 19000;
        char cea[16], level[8], native[8], profile[8];
        snprintf(cea, sizeof(cea), "%08x", 1u << mMode.ceaIndex);
        snprintf(level, sizeof(level), "%02x", mMode.levelBit);
        snprintf(profile, sizeof(profile), "%02x", mMode.profileBit);
        // Native display: CEA table (0) and the index of the chosen mode, bits 7:3.
        snprintf(native, sizeof(native), "%02x", mMode.ceaIndex << 3);
        // M4: the chosen format (one H.264 profile, level and CEA mode) and LPCM 48 kHz stereo when
        // the sink takes it (the "wfd" audio HAL module feeds it). Sinks such as the Windows
        // receiver refuse M4 without an audio codec, so AAC is named otherwise (video only).
        std::string sinkAudio = param(m.body, "wfd_audio_codecs");
        size_t lpcm = sinkAudio.find("LPCM ");
        bool lpcm48 = lpcm != std::string::npos &&
                      (strtoul(sinkAudio.c_str() + lpcm + 5, nullptr, 16) & 2);
        mAudioLpcm = lpcm48;
        std::string body = std::string("wfd_video_formats: ") + native + " 00 " + profile + " " + level + " " + cea +
                           " 00000000 00000000 00 0000 0000 00 none none\r\n" +
                           (lpcm48 ? "wfd_audio_codecs: LPCM 00000002 00\r\n"
                                   : "wfd_audio_codecs: AAC 00000001 00\r\n") +
                           "wfd_presentation_URL: rtsp://" + mLocalIp + "/wfd1.0/streamid=0 none\r\n" +
                           "wfd_client_rtp_ports: RTP/AVP/UDP;unicast " + std::to_string(mRtpPort) +
                           " 0 mode=play\r\n";
        ALOGI("rtsp: chose %dx%dp%d (CEA bit %d, %s, level bit %d), RTP port %d", mMode.width,
              mMode.height, mMode.fps, mMode.ceaIndex,
              mMode.profileBit == 2 ? "constrained high" : "constrained baseline", mMode.levelBit,
              mRtpPort);
        ok = request("SET_PARAMETER", "rtsp://localhost/wfd1.0", "", body, &m) &&
             // M5: trigger SETUP.
             request("SET_PARAMETER", "rtsp://localhost/wfd1.0", "", "wfd_trigger_method: SETUP\r\n",
                     &m);
    }
    // M6 (SETUP), M7 (PLAY) and later requests come from the sink.
    while (ok && !mStop && readMessage(&m)) {
        if (!m.isResponse() && !handleRequest(m)) break;
    }
    ALOGI("rtsp: session with %s ended", mSinkIp.c_str());
    if (!mStop && mListener.onTeardown) mListener.onTeardown(false);
}

void RtspSource::triggerTeardown() {
    std::string body = "wfd_trigger_method: TEARDOWN\r\n";
    std::string text = "SET_PARAMETER rtsp://localhost/wfd1.0 RTSP/1.0\r\nCSeq: " +
                       std::to_string(mCseq++) + "\r\nSession: " + mSessionId +
                       "\r\nContent-Type: text/parameters\r\nContent-Length: " +
                       std::to_string(body.size()) + "\r\n\r\n" + body;
    send(text);
}

}  // namespace hyos::wfd
