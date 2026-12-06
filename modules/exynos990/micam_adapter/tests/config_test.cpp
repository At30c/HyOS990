// HyOS990: host test of the MIVI adapter configuration parser (src/config.cpp) on the shipped
// hyos_micam.conf and on a synthetic file with every statement and error kind.
// Usage: config_test <hyos_micam.conf> <scratch file>. By At30c, GPL-3.0-or-later.
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <set>

#include "../src/config.h"

#include <system/camera_metadata.h>

static int warnings;

// liblog stand-in: counts warnings and errors.
extern "C" int __android_log_print(int prio, const char* tag, const char* fmt, ...) {
    if (prio >= 5 /* ANDROID_LOG_WARN */) {
        ++warnings;
        va_list args;
        va_start(args, fmt);
        fprintf(stderr, "  log: ");
        vfprintf(stderr, fmt, args);
        fprintf(stderr, "\n");
        va_end(args);
    }
    return 0;
}

static int failures;
#define CHECK(cond)                                              \
    do {                                                         \
        if (!(cond)) {                                           \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                          \
        }                                                        \
    } while (0)

using hyos::micam::Config;

static void shipped(const char* path) {
    Config config;
    warnings = 0;
    CHECK(hyos::micam::loadConfig(path, config));
    CHECK(warnings == 0);
    CHECK(config.module == "/vendor/lib64/hw/camera.exynos990.so");
    CHECK(config.cameras.size() == 3);
    std::set<std::string> names;
    bool role = false, roles = false;
    for (const auto& tag : config.tags) {
        CHECK(names.insert(tag.name).second);
        // The app reads the 60 fps video table under its Qualcomm name on a non-MediaTek SoC.
        CHECK(tag.name.rfind("xiaomi.", 0) == 0 || tag.name.rfind("com.xiaomi.", 0) == 0 ||
              tag.name.rfind("org.quic.camera2.customhfrfps.info.", 0) == 0);
        if (tag.name == "com.xiaomi.cameraid.role.cameraId") role = tag.type == TYPE_INT32;
        if (tag.name == "com.xiaomi.cameraid.role.cameraIds") roles = tag.type == TYPE_INT32;
        // Declared by the MIVI core itself.
        CHECK(tag.name != "com.xiaomi.ext.capabilities.watermark.version");
        CHECK(tag.name != "com.xiaomi.control.qcfa.isSuperRemosaic");
    }
    CHECK(role && roles);
    CHECK(config.copies.size() == 3);
    printf("shipped: %zu cameras, %zu tags, %zu copies\n", config.cameras.size(), config.tags.size(),
           config.copies.size());
}

static void synthetic(const char* path) {
    FILE* f = fopen(path, "w");
    fputs("module /x/camera.so  # comment\n"
          "camera 0 0\n"
          "camera 52 20\n"
          "camera -1 0\n"                     // bad id
          "tag a.b.c int32\n"
          "tag a.b.r rational\n"
          "tag a.f float\n"
          "tag nosection byte\n"              // no section
          "tag a.b.c byte\n"                  // duplicate: kept once, first type
          "set * a.b.c 1 0x10 -3\n"
          "set 52 a.b.r 1 2 3 4\n"
          "set 0 a.b.r 1 2 3\n"               // odd rational
          "set 0 a.f 1.5\n"
          "set 0 a.f x\n"                     // not a number
          "set 0 undeclared 1\n"
          "copy * a.b.c android.scaler.availableStreamConfigurations\n"
          "frobnicate\n",
          f);
    fclose(f);
    Config config;
    warnings = 0;
    CHECK(hyos::micam::loadConfig(path, config));
    CHECK(warnings == 6);
    CHECK(config.module == "/x/camera.so");
    CHECK(config.cameras.size() == 2 && config.cameras[1].id == 52 && config.cameras[1].role == 20);
    CHECK(config.tags.size() == 3 && config.tags[0].type == TYPE_INT32);
    CHECK(config.sets.size() == 3);
    if (config.sets.size() == 3) {
        const auto& ints = config.sets[0];
        int32_t expected[] = {1, 16, -3};
        CHECK(ints.camera == -1 && ints.count == 3 && ints.data.size() == sizeof(expected) &&
              memcmp(ints.data.data(), expected, sizeof(expected)) == 0);
        CHECK(config.sets[1].camera == 52 && config.sets[1].count == 2 && config.sets[1].data.size() == 16);
        float value;
        memcpy(&value, config.sets[2].data.data(), sizeof(value));
        CHECK(config.sets[2].count == 1 && value == 1.5f);
    }
    CHECK(config.copies.size() == 1 && config.copies[0].camera == -1);
    CHECK(!hyos::micam::loadConfig("/nonexistent/hyos_micam.conf", config));
}

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    shipped(argv[1]);
    synthetic(argv[2]);
    if (failures == 0) printf("config test passed\n");
    return failures == 0 ? 0 : 1;
}
