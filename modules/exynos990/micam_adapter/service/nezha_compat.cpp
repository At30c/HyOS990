// HyOS990: the nezha MIVI entry points that rodin's MIVI stack does not export.
//
// The service loads rodin's MIVI core (the only MIVI core with a platform adapter interface we
// can implement), but the portrait plugins come from nezha, the main donor
// (com.xiaomi.plugin.capdepth, capbokeh, capdepthrefine, depurple and their helpers
// libaispalgoprocessor, libcom.xiaomi.cam.miexifmgr, libmetatagwrapper). nezha's helper
// libraries (libcom.xiaomi.pluginutils, libcom.xiaomi.debug, com.xiaomi.camdfx) are a newer API
// than rodin's: 16 strong symbols those plugins import are missing from rodin's copies
// (docs/micam-portrait.md, "Bridge"). They are all logging, dump, performance lock and fault
// report (DFX) calls with no effect on the images, so they are defined here as no-ops (the
// two log calls are forwarded to logcat). This file is part of the service executable and the
// symbols are exported dynamically: the main executable is in the linker's global group, so it
// satisfies those plugins when the core loads them.
//
// Calling convention notes (AArch64, Itanium C++ ABI, nezha libc++ = std::__1):
// - std::string passed by value is a non-trivial type: the caller builds a temporary, passes its
//   address and destroys it afterwards, so the callee only receives a pointer.
// - CameraDFX::GetExifInfo returns a std::string through x8 (nezha com.xiaomi.camdfx.so stores
//   zeros to [x8], [x8+8], [x8+16] first). A libc++ std::string of 24 zero bytes is the empty
//   short string, so a 24-byte struct returned in memory (also through x8) is a valid result.
// - The constructors and destructors do nothing: every caller seen allocates the object itself
//   (ReportToDFX(code, int) memsets 4224 bytes and calls the constructor) and every other
//   DFXEvent member it calls is defined here too.
// By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosNezhaCompat"

#include <cstdarg>
#include <cstdint>

#include <android/log.h>

#define HYOS_EXPORT __attribute__((visibility("default"), used))

namespace {

struct EmptyString {
    uint64_t words[3];
};

void forwardLog(const char* tag, const char* fmt, va_list args) {
    if (fmt == nullptr) return;
    __android_log_vprint(ANDROID_LOG_DEBUG, tag != nullptr ? tag : LOG_TAG, fmt, args);
}

}  // namespace

