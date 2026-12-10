// HyOS990: a pass-through stand-in for the MediaTek Neuron runtime (libneuron_runtime.8.so), for a
// test-kit-only run of rodin's ArcSoft super night on the Exynos 990.
//
// rodin's libarcsoft_turbo_fusion_raw_super_night.so runs three of its stages (sky segmentation,
// scene detection, RGB AI denoise) as MediaTek NPU (MDLA 5.3) programs embedded in the library and
// opened through dlopen("/vendor|/odm/lib64/libneuron_runtime.8.so"); the S20+ has no such NPU and
// the library crashes on the missing runtime. This library answers the 28 NeuronRuntime_* entry
// points ArcSoft looks up, runs no network, and makes every output a copy of the input of the same
// shape (zeros when no input matches). The question it answers: does the rest of the ArcSoft
// pipeline (alignment and fusion of the RAW burst on the GPU) give a correct photo without its AI.
//
// Tensor sizes. The real runtime reads them from the compiled program, whose format is not public.
// ArcSoft calls getInputSize(i)/getOutputSize(j) from its run routine with the tensor table of the
// model in x19 (callee-saved there): count of inputs at +4 and outputs at +8, input i with its
// type at +20+56i, dimensions at +44/+48/+52+56i and buffer at +64+56i, output j with type at
// +356+56j, dimensions at +380/+384/+388+56j and buffer at +400+56j (type 116: 8-bit, which ArcSoft
// dequantizes as (byte - zero_point) * scale, copying d0*d1*d2 bytes). The size getters are naked
// trampolines that pass x19 on, and the table is read with process_vm_readv, so a wrong pointer
// gives an error and a log line, not a crash. Layout from the disassembly of the rodin library
// (docs/micam-raw-plugins.md); everything is logged under the tag hyos_neuron.
//
// The NeuronRuntime_* names and argument lists follow MediaTek's public NeuroPilot RuntimeAPI.h
// documentation; no MediaTek code is used. GPL-3.0-or-later, At30c.

#include <android/log.h>
#include <sys/ioctl.h>
#include <sys/uio.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "hyos_neuron", __VA_ARGS__)
#define EXPORT __attribute__((visibility("default")))
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, "hyos_neuron", __VA_ARGS__)

