// HyOS990: hyos_misys_service, a minimal vendor.xiaomi.hardware.misys.common.IMiSysImpl/default
// (stable AIDL V3) restricted to /data/vendor/camera. On Xiaomi devices the interface is served by
// hypsys_vendor (logging, rescue, files for any vendor path). The HyperOS camera app uses only
// its file calls, to copy the MIVI watermark layouts (watermarks/<group>/<id>/mivi_<n>.json and
// their images) into /data/vendor/camera, where the watermark plugin of the camera stack reads
// them (docs/micam-adapter.md, step 5). Only those file calls are served, below that one root;
// every other call fails as an unknown transaction. The app writes the layouts with WriteToFile
// (an Ashmem: a shared memory ParcelFileDescriptor and its size), the only way it copies them. Transaction codes, argument order and the
// FileInfo layout come from the app's generated Java stub (MiuiCamera 4.0.280.10,
// IMiSysImpl$Stub$Proxy, FileInfo.writeToParcel); the interface hash from rodin's
// vendor.xiaomi.hardware.misys.common-V3-ndk.so. By At30c, GPL-3.0-or-later.
#include <android/binder_ibinder.h>
#include <android/binder_manager.h>
#include <android/binder_parcel.h>
#include <android/binder_process.h>
#include <android/binder_stability.h>
#include <android/binder_status.h>
#include <log/log.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "misys_files.h"

#undef LOG_TAG
#define LOG_TAG "HyosMiSys"

namespace {

constexpr char kDescriptor[] = "vendor.xiaomi.hardware.misys.common.IMiSysImpl";
constexpr char kInstance[] = "vendor.xiaomi.hardware.misys.common.IMiSysImpl/default";
constexpr char kRoot[] = "/data/vendor/camera";
constexpr int32_t kVersion = 3;
constexpr char kHash[] = "89ea0007b0ca52d0b01833b7b78a2762062d9267";

enum : transaction_code_t {
    kDirListFiles = 0x1,
    kEraseFileOrDirectory = 0x2,
    kIsExists = 0x5,
    kMiSysCreateFolder = 0x6,
    kMiSysReadBuffer = 0x7,
    kMiSysWriteBuffer = 0x8,
    kGetFileSize = 0xf,
    kWriteToFile = 0x12,
    kMiSysCreateFolderMode = 0x14,
    kGetInterfaceHash = 0xfffffd,
    kGetInterfaceVersion = 0xfffffe,
};

const misys::Files& files() {
    static const misys::Files f(kRoot);
    return f;
}

bool stringAllocator(void* data, int32_t length, char** buffer) {
    if (length <= 0) return false;  // null (-1): not accepted
    auto* s = static_cast<std::string*>(data);
    s->resize(static_cast<size_t>(length - 1));
    *buffer = s->data();
    return true;
}

bool byteAllocator(void* data, int32_t length, int8_t** buffer) {
    if (length < 0) return false;
    auto* v = static_cast<std::vector<int8_t>*>(data);
    v->resize(static_cast<size_t>(length));
    *buffer = v->data();
    return true;
}

bool readString(const AParcel* in, std::string* s) {
    return AParcel_readString(in, s, stringAllocator) == STATUS_OK;
}

binder_status_t writeString(AParcel* out, const std::string& s) {
    return AParcel_writeString(out, s.c_str(), static_cast<int32_t>(s.size()));
}

// The status header: no exception, or EX_SECURITY outside the root, EX_ILLEGAL_ARGUMENT for a bad
// name, EX_SERVICE_SPECIFIC with the errno otherwise (the app logs it and goes on).
binder_status_t writeStatus(AParcel* out, int err, const char* call, const std::string& path,
                            const std::string& name) {
    AStatus* status;
    if (err == 0) {
        status = AStatus_newOk();
    } else {
        ALOGW("%s(%s, %s): %s", call, path.c_str(), name.c_str(), strerror(err));
        if (err == EACCES) {
            status = AStatus_fromExceptionCodeWithMessage(EX_SECURITY, "outside /data/vendor/camera");
        } else if (err == EINVAL) {
            status = AStatus_fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT, strerror(err));
        } else {
            status = AStatus_fromServiceSpecificErrorWithMessage(err, strerror(err));
        }
    }
    const binder_status_t r = AParcel_writeStatusHeader(out, status);
    AStatus_delete(status);
    return r;
}