extern "C" {

// midebug (libcom.xiaomi.debug): offline log switches, 4-byte objects in nezha. Zero = off.
HYOS_EXPORT uint32_t gNezhaOfflineLogGroup __asm__("_ZN7midebug21gMiCamOfflineLogGroupE") = 0;
HYOS_EXPORT uint32_t gNezhaOfflineLogLevel __asm__("_ZN7midebug21gMiCamOfflineLogLevelE") = 0;

// midebug::Log::catchLogEncryptLog(unsigned group, const char* file, int line,
//                                  const char* func, char level, const char* fmt, ...)
HYOS_EXPORT void nezhaCatchLogEncryptLog(uint32_t, const char*, int, const char*, char,
                                         const char* fmt, ...) __asm__(
        "_ZN7midebug3Log18catchLogEncryptLogEjPKciS2_cS2_z");
void nezhaCatchLogEncryptLog(uint32_t, const char*, int, const char*, char, const char* fmt,
                             ...) {
    va_list args;
    va_start(args, fmt);
    forwardLog(LOG_TAG, fmt, args);
    va_end(args);
}

// mialgo2::PluginUtils::printAndroidAndOfflineLog(int level, const char* tag, const char* fmt, ...)
HYOS_EXPORT void nezhaPrintAndroidAndOfflineLog(int, const char* tag, const char* fmt, ...) __asm__(
        "_ZN7mialgo211PluginUtils25printAndroidAndOfflineLogEiPKcS2_z");
void nezhaPrintAndroidAndOfflineLog(int, const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    forwardLog(tag, fmt, args);
    va_end(args);
}

// mialgo2::PluginUtils::dumpToFile(const char*, MiImageBuffer*, std::string*): image dumps.
HYOS_EXPORT int nezhaDumpToFile(const char*, void*, void*) __asm__(
        "_ZN7mialgo211PluginUtils10dumpToFileEPKcPNS_13MiImageBufferEPNSt3__112basic_stringIcNS5_"
        "11char_traitsIcEENS5_9allocatorIcEEEE");
int nezhaDumpToFile(const char*, void*, void*) { return 0; }

// mialgo2::PluginUtils::generateJsonFileOfDump(std::string, std::map<...>&, unsigned, unsigned,
//                                              MiaParams*, CreateInfo*, PreProcessInfo*,
//                                              ProcessRequestInfo*): dump descriptions.
HYOS_EXPORT int nezhaGenerateJsonFileOfDump(void*, void*, uint32_t, uint32_t, void*, void*, void*,
                                            void*) __asm__(
        "_ZN7mialgo211PluginUtils22generateJsonFileOfDumpENSt3__112basic_stringIcNS1_11char_"
        "traitsIcEENS1_9allocatorIcEEEERNS1_3mapIjNS1_6vectorIS7_NS5_IS7_EEEENS1_4lessIjEENS5_"
        "INS1_4pairIKjSB_EEEEEEjjP9MiaParamsP10CreateInfoP14PreProcessInfoP18ProcessRequestInfo");
int nezhaGenerateJsonFileOfDump(void*, void*, uint32_t, uint32_t, void*, void*, void*, void*) {
    return 0;
}

// mialgo2::PluginPerfLockManager(unsigned timeout, Perf_Lock_Algo, bool) and its destructor:
// Qualcomm perf locks (CPU boost hints); nothing to hold on the Exynos service.
HYOS_EXPORT void nezhaPerfLockCtor(void*, uint32_t, int, bool) __asm__(
        "_ZN7mialgo221PluginPerfLockManagerC1EjNS_14Perf_Lock_AlgoEb");
void nezhaPerfLockCtor(void*, uint32_t, int, bool) {}
HYOS_EXPORT void nezhaPerfLockDtor(void*) __asm__("_ZN7mialgo221PluginPerfLockManagerD1Ev");
void nezhaPerfLockDtor(void*) {}

// DFXEvent (com.xiaomi.camdfx): Xiaomi fault reports.
HYOS_EXPORT void nezhaDfxEventCtor(void*, int) __asm__("_ZN8DFXEventC1E12DFXErrorCode");
void nezhaDfxEventCtor(void*, int) {}
HYOS_EXPORT void nezhaDfxEventDtor(void*) __asm__("_ZN8DFXEventD1Ev");
void nezhaDfxEventDtor(void*) {}
HYOS_EXPORT void nezhaDfxSetErrorPicture(void*, void*) __asm__(
        "_ZN8DFXEvent15setErrorPictureENSt3__112basic_stringIcNS0_11char_traitsIcEENS0_9allocato"
        "rIcEEEE");
void nezhaDfxSetErrorPicture(void*, void*) {}
HYOS_EXPORT void nezhaDfxSetSkynetMessage(void*, void*) __asm__(
        "_ZN8DFXEvent16setSkynetMessageENSt3__112basic_stringIcNS0_11char_traitsIcEENS0_9allocat"
        "orIcEEEE");
void nezhaDfxSetSkynetMessage(void*, void*) {}
HYOS_EXPORT int nezhaDfxPutString(void*, const void*, const void*, bool) __asm__(
        "_ZN8DFXEvent9putStringERKNSt3__112basic_stringIcNS0_11char_traitsIcEENS0_9allocatorIcEE"
        "EES8_b");
int nezhaDfxPutString(void*, const void*, const void*, bool) { return 0; }

// CameraDFX (com.xiaomi.camdfx): static report entry points.
HYOS_EXPORT EmptyString nezhaGetExifInfo(void*) __asm__(
        "_ZN9CameraDFX11GetExifInfoENSt3__112basic_stringIcNS0_11char_traitsIcEENS0_9allocatorIc"
        "EEEE");
EmptyString nezhaGetExifInfo(void*) { return EmptyString{}; }
HYOS_EXPORT int nezhaReportToDfxCode(int, int) __asm__("_ZN9CameraDFX11ReportToDFXE12DFXErrorCodei");
int nezhaReportToDfxCode(int, int) { return 0; }
HYOS_EXPORT int nezhaReportToDfxEvent(void*, int) __asm__(
        "_ZN9CameraDFX11ReportToDFXER8DFXEventi");
int nezhaReportToDfxEvent(void*, int) { return 0; }

}  // extern "C"
