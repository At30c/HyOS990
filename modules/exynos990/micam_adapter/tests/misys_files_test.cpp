// HyOS990: host test of the confined file operations of hyos_misys_service (service/misys_files.cpp).
// Usage: misys_files_test SCRATCH_DIR (created, must not exist). By At30c, GPL-3.0-or-later.
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../service/misys_files.h"

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string scratch = argv[1];
    const std::string root = scratch + "/camera", outside = scratch + "/outside";
    if (mkdir(scratch.c_str(), 0700) != 0 || mkdir(root.c_str(), 0700) != 0 || mkdir(outside.c_str(), 0700) != 0) {
        std::perror("mkdir");
        return 2;
    }
    misys::Files f(root + "/");
    bool found = true;
    CHECK(f.exists(root, "watermarks", &found) == 0 && !found);
    CHECK(f.createFolder(root, "watermarks", 0770) == 0);
    CHECK(f.createFolder(root, "watermarks", 0770) == 0);  // already there
    CHECK(f.exists(root + "/", "watermarks", &found) == 0 && found);
    const std::string group = root + "/watermarks";
    CHECK(f.createFolder(group, "classic", 0770) == 0);
    const std::string dir = group + "/classic";
    const char text[] = "{\"version\":3}";
    const auto* bytes = reinterpret_cast<const int8_t*>(text);
    CHECK(f.writeBuffer(dir, "mivi_5.json", bytes, sizeof(text) - 1) == 0);
    std::vector<int8_t> back;
    CHECK(f.readBuffer(dir, "mivi_5.json", &back) == 0 && back.size() == sizeof(text) - 1 &&
          std::memcmp(back.data(), text, back.size()) == 0);
    int64_t size = 0;
    CHECK(f.fileSize(dir, "mivi_5.json", &size) == 0 && size == static_cast<int64_t>(sizeof(text) - 1));
    std::vector<misys::Entry> entries;
    CHECK(f.list(dir, &entries) == 0 && entries.size() == 1 && entries[0].name == "mivi_5.json");
    // Confinement: paths outside the root, names with separators or dot entries.
    CHECK(f.createFolder(outside, "x", 0770) == EACCES);
    CHECK(f.createFolder(scratch, "camera2", 0770) == EACCES);
    CHECK(f.writeBuffer(root + "/..", "evil", bytes, 1) == EACCES);
    CHECK(f.writeBuffer(root, "../outside/evil", bytes, 1) == EINVAL);
    CHECK(f.writeBuffer(root, "..", bytes, 1) == EINVAL);
    CHECK(f.writeBuffer(root, "", bytes, 1) == EINVAL);
    CHECK(f.writeBuffer("relative/path", "x", bytes, 1) == EINVAL);
    CHECK(f.erase(scratch, "camera") == EACCES);
    // The root named from its parent: exists() and createFolder() only.
    CHECK(f.exists(scratch, "camera", &found) == 0 && found);
    CHECK(f.exists(scratch + "/", "camera", &found) == 0 && found);
    CHECK(f.createFolder(scratch, "camera", 0770) == 0);
    CHECK(f.writeBuffer(scratch, "camera", bytes, 1) == EACCES);
    CHECK(f.readBuffer(scratch, "camera", &back) == EACCES);
    CHECK(f.exists(scratch, "outside", &found) == EACCES);
    CHECK(f.list(outside, &entries) == EACCES);
    // A symbolic link out of the root is never followed: as a directory path it resolves outside,
    // as the last name it is written over (O_NOFOLLOW) or removed, never its target.
    CHECK(symlink(outside.c_str(), (root + "/link").c_str()) == 0);
    CHECK(f.writeBuffer(root + "/link", "evil", bytes, 1) == EACCES);
    CHECK(f.writeBuffer(root, "link", bytes, 1) == ELOOP);
    CHECK(f.readBuffer(root, "link", &back) == ELOOP);
    CHECK(f.erase(root, "link") == 0);
    struct stat st;
    CHECK(stat(outside.c_str(), &st) == 0 && S_ISDIR(st.st_mode));
    // Recursive erase of a directory tree.
    CHECK(f.createFolder(dir, "17", 0770) == 0);
    CHECK(f.writeBuffer(dir + "/17", "logo.png", bytes, 4) == 0);
    CHECK(f.erase(root, "watermarks") == 0);
    CHECK(f.exists(root, "watermarks", &found) == 0 && !found);
    CHECK(f.erase(root, "watermarks") == 0);  // already gone
    CHECK(f.exists(root + "/missing", "x", &found) == 0 && !found);
    if (failures == 0) std::printf("misys files: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
