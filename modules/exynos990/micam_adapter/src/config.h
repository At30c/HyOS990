// HyOS990: configuration of the Exynos MIVI adapter (/vendor/etc/hyos_micam.conf).
// By At30c, GPL-3.0-or-later.
//
// One statement per line, '#' starts a comment; tags may be declared after the set/copy lines:
//   module <path>                       Samsung camera HAL3 module (default camera.exynos990.so)
//   camera <id> <role>                  a Samsung camera handed to the framework (in file order)
//                                       with its Xiaomi role (sets com.xiaomi.cameraid.role.cameraId
//                                       and role.cameraIds when those tags are declared)
//   tag <full.name> <type>              Xiaomi vendor tag: byte | int32 | float | int64 | double |
//                                       rational; section = name up to the last dot
//   set <id|*> <full.name> <v...>       static value of a declared tag (rational: num/den pairs)
//   copy <id|*> <full.name> <android tag>
//                                       a declared tag takes the value of a standard tag of the
//                                       same type from the Samsung characteristics
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hyos::micam {

struct Config {
    struct Camera {
        int id;
        int role;
    };
    struct Tag {
        std::string name;  // full name
        int type;          // AOSP camera_metadata type
    };
    struct Set {
        int camera;  // -1 = every camera
        std::string tag;
        int type;
        std::vector<uint8_t> data;  // packed values of the tag type
        size_t count;
    };
    struct Copy {
        int camera;  // -1 = every camera
        std::string tag;
        std::string source;
    };

    std::string module = "/vendor/lib64/hw/camera.exynos990.so";
    std::vector<Camera> cameras;
    std::vector<Tag> tags;
    std::vector<Set> sets;
    std::vector<Copy> copies;
};

// Parses the file; bad lines are logged and skipped. Returns false if the file cannot be read.
bool loadConfig(const char* path, Config& config);

}  // namespace hyos::micam
