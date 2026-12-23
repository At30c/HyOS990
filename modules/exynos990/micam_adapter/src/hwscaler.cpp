// HyOS990: Exynos 990 MSCL client (hwscaler.h). By At30c, GPL-3.0-or-later.
#include "hwscaler.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>

#include <android/log.h>

namespace hyos::mscl {
namespace {

constexpr char kTag[] = "HyosMscl";
constexpr char kDevice[] = "/dev/video50";
// SC_CID_FRAMERATE of the Exynos scaler driver (drivers/media/platform/exynos/scaler/scaler.h,
// V4L2_CID_EXYNOS_BASE + 110): the frame rate a context serves. With it the driver picks a level
// of the device tree's mscl_qos_table from the job's size (mscl_ppc_table) and requests those INT
// and MIF frequencies (PM QoS) until 50 ms after the last write (EXECUTE_ON_WRITE: every write
// renews it). Samsung's libacryl writes it before every request (acrylic_mscl3830.cpp, LineageOS
// samsung_slsi-linaro graphics); without it the MSCL ran at whatever clock the system was at.
constexpr uint32_t kScFrameRate = (V4L2_CTRL_CLASS_USER | 0x2000) + 110;

// The frame rate announced for a job. The driver turns it into the INT clock the larger of the two
// rects needs (pixels x rate / pixels-per-clock) and takes the lowest mscl_qos_table level that
// reaches it, or none above the top one. The S20+ device tree: INT 200, 266, 400 and 533 MHz (MIF
// 676 to 2028 MHz), 4.74 pixels a clock for 4:2:0 (mscl_ppc_table). At 30 fps even a 12 MP job
// stayed on the lowest level (~13 ms); 200 asks for a ~5 ms job: the preview's 1.5 MP jobs keep the
// lowest level, a 12 MP photo step gets the top one, lowered to fit it (measured 23/12/2026).
int frameRateFor(const Frame& src, const Frame& dst) {
    constexpr uint64_t kTopHz = 533000000, kPixelsPerClock100 = 474, kRate = 200;
    const uint64_t pixels = std::max<uint64_t>(static_cast<uint64_t>(src.rect.w) * src.rect.h,
                                               static_cast<uint64_t>(dst.rect.w) * dst.rect.h);
    if (pixels == 0) return static_cast<int>(kRate);
    const uint64_t fitting = kTopHz * kPixelsPerClock100 / 100 / pixels * 9 / 10;  // 10% below the top
    return static_cast<int>(std::clamp<uint64_t>(fitting, 30, kRate));
}
constexpr uint32_t kMinIn = 16, kMinOut = 4, kMax = 8192;
constexpr size_t kContexts = 3;  // concurrent callers served without waiting (preview, video, photo)

std::atomic<int> gErrors{0};
constexpr int kErrorLogs = 20;  // failures logged per process, the rest are counted only

#define MSCL_ERROR(...)                                                        \
    do {                                                                       \
        if (gErrors.fetch_add(1) < kErrorLogs)                                 \
            __android_log_print(ANDROID_LOG_WARN, kTag, __VA_ARGS__);          \
    } while (0)

uint32_t fourccOf(Format f) {
    switch (f) {
        case Format::kNv12: return V4L2_PIX_FMT_NV12;
        case Format::kNv21: return V4L2_PIX_FMT_NV21;
        case Format::kNv12M: return V4L2_PIX_FMT_NV12M;
        case Format::kNv21M: return V4L2_PIX_FMT_NV21M;
    }
    return 0;
}

int planesOf(Format f) { return f == Format::kNv12M || f == Format::kNv21M ? 2 : 1; }

int xioctl(int fd, unsigned long request, void* arg) {
    int r;
    do {
        r = ioctl(fd, request, arg);
    } while (r < 0 && errno == EINTR);
    return r;
}

// Bytes of a DMA-BUF (its file size).
uint32_t dmabufSize(int fd) {
    const off_t size = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    return size > 0 ? static_cast<uint32_t>(size) : 0;
}

bool sameRect(const Rect& a, const Rect& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }

bool sameShape(const Frame& a, const Frame& b) {
    return a.format == b.format && a.stride == b.stride && a.rows == b.rows && sameRect(a.rect, b.rect);
}

// One m2m context of the driver (one open of the device), used by one caller at a time: the
// driver serializes the jobs of all contexts on the hardware.
class Context {
public:
    ~Context() {
        if (fd_ >= 0) {
            stop();
            close(fd_);
        }
    }

    bool configured() const { return configured_; }

