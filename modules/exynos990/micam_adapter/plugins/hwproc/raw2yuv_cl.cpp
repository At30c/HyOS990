// HyOS990: OpenCL backend of the RAW to YUV development (raw2yuv.h), for the Mali GPU of the
// Exynos 990. The vendor libOpenCL.so (a link to the Mali driver libGLES_mali.so) is loaded at
// run time, so the plugin still loads where there is none. The kernels follow raw2yuv_cpu.cpp
// step for step (same formulas, same order).
// Headers: Khronos OpenCL-Headers (Apache-2.0, scripts/dependencies.sh).
// By At30c, GPL-3.0-or-later.
#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl.h>
#include <dlfcn.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "raw2yuv.h"

namespace hyos::raw2yuv {
namespace {

const char kSource[] = R"CL(
__constant int kColour[16] = {0, 1, 2, 3, 1, 0, 3, 2, 1, 3, 0, 2, 3, 1, 2, 0};
inline int channelOf(int cfa, int x, int y) { return kColour[(cfa & 3) * 4 + (((y & 1) << 1) | (x & 1))]; }
inline int mirror(int v, int size) { return v < 0 ? -v : (v >= size ? 2 * (size - 1) - v : v); }

// params: black[4], range[4] (white - black), gains[4], ccm[9].
__kernel void balance(__global const ushort* raw, int stride, int width, int height, int cfa,
                      __global const float* params, __global const float* lsc, int lw, int lh,
                      __global float* out) {
    const int x = get_global_id(0), y = get_global_id(1);
    if (x >= width || y >= height) return;
    const int c = channelOf(cfa, x, y);
    float v = ((float)raw[y * stride + x] - params[c]) / params[4 + c];
    float s = 1.0f;
    if (lw >= 2 && lh >= 2) {
        const float gx = (float)x * (lw - 1) / (width - 1);
        const float gy = (float)y * (lh - 1) / (height - 1);
        const int ix = min((int)gx, lw - 2), iy = min((int)gy, lh - 2);
        const float fx = gx - ix, fy = gy - iy;
        const float top = lsc[(iy * lw + ix) * 4 + c] * (1 - fx) + lsc[(iy * lw + ix + 1) * 4 + c] * fx;
        const float bottom = lsc[((iy + 1) * lw + ix) * 4 + c] * (1 - fx) + lsc[((iy + 1) * lw + ix + 1) * 4 + c] * fx;
        s = top * (1 - fy) + bottom * fy;
    }
    v *= s * params[8 + c];
    out[y * width + x] = clamp(v, 0.0f, 1.0f);
}

#define P(dx, dy) bal[mirror(y + (dy), height) * width + mirror(x + (dx), width)]

inline float3 demosaic(__global const float* bal, int width, int height, int cfa, int x, int y) {
    const int c = channelOf(cfa, x, y);
    const float c0 = P(0, 0);
    float3 rgb;
    if (c == 1 || c == 2) {
        const float diagonal = P(-1, -1) + P(1, -1) + P(-1, 1) + P(1, 1);
        const float row = (5 * c0 - diagonal - P(-2, 0) - P(2, 0) + 0.5f * (P(0, -2) + P(0, 2)) +
                           4 * (P(-1, 0) + P(1, 0))) / 8;
        const float column = (5 * c0 - diagonal - P(0, -2) - P(0, 2) + 0.5f * (P(-2, 0) + P(2, 0)) +
                              4 * (P(0, -1) + P(0, 1))) / 8;
        const bool redOnRow = channelOf(cfa, x + 1, y) == 0;
        rgb = (float3)(redOnRow ? row : column, c0, redOnRow ? column : row);
    } else {
        const float cross = P(-1, 0) + P(1, 0) + P(0, -1) + P(0, 1);
        const float far = P(-2, 0) + P(2, 0) + P(0, -2) + P(0, 2);
        const float diagonal = P(-1, -1) + P(1, -1) + P(-1, 1) + P(1, 1);
        const float green = (4 * c0 + 2 * cross - far) / 8;
        const float other = (6 * c0 + 2 * diagonal - 1.5f * far) / 8;
        rgb = (float3)(c == 0 ? c0 : other, green, c == 0 ? other : c0);
    }
    return fmax(rgb, (float3)(0.0f));
}

inline float toneOf(__global const float* tone, int n, float v) {
    const float t = clamp(v, 0.0f, 1.0f) * (n - 1);
    const int i = min((int)t, n - 2);
    const float f = t - i;
    return tone[i] * (1 - f) + tone[i + 1] * f;
}

inline uchar byteOf(float v) { return (uchar)clamp((int)(v + 0.5f), 0, 255); }

// The local tone gain at (x, y): gw x gh points over the whole frame (raw2yuv.h, gainAt).
inline float gainAt(__global const float* gm, int gw, int gh, int width, int height, float x, float y) {
    if (gw < 2 || gh < 2) return 1.0f;
    const float gx = clamp(x * (gw - 1) / (width - 1), 0.0f, (float)(gw - 1));
    const float gy = clamp(y * (gh - 1) / (height - 1), 0.0f, (float)(gh - 1));
    const int ix = min((int)gx, gw - 2), iy = min((int)gy, gh - 2);
    const float fx = gx - ix, fy = gy - iy;
    const float top = gm[iy * gw + ix] * (1 - fx) + gm[iy * gw + ix + 1] * fx;
    const float bottom = gm[(iy + 1) * gw + ix] * (1 - fx) + gm[(iy + 1) * gw + ix + 1] * fx;
    return top * (1 - fy) + bottom * fy;
}

__kernel void develop(__global const float* bal, int width, int height, int cfa,
                      __global const float* params, __global const float* tone, int toneN,
                      __global uchar* yOut, __global uchar* uvOut, int vu,
                      __global const float* gm, int gw, int gh) {
    const int bx = get_global_id(0), by = get_global_id(1);
    if (bx >= width / 2 || by >= height / 2) return;
    __global const float* m = params + 12;
    const float lg = gainAt(gm, gw, gh, width, height, bx * 2 + 0.5f, by * 2 + 0.5f);
    float cb = 0, cr = 0;
    for (int k = 0; k < 4; ++k) {
        const int x = bx * 2 + (k & 1), y = by * 2 + (k >> 1);
        const float3 rgb = demosaic(bal, width, height, cfa, x, y);
        const float r = toneOf(tone, toneN, (m[0] * rgb.x + m[1] * rgb.y + m[2] * rgb.z) * lg);
        const float g = toneOf(tone, toneN, (m[3] * rgb.x + m[4] * rgb.y + m[5] * rgb.z) * lg);
        const float b = toneOf(tone, toneN, (m[6] * rgb.x + m[7] * rgb.y + m[8] * rgb.z) * lg);
        yOut[y * width + x] = byteOf(255.0f * (0.299f * r + 0.587f * g + 0.114f * b));
        cb += -0.168736f * r - 0.331264f * g + 0.5f * b;
        cr += 0.5f * r - 0.418688f * g - 0.081312f * b;
    }
    const uchar u = byteOf(128.0f + 255.0f * cb / 4), v = byteOf(128.0f + 255.0f * cr / 4);
    uvOut[by * width + bx * 2] = vu ? v : u;
    uvOut[by * width + bx * 2 + 1] = vu ? u : v;
}
)CL";

// The OpenCL 1.2 entry points used, resolved from the vendor library.
struct Api {
#define CL_FN(name) decltype(&::name) name = nullptr;
    CL_FN(clGetPlatformIDs) CL_FN(clGetDeviceIDs) CL_FN(clGetDeviceInfo) CL_FN(clCreateContext)
    CL_FN(clCreateCommandQueue) CL_FN(clCreateProgramWithSource) CL_FN(clBuildProgram)
    CL_FN(clGetProgramBuildInfo) CL_FN(clCreateKernel) CL_FN(clCreateBuffer) CL_FN(clSetKernelArg)
    CL_FN(clEnqueueNDRangeKernel) CL_FN(clEnqueueWriteBuffer) CL_FN(clEnqueueReadBuffer) CL_FN(clFinish)
    CL_FN(clReleaseMemObject) CL_FN(clReleaseKernel) CL_FN(clReleaseProgram)
    CL_FN(clReleaseCommandQueue) CL_FN(clReleaseContext)
#undef CL_FN
};

std::string gError;

class OpenCl final : public Raw2Yuv {
public:
    ~OpenCl() override {
        releaseBuffers();
        if (api_.clReleaseKernel != nullptr) {
            if (balance_ != nullptr) api_.clReleaseKernel(balance_);
            if (develop_ != nullptr) api_.clReleaseKernel(develop_);
            if (program_ != nullptr) api_.clReleaseProgram(program_);
            if (queue_ != nullptr) api_.clReleaseCommandQueue(queue_);
            if (context_ != nullptr) api_.clReleaseContext(context_);
        }
        if (library_ != nullptr) dlclose(library_);
    }

