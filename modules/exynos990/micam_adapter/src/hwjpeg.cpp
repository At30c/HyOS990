// HyOS990: Exynos 990 SMFC hardware JPEG client (hwjpeg.h). By At30c, GPL-3.0-or-later.
#include "hwjpeg.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <atomic>
#include <cstring>

#include <android/log.h>

namespace hyos::smfc {
namespace {

constexpr char kTag[] = "HyosSmfc";
constexpr char kDevice[] = "/dev/video12";
constexpr uint32_t kMin = 16, kMax = 16368;
constexpr size_t kPage = 4096;
// The driver's private control (smfc-v4l2-ioctls.c): two 64-entry tables, luma then chroma.
constexpr uint32_t kCidQtables2 = V4L2_CID_JPEG_CLASS_BASE + 22;

std::atomic<int> gErrors{0};
constexpr int kErrorLogs = 20;  // failures logged per process, the rest are counted only
std::atomic<bool> gReported{false};

#define SMFC_ERROR(...)                                                        \
    do {                                                                       \
        if (gErrors.fetch_add(1) < kErrorLogs)                                 \
            __android_log_print(ANDROID_LOG_WARN, kTag, __VA_ARGS__);          \
    } while (0)

int xioctl(int fd, unsigned long request, void* arg) {
    int r;
    do {
        r = ioctl(fd, request, arg);
    } while (r < 0 && errno == EINTR);
    return r;
}

size_t pageAlign(size_t bytes) { return (bytes + kPage - 1) & ~(kPage - 1); }

// One compression: its own open of the device (an m2m context), closed at the end; the driver
// serializes the contexts on the hardware.
class Job {
public:
    explicit Job(const Request& r) : r_(r) {}
    ~Job() {
        if (fd_ < 0) return;
        if (streaming_) {
            uint32_t type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
            xioctl(fd_, VIDIOC_STREAMOFF, &type);
            type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            xioctl(fd_, VIDIOC_STREAMOFF, &type);
        }
        close(fd_);
    }

    size_t run(int timeoutMs) {
        fd_ = open(kDevice, O_RDWR | O_CLOEXEC | O_NONBLOCK);
        if (fd_ < 0) {
            SMFC_ERROR("open %s: %s", kDevice, strerror(errno));
            return 0;
        }
        if (!gReported.exchange(true)) {
            v4l2_capability cap = {};
            if (xioctl(fd_, VIDIOC_QUERYCAP, &cap) == 0)
                __android_log_print(ANDROID_LOG_INFO, kTag, "%s: %s (%s), device caps %#x", kDevice,
                                    reinterpret_cast<const char*>(cap.card), reinterpret_cast<const char*>(cap.driver),
                                    cap.device_caps);
        }
        if (!setFormat(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, V4L2_PIX_FMT_YUV420) ||
            !setFormat(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, V4L2_PIX_FMT_JPEG) || !setControls() ||
            !requestBuffers(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) || !requestBuffers(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) ||
            !queue(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) || !queue(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE))
            return 0;
        uint32_t type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
        if (xioctl(fd_, VIDIOC_STREAMON, &type) < 0) {
            SMFC_ERROR("STREAMON image: %s", strerror(errno));
            return 0;
        }
        streaming_ = true;
        type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        if (xioctl(fd_, VIDIOC_STREAMON, &type) < 0) {
            SMFC_ERROR("STREAMON stream: %s", strerror(errno));
            return 0;
        }
        pollfd p = {fd_, POLLIN | POLLOUT, 0};
        bool doneImage = false, doneStream = false;
        size_t length = 0;
        while (!doneImage || !doneStream) {
            const int ready = poll(&p, 1, timeoutMs);
            if (ready <= 0) {
                SMFC_ERROR("timeout after %d ms (%ux%u)", timeoutMs, r_.width, r_.height);
                return 0;
            }
            if (p.revents & POLLERR) {
                SMFC_ERROR("device error (%ux%u)", r_.width, r_.height);
                return 0;
            }
            if (!doneImage && (p.revents & POLLOUT)) doneImage = dequeue(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, nullptr);
            if (!doneStream && (p.revents & POLLIN)) doneStream = dequeue(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, &length);
        }
        if (failed_) return 0;
        if (length == 0 || length > r_.outBytes) {
            SMFC_ERROR("stream of %zu bytes for a buffer of %zu", length, r_.outBytes);
            return 0;
        }
        return length;
    }

private:
    bool setFormat(uint32_t type, uint32_t fourcc) {
        v4l2_format fmt = {};
        fmt.type = type;
        fmt.fmt.pix_mp.width = r_.width;
        fmt.fmt.pix_mp.height = r_.height;
        fmt.fmt.pix_mp.pixelformat = fourcc;
        fmt.fmt.pix_mp.num_planes = 1;
        fmt.fmt.pix_mp.field = V4L2_FIELD_ANY;
        if (xioctl(fd_, VIDIOC_S_FMT, &fmt) < 0) {
            SMFC_ERROR("S_FMT %s %ux%u: %s", fourcc == V4L2_PIX_FMT_JPEG ? "stream" : "image", r_.width, r_.height,
                       strerror(errno));
            return false;
        }
        if (fmt.fmt.pix_mp.pixelformat != fourcc) {
            SMFC_ERROR("S_FMT replaced %#x with %#x", fourcc, fmt.fmt.pix_mp.pixelformat);
            return false;
        }
        if (fourcc != V4L2_PIX_FMT_JPEG) imageBytes_ = fmt.fmt.pix_mp.plane_fmt[0].sizeimage;
        return true;
    }

