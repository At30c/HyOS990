// HyOS990 Wi-Fi Display source session: H.264 encoder on the Exynos MFC. By At30c,
// GPL-3.0-or-later. Control order and values follow the MFC driver in the kernel tree and the
// LineageOS Exynos WFD encoder parameters (hardware/samsung_slsi-linaro, Apache-2.0), rewritten.
#include "MfcEncoder.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

#include "Log.h"

// ION uapi of the Exynos 4.19 kernel (drivers/staging/android/uapi/ion.h).
struct hyos_ion_allocation_data {
    uint64_t len;
    uint32_t heap_id_mask;
    uint32_t flags;
    uint32_t fd;
    uint32_t unused;
};
struct hyos_ion_heap_data {
    char name[32];
    uint32_t type;
    uint32_t heap_id;
    uint32_t size;
    uint32_t heap_flags;
    uint32_t reserved2;
};
struct hyos_ion_heap_query {
    uint32_t cnt;
    uint32_t reserved0;
    uint64_t heaps;
    uint32_t reserved1;
    uint32_t reserved2;
};
#define HYOS_ION_IOC_ALLOC _IOWR('I', 0, struct hyos_ion_allocation_data)
#define HYOS_ION_IOC_HEAP_QUERY _IOWR('I', 8, struct hyos_ion_heap_query)

// Exynos MFC controls and formats (exynos_mfc_media.h of the kernel tree).
#define HYOS_MFC_BASE (V4L2_CTRL_CLASS_MPEG | 0x2000)
#define HYOS_CID_H264_RC_FRAME_RATE (HYOS_MFC_BASE + 21)
#define HYOS_CID_H264_PREPEND_SPSPPS_TO_IDR (HYOS_MFC_BASE + 46)
#define HYOS_CID_H264_VUI_RESTRICTION_ENABLE (HYOS_MFC_BASE + 106)
#define HYOS_PIX_FMT_RGB32X v4l2_fourcc('R', 'G', 'B', 'X')