    const char* name() const override { return name_.c_str(); }

    bool init() {
        library_ = dlopen("libOpenCL.so", RTLD_NOW | RTLD_LOCAL);
        if (library_ == nullptr) return fail(std::string("dlopen libOpenCL.so: ") + dlerror());
#define CL_LOAD(fn)                                                         \
    api_.fn = reinterpret_cast<decltype(api_.fn)>(dlsym(library_, #fn));    \
    if (api_.fn == nullptr) return fail("libOpenCL.so has no " #fn);
        CL_LOAD(clGetPlatformIDs) CL_LOAD(clGetDeviceIDs) CL_LOAD(clGetDeviceInfo) CL_LOAD(clCreateContext)
        CL_LOAD(clCreateCommandQueue) CL_LOAD(clCreateProgramWithSource) CL_LOAD(clBuildProgram)
        CL_LOAD(clGetProgramBuildInfo) CL_LOAD(clCreateKernel) CL_LOAD(clCreateBuffer) CL_LOAD(clSetKernelArg)
        CL_LOAD(clEnqueueNDRangeKernel) CL_LOAD(clEnqueueWriteBuffer) CL_LOAD(clEnqueueReadBuffer)
        CL_LOAD(clFinish) CL_LOAD(clReleaseMemObject) CL_LOAD(clReleaseKernel) CL_LOAD(clReleaseProgram)
        CL_LOAD(clReleaseCommandQueue) CL_LOAD(clReleaseContext)
#undef CL_LOAD
        cl_platform_id platform;
        cl_uint count = 0;
        if (api_.clGetPlatformIDs(1, &platform, &count) != CL_SUCCESS || count == 0) return fail("no OpenCL platform");
        if (api_.clGetDeviceIDs(platform, CL_DEVICE_TYPE_GPU, 1, &device_, &count) != CL_SUCCESS || count == 0) {
            return fail("no OpenCL GPU device");
        }
        char device[128] = {};
        api_.clGetDeviceInfo(device_, CL_DEVICE_NAME, sizeof(device) - 1, device, nullptr);
        name_ = std::string("opencl ") + device;
        cl_int err;
        context_ = api_.clCreateContext(nullptr, 1, &device_, nullptr, nullptr, &err);
        if (context_ == nullptr) return fail("clCreateContext: " + std::to_string(err));
        queue_ = api_.clCreateCommandQueue(context_, device_, 0, &err);
        if (queue_ == nullptr) return fail("clCreateCommandQueue: " + std::to_string(err));
        const char* source = kSource;
        program_ = api_.clCreateProgramWithSource(context_, 1, &source, nullptr, &err);
        if (program_ == nullptr) return fail("clCreateProgramWithSource: " + std::to_string(err));
        if (api_.clBuildProgram(program_, 1, &device_, "", nullptr, nullptr) != CL_SUCCESS) {
            char log[4096] = {};
            api_.clGetProgramBuildInfo(program_, device_, CL_PROGRAM_BUILD_LOG, sizeof(log) - 1, log, nullptr);
            return fail(std::string("clBuildProgram: ") + log);
        }
        balance_ = api_.clCreateKernel(program_, "balance", &err);
        if (balance_ == nullptr) return fail("clCreateKernel balance: " + std::to_string(err));
        develop_ = api_.clCreateKernel(program_, "develop", &err);
        if (develop_ == nullptr) return fail("clCreateKernel develop: " + std::to_string(err));
        return true;
    }

    bool develop(const RawImage& raw, const Params& p, const YuvImage& out) override {
        const int w = raw.width, h = raw.height;
        if (raw.data == nullptr || w < 4 || h < 4 || (w & 1) || (h & 1) || out.width != w || out.height != h ||
            out.y == nullptr || out.uv == nullptr ||
            (!p.lsc.empty() && p.lsc.size() != static_cast<size_t>(p.lscWidth) * p.lscHeight * 4) ||
            (!p.gain.empty() && p.gain.size() != static_cast<size_t>(p.gainWidth) * p.gainHeight)) {
            return false;
        }
        if (!buffers(raw.stride, w, h)) return false;
        float params[21];
        for (int c = 0; c < 4; ++c) {
            params[c] = p.black[c];
            params[4 + c] = p.white - p.black[c];
            params[8 + c] = p.gains[c];
        }
        std::copy(p.ccm, p.ccm + 9, params + 12);
        const std::vector<float> tone = p.tone.size() >= 2 ? p.tone : srgbCurve(4096);
        const bool shading = p.lscWidth >= 2 && p.lscHeight >= 2 && !p.lsc.empty();
        const float none = 1.0f;
        cl_mem params_mem = upload(params, sizeof(params));
        cl_mem lsc_mem = shading ? upload(p.lsc.data(), p.lsc.size() * sizeof(float)) : upload(&none, sizeof(none));
        cl_mem tone_mem = upload(tone.data(), tone.size() * sizeof(float));
        const bool local = p.gainWidth >= 2 && p.gainHeight >= 2 && !p.gain.empty();
        cl_mem gain_mem = local ? upload(p.gain.data(), p.gain.size() * sizeof(float)) : upload(&none, sizeof(none));
        bool ok = params_mem != nullptr && lsc_mem != nullptr && tone_mem != nullptr && gain_mem != nullptr &&
                  api_.clEnqueueWriteBuffer(queue_, raw_, CL_FALSE, 0, sizeof(uint16_t) * raw.stride * h, raw.data, 0,
                                            nullptr, nullptr) == CL_SUCCESS;
        if (ok) {
            const cl_int stride = raw.stride, width = w, height = h, cfa = p.cfa;
            const cl_int lw = shading ? p.lscWidth : 0, lh = shading ? p.lscHeight : 0;
            const cl_int toneN = static_cast<cl_int>(tone.size()), vu = out.vu ? 1 : 0;
            const cl_int gw = local ? p.gainWidth : 0, gh = local ? p.gainHeight : 0;
            ok = arg(balance_, 0, raw_) && arg(balance_, 1, stride) && arg(balance_, 2, width) &&
                 arg(balance_, 3, height) && arg(balance_, 4, cfa) && arg(balance_, 5, params_mem) &&
                 arg(balance_, 6, lsc_mem) && arg(balance_, 7, lw) && arg(balance_, 8, lh) &&
                 arg(balance_, 9, balanced_) &&
                 arg(develop_, 0, balanced_) && arg(develop_, 1, width) && arg(develop_, 2, height) &&
                 arg(develop_, 3, cfa) && arg(develop_, 4, params_mem) && arg(develop_, 5, tone_mem) &&
                 arg(develop_, 6, toneN) && arg(develop_, 7, y_) && arg(develop_, 8, uv_) && arg(develop_, 9, vu) &&
                 arg(develop_, 10, gain_mem) && arg(develop_, 11, gw) && arg(develop_, 12, gh);
            const size_t pixels[2] = {static_cast<size_t>(w), static_cast<size_t>(h)};
            const size_t blocks[2] = {static_cast<size_t>(w / 2), static_cast<size_t>(h / 2)};
            ok = ok &&
                 api_.clEnqueueNDRangeKernel(queue_, balance_, 2, nullptr, pixels, nullptr, 0, nullptr, nullptr) ==
                         CL_SUCCESS &&
                 api_.clEnqueueNDRangeKernel(queue_, develop_, 2, nullptr, blocks, nullptr, 0, nullptr, nullptr) ==
                         CL_SUCCESS;
        }
        // Read back into the output planes (compact on the GPU, strided outside).
        if (ok) {
            ok = read(y_, out.y, out.yStride, w, h) && read(uv_, out.uv, out.uvStride, w, h / 2);
        }
        api_.clFinish(queue_);
        for (cl_mem m : {params_mem, lsc_mem, tone_mem, gain_mem}) {
            if (m != nullptr) api_.clReleaseMemObject(m);
        }
        return ok;
    }

private:
    bool fail(const std::string& why) {
        gError = why;
        return false;
    }

    template <typename T>
    bool arg(cl_kernel k, cl_uint index, const T& value) {
        return api_.clSetKernelArg(k, index, sizeof(T), &value) == CL_SUCCESS;
    }

    cl_mem upload(const void* data, size_t bytes) {
        cl_int err;
        return api_.clCreateBuffer(context_, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, bytes, const_cast<void*>(data),
                                   &err);
    }

    bool read(cl_mem from, uint8_t* to, int stride, int width, int rows) {
        if (stride == width) {
            return api_.clEnqueueReadBuffer(queue_, from, CL_TRUE, 0, static_cast<size_t>(width) * rows, to, 0, nullptr,
                                            nullptr) == CL_SUCCESS;
        }
        staging_.resize(static_cast<size_t>(width) * rows);
        if (api_.clEnqueueReadBuffer(queue_, from, CL_TRUE, 0, staging_.size(), staging_.data(), 0, nullptr,
                                     nullptr) != CL_SUCCESS) {
            return false;
        }
        for (int r = 0; r < rows; ++r) memcpy(to + static_cast<size_t>(r) * stride, &staging_[static_cast<size_t>(r) * width], width);
        return true;
    }

    // The frame buffers, kept while the size stays the same.
    bool buffers(int stride, int w, int h) {
        if (raw_ != nullptr && stride == stride_ && w == width_ && h == height_) return true;
        releaseBuffers();
        cl_int err;
        raw_ = api_.clCreateBuffer(context_, CL_MEM_READ_ONLY, sizeof(uint16_t) * stride * h, nullptr, &err);
        balanced_ = api_.clCreateBuffer(context_, CL_MEM_READ_WRITE, sizeof(float) * w * h, nullptr, &err);
        y_ = api_.clCreateBuffer(context_, CL_MEM_WRITE_ONLY, static_cast<size_t>(w) * h, nullptr, &err);
        uv_ = api_.clCreateBuffer(context_, CL_MEM_WRITE_ONLY, static_cast<size_t>(w) * h / 2, nullptr, &err);
        if (raw_ == nullptr || balanced_ == nullptr || y_ == nullptr || uv_ == nullptr) {
            releaseBuffers();
            return fail("clCreateBuffer: " + std::to_string(err));
        }
        stride_ = stride;
        width_ = w;
        height_ = h;
        return true;
    }

    void releaseBuffers() {
        for (cl_mem* m : {&raw_, &balanced_, &y_, &uv_}) {
            if (*m != nullptr) api_.clReleaseMemObject(*m);
            *m = nullptr;
        }
        stride_ = width_ = height_ = 0;
    }

    void* library_ = nullptr;
    Api api_;
    std::string name_ = "opencl";
    cl_device_id device_ = nullptr;
    cl_context context_ = nullptr;
    cl_command_queue queue_ = nullptr;
    cl_program program_ = nullptr;
    cl_kernel balance_ = nullptr, develop_ = nullptr;
    cl_mem raw_ = nullptr, balanced_ = nullptr, y_ = nullptr, uv_ = nullptr;
    int stride_ = 0, width_ = 0, height_ = 0;
    std::vector<uint8_t> staging_;
};

}  // namespace

std::unique_ptr<Raw2Yuv> createOpenCl(const char** error) {
    auto backend = std::make_unique<OpenCl>();
    if (!backend->init()) {
        if (error != nullptr) *error = gError.c_str();
        return nullptr;
    }
    return backend;
}

}  // namespace hyos::raw2yuv