namespace {

constexpr int kNoError = 0;
constexpr int kBadData = 1;  // NEURONRUNTIME_BAD_DATA
constexpr int kMaxTensors = 6;  // ArcSoft refuses more than six inputs or outputs
constexpr size_t kTableBytes = 400 + 56 * kMaxTensors;

struct Tensor {
    int32_t type = 0;
    uint32_t dims[3] = {};
    size_t bytes = 0;        // what the getter answered
    void* buffer = nullptr;  // what setInput/setOutput got
    size_t length = 0;
    int fd = -1;  // BufferAttribute.ionFd: the dma-buf behind buffer (-1 = plain memory)
};

// ArcSoft fills the network inputs on the GPU (OpenCL) in dma-bufs and hands their fd in the
// BufferAttribute; MediaTek's APU reads the memory directly, but a CPU copy has to bracket its
// access with DMA_BUF_IOCTL_SYNC or it reads stale cache lines (the inputs read as zeros on
// 09/12/2026).
struct DmaBufSync {
    uint64_t flags;
};
constexpr unsigned long kDmaBufIoctlSync = 0x40086200;  // _IOW('b', 0, struct dma_buf_sync)
constexpr uint64_t kSyncRead = 1, kSyncWrite = 2, kSyncStart = 0, kSyncEnd = 4;

void dma_sync(int fd, uint64_t flags) {
    if (fd < 0) return;
    DmaBufSync sync{flags};
    if (ioctl(fd, kDmaBufIoctlSync, &sync) != 0) LOGW("dma-buf %d: sync %llu failed", fd,
                                                       static_cast<unsigned long long>(flags));
}

struct Runtime {
    uint32_t magic = 0x4e455552;  // "NEUR"
    uint32_t model = 0;           // FNV-1a of the first 4 KiB of the program, to tell models apart
    size_t program_size = 0;
    uint64_t runs = 0;
    Tensor in[kMaxTensors];
    Tensor out[kMaxTensors];
};

Runtime* runtime_of(void* handle) {
    auto* runtime = static_cast<Runtime*>(handle);
    return runtime && runtime->magic == 0x4e455552 ? runtime : nullptr;
}

bool read_table(const void* table, uint8_t* copy) {
    iovec local{copy, kTableBytes};
    iovec remote{const_cast<void*>(table), kTableBytes};
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == static_cast<ssize_t>(kTableBytes);
}

template <typename T>
T field(const uint8_t* table, size_t offset) {
    T value;
    memcpy(&value, table + offset, sizeof(value));
    return value;
}

// Fills runtime->in[index] or ->out[index] from ArcSoft's tensor table and returns its size.
int tensor_size(void* handle, uint64_t index, size_t* size, const void* table, bool output) {
    Runtime* runtime = runtime_of(handle);
    if (!runtime || !size) return kBadData;
    *size = 0;
    uint8_t copy[kTableBytes];
    if (!table || !read_table(table, copy)) {
        LOGW("model %08x: tensor table %p unreadable (%s %llu)", runtime->model, table,
             output ? "output" : "input", static_cast<unsigned long long>(index));
        return kNoError;
    }
    int32_t count = field<int32_t>(copy, output ? 8 : 4);
    if (count < 1 || count > kMaxTensors || index >= static_cast<uint64_t>(count)) {
        LOGW("model %08x: %s %llu outside the table (count %d)", runtime->model,
             output ? "output" : "input", static_cast<unsigned long long>(index), count);
        return kNoError;
    }
    size_t base = (output ? 344 : 8) + 56 * index;
    Tensor& tensor = (output ? runtime->out : runtime->in)[index];
    tensor.type = field<int32_t>(copy, base + 12);
    for (int d = 0; d < 3; ++d) tensor.dims[d] = field<uint32_t>(copy, base + 36 + 4 * d);
    // Only type 116 (8-bit) is known; any other type is logged and sized as bytes, which can only
    // be smaller than ArcSoft's buffer, never larger.
    uint64_t bytes = static_cast<uint64_t>(tensor.dims[0]) * tensor.dims[1] * tensor.dims[2];
    tensor.bytes = bytes > (1u << 30) ? 0 : static_cast<size_t>(bytes);
    *size = tensor.bytes;
    if (runtime->runs == 0) {
        LOGI("model %08x: %s %llu type %d dims %u x %u x %u = %zu bytes, buffer %p", runtime->model,
             output ? "output" : "input", static_cast<unsigned long long>(index), tensor.type,
             tensor.dims[0], tensor.dims[1], tensor.dims[2], tensor.bytes,
             field<void*>(copy, base + 56));
        if (tensor.type != 116) LOGW("model %08x: unknown tensor type %d", runtime->model, tensor.type);
    }
    return kNoError;
}

void fill_outputs(Runtime* runtime) {
    for (int j = 0; j < kMaxTensors; ++j) {
        Tensor& out = runtime->out[j];
        if (!out.buffer || !out.length) continue;
        const Tensor* source = nullptr;
        for (const Tensor& in : runtime->in) {
            if (in.buffer && in.length && in.type == out.type &&
                !memcmp(in.dims, out.dims, sizeof(out.dims))) {
                source = &in;
                break;
            }
        }
        size_t length = out.length;
        if (source) dma_sync(source->fd, kSyncStart | kSyncRead);
        dma_sync(out.fd, kSyncStart | kSyncWrite);
        if (source) {
            length = source->length < out.length ? source->length : out.length;
            memmove(out.buffer, source->buffer, length);
        } else {
            memset(out.buffer, 0, out.length);
        }
        if (runtime->runs < 3) {
            uint64_t sum = 0;
            size_t nonzero = 0;
            const auto* bytes = static_cast<const uint8_t*>(out.buffer);
            for (size_t k = 0; k < length; ++k) {
                sum += bytes[k];
                nonzero += bytes[k] != 0;
            }
            LOGI("model %08x run %llu: output %d %s (%zu bytes, mean %.2f, %zu nonzero; fds in %d out %d)",
                 runtime->model, static_cast<unsigned long long>(runtime->runs), j,
                 source ? "copied from the matching input" : "zeroed: no input of that shape",
                 length, length ? static_cast<double>(sum) / length : 0.0, nonzero,
                 source ? source->fd : -1, out.fd);
        }
        dma_sync(out.fd, kSyncEnd | kSyncWrite);
        if (source) dma_sync(source->fd, kSyncEnd | kSyncRead);
    }
}

int set_tensor(void* handle, uint64_t index, const void* buffer, size_t length, int fd, bool output) {
    Runtime* runtime = runtime_of(handle);
    if (!runtime || index >= kMaxTensors) return kBadData;
    Tensor& tensor = (output ? runtime->out : runtime->in)[index];
    tensor.buffer = const_cast<void*>(buffer);
    tensor.length = length;
    tensor.fd = fd;
    if (runtime->runs == 0) {
        LOGI("model %08x: set %s %llu: %p, %zu bytes, fd %d", runtime->model, output ? "output" : "input",
             static_cast<unsigned long long>(index), buffer, length, fd);
    }
    return kNoError;
}

}  // namespace

