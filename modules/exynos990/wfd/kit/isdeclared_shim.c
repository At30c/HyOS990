// HyOS990 WFD test kit only (never installed): LD_PRELOAD shim for the HyperOS wfdservice64 run
// from su. The kit registers our session instances without a VINTF declaration, and the
// libwfdservice helper checks AServiceManager_isDeclared before it binds; this answers true for the
// wifidisplaysession_aidl instances and forwards every other name. By At30c, GPL-3.0-or-later.
#include <dlfcn.h>
#include <stdbool.h>
#include <string.h>

static const char kPrefix[] = "vendor.qti.hardware.wifidisplaysession_aidl.";

bool AServiceManager_isDeclared(const char* instance) {
    static bool (*real)(const char*);
    if (instance && strncmp(instance, kPrefix, sizeof(kPrefix) - 1) == 0) return true;
    if (!real) real = (bool (*)(const char*))dlsym(RTLD_NEXT, "AServiceManager_isDeclared");
    return real ? real(instance) : false;
}