namespace hyos::wfd {

namespace {
constexpr int kInBuffers = 8;
constexpr int kOutBuffers = 4;
constexpr size_t kOutSize = 2 * 1024 * 1024;
constexpr const char* kNode = "/dev/video7";  // EXYNOS_VIDEONODE_MFC_ENC

int xioctl(int fd, unsigned long req, void* arg) {
    int r;
    do r = ioctl(fd, req, arg);
    while (r < 0 && errno == EINTR);
    return r;
}
}  // namespace

MfcEncoder::~MfcEncoder() { close(); }

int MfcEncoder::allocIon(size_t size) {
    hyos_ion_allocation_data a{};
    a.len = size;
    a.heap_id_mask = mIonHeapMask;
    a.flags = 0;  // uncached: the CPU reads what the MFC wrote without a cache sync
    if (xioctl(mIon, HYOS_ION_IOC_ALLOC, &a) < 0) {
        ALOGE("mfc: ION alloc %zu: %s", size, strerror(errno));
        return -1;
    }
    return static_cast<int>(a.fd);
}

bool MfcEncoder::setControls() {
    const Config& c = mConfig;
    struct {
        uint32_t id;
        int32_t value;
    } list[] = {
            {V4L2_CID_MPEG_VIDEO_GOP_SIZE, c.gop},
            {V4L2_CID_MPEG_VIDEO_MULTI_SLICE_MODE, 0},
            {V4L2_CID_MPEG_VIDEO_CYCLIC_INTRA_REFRESH_MB, 0},
            {V4L2_CID_MPEG_MFC51_VIDEO_PADDING, 0},
            {V4L2_CID_MPEG_VIDEO_FRAME_RC_ENABLE, 1},
            {V4L2_CID_MPEG_VIDEO_MB_RC_ENABLE, 1},
            {V4L2_CID_MPEG_VIDEO_BITRATE, c.bitrate},
            {V4L2_CID_MPEG_VIDEO_H264_I_FRAME_QP, 30},
            {V4L2_CID_MPEG_VIDEO_H264_P_FRAME_QP, 30},
            {V4L2_CID_MPEG_VIDEO_H264_MAX_QP, 51},
            {V4L2_CID_MPEG_VIDEO_H264_MIN_QP, 10},
            {V4L2_CID_MPEG_MFC51_VIDEO_RC_REACTION_COEFF, 10},  // CBR, as the WFD encoder
            {V4L2_CID_MPEG_VIDEO_H264_PROFILE,
             c.high ? V4L2_MPEG_VIDEO_H264_PROFILE_CONSTRAINED_HIGH
                    : V4L2_MPEG_VIDEO_H264_PROFILE_CONSTRAINED_BASELINE},
            {V4L2_CID_MPEG_VIDEO_H264_LEVEL, c.levelV4l2},
            {V4L2_CID_MPEG_MFC51_VIDEO_H264_NUM_REF_PIC_FOR_P, 1},
            {V4L2_CID_MPEG_VIDEO_B_FRAMES, 0},
            {V4L2_CID_MPEG_VIDEO_H264_LOOP_FILTER_MODE, 0},
            {V4L2_CID_MPEG_VIDEO_H264_ENTROPY_MODE,
             c.high ? V4L2_MPEG_VIDEO_H264_ENTROPY_MODE_CABAC : V4L2_MPEG_VIDEO_H264_ENTROPY_MODE_CAVLC},
            {V4L2_CID_MPEG_VIDEO_H264_8X8_TRANSFORM, c.high ? 1 : 0},  // high only
            {HYOS_CID_H264_RC_FRAME_RATE, c.fps},
            {V4L2_CID_MPEG_MFC51_VIDEO_H264_ADAPTIVE_RC_DARK, 1},
            {V4L2_CID_MPEG_MFC51_VIDEO_H264_ADAPTIVE_RC_SMOOTH, 1},
            {V4L2_CID_MPEG_MFC51_VIDEO_H264_ADAPTIVE_RC_STATIC, 1},
            {V4L2_CID_MPEG_MFC51_VIDEO_H264_ADAPTIVE_RC_ACTIVITY, 1},
            {V4L2_CID_MPEG_VIDEO_GOP_CLOSURE, 1},
            {V4L2_CID_MPEG_VIDEO_HEADER_MODE, V4L2_MPEG_VIDEO_HEADER_MODE_JOINED_WITH_1ST_FRAME},
            {V4L2_CID_MPEG_MFC51_VIDEO_FRAME_SKIP_MODE,
             V4L2_MPEG_MFC51_VIDEO_FRAME_SKIP_MODE_DISABLED},
            {HYOS_CID_H264_VUI_RESTRICTION_ENABLE, 1},
    };
    // One control at a time: a refused control is logged instead of failing the whole set.
    for (const auto& e : list) {
        v4l2_ext_control ctrl{};
        ctrl.id = e.id;
        ctrl.value = e.value;
        v4l2_ext_controls ctrls{};
        ctrls.ctrl_class = V4L2_CTRL_CLASS_MPEG;
        ctrls.count = 1;
        ctrls.controls = &ctrl;
        if (xioctl(mFd, VIDIOC_S_EXT_CTRLS, &ctrls) < 0)
            ALOGW("mfc: control 0x%x=%d refused: %s", e.id, e.value, strerror(errno));
    }
    // SPS/PPS before every IDR, so a sink that missed the start or asked for an IDR can decode.
    v4l2_control prepend{HYOS_CID_H264_PREPEND_SPSPPS_TO_IDR, 1};
    if (xioctl(mFd, VIDIOC_S_CTRL, &prepend) < 0)
        ALOGW("mfc: prepend SPS/PPS refused: %s", strerror(errno));
    return true;
}

bool MfcEncoder::open(const Config& config) {
    std::lock_guard<std::mutex> lock(mLock);
    mConfig = config;
    mFd = ::open(kNode, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (mFd < 0) {
        ALOGE("mfc: open %s: %s", kNode, strerror(errno));
        return false;
    }
    mIon = ::open("/dev/ion", O_RDONLY | O_CLOEXEC);
    if (mIon < 0) {
        ALOGE("mfc: open /dev/ion: %s", strerror(errno));
        return false;
    }
    hyos_ion_heap_data heaps[32]{};
    hyos_ion_heap_query q{};
    q.cnt = 32;
    q.heaps = reinterpret_cast<uintptr_t>(heaps);
    if (xioctl(mIon, HYOS_ION_IOC_HEAP_QUERY, &q) == 0) {
        for (uint32_t i = 0; i < q.cnt; i++) {
            if (heaps[i].type == 0 && !mIonHeapMask) {  // ION_HEAP_TYPE_SYSTEM
                mIonHeapMask = 1u << heaps[i].heap_id;
                ALOGI("mfc: ION heap '%s' id %u", heaps[i].name, heaps[i].heap_id);
            }
        }
    }
    if (!mIonHeapMask) mIonHeapMask = 1;

    v4l2_capability cap{};
    if (xioctl(mFd, VIDIOC_QUERYCAP, &cap) == 0)
        ALOGI("mfc: %s (%s) caps 0x%x", cap.card, cap.driver, cap.device_caps);

    setControls();

    v4l2_format src{};
    src.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    src.fmt.pix_mp.pixelformat = HYOS_PIX_FMT_RGB32X;  // RGBX8888: gralloc RGBA_8888 byte order
    src.fmt.pix_mp.width = config.width;
    src.fmt.pix_mp.height = config.height;
    src.fmt.pix_mp.num_planes = 1;
    src.fmt.pix_mp.plane_fmt[0].bytesperline = config.stride * 4;
    if (xioctl(mFd, VIDIOC_S_FMT, &src) < 0) {
        ALOGE("mfc: S_FMT RGBX %dx%d: %s", config.width, config.height, strerror(errno));
        return false;
    }
    v4l2_format dst{};
    dst.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    dst.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_H264;
    dst.fmt.pix_mp.width = config.width;  // checked against the 32x32 minimum
    dst.fmt.pix_mp.height = config.height;
    dst.fmt.pix_mp.num_planes = 1;
    dst.fmt.pix_mp.plane_fmt[0].sizeimage = kOutSize;
    if (xioctl(mFd, VIDIOC_S_FMT, &dst) < 0) {
        ALOGE("mfc: S_FMT bitstream: %s", strerror(errno));
        return false;
    }

    v4l2_requestbuffers req{};
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_DMABUF;
    req.count = kOutBuffers;
    if (xioctl(mFd, VIDIOC_REQBUFS, &req) < 0) {
        ALOGE("mfc: REQBUFS bitstream: %s", strerror(errno));
        return false;
    }
    ALOGI("mfc: %u bitstream buffers", req.count);
    req = {};
    req.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    req.memory = V4L2_MEMORY_DMABUF;
    req.count = kInBuffers;
    if (xioctl(mFd, VIDIOC_REQBUFS, &req) < 0) {
        ALOGE("mfc: REQBUFS frames: %s", strerror(errno));
        return false;
    }
    mInCount = req.count ? static_cast<int>(req.count) : 1;
    ALOGI("mfc: %d frame buffers", mInCount);

    mOut.resize(kOutBuffers);
    for (int i = 0; i < kOutBuffers; i++) {
        OutBuf& b = mOut[i];
        b.fd = allocIon(kOutSize);
        if (b.fd < 0) return false;
        b.size = kOutSize;
        b.map = mmap(nullptr, kOutSize, PROT_READ, MAP_SHARED, b.fd, 0);
        if (b.map == MAP_FAILED) {
            b.map = nullptr;
            ALOGE("mfc: mmap bitstream: %s", strerror(errno));
            return false;
        }
        if (!queueOut(i)) return false;
    }
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(mFd, VIDIOC_STREAMON, &type) < 0) {
        ALOGE("mfc: STREAMON bitstream: %s", strerror(errno));
        return false;
    }
    type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    if (xioctl(mFd, VIDIOC_STREAMON, &type) < 0) {
        ALOGE("mfc: STREAMON frames: %s", strerror(errno));
        return false;
    }
    mIdrPending = true;
    ALOGI("mfc: encoder ready %dx%d stride %d @%d fps, %d bit/s, %s, level %d", config.width,
          config.height, config.stride, config.fps, config.bitrate,
          config.high ? "constrained high" : "constrained baseline", config.levelV4l2);
    return true;
}

bool MfcEncoder::queueOut(int index) {
    v4l2_plane plane{};
    plane.m.fd = mOut[index].fd;
    plane.length = mOut[index].size;
    v4l2_buffer buf{};
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    buf.memory = V4L2_MEMORY_DMABUF;
    buf.index = index;
    buf.length = 1;
    buf.m.planes = &plane;
    if (xioctl(mFd, VIDIOC_QBUF, &buf) < 0) {
        ALOGE("mfc: QBUF bitstream %d: %s", index, strerror(errno));
        return false;
    }
    return true;
}

bool MfcEncoder::encode(int dmabufFd, size_t dmabufSize, int64_t timeUs, bool forceIdr,
                        const Sink& sink) {
    std::lock_guard<std::mutex> lock(mLock);
    if (mFd < 0) return false;
    if (forceIdr || mIdrPending) {
        v4l2_control idr{V4L2_CID_MPEG_MFC51_VIDEO_FORCE_FRAME_TYPE,
                         V4L2_MPEG_MFC51_VIDEO_FORCE_FRAME_TYPE_I_FRAME};
        if (xioctl(mFd, VIDIOC_S_CTRL, &idr) < 0)
            ALOGW("mfc: force IDR refused: %s", strerror(errno));
        mIdrPending = false;
    }

    int index = mNextIn;
    mNextIn = (mNextIn + 1) % mInCount;
    v4l2_plane plane{};
    plane.m.fd = dmabufFd;
    plane.length = dmabufSize;
    plane.bytesused = 0;  // the driver takes the whole plane
    v4l2_buffer in{};
    in.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    in.memory = V4L2_MEMORY_DMABUF;
    in.index = index;
    in.length = 1;
    in.m.planes = &plane;
    in.timestamp.tv_sec = timeUs / 1000000;
    in.timestamp.tv_usec = timeUs % 1000000;
    if (xioctl(mFd, VIDIOC_QBUF, &in) < 0) {
        ALOGE("mfc: QBUF frame: %s", strerror(errno));
        return false;
    }

    // The MFC poll only reports the frame queue ("wait source buffer" once it is empty), so both
    // queues are dequeued without blocking and the wait is a short poll on the frame side.
    bool inDone = false, gotStream = false;
    for (int waited = 0; (!inDone || !gotStream) && waited < 500;) {
        if (!inDone) {
            pollfd p{mFd, POLLOUT, 0};
            poll(&p, 1, 5);
        } else {
            usleep(1000);
        }
        waited += inDone ? 1 : 5;
        if (!gotStream) {
            v4l2_plane op{};
            v4l2_buffer out{};
            out.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            out.memory = V4L2_MEMORY_DMABUF;
            out.length = 1;
            out.m.planes = &op;
            if (xioctl(mFd, VIDIOC_DQBUF, &out) == 0) {
                if (mFrames < 3) ALOGI("mfc: DQBUF bitstream %u bytesused %u offset %u flags 0x%x", out.index, op.bytesused, op.data_offset, out.flags);
                if (op.bytesused > 0 && out.index < mOut.size()) {
                    bool key = out.flags & V4L2_BUF_FLAG_KEYFRAME;
                    const uint8_t* data = static_cast<const uint8_t*>(mOut[out.index].map) +
                                          op.data_offset;
                    if (mFrames < 3 || key)
                        ALOGI("mfc: AU #%llu %u bytes%s", (unsigned long long)mFrames,
                              op.bytesused, key ? " (IDR)" : "");
                    mFrames++;
                    sink(data, op.bytesused - op.data_offset, timeUs, key);
                    gotStream = true;
                }
                queueOut(out.index);
            }
        }
        if (!inDone) {
            v4l2_plane ip{};
            v4l2_buffer done{};
            done.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
            done.memory = V4L2_MEMORY_DMABUF;
            done.length = 1;
            done.m.planes = &ip;
            if (xioctl(mFd, VIDIOC_DQBUF, &done) == 0) inDone = true;
        }
    }
    if (!inDone) ALOGW("mfc: frame %d not released by the encoder in time", index);
    return inDone;
}

void MfcEncoder::close() {
    std::lock_guard<std::mutex> lock(mLock);
    if (mFd >= 0) {
        int type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
        xioctl(mFd, VIDIOC_STREAMOFF, &type);
        type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        xioctl(mFd, VIDIOC_STREAMOFF, &type);
        v4l2_requestbuffers req{};
        req.memory = V4L2_MEMORY_DMABUF;
        req.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
        xioctl(mFd, VIDIOC_REQBUFS, &req);
        req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        xioctl(mFd, VIDIOC_REQBUFS, &req);
    }
    for (auto& b : mOut) {
        if (b.map) munmap(b.map, b.size);
        if (b.fd >= 0) ::close(b.fd);
    }
    mOut.clear();
    if (mFd >= 0) ::close(mFd);
    if (mIon >= 0) ::close(mIon);
    mFd = mIon = -1;
}

}  // namespace hyos::wfd