    // True when the context is streaming with these shapes (a job runs without a reconfiguration).
    bool matches(const Frame& src, const Frame& dst) const {
        return fd_ >= 0 && configured_ && sameShape(src, src_) && sameShape(dst, dst_);
    }

    bool run(const Frame& src, const Frame& dst, Flip flip, int timeoutMs) {
        if (fd_ < 0) {
            if (failedOpen_) return false;
            fd_ = open(kDevice, O_RDWR | O_CLOEXEC | O_NONBLOCK);
            if (fd_ < 0) {
                failedOpen_ = true;
                MSCL_ERROR("open %s: %s", kDevice, strerror(errno));
                return false;
            }
            __android_log_print(ANDROID_LOG_INFO, kTag, "%s opened", kDevice);
        }
        // The mirror is a control of the context, read by the driver for every job: no restart.
        if ((!flipKnown_ || flip != flip_) && !setFlip(flip)) return false;
        if (!configured_ || !sameShape(src, src_) || !sameShape(dst, dst_)) {
            if (!configure(src, dst)) {
                configured_ = false;
                return false;
            }
            // The driver computes the QoS level when the frame rate changes: a new size gets 0 first.
            if (qosSet_) setControl(kScFrameRate, 0);
            qosSet_ = false;
        }
        // Renewed before every job (the request lapses 50 ms after the last write). A refusal (no
        // QoS table) only costs the speed.
        if (!qosFailed_) {
            if (setControl(kScFrameRate, frameRateFor(src, dst))) {
                qosSet_ = true;
            } else {
                qosFailed_ = true;
            }
        }
        if (!queue(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, src) || !queue(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, dst)) {
            stop();
            configured_ = false;
            return false;
        }
        pollfd p = {fd_, POLLIN | POLLOUT, 0};
        bool doneOut = false, doneCap = false;
        while (!doneOut || !doneCap) {
            const int r = poll(&p, 1, timeoutMs);
            if (r <= 0) {
                MSCL_ERROR("timeout after %d ms (%ux%u -> %ux%u)", timeoutMs, src.rect.w, src.rect.h, dst.rect.w,
                           dst.rect.h);
                stop();
                configured_ = false;
                return false;
            }
            if (p.revents & POLLERR) {
                MSCL_ERROR("device error");
                stop();
                configured_ = false;
                return false;
            }
            if (!doneOut && (p.revents & POLLOUT)) doneOut = dequeue(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, src);
            if (!doneCap && (p.revents & POLLIN)) {
                doneCap = dequeue(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, dst);
                if (doneCap && failedJob_) {
                    failedJob_ = false;
                    stop();
                    configured_ = false;
                    return false;
                }
            }
        }
        return true;
    }

private:
    bool setControl(uint32_t id, int32_t value) {
        v4l2_control control = {};
        control.id = id;
        control.value = value;
        if (xioctl(fd_, VIDIOC_S_CTRL, &control) < 0) {
            MSCL_ERROR("S_CTRL %s %d: %s",
                       id == V4L2_CID_HFLIP ? "HFLIP" : id == V4L2_CID_VFLIP ? "VFLIP" : "FRAMERATE", value,
                       strerror(errno));
            return false;
        }
        return true;
    }

    bool setFlip(Flip flip) {
        flipKnown_ = false;  // until both controls are set
        if (!setControl(V4L2_CID_HFLIP, flip == Flip::kHorizontal) ||
            !setControl(V4L2_CID_VFLIP, flip == Flip::kVertical)) {
            return false;
        }
        flip_ = flip;
        flipKnown_ = true;
        return true;
    }

    bool setFormat(uint32_t type, const Frame& f) {
        v4l2_format fmt = {};
        fmt.type = type;
        fmt.fmt.pix_mp.width = f.stride;
        fmt.fmt.pix_mp.height = f.rows;
        fmt.fmt.pix_mp.pixelformat = fourccOf(f.format);
        fmt.fmt.pix_mp.num_planes = planesOf(f.format);
        fmt.fmt.pix_mp.field = V4L2_FIELD_ANY;
        if (xioctl(fd_, VIDIOC_S_FMT, &fmt) < 0) {
            MSCL_ERROR("S_FMT %s %ux%u: %s", type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE ? "src" : "dst", f.stride,
                       f.rows, strerror(errno));
            return false;
        }
        if (fmt.fmt.pix_mp.width != f.stride || fmt.fmt.pix_mp.height != f.rows) {
            MSCL_ERROR("S_FMT changed %ux%u to %ux%u", f.stride, f.rows, fmt.fmt.pix_mp.width,
                       fmt.fmt.pix_mp.height);
            return false;
        }
        for (int i = 0; i < planesOf(f.format); ++i) planeBytes_[type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE][i] =
                fmt.fmt.pix_mp.plane_fmt[i].sizeimage;
        return true;
    }

