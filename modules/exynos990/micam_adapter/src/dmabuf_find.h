// HyOS990: the file behind an address of this process, for the hardware blocks that take
// DMA-BUFs. Some rodin plugins hand image buffers with their mapped addresses only: swflip copies
// the engine's ImageParams into its MiImageBuffer without the plane fds (they stay 0). The
// buffer is then found the way /proc shows it: the /proc/self/maps line holding the address names
// the file mapped there, and /proc/self/fd lists the open descriptors with the same names. On the
// Exynos kernel every ION DMA-BUF file has its own name, "anon_inode:dmabuf_ion-<id>", with an id
// unique among the live buffers (drivers/dma-buf/dma-buf.c and the ION buffer IDA of
// drivers/staging/android/ion/ion_exynos.c), so a name match is the buffer itself; names shared by
// several buffers are not looked up (isUniqueName). No Android dependency: the host test
// (tests/dmabuf_find_test.cpp) runs it on ordinary files.
// By At30c, GPL-3.0-or-later.
#pragma once

#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace hyos::dmabuf {

// One /proc/self/maps line: the mapping, its offset in the file and the file's name.
struct Region {
    uintptr_t start = 0, end = 0;
    uint64_t offset = 0;
    std::string name;
    bool found() const { return end > start; }
};

// The mapping holding `address` (found() false when there is none). /proc/self/maps is not read
// atomically: while other threads map and unmap, a line can be skipped, so a miss is read again.
inline Region regionOf(const void* address) {
    const uintptr_t a = reinterpret_cast<uintptr_t>(address);
    for (int attempt = 0; attempt < 2; ++attempt) {
        FILE* maps = fopen("/proc/self/maps", "re");
        if (maps == nullptr) return {};
        char line[512];
        while (fgets(line, sizeof(line), maps) != nullptr) {
            uintptr_t start = 0, end = 0;
            uint64_t offset = 0;
            int nameAt = 0;
            if (sscanf(line, "%" SCNxPTR "-%" SCNxPTR " %*s %" SCNx64 " %*s %*s %n", &start, &end, &offset,
                       &nameAt) < 3 || a < start || a >= end) {
                continue;
            }
            Region region{start, end, offset, {}};
            if (nameAt > 0) {
                std::string name(line + nameAt);
                while (!name.empty() && (name.back() == '\n' || name.back() == ' ')) name.pop_back();
                region.name = std::move(name);
            }
            fclose(maps);
            return region;
        }
        fclose(maps);
    }
    return {};
}

// The name of an open descriptor as /proc/self/fd shows it ("" when it is not open).
inline std::string fdName(int fd) {
    if (fd < 0) return {};
    char path[32], name[256];
    snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
    const ssize_t length = readlink(path, name, sizeof(name) - 1);
    return length > 0 ? std::string(name, static_cast<size_t>(length)) : std::string();
}

// A new descriptor (close-on-exec; the caller closes it) of the open file named `name`, -1 when
// none is open. The copy is checked again after the dup, since another thread may close and reuse
// a descriptor number between the listing and the dup.
inline int dupNamed(const std::string& name) {
    if (name.empty()) return -1;
    DIR* dir = opendir("/proc/self/fd");
    if (dir == nullptr) return -1;
    const int self = dirfd(dir);
    int found = -1;
    char target[256];
    while (dirent* entry = readdir(dir)) {
        if (entry->d_name[0] < '0' || entry->d_name[0] > '9') continue;
        const int fd = atoi(entry->d_name);
        if (fd == self) continue;
        const ssize_t length = readlinkat(self, entry->d_name, target, sizeof(target) - 1);
        if (length <= 0 || static_cast<size_t>(length) != name.size() || name.compare(0, name.size(), target, length) != 0) {
            continue;
        }
        const int copy = fcntl(fd, F_DUPFD_CLOEXEC, 0);
        if (copy < 0) continue;
        if (fdName(copy) == name) {
            found = copy;
            break;
        }
        close(copy);
    }
    closedir(dir);
    return found;
}

// True when `name` is a DMA-BUF file as the kernel names it ("anon_inode:dmabuf..." on 4.19,
// "/dmabuf:..." with the DMA-BUF filesystem of later kernels).
inline bool isDmabufName(const std::string& name) {
    return name.rfind("anon_inode:dmabuf", 0) == 0 || name.rfind("/dmabuf:", 0) == 0;
}

// True when `name` belongs to one live DMA-BUF only, so dupNamed finds that buffer and no other:
// the Exynos ION names, "anon_inode:dmabuf_ion-<buffer id>". The plain "anon_inode:dmabuf" of
// other 4.19 exporters and the "/dmabuf:<name>" of later kernels (a name user space sets, often
// empty) are shared by many buffers, and a lookup by them could hand back another buffer.
inline bool isUniqueName(const std::string& name) {
    constexpr char kPrefix[] = "anon_inode:dmabuf_ion-";
    constexpr size_t kLength = sizeof(kPrefix) - 1;
    if (name.size() <= kLength || name.compare(0, kLength, kPrefix) != 0) return false;
    for (size_t i = kLength; i < name.size(); ++i)
        if (name[i] < '0' || name[i] > '9') return false;
    return true;
}

}  // namespace hyos::dmabuf