// FileInfo[] as the Java createTypedArray reads it: the count, then per element a non-null marker
// and the parcelable (its total size first, then name, size, modification time).
binder_status_t writeEntries(AParcel* out, const std::vector<misys::Entry>& entries) {
    binder_status_t r = AParcel_writeInt32(out, static_cast<int32_t>(entries.size()));
    for (const auto& e : entries) {
        if (r != STATUS_OK) break;
        r = AParcel_writeInt32(out, 1);
        const int32_t start = AParcel_getDataPosition(out);
        if (r == STATUS_OK) r = AParcel_writeInt32(out, 0);
        if (r == STATUS_OK) r = writeString(out, e.name);
        if (r == STATUS_OK) r = AParcel_writeInt64(out, e.size);
        if (r == STATUS_OK) r = AParcel_writeInt64(out, e.mtime);
        if (r != STATUS_OK) break;
        const int32_t end = AParcel_getDataPosition(out);
        r = AParcel_setDataPosition(out, start);
        if (r == STATUS_OK) r = AParcel_writeInt32(out, end - start);
        if (r == STATUS_OK) r = AParcel_setDataPosition(out, end);
    }
    return r;
}

binder_status_t onTransact(AIBinder*, transaction_code_t code, const AParcel* in, AParcel* out) {
    std::string path, name;
    switch (code) {
        case kIsExists: {
            if (!readString(in, &path) || !readString(in, &name)) return STATUS_BAD_VALUE;
            bool found = false;
            const int err = files().exists(path, name, &found);
            binder_status_t r = writeStatus(out, err, "IsExists", path, name);
            if (r == STATUS_OK && err == 0) r = AParcel_writeBool(out, found);
            return r;
        }
        case kMiSysCreateFolder:
        case kMiSysCreateFolderMode: {
            int32_t mode = 0770;
            if (!readString(in, &path) || !readString(in, &name)) return STATUS_BAD_VALUE;
            if (code == kMiSysCreateFolderMode && AParcel_readInt32(in, &mode) != STATUS_OK) return STATUS_BAD_VALUE;
            const int err = files().createFolder(path, name, static_cast<uint32_t>(mode));
            if (err == 0) ALOGI("created %s/%s", path.c_str(), name.c_str());
            return writeStatus(out, err, "MiSysCreateFolder", path, name);
        }
        case kMiSysWriteBuffer: {
            std::vector<int8_t> data;
            int64_t length = 0;
            if (!readString(in, &path) || !readString(in, &name) ||
                AParcel_readByteArray(in, &data, byteAllocator) != STATUS_OK ||
                AParcel_readInt64(in, &length) != STATUS_OK) {
                return STATUS_BAD_VALUE;
            }
            int err = EINVAL;
            if (length >= 0 && static_cast<uint64_t>(length) <= data.size()) {
                err = files().writeBuffer(path, name, data.data(), static_cast<size_t>(length));
            }
            if (err == 0) ALOGI("wrote %s/%s (%lld bytes)", path.c_str(), name.c_str(), static_cast<long long>(length));
            return writeStatus(out, err, "MiSysWriteBuffer", path, name);
        }
        case kWriteToFile: {
            // Ashmem (non-null marker, then the parcelable: its total size, the descriptor, the
            // size), the path, the name, the length to write.
            int32_t present = 0, parcelSize = 0;
            if (AParcel_readInt32(in, &present) != STATUS_OK || present == 0) return STATUS_UNEXPECTED_NULL;
            const int32_t start = AParcel_getDataPosition(in);
            int fd = -1;
            int64_t ashmemSize = 0, length = 0;
            if (AParcel_readInt32(in, &parcelSize) != STATUS_OK || parcelSize < 4 ||
                AParcel_readParcelFileDescriptor(in, &fd) != STATUS_OK) {
                return STATUS_BAD_VALUE;
            }
            struct Closer {
                int fd;
                ~Closer() {
                    if (fd >= 0) close(fd);
                }
            } closer{fd};
            if (AParcel_readInt64(in, &ashmemSize) != STATUS_OK ||
                AParcel_setDataPosition(in, start + parcelSize) != STATUS_OK || !readString(in, &path) ||
                !readString(in, &name) || AParcel_readInt64(in, &length) != STATUS_OK) {
                return STATUS_BAD_VALUE;
            }
            int err = EINVAL;
            if (fd >= 0 && length >= 0 && length <= ashmemSize &&
                static_cast<uint64_t>(length) <= misys::Files::kMaxRead) {
                if (length == 0) {
                    err = files().writeBuffer(path, name, nullptr, 0);
                } else if (void* map = mmap(nullptr, static_cast<size_t>(length), PROT_READ, MAP_SHARED, fd, 0);
                           map != MAP_FAILED) {
                    err = files().writeBuffer(path, name, static_cast<const int8_t*>(map), static_cast<size_t>(length));
                    munmap(map, static_cast<size_t>(length));
                } else {
                    err = errno;
                }
            }
            if (err == 0) ALOGI("wrote %s/%s (%lld bytes)", path.c_str(), name.c_str(), static_cast<long long>(length));
            return writeStatus(out, err, "WriteToFile", path, name);
        }
        case kMiSysReadBuffer: {
            if (!readString(in, &path) || !readString(in, &name)) return STATUS_BAD_VALUE;
            std::vector<int8_t> data;
            const int err = files().readBuffer(path, name, &data);
            binder_status_t r = writeStatus(out, err, "MiSysReadBuffer", path, name);
            if (r == STATUS_OK && err == 0) r = AParcel_writeByteArray(out, data.data(), static_cast<int32_t>(data.size()));
            return r;
        }
        case kEraseFileOrDirectory: {
            if (!readString(in, &path) || !readString(in, &name)) return STATUS_BAD_VALUE;
            const int err = files().erase(path, name);
            if (err == 0) ALOGI("erased %s/%s", path.c_str(), name.c_str());
            return writeStatus(out, err, "EraseFileOrDirectory", path, name);
        }
        case kDirListFiles: {
            if (!readString(in, &path)) return STATUS_BAD_VALUE;
            std::vector<misys::Entry> entries;
            const int err = files().list(path, &entries);
            binder_status_t r = writeStatus(out, err, "DirListFiles", path, "");
            if (r == STATUS_OK && err == 0) r = writeEntries(out, entries);
            return r;
        }
        case kGetFileSize: {
            if (!readString(in, &path) || !readString(in, &name)) return STATUS_BAD_VALUE;
            int64_t size = -1;
            const int err = files().fileSize(path, name, &size);
            binder_status_t r = writeStatus(out, err, "GetFileSize", path, name);
            if (r == STATUS_OK && err == 0) r = AParcel_writeInt64(out, size);
            return r;
        }
        case kGetInterfaceVersion: {
            binder_status_t r = writeStatus(out, 0, "", "", "");
            if (r == STATUS_OK) r = AParcel_writeInt32(out, kVersion);
            return r;
        }
        case kGetInterfaceHash: {
            binder_status_t r = writeStatus(out, 0, "", "", "");
            if (r == STATUS_OK) r = writeString(out, kHash);
            return r;
        }
        default:
            ALOGW("transaction %#x not served (only the file calls below %s)", code, kRoot);
            return STATUS_UNKNOWN_TRANSACTION;
    }
}

void* onCreate(void* args) {
    return args;
}

void onDestroy(void*) {}

}  // namespace

int main() {
    umask(0007);
    ABinderProcess_setThreadPoolMaxThreadCount(4);
    ABinderProcess_startThreadPool();
    AIBinder_Class* cls = AIBinder_Class_define(kDescriptor, onCreate, onDestroy, onTransact);
    AIBinder* binder = AIBinder_new(cls, nullptr);
    // Declared in the vendor VINTF manifest and called by system apps.
    AIBinder_markVintfStability(binder);
    const binder_exception_t status = AServiceManager_addService(binder, kInstance);
    if (status != EX_NONE) {
        ALOGE("addService(%s) failed: %d", kInstance, status);
        return 1;
    }
    ALOGI("%s registered (files below %s only)", kInstance, kRoot);
    ABinderProcess_joinThreadPool();
    return 0;
}