    bool setCrop(uint32_t type, const Rect& r) {
        v4l2_crop crop = {};
        crop.type = type;
        crop.c.left = static_cast<int32_t>(r.x);
        crop.c.top = static_cast<int32_t>(r.y);
        crop.c.width = r.w;
        crop.c.height = r.h;
        if (xioctl(fd_, VIDIOC_S_CROP, &crop) < 0) {
            MSCL_ERROR("S_CROP %s %u,%u %ux%u: %s", type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE ? "src" : "dst", r.x,
                       r.y, r.w, r.h, strerror(errno));
            return false;
        }
        return true;
    }

    bool requestBuffers(uint32_t type, uint32_t count) {
        v4l2_requestbuffers req = {};
        req.count = count;
        req.type = type;
        req.memory = V4L2_MEMORY_DMABUF;
        if (xioctl(fd_, VIDIOC_REQBUFS, &req) < 0) {
            MSCL_ERROR("REQBUFS %u: %s", count, strerror(errno));
            return false;
        }
        return true;
    }

    void stop() {
        if (!streaming_) return;
        uint32_t type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
        xioctl(fd_, VIDIOC_STREAMOFF, &type);
        type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        xioctl(fd_, VIDIOC_STREAMOFF, &type);
        requestBuffers(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, 0);
        requestBuffers(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, 0);
        streaming_ = false;
    }

    bool configure(const Frame& src, const Frame& dst) {
        stop();
        if (!setFormat(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, src) || !setFormat(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, dst) ||
            !setCrop(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, src.rect) || !setCrop(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, dst.rect) ||
            !requestBuffers(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, 1) || !requestBuffers(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, 1)) {
            stop();
            return false;
        }
        uint32_t type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
        if (xioctl(fd_, VIDIOC_STREAMON, &type) < 0) {
            MSCL_ERROR("STREAMON src: %s", strerror(errno));
            return false;
        }
        streaming_ = true;
        type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        if (xioctl(fd_, VIDIOC_STREAMON, &type) < 0) {
            MSCL_ERROR("STREAMON dst: %s", strerror(errno));
            stop();
            return false;
        }
        src_ = src;
        dst_ = dst;
        configured_ = true;
        if (configures_++ < 4)
            __android_log_print(ANDROID_LOG_INFO, kTag, "%ux%u (%u,%u %ux%u) -> %ux%u (%u,%u %ux%u)", src.stride,
                                src.rows, src.rect.x, src.rect.y, src.rect.w, src.rect.h, dst.stride, dst.rows,
                                dst.rect.x, dst.rect.y, dst.rect.w, dst.rect.h);
        return true;
    }

    bool queue(uint32_t type, const Frame& f) {
        v4l2_plane planes[2] = {};
        v4l2_buffer buf = {};
        buf.type = type;
        buf.memory = V4L2_MEMORY_DMABUF;
        buf.index = 0;
        buf.m.planes = planes;
        buf.length = planesOf(f.format);
        const int side = type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
        for (uint32_t i = 0; i < buf.length; ++i) {
            const uint32_t size = dmabufSize(f.fd[i]);
            if (size < planeBytes_[side][i]) {
                MSCL_ERROR("%s plane %u: DMA-BUF of %u bytes, %u needed", side ? "src" : "dst", i, size,
                           planeBytes_[side][i]);
                return false;
            }
            planes[i].m.fd = f.fd[i];
            planes[i].length = size;
            planes[i].bytesused = side ? planeBytes_[side][i] : 0;
        }
        if (xioctl(fd_, VIDIOC_QBUF, &buf) < 0) {
            MSCL_ERROR("QBUF %s: %s", side ? "src" : "dst", strerror(errno));
            return false;
        }
        return true;
    }

    bool dequeue(uint32_t type, const Frame& f) {
        v4l2_plane planes[2] = {};
        v4l2_buffer buf = {};
        buf.type = type;
        buf.memory = V4L2_MEMORY_DMABUF;
        buf.m.planes = planes;
        buf.length = planesOf(f.format);
        if (xioctl(fd_, VIDIOC_DQBUF, &buf) < 0) {
            if (errno == EAGAIN) return false;  // not done yet
            MSCL_ERROR("DQBUF: %s", strerror(errno));
            failedJob_ = true;
            return true;
        }
        if (buf.flags & V4L2_BUF_FLAG_ERROR) {
            MSCL_ERROR("job failed (%ux%u -> %ux%u)", src_.rect.w, src_.rect.h, dst_.rect.w, dst_.rect.h);
            failedJob_ = true;
        }
        return true;
    }