    bool setControls() {
        v4l2_ext_control controls[2] = {};
        controls[0].id = V4L2_CID_JPEG_CHROMA_SUBSAMPLING;
        controls[0].value = V4L2_JPEG_CHROMA_SUBSAMPLING_420;
        controls[1].id = kCidQtables2;
        controls[1].size = sizeof(r_.qtables);
        controls[1].p_u8 = const_cast<uint8_t*>(&r_.qtables[0][0]);
        for (auto& control : controls) {
            v4l2_ext_controls set = {};
            set.which = V4L2_CTRL_WHICH_CUR_VAL;
            set.count = 1;
            set.controls = &control;
            if (xioctl(fd_, VIDIOC_S_EXT_CTRLS, &set) < 0) {
                SMFC_ERROR("control %#x: %s", control.id, strerror(errno));
                return false;
            }
        }
        return true;
    }

    bool requestBuffers(uint32_t type) {
        v4l2_requestbuffers req = {};
        req.count = 1;
        req.type = type;
        req.memory = V4L2_MEMORY_USERPTR;
        if (xioctl(fd_, VIDIOC_REQBUFS, &req) < 0 || req.count < 1) {
            SMFC_ERROR("REQBUFS %s: %s", type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE ? "image" : "stream",
                       strerror(errno));
            return false;
        }
        return true;
    }

    bool queue(uint32_t type) {
        v4l2_plane plane = {};
        v4l2_buffer buf = {};
        buf.type = type;
        buf.memory = V4L2_MEMORY_USERPTR;
        buf.index = 0;
        buf.m.planes = &plane;
        buf.length = 1;
        const bool image = type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
        if (image) {
            if (r_.yuvBytes < imageBytes_) {
                SMFC_ERROR("image buffer of %zu bytes, %u needed", r_.yuvBytes, imageBytes_);
                return false;
            }
            plane.m.userptr = reinterpret_cast<unsigned long>(r_.yuv);
            plane.length = static_cast<uint32_t>(r_.yuvBytes);
            plane.bytesused = imageBytes_;
        } else {
            plane.m.userptr = reinterpret_cast<unsigned long>(r_.out);
            plane.length = static_cast<uint32_t>(r_.outBytes);
        }
        if (xioctl(fd_, VIDIOC_QBUF, &buf) < 0) {
            SMFC_ERROR("QBUF %s: %s", image ? "image" : "stream", strerror(errno));
            return false;
        }
        return true;
    }

    // True once the buffer is back (done or failed); false while the job still runs.
    bool dequeue(uint32_t type, size_t* length) {
        v4l2_plane plane = {};
        v4l2_buffer buf = {};
        buf.type = type;
        buf.memory = V4L2_MEMORY_USERPTR;
        buf.m.planes = &plane;
        buf.length = 1;
        if (xioctl(fd_, VIDIOC_DQBUF, &buf) < 0) {
            if (errno == EAGAIN) return false;
            SMFC_ERROR("DQBUF: %s", strerror(errno));
            failed_ = true;
            return true;
        }
        if (buf.flags & V4L2_BUF_FLAG_ERROR) {
            SMFC_ERROR("job failed (%ux%u)", r_.width, r_.height);
            failed_ = true;
        }
        if (length != nullptr) *length = plane.bytesused;
        return true;
    }

    const Request& r_;
    int fd_ = -1;
    bool streaming_ = false;
    bool failed_ = false;
    uint32_t imageBytes_ = 0;
};

}  // namespace

size_t outputBytes(uint32_t width, uint32_t height) {
    return pageAlign(static_cast<size_t>(width) * height * 4 + (1u << 20));
}

bool sizeSupported(uint32_t width, uint32_t height) {
    return width >= kMin && height >= kMin && width <= kMax && height <= kMax && !((width | height) & 1);
}

size_t encode(const Request& request, int timeoutMs) {
    if (!sizeSupported(request.width, request.height) || request.yuv == nullptr || request.out == nullptr ||
        request.outBytes < outputBytes(request.width, request.height) ||
        request.yuvBytes < static_cast<size_t>(request.width) * request.height * 3 / 2 ||
        (reinterpret_cast<uintptr_t>(request.yuv) | reinterpret_cast<uintptr_t>(request.out)) & (kPage - 1))
        return 0;
    for (const auto& table : request.qtables)
        for (uint8_t v : table)
            if (v == 0) return 0;
    Job job(request);
    return job.run(timeoutMs);
}

}  // namespace hyos::smfc
