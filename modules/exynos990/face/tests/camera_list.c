/*
 * HyOS990: lists every camera the Samsung Exynos 990 HAL3 module knows, hidden ids included, without
 * opening any, for the face unlock work: which camera is the secure face camera libFaceService looks
 * for (front facing, SECURE_IMAGE_DATA, samsung.android.control.availableFaceLockFpsRange).
 * By At30c, GPL-3.0-or-later.
 *
 *   camera_list [module] [MAX_ID] [full ID...]
 *
 * For each id from 0 to MAX_ID (default 63) that get_camera_info accepts it prints the facing, cost,
 * conflicting devices, capabilities, active array size, the output stream formats and the Samsung
 * face tags; "full ID" also dumps every static entry of that id. Run as root with vendor.camera.provider
 * and cameraserver stopped; it drops to the provider identity like zoom_probe.
 */
#include <dlfcn.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <hardware/camera3.h>
#include <hardware/camera_common.h>
#include <hardware/hardware.h>
#include <system/camera_metadata.h>
#include <system/camera_vendor_tags.h>

int set_camera_metadata_vendor_ops(const vendor_tag_ops_t* query_ops);

static vendor_tag_ops_t g_vops;
static int g_have_vops;

static void cb_status(const struct camera_module_callbacks* cb, int id, int status) { (void)cb; (void)id; (void)status; }
static void cb_torch(const struct camera_module_callbacks* cb, const char* id, int status) { (void)cb; (void)id; (void)status; }
static const camera_module_callbacks_t g_mcb = {cb_status, cb_torch};

static int find_tag(const char* full, uint32_t* tag) {
    if (!g_have_vops) return -1;
    int n = g_vops.get_tag_count(&g_vops);
    if (n <= 0) return -1;
    uint32_t* tags = calloc((size_t)n, sizeof(*tags));
    if (!tags) return -1;
    g_vops.get_all_tags(&g_vops, tags);
    int found = -1;
    for (int i = 0; i < n && found; i++) {
        const char* s = g_vops.get_section_name(&g_vops, tags[i]);
        const char* t = g_vops.get_tag_name(&g_vops, tags[i]);
        if (!s || !t) continue;
        size_t sl = strlen(s);
        if (!strncmp(full, s, sl) && full[sl] == '.' && !strcmp(full + sl + 1, t)) { *tag = tags[i]; found = 0; }
    }
    free(tags);
    return found;
}

static void print_values(const camera_metadata_ro_entry_t* e, size_t max) {
    size_t n = e->count < max ? e->count : max;
    for (size_t i = 0; i < n; i++) {
        switch (e->type) {
            case TYPE_BYTE: printf(" %u", e->data.u8[i]); break;
            case TYPE_INT32: printf(" %d", e->data.i32[i]); break;
            case TYPE_FLOAT: printf(" %g", e->data.f[i]); break;
            case TYPE_INT64: printf(" %lld", (long long)e->data.i64[i]); break;
            case TYPE_DOUBLE: printf(" %g", e->data.d[i]); break;
            case TYPE_RATIONAL: printf(" %d/%d", e->data.r[i].numerator, e->data.r[i].denominator); break;
        }
    }
    if (e->count > n) printf(" ... (%zu)", e->count);
}

static void dump(const camera_metadata_t* m) {
    size_t count = get_camera_metadata_entry_count(m);
    for (size_t i = 0; i < count; i++) {
        camera_metadata_ro_entry_t e;
        if (get_camera_metadata_ro_entry(m, i, &e)) continue;
        const char* s = get_camera_metadata_section_name(e.tag);
        const char* t = get_camera_metadata_tag_name(e.tag);
        printf("    0x%08x %s.%s:", e.tag, s ? s : "?", t ? t : "?");
        print_values(&e, 24);
        printf("\n");
    }
}

