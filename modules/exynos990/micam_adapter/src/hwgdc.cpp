// HyOS990: Exynos 990 GDC client (hwgdc.h). By At30c, GPL-3.0-or-later.
#include "hwgdc.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include <android/log.h>

namespace hyos::gdc {

namespace {

constexpr char kTag[] = "HyosGdc";
constexpr char kName[] = "camerapp-gdc:m2m";
constexpr char kFallbackDevice[] = "/dev/video155";
// include/uapi/linux/videodev2_exynos_camera.h: V4L2_CID_CAMERAPP_BASE + 5.
constexpr uint32_t kGridControl = (V4L2_CTRL_CLASS_CAMERA | 0x4000) + 5;
constexpr uint32_t kMinW = 96, kMinH = 64, kMaxW = 8192, kMaxH = 6144;

// struct gdc_crop_param of camerapp-gdc.h (GRID_X_SIZE = GRID_Y_SIZE = 33 for v3.x), copied by the
// driver with copy_from_user(sizeof): the layout must match the kernel's exactly.
struct KernelCropParam {
    uint32_t sensor_num;
    uint32_t sensor_width;
    uint32_t sensor_height;
    uint32_t crop_start_x;
    uint32_t crop_start_y;
    uint32_t crop_width;
    uint32_t crop_height;
    bool is_crop_dzoom;
    bool is_scaled;
    bool use_calculated_grid;
    int32_t calculated_grid_x[kGridY][kGridX];
    int32_t calculated_grid_y[kGridY][kGridX];
    int32_t reserved[32];
};
static_assert(offsetof(KernelCropParam, is_crop_dzoom) == 28, "gdc_crop_param layout");
static_assert(offsetof(KernelCropParam, calculated_grid_x) == 32, "gdc_crop_param layout");
static_assert(sizeof(KernelCropParam) == 32 + 2 * kGridX * kGridY * 4 + 128, "gdc_crop_param size");

std::atomic<int> gErrors{0};
constexpr int kErrorLogs = 20;

#define GDC_ERROR(...)                                                         \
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

uint32_t dmabufSize(int fd) {
    const off_t size = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    return size > 0 ? static_cast<uint32_t>(size) : 0;
}

uint32_t fourccOf(Format f) { return f == Format::kNv21 ? V4L2_PIX_FMT_NV21 : V4L2_PIX_FMT_NV12; }

uint32_t bytesOf(const Frame& f) { return f.width * f.height * 3 / 2; }

// The device node whose V4L2 name is the GDC's (the number may change with the kernel).
std::string findDevice() {
    if (DIR* d = opendir("/sys/class/video4linux")) {
        while (dirent* e = readdir(d)) {
            if (strncmp(e->d_name, "video", 5) != 0) continue;
            char path[128], name[64] = {};
            snprintf(path, sizeof(path), "/sys/class/video4linux/%s/name", e->d_name);
            if (FILE* f = fopen(path, "re")) {
                if (fgets(name, sizeof(name), f) == nullptr) name[0] = 0;
                fclose(f);
            }
            if (strncmp(name, kName, strlen(kName)) == 0) {
                closedir(d);
                return std::string("/dev/") + e->d_name;
            }
        }
        closedir(d);
    }
    return kFallbackDevice;
}

class Context {
public:
    ~Context() {
        if (fd_ >= 0) {
            stop();
            close(fd_);
        }
    }

    bool run(const Frame& src, const Frame& dst, const Grid& grid, int timeoutMs) {
        if (fd_ < 0) {
            if (failedOpen_) return false;
            const std::string device = findDevice();
            fd_ = open(device.c_str(), O_RDWR | O_CLOEXEC | O_NONBLOCK);
            if (fd_ < 0) {
                failedOpen_ = true;
                GDC_ERROR("open %s: %s", device.c_str(), strerror(errno));
                return false;
            }
            __android_log_print(ANDROID_LOG_INFO, kTag, "%s opened", device.c_str());
        }
        if (!configured_ || !same(src, src_) || !same(dst, dst_)) {
            if (!configure(src, dst)) {
                configured_ = false;
                return false;
            }
        }
        // The warp of this job (read by the driver when the job starts).
        if (!setGrid(src, grid)) return false;
        if (!queue(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, src) || !queue(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, dst)) {
            stop();
            configured_ = false;
            return false;
        }
        pollfd p = {fd_, POLLIN | POLLOUT, 0};
        bool doneOut = false, doneCap = false;
        while (!doneOut || !doneCap) {
            const int r = poll(&p, 1, timeoutMs);
            if (r <= 0 || (p.revents & POLLERR)) {
                GDC_ERROR("%s after %d ms (%ux%u -> %ux%u)", r <= 0 ? "timeout" : "device error", timeoutMs, src.width,
                          src.height, dst.width, dst.height);
                stop();
                configured_ = false;
                return false;
            }
            if (!doneOut && (p.revents & POLLOUT)) doneOut = dequeue(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE);
            if (!doneCap && (p.revents & POLLIN)) doneCap = dequeue(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE);
        }
        if (failedJob_) {
            failedJob_ = false;
            stop();
            configured_ = false;
            return false;
        }
        return true;
    }

private:
    static bool same(const Frame& a, const Frame& b) {
        return a.format == b.format && a.width == b.width && a.height == b.height;
    }

