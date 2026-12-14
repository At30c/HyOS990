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
    // The rear portrait camera: wide 0 master, ultra wide 2 slave, Xiaomi role 61.
    CHECK(config.logicals.size() == 1 && config.logicals[0].as == 3 && config.logicals[0].role == 61 && config.logicals[0].master == 0 &&
          config.logicals[0].slave == 2);
    std::set<std::string> names;
    bool role = false, roles = false;
    for (const auto& tag : config.tags) {
        CHECK(names.insert(tag.name).second);
        // The app reads the 60 fps video table under its Qualcomm name on a non-MediaTek SoC.
        CHECK(tag.name.rfind("xiaomi.", 0) == 0 || tag.name.rfind("com.xiaomi.", 0) == 0 ||
              tag.name.rfind("org.quic.camera2.customhfrfps.info.", 0) == 0 ||
              (tag.name.rfind("com.mediatek.", 0) == 0 && tag.id != 0));
        // Only the MediaTek ids the RAW plugins read by number are fixed.
        CHECK(tag.id == 0 || tag.name.rfind("com.mediatek.", 0) == 0);
        if (tag.name == "com.xiaomi.cameraid.role.cameraId") role = tag.type == TYPE_INT32;
        if (tag.name == "com.xiaomi.cameraid.role.cameraIds") roles = tag.type == TYPE_INT32;
        // Declared by the MIVI core itself.
        CHECK(tag.name != "com.xiaomi.ext.capabilities.watermark.version");
        CHECK(tag.name != "com.xiaomi.control.qcfa.isSuperRemosaic");
    }
    CHECK(role && roles);
    CHECK(config.copies.size() == 3);
    // RAW plugins: the black level the HDR plugins would otherwise force to 256, and the sections
    // of the MediaTek ids read by number kept free (docs/micam-raw-plugins.md).
    bool black = false;
    for (const auto& r : config.results) {
        if (r.tag == "android.sensor.dynamicBlackLevel") black = r.camera == -1 && r.values.size() == 4;
    }
    CHECK(black);
    std::set<uint32_t> reserved(config.reserved.begin(), config.reserved.end());
    CHECK(reserved.count(0x8024) == 1 && reserved.count(0x9100) == 1 && reserved.count(0x9101) == 1);
    // Auto super night of the photo mode: a night statement and the checker tag as a byte blob.
    bool checker = false;
    for (const auto& tag : config.tags) {
        if (tag.name == "xiaomi.supernight.checker") checker = tag.type == TYPE_BYTE;
    }
    CHECK(!config.nights.empty() && config.nights[0].frames >= 1 && checker);
    printf("shipped: %zu cameras, %zu tags, %zu copies, %zu results, %zu derived\n", config.cameras.size(),
           config.tags.size(), config.copies.size(), config.results.size(), config.derives.size());
}

static void synthetic(const char* path) {
    FILE* f = fopen(path, "w");
    fputs("module /x/camera.so  # comment\n"
          "camera 0 0\n"
          "camera 52 20\n"
          "camera 20 60 7\n"                  // framework id 7
          "camera -1 0\n"                     // bad id
          "camera 3 0 x\n"                    // bad framework id
          "fusion 20 8 30\n"
          "fusion 20 8 4\n"                   // app max under the HAL max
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
          "tag m.k.g int32 0x80060010\n"      // fixed id
          "tag m.k.h int32 0x10\n"            // fixed id outside the vendor range
          "tag m.k.i int32 0xF0000001\n"      // fixed id in the core range
          "reserve 0x80240001\n"
          "reserve 7\n"                       // not a vendor id
          "result * android.sensor.dynamicBlackLevel 0 0 0 0\n"
          "result 20 a.b.c @android.sensor.info.whiteLevel\n"
          "result 20 a.b.c @x 1\n"            // '@' with more values
          "result 20 a.b.c\n"                 // no value
          "derive * m.k.g android.sensor.sensitivity 10.24\n"
          "derive * m.k.g android.sensor.sensitivity x\n"  // not a number
          "night 20 1500 2000\n"              // default burst: 6 frames, EV 0
          "night * 800 1000 4 -2 0 2\n"       // 4 frames, 3 EVs given
          "night 0 1500 2000 9\n"             // more than 8 frames
          "night 0 1500 2000 6 1 2 3 4 5 6 7 8 9\n"  // more than 8 EVs
          "night 0 0 2000\n"                  // enter not positive
          "nightexp 0 4 250 3200\n"           // 4x, up to 250 ms and ISO 3200
          "nightexp * 0.5 250 3200\n"         // gain below 1
          "nightexp 0 4 2000 3200\n"          // exposure cap above 1 s
          "hdr 0 6 -16 -16 -16 -16 -16 -16\n"  // 6 frames at -1 EV
          "hdr * 7\n"                         // more than 6 frames
          "hdr 0 6 0 0 0 0 0 0 0\n"           // more than 6 EVs
          "logical 61 61 0 2\n"
          "logical 62 61 0 0\n"               // slave is the master
          "logical 62 61 0\n"                 // no slave
          "frobnicate\n",
          f);
    fclose(f);
    Config config;
    warnings = 0;
    CHECK(hyos::micam::loadConfig(path, config));
    CHECK(warnings == 23);
    CHECK(config.logicals.size() == 1 && config.logicals[0].as == 61 && config.logicals[0].role == 61 &&
          config.logicals[0].master == 0 && config.logicals[0].slave == 2);
    CHECK(config.hdrs.size() == 1 && config.hdrs[0].camera == 0 && config.hdrs[0].frames == 6 &&
          config.hdrs[0].ev[0] == -16 && config.hdrs[0].ev[5] == -16);
    CHECK(config.nightExposures.size() == 1 && config.nightExposures[0].camera == 0 &&
          config.nightExposures[0].gain == 4.0 && config.nightExposures[0].maxMs == 250.0 &&
          config.nightExposures[0].maxIso == 3200);
    CHECK(config.nights.size() == 2 && config.nights[0].camera == 20 && config.nights[0].frames == 6 &&
          config.nights[0].captureMs == 2000 && config.nights[0].ev[0] == 0);
    CHECK(config.nights.size() == 2 && config.nights[1].camera == -1 && config.nights[1].frames == 4 &&
          config.nights[1].ev[0] == -2 && config.nights[1].ev[2] == 2 && config.nights[1].ev[3] == 0);
    CHECK(config.module == "/x/camera.so");
    CHECK(config.cameras.size() == 3 && config.cameras[1].id == 52 && config.cameras[1].role == 20 &&
          config.cameras[1].as == 52);
    CHECK(config.cameras.size() == 3 && config.cameras[2].id == 20 && config.cameras[2].as == 7);
    CHECK(config.fusions.size() == 1 && config.fusions[0].camera == 20 && config.fusions[0].halMax == 8.0f &&
          config.fusions[0].appMax == 30.0f);
    CHECK(config.tags.size() == 4 && config.tags[0].type == TYPE_INT32 && config.tags[0].id == 0);
    CHECK(config.tags.size() == 4 && config.tags[3].name == "m.k.g" && config.tags[3].id == 0x80060010u);
    CHECK(config.reserved.size() == 1 && config.reserved[0] == 0x8024);
    CHECK(config.results.size() == 2 && config.results[0].camera == -1 &&
          config.results[0].values.size() == 4 && config.results[1].camera == 20 &&
          config.results[1].values[0] == "@android.sensor.info.whiteLevel");
    CHECK(config.derives.size() == 1 && config.derives[0].factor == 10.24 &&
          config.derives[0].source == "android.sensor.sensitivity");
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
