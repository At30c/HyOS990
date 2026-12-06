// HyOS990: file operations of the minimal IMiSysImpl, confined to one root (misys_files.h).
// By At30c, GPL-3.0-or-later.
#include "misys_files.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <utility>

namespace misys {

namespace {

bool validName(const std::string& name) {
    return !name.empty() && name.size() < NAME_MAX && name != "." && name != ".." &&
           name.find('/') == std::string::npos && name.find('\0') == std::string::npos;
}

struct Fd {
    int fd = -1;
    ~Fd() {
        if (fd >= 0) close(fd);
    }
};

// Removes the entry `name` of the directory `dir` and, for a directory, everything below it.
// Symbolic links are removed, never followed.
int removeAt(int dir, const char* name, int depth) {
    if (depth > 32) return ELOOP;
    struct stat st;
    if (fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) != 0) return errno;
    if (!S_ISDIR(st.st_mode)) return unlinkat(dir, name, 0) == 0 ? 0 : errno;
    const int sub = openat(dir, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (sub < 0) return errno;
    DIR* d = fdopendir(sub);
    if (d == nullptr) {
        const int e = errno;
        close(sub);
        return e;
    }
    int result = 0;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] == '.' && (e->d_name[1] == '\0' || (e->d_name[1] == '.' && e->d_name[2] == '\0'))) {
            continue;
        }
        if (int r = removeAt(dirfd(d), e->d_name, depth + 1); r != 0 && result == 0) result = r;
    }
    closedir(d);
    if (result != 0) return result;
    return unlinkat(dir, name, AT_REMOVEDIR) == 0 ? 0 : errno;
}

}  // namespace

Files::Files(std::string root) : root_(std::move(root)) {
    while (root_.size() > 1 && root_.back() == '/') root_.pop_back();
}

int Files::openDir(const std::string& path, int* fd) const {
    if (path.empty() || path[0] != '/' || path.find('\0') != std::string::npos) return EINVAL;
    char real[PATH_MAX];
    if (realpath(path.c_str(), real) == nullptr) return errno;
    const std::string r(real);
    if (r != root_ && r.compare(0, root_.size() + 1, root_ + "/") != 0) return EACCES;
    *fd = open(real, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    return *fd < 0 ? errno : 0;
}

bool Files::isRoot(const std::string& path, const std::string& name) const {
    const size_t slash = root_.rfind('/');
    if (slash == std::string::npos || name != root_.substr(slash + 1) || path.empty() || path[0] != '/') return false;
    char real[PATH_MAX];
    if (realpath(path.c_str(), real) == nullptr) return false;
    return std::string(real) == (slash == 0 ? std::string("/") : root_.substr(0, slash));
}

int Files::exists(const std::string& path, const std::string& name, bool* found) const {
    *found = false;
    if (!validName(name)) return EINVAL;
    if (isRoot(path, name)) {
        struct stat st;
        *found = lstat(root_.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
        return 0;
    }
    Fd dir;
    if (int r = openDir(path, &dir.fd); r != 0) return r == ENOENT ? 0 : r;
    struct stat st;
    if (fstatat(dir.fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0) {
        *found = true;
        return 0;
    }
    return errno == ENOENT ? 0 : errno;
}

int Files::createFolder(const std::string& path, const std::string& name, uint32_t mode) const {
    if (!validName(name)) return EINVAL;
    if (isRoot(path, name)) {
        struct stat st;
        return lstat(root_.c_str(), &st) == 0 && S_ISDIR(st.st_mode) ? 0 : EACCES;
    }
    Fd dir;
    if (int r = openDir(path, &dir.fd); r != 0) return r;
    if (mkdirat(dir.fd, name.c_str(), mode & 0777) == 0) return 0;
    if (errno != EEXIST) return errno;
    struct stat st;
    if (fstatat(dir.fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) return errno;
    return S_ISDIR(st.st_mode) ? 0 : EEXIST;
}

int Files::writeBuffer(const std::string& path, const std::string& name, const int8_t* data, size_t size) const {
    if (!validName(name)) return EINVAL;
    Fd dir;
    if (int r = openDir(path, &dir.fd); r != 0) return r;
    Fd file;
    file.fd = openat(dir.fd, name.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0660);
    if (file.fd < 0) return errno;
    struct stat st;
    if (fstat(file.fd, &st) != 0) return errno;
    if (!S_ISREG(st.st_mode)) return EINVAL;
    size_t done = 0;
    while (done < size) {
        const ssize_t n = write(file.fd, data + done, size - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            return errno;
        }
        done += static_cast<size_t>(n);
    }
    return 0;
}

int Files::readBuffer(const std::string& path, const std::string& name, std::vector<int8_t>* data) const {
    data->clear();
    if (!validName(name)) return EINVAL;
    Fd dir;
    if (int r = openDir(path, &dir.fd); r != 0) return r;
    Fd file;
    file.fd = openat(dir.fd, name.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (file.fd < 0) return errno;
    struct stat st;
    if (fstat(file.fd, &st) != 0) return errno;
    if (!S_ISREG(st.st_mode)) return EINVAL;
    if (static_cast<uint64_t>(st.st_size) > kMaxRead) return EFBIG;
    data->resize(static_cast<size_t>(st.st_size));
    size_t done = 0;
    while (done < data->size()) {
        const ssize_t n = read(file.fd, data->data() + done, data->size() - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            return errno;
        }
        if (n == 0) break;
        done += static_cast<size_t>(n);
    }
    data->resize(done);
    return 0;
}

int Files::erase(const std::string& path, const std::string& name) const {
    if (!validName(name)) return EINVAL;
    Fd dir;
    if (int r = openDir(path, &dir.fd); r != 0) return r == ENOENT ? 0 : r;
    const int r = removeAt(dir.fd, name.c_str(), 0);
    return r == ENOENT ? 0 : r;
}

int Files::list(const std::string& path, std::vector<Entry>* entries) const {
    entries->clear();
    Fd dir;
    if (int r = openDir(path, &dir.fd); r != 0) return r;
    const int copy = dup(dir.fd);
    if (copy < 0) return errno;
    DIR* d = fdopendir(copy);
    if (d == nullptr) {
        const int e = errno;
        close(copy);
        return e;
    }
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] == '.' && (e->d_name[1] == '\0' || (e->d_name[1] == '.' && e->d_name[2] == '\0'))) {
            continue;
        }
        struct stat st;
        if (fstatat(dir.fd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
        entries->push_back({e->d_name, static_cast<int64_t>(st.st_size), static_cast<int64_t>(st.st_mtime)});
    }
    closedir(d);
    return 0;
}

int Files::fileSize(const std::string& path, const std::string& name, int64_t* size) const {
    *size = -1;
    if (!validName(name)) return EINVAL;
    Fd dir;
    if (int r = openDir(path, &dir.fd); r != 0) return r;
    struct stat st;
    if (fstatat(dir.fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) return errno;
    *size = static_cast<int64_t>(st.st_size);
    return 0;
}

}  // namespace misys