extern "C" {

// Called by the naked trampolines below with ArcSoft's tensor table (x19) as the fourth argument.
__attribute__((used, visibility("hidden"))) int hyos_neuron_input_size(void* handle, uint64_t index,
                                                                       size_t* size, const void* table) {
    return tensor_size(handle, index, size, table, false);
}
__attribute__((used, visibility("hidden"))) int hyos_neuron_output_size(void* handle, uint64_t index,
                                                                        size_t* size, const void* table) {
    return tensor_size(handle, index, size, table, true);
}

EXPORT __attribute__((naked)) int NeuronRuntime_getInputSize(void*, uint64_t, size_t*) {
    asm("mov x3, x19\n\tb hyos_neuron_input_size");
}
EXPORT __attribute__((naked)) int NeuronRuntime_getOutputSize(void*, uint64_t, size_t*) {
    asm("mov x3, x19\n\tb hyos_neuron_output_size");
}

EXPORT int NeuronRuntime_create(const void*, void** runtime) {
    if (!runtime) return kBadData;
    *runtime = new Runtime();
    return kNoError;
}

EXPORT int NeuronRuntime_create_with_options(const char*, const void*, void** runtime) {
    return NeuronRuntime_create(nullptr, runtime);
}

EXPORT int NeuronRuntime_clone(void* handle, void** clone) {
    Runtime* runtime = runtime_of(handle);
    if (!runtime || !clone) return kBadData;
    auto* copy = new Runtime();
    copy->model = runtime->model;
    copy->program_size = runtime->program_size;
    *clone = copy;
    return kNoError;
}

EXPORT int NeuronRuntime_loadNetworkFromBuffer(void* handle, const void* buffer, size_t size) {
    Runtime* runtime = runtime_of(handle);
    if (!runtime || !buffer) return kBadData;
    uint32_t hash = 2166136261u;
    const auto* bytes = static_cast<const uint8_t*>(buffer);
    for (size_t k = 0; k < size && k < 4096; ++k) hash = (hash ^ bytes[k]) * 16777619u;
    runtime->model = hash;
    runtime->program_size = size;
    LOGI("model %08x: program of %zu bytes loaded, no NPU: outputs pass inputs through", hash, size);
    return kNoError;
}

EXPORT int NeuronRuntime_loadNetworkFromFile(void*, const char* path) {
    LOGW("loadNetworkFromFile(%s) is not supported", path ? path : "(null)");
    return kBadData;
}

// The last argument is NeuroPilot's BufferAttribute ({int ionFd}, passed by value).
EXPORT int NeuronRuntime_setInput(void* handle, uint64_t index, const void* buffer, size_t length, int fd) {
    return set_tensor(handle, index, buffer, length, fd, false);
}
EXPORT int NeuronRuntime_setOutput(void* handle, uint64_t index, void* buffer, size_t length, int fd) {
    return set_tensor(handle, index, buffer, length, fd, true);
}
EXPORT int NeuronRuntime_setSingleInput(void* handle, const void* buffer, size_t length, int fd) {
    return set_tensor(handle, 0, buffer, length, fd, false);
}
EXPORT int NeuronRuntime_setSingleOutput(void* handle, void* buffer, size_t length, int fd) {
    return set_tensor(handle, 0, buffer, length, fd, true);
}

EXPORT int NeuronRuntime_setQoSOption(void* handle, const void*) {
    return runtime_of(handle) ? kNoError : kBadData;
}

EXPORT int NeuronRuntime_inference(void* handle) {
    Runtime* runtime = runtime_of(handle);
    if (!runtime) return kBadData;
    fill_outputs(runtime);
    ++runtime->runs;
    return kNoError;
}

EXPORT int NeuronRuntime_inferenceFenced(void*, int, int*) { return kBadData; }

EXPORT int NeuronRuntime_isFenceSupported(void* handle, bool* supported) {
    if (supported) *supported = false;
    return runtime_of(handle) ? kNoError : kBadData;
}

EXPORT void NeuronRuntime_release(void* handle) {
    Runtime* runtime = runtime_of(handle);
    if (!runtime) return;
    LOGI("model %08x: released after %llu runs", runtime->model,
         static_cast<unsigned long long>(runtime->runs));
    runtime->magic = 0;
    delete runtime;
}

EXPORT int NeuronRuntime_getVersion(uint8_t* version) {
    if (!version) return kBadData;
    version[0] = 8;  // the SDK named by the programs: neuropilot-sdk-premium-8.0.2
    version[1] = 0;
    version[2] = 2;
    return kNoError;
}

// Not called by ArcSoft (no reference in the library): answered with no data.
EXPORT int NeuronRuntime_getSingleInputSize(void*, size_t* size) { if (size) *size = 0; return kBadData; }
EXPORT int NeuronRuntime_getSingleOutputSize(void*, size_t* size) { if (size) *size = 0; return kBadData; }
EXPORT int NeuronRuntime_getInputPaddedSize(void*, uint64_t, size_t* size) { if (size) *size = 0; return kBadData; }
EXPORT int NeuronRuntime_getOutputPaddedSize(void*, uint64_t, size_t* size) { if (size) *size = 0; return kBadData; }
EXPORT int NeuronRuntime_getSingleInputPaddedSize(void*, size_t* size) { if (size) *size = 0; return kBadData; }
EXPORT int NeuronRuntime_getSingleOutputPaddedSize(void*, size_t* size) { if (size) *size = 0; return kBadData; }
EXPORT int NeuronRuntime_getInputPaddedDimensions(void*, uint64_t, void*) { return kBadData; }
EXPORT int NeuronRuntime_getOutputPaddedDimensions(void*, uint64_t, void*) { return kBadData; }
EXPORT int NeuronRuntime_getSingleInputPaddedDimensions(void*, void*) { return kBadData; }
EXPORT int NeuronRuntime_getSingleOutputPaddedDimensions(void*, void*) { return kBadData; }
EXPORT int NeuronRuntime_getProfiledQoSData(void*, void**, uint8_t*) { return kBadData; }

}  // extern "C"
