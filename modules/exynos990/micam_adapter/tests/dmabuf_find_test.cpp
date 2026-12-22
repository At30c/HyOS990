// HyOS990: host test of src/dmabuf_find.h on ordinary files: the mapping that holds an address (its
// start, offset and name), the descriptor found by that name (the same open file, a new
// descriptor), nothing once the file is closed, and the DMA-BUF name check. By At30c,
// GPL-3.0-or-later.
#include "../src/dmabuf_find.h"

#include <sys/mman.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

}  // namespace

int main() {
    char path[] = "/tmp/hyos_dmabuf_find_XXXXXX";
    const int fd = mkstemp(path);
    if (fd < 0) {
        perror("mkstemp");
        return 1;
    }
    const long page = sysconf(_SC_PAGESIZE);
    if (ftruncate(fd, 4 * page) != 0) {
        perror("ftruncate");
        return 1;
    }
    auto* whole = static_cast<uint8_t*>(mmap(nullptr, 3 * page, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
    auto* tail = static_cast<uint8_t*>(mmap(nullptr, page, PROT_READ, MAP_SHARED, fd, 2 * page));
    if (whole == MAP_FAILED || tail == MAP_FAILED) {
        perror("mmap");
        return 1;
    }
    const std::string name = hyos::dmabuf::fdName(fd);
    check(name == path, "fdName gives the file's path");

    const hyos::dmabuf::Region region = hyos::dmabuf::regionOf(whole + 100);
    check(region.found(), "the mapping holding an address inside it is found");
    check(region.start == reinterpret_cast<uintptr_t>(whole), "its start is the mapped address");
    check(region.end - region.start == static_cast<uintptr_t>(3 * page), "its size is the mapped length");
    check(region.offset == 0, "its file offset is 0");
    check(region.name == name, "its name is the file's");
    const hyos::dmabuf::Region second = hyos::dmabuf::regionOf(tail);
    check(second.found() && second.offset == static_cast<uint64_t>(2 * page), "a mapping at an offset reports it");

    const int copy = hyos::dmabuf::dupNamed(region.name);
    check(copy >= 0 && copy != fd, "a new descriptor is found by the mapping's name");
    struct stat a {}, b {};
    check(copy >= 0 && fstat(fd, &a) == 0 && fstat(copy, &b) == 0 && a.st_ino == b.st_ino && a.st_dev == b.st_dev,
          "it is the same file");
    check(copy >= 0 && (fcntl(copy, F_GETFD) & FD_CLOEXEC) != 0, "it is close-on-exec");
    if (copy >= 0) close(copy);
    close(fd);
    check(hyos::dmabuf::dupNamed(region.name) < 0, "no descriptor once the file is closed (the mapping alone is not one)");
    check(hyos::dmabuf::dupNamed("") < 0, "an empty name finds nothing");

    int local = 0;
    const hyos::dmabuf::Region stack = hyos::dmabuf::regionOf(&local);
    check(stack.found() && stack.name == "[stack]", "a stack address is in [stack]");
    check(!hyos::dmabuf::regionOf(nullptr).found(), "address 0 is in no mapping");

    check(hyos::dmabuf::isDmabufName("anon_inode:dmabuf_ion-1966"), "an Exynos ION DMA-BUF name is a DMA-BUF");
    check(hyos::dmabuf::isDmabufName("anon_inode:dmabuf"), "the plain 4.19 name is a DMA-BUF");
    check(hyos::dmabuf::isDmabufName("/dmabuf:system"), "a dmabuf filesystem name is a DMA-BUF");
    check(!hyos::dmabuf::isDmabufName(name), "an ordinary file is not");
    check(!hyos::dmabuf::isDmabufName("anon_inode:[eventfd]"), "another anonymous inode is not");
    check(hyos::dmabuf::isUniqueName("anon_inode:dmabuf_ion-1966"), "an Exynos ION name is one buffer's");
    check(!hyos::dmabuf::isUniqueName("anon_inode:dmabuf"), "the plain 4.19 name is shared");
    check(!hyos::dmabuf::isUniqueName("anon_inode:dmabuf_ion-"), "an ION name without its id is not one buffer's");
    check(!hyos::dmabuf::isUniqueName("anon_inode:dmabuf_ion-12a"), "an ION name with a non-numeric id is not");
    check(!hyos::dmabuf::isUniqueName("/dmabuf:system"), "a name set from user space is not");

    munmap(whole, 3 * page);
    munmap(tail, page);
    unlink(path);
    printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