    int fd_ = -1;
    bool failedOpen_ = false;
    bool configured_ = false;
    bool streaming_ = false;
    bool failedJob_ = false;
    bool flipKnown_ = false;  // flip_ is what the driver has (false before the first set and after a failure)
    bool qosSet_ = false;     // the frame rate was written since the last configuration
    bool qosFailed_ = false;  // the driver refused it: not tried again
    Flip flip_ = Flip::kNone;
    int configures_ = 0;
    Frame src_, dst_;
    uint32_t planeBytes_[2][2] = {};  // [capture, output][plane]
};

bool validFrame(const Frame& f, uint32_t minSize) {
    if (f.stride < minSize || f.rows < minSize || f.stride > kMax || f.rows > kMax) return false;
    if (f.rect.w < minSize || f.rect.h < minSize) return false;
    if (f.rect.x + f.rect.w > f.stride || f.rect.y + f.rect.h > f.rows) return false;
    if ((f.stride | f.rows | f.rect.x | f.rect.y | f.rect.w | f.rect.h) & 1) return false;  // 4:2:0
    for (int i = 0; i < planesOf(f.format); ++i)
        if (f.fd[i] < 0) return false;
    return true;
}

}  // namespace

bool ratioSupported(uint32_t in, uint32_t out) {
    return in > 0 && out > 0 && static_cast<uint64_t>(out) <= 8ull * in && static_cast<uint64_t>(in) <= 16ull * out;
}

namespace {

bool transform(const Frame& src, const Frame& dst, Flip flip, int timeoutMs) {
    if (!validFrame(src, kMinIn) || !validFrame(dst, kMinOut)) return false;
    if (!ratioSupported(src.rect.w, dst.rect.w) || !ratioSupported(src.rect.h, dst.rect.h)) return false;
    // A few contexts shared by the callers (no thread_local: it brings emulated TLS exports into
    // the adapter library): a free one already configured for these shapes, else the first free
    // one, else wait for the first. The preview's two passes (anchor to the virtual sink, that to
    // the app buffer) have different shapes: on one context every job reconfigured it
    // (STREAMOFF, REQBUFS, S_FMT, STREAMON; 23/12/2026).
    static Context contexts[kContexts];
    static std::mutex locks[kContexts];
    for (size_t i = 0; i < kContexts; ++i) {
        std::unique_lock lock(locks[i], std::try_to_lock);
        if (lock.owns_lock() && contexts[i].matches(src, dst)) return contexts[i].run(src, dst, flip, timeoutMs);
    }
    // A free context: one not streaming first (it keeps the others' configurations), then any.
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t i = 0; i < kContexts; ++i) {
            std::unique_lock lock(locks[i], std::try_to_lock);
            if (!lock.owns_lock()) continue;
            if (pass == 0 && contexts[i].configured()) continue;
            return contexts[i].run(src, dst, flip, timeoutMs);
        }
    }
    std::lock_guard lock(locks[0]);
    return contexts[0].run(src, dst, flip, timeoutMs);
}

}  // namespace

bool scale(const Frame& src, const Frame& dst, int timeoutMs) { return transform(src, dst, Flip::kNone, timeoutMs); }

bool mirror(const Frame& src, const Frame& dst, Flip flip, int timeoutMs) {
    if (src.fd[0] == dst.fd[0] || (src.fd[1] >= 0 && src.fd[1] == dst.fd[1])) return false;
    return transform(src, dst, flip, timeoutMs);
}

bool softwareForced() {
    static std::atomic<int64_t> checkedMs{-1000000};
    static std::atomic<bool> forced{false};
    const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now().time_since_epoch()).count();
    if (now - checkedMs.load() >= 1000) {
        const bool on = access("/data/vendor/camera/hyos_mscl_software", F_OK) == 0;
        if (on != forced.exchange(on))
            __android_log_print(ANDROID_LOG_INFO, kTag, "photo steps on the %s (hyos_mscl_software %s)",
                                on ? "CPU" : "MSCL", on ? "present" : "removed");
        checkedMs.store(now);
    }
    return forced.load();
}

}  // namespace hyos::mscl
