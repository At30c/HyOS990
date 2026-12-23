// HyOS990: configuration of the Exynos MIVI adapter (/vendor/etc/hyos_micam.conf).
// By At30c, GPL-3.0-or-later.
//
// One statement per line, '#' starts a comment; tags may be declared after the set/copy lines:
//   module <path>                       Samsung camera HAL3 module (default camera.exynos990.so)
//   camera <id> <role> [<as>]           a Samsung camera handed to the framework (in file order)
//                                       with its Xiaomi role (sets com.xiaomi.cameraid.role.cameraId
//                                       and role.cameraIds when those tags are declared), under the
//                                       framework id <as> (default: the Samsung id). The other
//                                       statements name the Samsung id.
//   tag <full.name> <type> [<id>]       Xiaomi vendor tag: byte | int32 | float | int64 | double |
//                                       rational; section = name up to the last dot. With <id> the
//                                       tag keeps that fixed id (the MediaTek ids the rodin plugins
//                                       read by number); a Samsung tag with the same id and type
//                                       serves it under both names
//   reserve <id>                        the section of <id> is kept free of the numbered Xiaomi
//                                       sections (a MediaTek id a plugin reads, not declared here)
//   result <id|*> <full.name> <v...>    value put in every frame result (the one carrying
//                                       android.sensor.exposureTime), replacing the HAL's; a
//                                       declared or Android tag. "@<android tag>" as the only
//                                       value takes it from the camera characteristics
//   derive <id|*> <full.name> <source> <factor>
//                                       in those results, <full.name> = <source> × <factor> per
//                                       element (source: any tag of the result, Samsung ones too);
//                                       a rational target gets denominator 65536
//   set <id|*> <full.name> <v...>       static value of a declared tag (rational: num/den pairs)
//   copy <id|*> <full.name> <android tag>
//                                       a declared tag takes the value of a standard tag of the
//                                       same type from the Samsung characteristics
//   request <full.name>                 a declared tag listed in android.request.availableRequestKeys
//                                       and availableResultKeys (the HyperOS app turns features on
//                                       only for listed keys, n9.d.S0)
//   night <id|*> <enter> <capture ms> [<frames> [<ev>...]]
//                                       low-light detection standing in for the Xiaomi scene
//                                       detector: when exposure ms × ISO / 100 × the post-RAW boost
//                                       reaches <enter> (and until it falls below half of it), the
//                                       frame result carries xiaomi.ai.misd.NonSemanticScene night
//                                       on and xiaomi.ai.misd.SuperNightCaptureExpTime with
//                                       <capture ms>, which turn on the app's auto super night,
//                                       and xiaomi.supernight.checker with <frames> (1..8, default
//                                       6) and up to 8 per-frame EVs (default 0): the burst the
//                                       MIVI super night photographer requests
//   params <id> <key=value;...>         CameraParameters string handed to the Samsung HAL
//                                       set_parameters extension (camera3_device_ops reserved[0])
//                                       after each stream configuration of that camera; it starts
//                                       the HAL plugin loader (the fusion plugins of camera 20)
//   fusion <id> <hal max> <app max>     the Samsung seamless zoom camera: the app zoom (crop region
//                                       and android.control.zoomRatio, up to <app max>, announced
//                                       as availableMaxDigitalZoom) goes to the HAL as
//                                       samsung.android.scaler.zoomRatio with the crop region
//                                       capped at <hal max>; the fusion plugin crops the rest. The
//                                       AE target range is fixed at its maximum (both sensors in
//                                       step), and the logical multi-camera entries are removed.
//   rawscale <id|*> <mul> <add> <max>   every RAW16 frame of that camera is rewritten in place as
//                                       min(v × <mul> + <add>, <max>) before it goes to the MIVI
//                                       core. The rodin ArcSoft super night takes MediaTek 14-bit
//                                       RAW with a black level near 1024 from its own per-sensor
//                                       table; the Samsung RAW16 is 10-bit with the black removed
//                                       (kept for the other RAW plugins; unused by our own merge)
//   nightexp <id|*> <gain> <max ms> <max iso>
//                                       the super night burst frames (requests with a RAW16 buffer
//                                       while the `night` state is on) go to the HAL with manual
//                                       exposure: the last auto-exposed frame's exposure × ISO
//                                       times <gain>, as exposure time up to <max ms> first, the
//                                       rest as ISO up to <max iso>. The Samsung HAL otherwise keeps
//                                       the preview's short exposure for the burst
//   nightexp <id|*> <gain> <max ms> <max iso> yuv
//                                       the same for the multi-frame YUV photo burst (still capture
//                                       requests) while the scene is dark, and the night state is
//                                       not shown to the app, so it never asks for the RAW super
//                                       night: the Samsung HAL aborts a RAW capture in its dual
//                                       seamless zoom mode ("reprocessing fail!!! pipeId 209",
//                                       23/12/2026); our multi-frame merge (hwproc MfnrInstance)
//                                       then merges the long frames
//   hdr <id|*> <frames> <ev>...         the RAW HDR shot (docs/micam-raw-plugins.md): while the app's
//                                       HDR is on (xiaomi.hdr.hdrChecker.status 2), the frame results
//                                       report an HDR scene (xiaomi.hdr.hdrDetected and the
//                                       xiaomi.hdr.hdrChecker burst plan: <frames>, 1 to 6, and up to
//                                       6 per-frame EVs in the checker's units). The burst frames
//                                       (a RAW16 buffer and xiaomi.hdr.raw.enabled) go to the HAL with
//                                       manual exposure: the last auto-exposed frame's exposure
//                                       scaled by the frame's android.control.aeExposureCompensation
//                                       (in the characteristics' compensation steps), ISO kept
//   hdr <id|*> <frames> <ev>... yuv  while the app's HDR is not off (nezha's "HDR A" is sent as 2) and
//                                       2 % or more of the last preview is blown (luma 250 and up), the
//                                       multi-frame YUV photo burst
//                                       (still capture requests) goes at <ev> (the first one, in
//                                       compensation steps), ISO kept, and the app is not told (no
//                                       RAW HDR burst: camera 20 cannot capture RAW, 23/12/2026); each
//                                       such frame result carries xiaomi.hyos990.hdrGain (float, the
//                                       light it lacks), which our hwproc MfnrInstance gives back
//                                       after the merge with its local tone map (yuvtone.h)
//   logical <as> <role> <master> <slave>
//                                       a logical multi-camera of two Samsung cameras opened
//                                       together (the rear portrait camera, Xiaomi role 61:
//                                       docs/micam-portrait.md), under the framework id <as>, with
//                                       the master's characteristics. Its physical ids are the
//                                       framework ids of the two cameras when they are handed over,
//                                       100 + the Samsung id otherwise; streams of the slave's
//                                       physical id go to the slave, the rest to the master
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hyos::micam {

struct Config {
    struct Camera {
        int id;  // Samsung camera id
        int role;
        int as;  // framework id
    };
    struct Tag {
        std::string name;  // full name
        int type;          // AOSP camera_metadata type
        uint32_t id = 0;   // fixed vendor id; 0 = numbered by the adapter
    };
    struct Result {
        int camera;  // -1 = every camera
        std::string tag;
        std::vector<std::string> values;  // packed once the tag type is known (packConfigValues)
    };
    struct Derive {
        int camera;  // -1 = every camera
        std::string tag;
        std::string source;
        double factor;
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
    struct Params {
        int camera;
        std::string text;
    };
    struct Fusion {
        int camera;
        float halMax;
        float appMax;
    };
    struct RawScale {
        int camera;  // -1 = every camera
        int mul;
        int add;
        int max;
    };
    struct Night {
        int camera;      // -1 = every camera
        double enter;    // exposure ms × ISO / 100 at or above which the scene is dark
        int captureMs;   // capture time announced to the app
        int frames = 6;  // super night burst length (xiaomi.supernight.checker number)
        int ev[8] = {};  // per-frame EV of the burst
    };
    struct NightExposure {
        int camera;     // -1 = every camera
        double gain;    // exposure × ISO of the burst frames over the last auto-exposed frame's
        double maxMs;   // longest exposure per frame
        int maxIso;     // highest ISO per frame
        bool yuv = false;  // the YUV photo burst instead of the RAW super night (the app is not told)
    };
    struct Hdr {
        int camera;      // -1 = every camera
        int frames = 6;  // xiaomi.hdr.hdrChecker number
        int ev[6] = {};  // per-frame EV, in the checker's units
        bool yuv = false;  // the YUV photo burst at ev[0] (the app is not told; xiaomi.hyos990.hdrGain per frame)
    };
    struct Logical {
        int as;      // framework id
        int role;    // Xiaomi role
        int master;  // Samsung ids
        int slave;
    };

    std::string module = "/vendor/lib64/hw/camera.exynos990.so";
    std::vector<Camera> cameras;
    std::vector<Tag> tags;
    std::vector<Set> sets;
    std::vector<Copy> copies;
    std::vector<Params> params;
    std::vector<Fusion> fusions;
    std::vector<uint32_t> reserved;  // vendor section numbers (id >> 16) kept free
    std::vector<Result> results;
    std::vector<Derive> derives;
    std::vector<Night> nights;
    std::vector<RawScale> rawScales;
    std::vector<NightExposure> nightExposures;
    std::vector<Hdr> hdrs;
    std::vector<Logical> logicals;
    std::vector<std::string> requestKeys;  // tags listed as request and result keys
};

// Parses the file; bad lines are logged and skipped. Returns false if the file cannot be read.
bool loadConfig(const char* path, Config& config);

// Packs text values of an AOSP metadata type (rational: num/den pairs); count is in elements.
bool packConfigValues(int type, const std::vector<const char*>& values, std::vector<uint8_t>& data,
                      size_t& count);

}  // namespace hyos::micam