static void summary(int id, const struct camera_info* info) {
    const camera_metadata_t* m = info->static_camera_characteristics;
    camera_metadata_ro_entry_t e;
    printf("camera %d: facing %d, orientation %d, cost %d", id, info->facing, info->orientation, info->resource_cost);
    for (size_t i = 0; i < info->conflicting_devices_length; i++) printf(", conflicts %s", info->conflicting_devices[i]);
    printf("\n");
    if (!m) return;
    int secure = 0;
    if (!find_camera_metadata_ro_entry(m, ANDROID_REQUEST_AVAILABLE_CAPABILITIES, &e)) {
        printf("  capabilities:");
        print_values(&e, 32);
        for (size_t i = 0; i < e.count; i++) secure |= e.data.u8[i] == ANDROID_REQUEST_AVAILABLE_CAPABILITIES_SECURE_IMAGE_DATA;
        printf("%s\n", secure ? "  (SECURE_IMAGE_DATA)" : "");
    }
    if (!find_camera_metadata_ro_entry(m, ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, &e)) { printf("  active array:"); print_values(&e, 4); printf("\n"); }
    if (!find_camera_metadata_ro_entry(m, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, &e)) {
        printf("  output streams (format WxH):");
        int shown = 0;
        for (size_t i = 0; i + 3 < e.count && shown < 24; i += 4) {
            if (e.data.i32[i + 3] != ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT) continue;
            printf(" 0x%x:%dx%d", e.data.i32[i], e.data.i32[i + 1], e.data.i32[i + 2]); shown++;
        }
        printf("\n");
    }
    static const char* names[] = {"samsung.android.control.availableFaceLockFpsRange", "samsung.android.control.availableFeatures",
                                  "samsung.android.control.pafMode", "samsung.android.control.shootingMode",
                                  "samsung.android.control.cameraClient", "samsung.android.control.deviceState"};
    for (size_t k = 0; k < sizeof(names) / sizeof(names[0]); k++) {
        uint32_t tag;
        if (find_tag(names[k], &tag)) continue;
        if (!find_camera_metadata_ro_entry(m, tag, &e)) { printf("  %s (0x%08x):", names[k], tag); print_values(&e, 24); printf("\n"); }
    }
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (getuid() == 0) {
        gid_t groups[] = {1005, 1006, 1004, 1026, 1018};
        if (setgroups(5, groups) || setgid(1047) || setuid(1047)) { perror("drop to cameraserver"); return 1; }
        FILE* con = fopen("/proc/thread-self/attr/current", "we");
        if (!con || fputs("u:r:hal_camera_default:s0", con) < 0 || fclose(con)) { perror("setcon"); return 1; }
    }
    const char* path = "/vendor/lib64/hw/camera.exynos990.so";
    int arg = 1, max_id = 63;
    if (argc > arg && argv[arg][0] == '/') path = argv[arg++];
    if (argc > arg && strcmp(argv[arg], "full")) max_id = atoi(argv[arg++]);
    void* lib = dlopen(path, RTLD_NOW);
    if (!lib) { printf("dlopen %s: %s\n", path, dlerror()); return 1; }
    camera_module_t* mod = (camera_module_t*)dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
    if (!mod) { printf("no HMI\n"); return 1; }
    if (mod->init) mod->init();
    if (mod->set_callbacks) mod->set_callbacks(&g_mcb);
    if (mod->get_vendor_tag_ops) { mod->get_vendor_tag_ops(&g_vops); g_have_vops = !set_camera_metadata_vendor_ops(&g_vops); }
    printf("module %s, api 0x%x, get_number_of_cameras %d\n", path, mod->common.module_api_version, mod->get_number_of_cameras());
    for (int id = 0; id <= max_id; id++) {
        struct camera_info info;
        memset(&info, 0, sizeof(info));
        if (mod->get_camera_info(id, &info)) continue;
        summary(id, &info);
    }
    for (; arg < argc; arg++) {
        if (strcmp(argv[arg], "full") || arg + 1 >= argc) continue;
        int id = atoi(argv[++arg]);
        struct camera_info info;
        memset(&info, 0, sizeof(info));
        if (mod->get_camera_info(id, &info) || !info.static_camera_characteristics) { printf("camera %d: no info\n", id); continue; }
        printf("camera %d static metadata:\n", id);
        dump(info.static_camera_characteristics);
    }
    _exit(0);
}