namespace hyos::wfd {

// Device check without a sink: encodes moving RGBA bars from an ION buffer and writes the
// Annex B stream to path (vendor.qti...-service.hyos990 --enc-test <path>).
int encoderSelfTest(const char* path, int frames) {
    MfcEncoder::Config config;
    MfcEncoder enc;
    if (!enc.open(config)) return 1;
    int ion = ::open("/dev/ion", O_RDONLY | O_CLOEXEC);
    size_t size = static_cast<size_t>(config.stride) * 1088 * 4 + 4096;
    hyos_ion_allocation_data a{};
    a.len = size;
    a.heap_id_mask = 1;
    if (ion < 0 || xioctl(ion, HYOS_ION_IOC_ALLOC, &a) < 0) {
        fprintf(stderr, "ION alloc failed: %s\n", strerror(errno));
        return 1;
    }
    int fd = a.fd;
    auto* px = static_cast<uint32_t*>(mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
    if (px == MAP_FAILED) return 1;
    FILE* out = fopen(path, "wb");
    if (!out) return 1;
    size_t total = 0;
    int encoded = 0;
    for (int f = 0; f < frames; f++) {
        for (int y = 0; y < config.height; y++)
            for (int x = 0; x < config.width; x++) {
                int bar = ((x + f * 16) / 240) & 7;
                uint8_t r = (bar & 1) ? 255 : 0, g = (bar & 2) ? 255 : 0, b = (bar & 4) ? 255 : 0;
                px[y * config.stride + x] = r | (g << 8) | (b << 16) | 0xff000000u;  // RGBA bytes
            }
        int64_t t = f * 33333LL;
        bool ok = enc.encode(fd, size, t, false, [&](const uint8_t* d, size_t n, int64_t, bool key) {
            fwrite(d, 1, n, out);
            total += n;
            encoded++;
            if (f < 3 || key) printf("frame %d: %zu bytes%s\n", f, n, key ? " IDR" : "");
        });
        if (!ok) printf("frame %d: not released\n", f);
    }
    fclose(out);
    printf("%d access units, %zu bytes\n", encoded, total);
    return encoded ? 0 : 1;
}

}  // namespace hyos::wfd
