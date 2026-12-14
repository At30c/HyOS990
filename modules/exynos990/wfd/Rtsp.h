// HyOS990 Wi-Fi Display source session: RTSP source side of the Wi-Fi Display (Miracast) session
// setup, messages M1-M8 of the Wi-Fi Display Technical Specification. By At30c, GPL-3.0-or-later.
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace hyos::wfd {

struct VideoMode {
    int width = 640;
    int height = 480;
    int fps = 60;
    int ceaIndex = 0;   // bit of the CEA table in wfd_video_formats
    int levelBit = 1;   // H.264 level bitmap: 1 = 3.1, 2 = 3.2, 4 = 4.0, 8 = 4.1, 16 = 4.2
    int profileBit = 1; // H.264 profile bitmap: 1 = constrained baseline, 2 = constrained high
};

class RtspSource {
  public:
    struct Listener {
        // Capabilities exchanged (after M4): mode chosen, sink address and RTP port.
        std::function<void(const VideoMode&, const std::string& sinkIp, int rtpPort)> onEstablished;
        std::function<void()> onPlay;
        std::function<void()> onPause;
        std::function<void(bool remote)> onTeardown;
        std::function<void()> onIdrRequest;
    };

    RtspSource(int port, Listener listener);
    ~RtspSource();

    bool start();
    void stop();
    // Source-initiated teardown (M5 with wfd_trigger_method: TEARDOWN).
    void triggerTeardown();
    std::string localIp() const { return mLocalIp; }

  private:
    struct Message {
        std::string startLine;
        std::map<std::string, std::string> headers;  // lower-case names
        std::string body;
        int cseq() const;
        bool isResponse() const { return startLine.rfind("RTSP/", 0) == 0; }
        int status() const;
    };

    void run();
    bool readMessage(Message* m);
    bool send(const std::string& text);
    bool request(const std::string& method, const std::string& uri, const std::string& extraHeaders,
                 const std::string& body, Message* reply);
    bool reply(const Message& req, int code, const std::string& extraHeaders = "",
               const std::string& body = "");
    bool handleRequest(const Message& req);
    VideoMode chooseMode(const std::string& sinkFormats);
  public:
    bool audioLpcm() const { return mAudioLpcm; }

  private:

    const int mPort;
    Listener mListener;
    std::atomic<bool> mStop{false};
    int mListenFd = -1;
    std::atomic<int> mFd{-1};
    std::thread mThread;
    std::mutex mSendLock;
    int mCseq = 1;
    std::string mBuffer;
    std::string mLocalIp, mSinkIp;
    int mRtpPort = 0;
    std::string mSessionId;
    VideoMode mMode;
    bool mAudioLpcm = false;  // LPCM 48 kHz stereo agreed in M4
    bool mPlaying = false;
};

}  // namespace hyos::wfd