    bool setFormat(uint32_t type, const Frame& f) {
        v4l2_format fmt = {};
        fmt.type = type;
        fmt.fmt.pix_mp.width = f.width;
        fmt.fmt.pix_mp.height = f.height;
        fmt.fmt.pix_mp.pixelformat = fourccOf(f.format);
        fmt.fmt.pix_mp.num_planes = 1;
        fmt.fmt.pix_mp.flags = 0;  // 8-bit samples, no SBWC compression
        if (xioctl(fd_, VIDIOC_S_FMT, &fmt) < 0) {
            GDC_ERROR("S_FMT %s %ux%u: %s", type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE ? "source" : "destination",
                      f.width, f.height, strerror(errno));
            return false;
        }
        return true;
    }

    bool request(uint32_t type, uint32_t count) {
        v4l2_requestbuffers req = {};
        req.count = count;
        req.type = type;
        req.memory = V4L2_MEMORY_DMABUF;
        if (xioctl(fd_, VIDIOC_REQBUFS, &req) < 0) {
            GDC_ERROR("REQBUFS %u: %s", count, strerror(errno));
            return false;
        }
        return true;
    }

    bool stream(uint32_t type, bool on) {
        int t = static_cast<int>(type);
        if (xioctl(fd_, on ? VIDIOC_STREAMON : VIDIOC_STREAMOFF, &t) < 0) {
            if (on) GDC_ERROR("STREAMON: %s", strerror(errno));
            return false;
        }
        return true;
    }

    void stop() {
        if (!streaming_) return;
        stream(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, false);
        stream(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, false);
        request(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, 0);
        request(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, 0);
        streaming_ = false;
    }

    bool configure(const Frame& src, const Frame& dst) {
        stop();
        if (!setFormat(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, src) || !setFormat(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, dst) ||
            !request(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, 1) || !request(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, 1)) {
            return false;
        }
        if (!stream(V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, true) || !stream(V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, true)) {
            streaming_ = true;
            stop();
            return false;
        }
        streaming_ = true;
        src_ = src;
        dst_ = dst;
        configured_ = true;
        return true;
    }

    bool setGrid(const Frame& src, const Grid& grid) {
        param_ = {};
        param_.sensor_num = 0;
        param_.sensor_width = src.width;
        param_.sensor_height = src.height;
        param_.crop_start_x = 0;
        param_.crop_start_y = 0;
        param_.crop_width = src.width;
        param_.crop_height = src.height;
        param_.use_calculated_grid = true;
        memcpy(param_.calculated_grid_x, grid.dx, sizeof(grid.dx));
        memcpy(param_.calculated_grid_y, grid.dy, sizeof(grid.dy));
        v4l2_ext_control control = {};
        control.id = kGridControl;
        control.size = sizeof(param_);
        control.ptr = &param_;
        v4l2_ext_controls controls = {};
        controls.which = 0;
        controls.count = 1;
        controls.controls = &control;
        if (xioctl(fd_, VIDIOC_S_EXT_CTRLS, &controls) < 0) {
            GDC_ERROR("S_EXT_CTRLS grid: %s", strerror(errno));
            return false;
        }
        return true;
    }

    bool queue(uint32_t type, const Frame& f) {
        v4l2_plane plane = {};
        plane.m.fd = f.fd;
        plane.length = dmabufSize(f.fd);
        plane.bytesused = bytesOf(f);
        if (plane.length < plane.bytesused) {
            GDC_ERROR("buffer of %u bytes for a %ux%u frame", plane.length, f.width, f.height);
            return false;
        }
        v4l2_buffer buf = {};
        buf.type = type;
        buf.memory = V4L2_MEMORY_DMABUF;
        buf.index = 0;
        buf.length = 1;
        buf.m.planes = &plane;
        if (xioctl(fd_, VIDIOC_QBUF, &buf) < 0) {
            GDC_ERROR("QBUF %s: %s", type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE ? "source" : "destination",
                      strerror(errno));
            return false;
        }
        return true;
    }

    bool dequeue(uint32_t type) {
        v4l2_plane plane = {};
        v4l2_buffer buf = {};
        buf.type = type;
        buf.memory = V4L2_MEMORY_DMABUF;
        buf.length = 1;
        buf.m.planes = &plane;
        if (xioctl(fd_, VIDIOC_DQBUF, &buf) < 0) {
            if (errno == EAGAIN) return false;
            GDC_ERROR("DQBUF: %s", strerror(errno));
            failedJob_ = true;
            return true;
        }
        if (buf.flags & V4L2_BUF_FLAG_ERROR) {
            GDC_ERROR("job error");
            failedJob_ = true;
        }
        return true;
    }

    int fd_ = -1;
    bool failedOpen_ = false;
    bool configured_ = false;
    bool streaming_ = false;
    bool failedJob_ = false;
    Frame src_, dst_;
    KernelCropParam param_ = {};
};

std::mutex gLock;
Context gContext;

bool sizeOk(const Frame& f) {
    return f.fd >= 0 && f.width >= kMinW && f.height >= kMinH && f.width <= kMaxW && f.height <= kMaxH;
}

}  // namespace

bool warp(const Frame& src, const Frame& dst, const Grid& grid, int timeoutMs) {
    if (!sizeOk(src) || !sizeOk(dst) || (dst.width & 3) != 0 || (dst.height & 1) != 0 || dst.width < src.width ||
        dst.height < src.height || dst.width > 2 * src.width || dst.height > 2 * src.height) {
        GDC_ERROR("refused %ux%u -> %ux%u", src.width, src.height, dst.width, dst.height);
        return false;
    }
    std::lock_guard lock(gLock);
    return gContext.run(src, dst, grid, timeoutMs);
}

}  // namespace hyos::gdc
