// HyOS990: the file operations of our minimal Xiaomi IMiSysImpl (misys_service.cpp), confined to
// one root directory (/data/vendor/camera on the device). The HyperOS camera app hands the MIVI
// watermark layouts to the camera stack through this service (docs/micam-adapter.md, step 5).
// Every call takes a directory path and a single name, as the app does: the path is resolved
// (realpath) and must be the root or below it, the name is one component (no '/', not "." or
// ".."), and the last component is never followed when it is a symbolic link. The root itself,
// named from its parent (the app checks and creates /data/vendor + camera first), is accepted by
// exists() and createFolder() only, which never create it. By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace misys {

struct Entry {
    std::string name;
    int64_t size;
    int64_t mtime;  // seconds since the epoch
};

class Files {
  public:
    explicit Files(std::string root);
    // 0 or a positive errno. EACCES: the path is outside the root; EINVAL: a bad name.
    int exists(const std::string& path, const std::string& name, bool* found) const;
    int createFolder(const std::string& path, const std::string& name, uint32_t mode) const;
    int writeBuffer(const std::string& path, const std::string& name, const int8_t* data, size_t size) const;
    int readBuffer(const std::string& path, const std::string& name, std::vector<int8_t>* data) const;
    int erase(const std::string& path, const std::string& name) const;
    int list(const std::string& path, std::vector<Entry>* entries) const;
    int fileSize(const std::string& path, const std::string& name, int64_t* size) const;

    static constexpr size_t kMaxRead = 64u << 20;  // a layout or a resource image, never more

  private:
    int openDir(const std::string& path, int* fd) const;  // validated, O_DIRECTORY
    bool isRoot(const std::string& path, const std::string& name) const;  // parent + root's name
    std::string root_;
};

}  // namespace misys
