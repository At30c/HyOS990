/*
 * HyOS990 camera module wrapper (camera.unihal) for the Exynos 990 Samsung camera HAL3 module.
 * By At30c, GPL-3.0-or-later.
 *
 * The LineageOS Samsung camera provider (hardware/samsung aidl/camera, Apache-2.0) loads the
 * "camera.unihal" module first and falls back to "camera.<platform>". This module takes that first
 * slot: it opens the real Samsung module (camera.exynos990.so), forwards every call and adds what
 * the HyperOS camera app (MiuiCamera) reads from the Xiaomi camera HAL:
 *
 *   - vendor tags declared in /vendor/etc/hyos_camera.conf, appended after the Samsung sections of
 *     get_vendor_tag_ops (new section indexes, so no Samsung tag id changes);
 *   - static values of those tags per camera id, added to the characteristics of get_camera_info
 *     and listed in android.request.availableCharacteristicsKeys.
 *
 * Configuration (one statement per line, '#' starts a comment):
 *   module <path>                         real HAL3 module (default below)
 *   tag <section.name> <type>             byte | int32 | float | int64 | double | rational
 *   set <camera id> <section.name> <v...> static value of a declared tag (one or more numbers;
 *                                         rational takes num/den pairs)
 *   copy <camera id> <section.name> <standard tag>
 *                                         a declared tag takes the value of a standard Android
 *                                         tag of the same type from the HAL characteristics (for
 *                                         keys the app reads only under a Xiaomi name)
 * A camera id of "*" means every camera.
 */

#define LOG_TAG "hyos_camera"

#include <dlfcn.h>
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <android/log.h>
#include <hardware/camera_common.h>
#include <hardware/hardware.h>
#include <system/camera_metadata.h>
#include <system/camera_vendor_tags.h>

#include "logical_camera.h"

// Exported by libcamera_metadata (system/media private camera_metadata_hidden.h).
int set_camera_metadata_vendor_ops(const vendor_tag_ops_t* query_ops);

#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define ALOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#ifndef CONFIG_PATH
#define CONFIG_PATH "/vendor/etc/hyos_camera.conf"
#endif
#define DEFAULT_MODULE "/vendor/lib64/hw/camera.exynos990.so"
#define MAX_TAGS 1024
#define MAX_SECTIONS 64
#define MAX_SETS 4096
#define MAX_VALUES 64
#define MAX_CAMERAS 128
#define MAX_COPIES 256

struct tag_def {
    char section[96];
    char name[96];
    int type;
    uint32_t id;
};

struct set_def {
    int camera;
    int tag;  // index in tags[]
    int count;
    union {
        uint8_t u8[MAX_VALUES * 8];
        int32_t i32[MAX_VALUES * 2];
        float f[MAX_VALUES * 2];
        int64_t i64[MAX_VALUES];
        double d[MAX_VALUES];
    } v;
};

struct copy_def {
    int camera;
    int tag;  // index in tags[]
    char source[128];
};

static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static camera_module_t* g_real;
static char g_module_path[256] = DEFAULT_MODULE;
static struct tag_def g_tags[MAX_TAGS];
static int g_tag_count;
static char g_sections[MAX_SECTIONS][96];
static int g_section_count;
static uint32_t g_first_section;  // section index (tag >> 16) of our first section
static struct set_def* g_sets;
static int g_set_count;
static struct copy_def g_copies[MAX_COPIES];
static int g_copy_count;
static vendor_tag_ops_t g_real_ops;
static int g_have_real_ops;
static vendor_tag_ops_t g_ops;
static camera_metadata_t* g_static[MAX_CAMERAS];
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static int parse_type(const char* s) {
    if (!strcmp(s, "byte")) return TYPE_BYTE;
    if (!strcmp(s, "int32")) return TYPE_INT32;
    if (!strcmp(s, "float")) return TYPE_FLOAT;
    if (!strcmp(s, "int64")) return TYPE_INT64;
    if (!strcmp(s, "double")) return TYPE_DOUBLE;
    if (!strcmp(s, "rational")) return TYPE_RATIONAL;
    return -1;
}

static int find_tag(const char* full) {
    for (int i = 0; i < g_tag_count; i++) {
        size_t n = strlen(g_tags[i].section);
        if (!strncmp(full, g_tags[i].section, n) && full[n] == '.' && !strcmp(full + n + 1, g_tags[i].name))
            return i;
    }
    return -1;
}

static int section_index(const char* section) {
    for (int i = 0; i < g_section_count; i++)
        if (!strcmp(g_sections[i], section)) return i;
    if (g_section_count == MAX_SECTIONS) return -1;
    snprintf(g_sections[g_section_count], sizeof(g_sections[0]), "%s", section);
    return g_section_count++;
}

static void parse_set(int line, char* rest) {
    char* save = NULL;
    char* cam = strtok_r(rest, " \t", &save);
    char* name = strtok_r(NULL, " \t", &save);
    if (!cam || !name) { ALOGW("line %d: set needs a camera id and a tag", line); return; }
    int t = find_tag(name);
    if (t < 0) { ALOGW("line %d: tag %s is not declared", line, name); return; }
    if (g_set_count == MAX_SETS) { ALOGW("line %d: too many values", line); return; }
    struct set_def* s = &g_sets[g_set_count];
    memset(s, 0, sizeof(*s));
    s->camera = strcmp(cam, "*") ? atoi(cam) : -1;
    s->tag = t;
    char* tok;
    while ((tok = strtok_r(NULL, " \t", &save)) && s->count < MAX_VALUES) {
        switch (g_tags[t].type) {
            case TYPE_BYTE: s->v.u8[s->count++] = (uint8_t)strtol(tok, NULL, 0); break;
            case TYPE_INT32: s->v.i32[s->count++] = (int32_t)strtol(tok, NULL, 0); break;
            case TYPE_FLOAT: s->v.f[s->count++] = strtof(tok, NULL); break;
            case TYPE_INT64: s->v.i64[s->count++] = strtoll(tok, NULL, 0); break;
            case TYPE_DOUBLE: s->v.d[s->count++] = strtod(tok, NULL); break;
            case TYPE_RATIONAL: {
                char* slash = strchr(tok, '/');
                s->v.i32[s->count * 2] = (int32_t)strtol(tok, NULL, 0);
                s->v.i32[s->count * 2 + 1] = slash ? (int32_t)strtol(slash + 1, NULL, 0) : 1;
                s->count++;
                break;
            }
        }
    }
    if (s->count == 0) { ALOGW("line %d: no value for %s", line, name); return; }
    g_set_count++;
}

static void load_config(void) {
    FILE* f = fopen(CONFIG_PATH, "re");
    if (!f) { ALOGW("%s: %s; only forwarding", CONFIG_PATH, strerror(errno)); return; }
    char buf[2048];
    int line = 0;
    while (fgets(buf, sizeof(buf), f)) {
        line++;
        char* hash = strchr(buf, '#');
        if (hash) *hash = 0;
        char* save = NULL;
        char* word = strtok_r(buf, " \t\r\n", &save);
        if (!word) continue;
        char* rest = strtok_r(NULL, "\r\n", &save);
        if (!strcmp(word, "module")) {
            char* path = rest ? strtok_r(rest, " \t", &save) : NULL;
            if (path) snprintf(g_module_path, sizeof(g_module_path), "%s", path);
        } else if (!strcmp(word, "tag")) {
            char* s2 = NULL;
            char* full = rest ? strtok_r(rest, " \t", &s2) : NULL;
            char* type = full ? strtok_r(NULL, " \t", &s2) : NULL;
            char* dot = full ? strrchr(full, '.') : NULL;
            int ty = type ? parse_type(type) : -1;
            if (!dot || dot == full || ty < 0 || g_tag_count == MAX_TAGS) {
                ALOGW("line %d: bad tag declaration", line);
                continue;
            }
            if (find_tag(full) >= 0) continue;
            struct tag_def* t = &g_tags[g_tag_count];
            *dot = 0;
            snprintf(t->section, sizeof(t->section), "%s", full);
            snprintf(t->name, sizeof(t->name), "%s", dot + 1);
            t->type = ty;
            if (section_index(t->section) < 0) { ALOGW("line %d: too many sections", line); continue; }
            g_tag_count++;
        } else if (!strcmp(word, "set")) {
            if (rest) parse_set(line, rest);
        } else if (!strcmp(word, "logical")) {
            char* s2 = NULL;
            char* tok = rest ? strtok_r(rest, " \t", &s2) : NULL;
            g_logical.id = tok ? atoi(tok) : -1;
            g_logical.count = 0;
            while ((tok = strtok_r(NULL, " \t", &s2)) && g_logical.count < LOGICAL_MAX_PHYSICAL)
                g_logical.physical[g_logical.count++] = atoi(tok);
            if (g_logical.id < 0 || g_logical.count < 2) {
                ALOGW("line %d: logical needs an id and at least two physical cameras", line);
                g_logical.id = -1;
            }
        } else if (!strcmp(word, "copy")) {
            char* s2 = NULL;
            char* cam = rest ? strtok_r(rest, " \t", &s2) : NULL;
            char* name = cam ? strtok_r(NULL, " \t", &s2) : NULL;
            char* source = name ? strtok_r(NULL, " \t", &s2) : NULL;
            int t = name ? find_tag(name) : -1;
            if (!source || t < 0 || g_copy_count == MAX_COPIES) {
                ALOGW("line %d: bad copy (the target tag must be declared first)", line);
                continue;
            }
            struct copy_def* c = &g_copies[g_copy_count++];
            c->camera = strcmp(cam, "*") ? atoi(cam) : -1;
            c->tag = t;
            snprintf(c->source, sizeof(c->source), "%s", source);
        } else {
            ALOGW("line %d: unknown statement %s", line, word);
        }
    }
    fclose(f);
}

/* --- Vendor tags: the Samsung ones first, then ours in new sections. --- */

static int is_ours(uint32_t tag) {
    return g_tag_count > 0 && (tag >> 16) >= g_first_section && (tag >> 16) < g_first_section + (uint32_t)g_section_count;
}

static const struct tag_def* our_tag(uint32_t tag) {
    for (int i = 0; i < g_tag_count; i++)
        if (g_tags[i].id == tag) return &g_tags[i];
    return NULL;
}

static int ops_get_tag_count(const vendor_tag_ops_t* v) {
    (void)v;
    int n = g_have_real_ops ? g_real_ops.get_tag_count(&g_real_ops) : 0;
    return (n < 0 ? 0 : n) + g_tag_count;
}

static void ops_get_all_tags(const vendor_tag_ops_t* v, uint32_t* out) {
    (void)v;
    int n = 0;
    if (g_have_real_ops) {
        n = g_real_ops.get_tag_count(&g_real_ops);
        if (n > 0) g_real_ops.get_all_tags(&g_real_ops, out);
        else n = 0;
    }
    for (int i = 0; i < g_tag_count; i++) out[n + i] = g_tags[i].id;
}

static const char* ops_get_section_name(const vendor_tag_ops_t* v, uint32_t tag) {
    (void)v;
    if (is_ours(tag)) {
        const struct tag_def* t = our_tag(tag);
        return t ? t->section : NULL;
    }
    return g_have_real_ops ? g_real_ops.get_section_name(&g_real_ops, tag) : NULL;
}

static const char* ops_get_tag_name(const vendor_tag_ops_t* v, uint32_t tag) {
    (void)v;
    if (is_ours(tag)) {
        const struct tag_def* t = our_tag(tag);
        return t ? t->name : NULL;
    }
    return g_have_real_ops ? g_real_ops.get_tag_name(&g_real_ops, tag) : NULL;
}

static int ops_get_tag_type(const vendor_tag_ops_t* v, uint32_t tag) {
    (void)v;
    if (is_ours(tag)) {
        const struct tag_def* t = our_tag(tag);
        return t ? t->type : -1;
    }
    return g_have_real_ops ? g_real_ops.get_tag_type(&g_real_ops, tag) : -1;
}

static void init_once(void) {
    g_sets = calloc(MAX_SETS, sizeof(*g_sets));
    if (g_sets) load_config();
    void* handle = dlopen(g_module_path, RTLD_NOW);
    if (!handle) { ALOGE("dlopen %s: %s", g_module_path, dlerror()); return; }
    g_real = (camera_module_t*)dlsym(handle, HAL_MODULE_INFO_SYM_AS_STR);
    if (!g_real) { ALOGE("%s has no %s", g_module_path, HAL_MODULE_INFO_SYM_AS_STR); return; }

    uint32_t max_section = VENDOR_SECTION - 1;
    if (g_real->get_vendor_tag_ops) {
        memset(&g_real_ops, 0, sizeof(g_real_ops));
        g_real->get_vendor_tag_ops(&g_real_ops);
        if (g_real_ops.get_tag_count && g_real_ops.get_all_tags && g_real_ops.get_section_name &&
            g_real_ops.get_tag_name && g_real_ops.get_tag_type) {
            g_have_real_ops = 1;
            int n = g_real_ops.get_tag_count(&g_real_ops);
            if (n > 0) {
                uint32_t* all = calloc((size_t)n, sizeof(uint32_t));
                if (all) {
                    g_real_ops.get_all_tags(&g_real_ops, all);
                    for (int i = 0; i < n; i++)
                        if ((all[i] >> 16) > max_section) max_section = all[i] >> 16;
                    free(all);
                }
            }
        }
    }
    g_first_section = max_section + 1;
    int next[MAX_SECTIONS] = {0};
    for (int i = 0; i < g_tag_count; i++) {
        int s = section_index(g_tags[i].section);
        g_tags[i].id = ((g_first_section + (uint32_t)s) << 16) | (uint32_t)next[s]++;
    }
    g_ops.get_tag_count = ops_get_tag_count;
    g_ops.get_all_tags = ops_get_all_tags;
    g_ops.get_section_name = ops_get_section_name;
    g_ops.get_tag_name = ops_get_tag_name;
    g_ops.get_tag_type = ops_get_tag_type;
    ALOGI("forwarding to %s (api %x); %d tags in %d sections from 0x%x, %d values",
          g_module_path, g_real->common.module_api_version, g_tag_count, g_section_count,
          g_first_section << 16, g_set_count);
}

static int ready(void) {
    pthread_once(&g_once, init_once);
    return g_real != NULL;
}

/* --- Static characteristics. --- */

static size_t value_bytes(const struct set_def* s) {
    return (size_t)s->count * (size_t)camera_metadata_type_size[g_tags[s->tag].type];
}

static int for_camera(int wanted, int id) { return wanted == -1 || wanted == id; }

/* Standard (non-vendor) tag id from its "section.name", or 0. */
static uint32_t standard_tag(const char* full) {
    for (uint32_t section = 0; section < 64; section++) {
        for (uint32_t index = 0; index < 1024; index++) {
            uint32_t tag = (section << 16) | index;
            const char* s = get_camera_metadata_section_name(tag);
            const char* n = get_camera_metadata_tag_name(tag);
            if (!s || !n) break;
            size_t len = strlen(s);
            if (!strncmp(full, s, len) && full[len] == '.' && !strcmp(full + len + 1, n)) return tag;
        }
    }
    return 0;
}

static camera_metadata_t* extend(int id, const camera_metadata_t* base) {
    size_t entries = get_camera_metadata_entry_count(base);
    size_t data = get_camera_metadata_data_count(base);
    int added = 0;
    for (int i = 0; i < g_set_count; i++) {
        if (!for_camera(g_sets[i].camera, id)) continue;
        entries++;
        data += value_bytes(&g_sets[i]) + 8;
        added++;
    }
    uint32_t sources[MAX_COPIES] = {0};
    for (int i = 0; i < g_copy_count; i++) {
        camera_metadata_ro_entry_t e;
        if (!for_camera(g_copies[i].camera, id)) continue;
        sources[i] = standard_tag(g_copies[i].source);
        if (!sources[i] || find_camera_metadata_ro_entry(base, sources[i], &e) != 0) {
            sources[i] = 0;
            continue;
        }
        if (e.type != g_tags[g_copies[i].tag].type) {
            ALOGW("camera %d: %s has another type than its copy", id, g_copies[i].source);
            sources[i] = 0;
            continue;
        }
        entries++;
        data += e.count * (size_t)camera_metadata_type_size[e.type] + 8;
        added++;
    }
    if (!added) return NULL;
    data += (size_t)added * sizeof(int32_t) + 8;  // availableCharacteristicsKeys grows

    camera_metadata_t* m = allocate_camera_metadata(entries + 1, data);
    if (!m) return NULL;
    if (append_camera_metadata(m, base) != 0) { free_camera_metadata(m); return NULL; }

    // Our tags need a type lookup: libcamera_metadata uses the global vendor ops.
    set_camera_metadata_vendor_ops(&g_ops);
    int32_t* keys = calloc((size_t)added, sizeof(int32_t));
    int nkeys = 0;
    for (int i = 0; i < g_set_count; i++) {
        const struct set_def* s = &g_sets[i];
        if (!for_camera(s->camera, id)) continue;
        uint32_t tag = g_tags[s->tag].id;
        camera_metadata_entry_t e;
        int r = find_camera_metadata_entry(m, tag, &e) == 0
                        ? update_camera_metadata_entry(m, e.index, &s->v, (size_t)s->count, NULL)
                        : add_camera_metadata_entry(m, tag, &s->v, (size_t)s->count);
        if (r != 0) {
            ALOGW("camera %d: cannot add %s.%s", id, g_tags[s->tag].section, g_tags[s->tag].name);
            continue;
        }
        if (keys) keys[nkeys++] = (int32_t)tag;
    }
    for (int i = 0; i < g_copy_count; i++) {
        if (!sources[i]) continue;
        camera_metadata_ro_entry_t src;
        uint32_t tag = g_tags[g_copies[i].tag].id;
        if (find_camera_metadata_ro_entry(base, sources[i], &src) != 0) continue;
        camera_metadata_entry_t e;
        if (find_camera_metadata_entry(m, tag, &e) == 0) continue;  // a set wins
        if (add_camera_metadata_entry(m, tag, src.data.u8, src.count) != 0) {
            ALOGW("camera %d: cannot copy %s", id, g_copies[i].source);
            continue;
        }
        if (keys) keys[nkeys++] = (int32_t)tag;
    }
    camera_metadata_entry_t e;
    if (keys && nkeys && find_camera_metadata_entry(m, ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS, &e) == 0) {
        int32_t* all = calloc(e.count + (size_t)nkeys, sizeof(int32_t));
        if (all) {
            memcpy(all, e.data.i32, e.count * sizeof(int32_t));
            memcpy(all + e.count, keys, (size_t)nkeys * sizeof(int32_t));
            if (update_camera_metadata_entry(m, e.index, all, e.count + (size_t)nkeys, NULL) != 0)
                ALOGW("camera %d: cannot extend availableCharacteristicsKeys", id);
            free(all);
        }
    }
    free(keys);
    if (validate_camera_metadata_structure(m, NULL) != 0) {
        ALOGE("camera %d: extended metadata is invalid; using the original", id);
        free_camera_metadata(m);
        return NULL;
    }
    ALOGI("camera %d: %d values added", id, nkeys);
    return m;
}

static int is_logical(int id) { return g_logical.id >= 0 && id == g_logical.id; }

// Physical id string for calls the logical camera answers with its main lens (torch...).
static const char* real_id(const char* id, char* buf, size_t n) {
    if (id && is_logical(atoi(id)) && strcmp(id, "0") != 0) {
        snprintf(buf, n, "%d", g_logical.physical[0]);
        return buf;
    }
    return id;
}

static int w_get_camera_info(int id, struct camera_info* info) {
    if (!ready()) return -ENODEV;
    if (is_logical(id) && id < MAX_CAMERAS) {
        pthread_mutex_lock(&g_lock);
        static camera_metadata_t* base;
        static struct camera_info logical_info;
        int r = 0;
        if (!base) r = logical_camera_info(g_real, &logical_info, &base);
        if (r == 0 && !g_static[id]) g_static[id] = extend(id, base);
        if (r == 0) {
            *info = logical_info;
            info->static_camera_characteristics = g_static[id] ? g_static[id] : base;
        }
        pthread_mutex_unlock(&g_lock);
        return r;
    }
    int r = g_real->get_camera_info(id, info);
    if (r != 0 || !info || !info->static_camera_characteristics || id < 0 || id >= MAX_CAMERAS) return r;
    pthread_mutex_lock(&g_lock);
    if (!g_static[id]) g_static[id] = extend(id, info->static_camera_characteristics);
    if (g_static[id]) info->static_camera_characteristics = g_static[id];
    pthread_mutex_unlock(&g_lock);
    return r;
}

/* --- Plain forwarding. --- */

static int w_get_number_of_cameras(void) {
    if (!ready()) return 0;
    int n = g_real->get_number_of_cameras();
    // The provider enumerates 0..n-1: the logical camera must take the next id.
    if (g_logical.id == n) return n + 1;
    if (g_logical.id >= 0) ALOGW("logical id %d is not the next id (%d); not published", g_logical.id, n);
    return n;
}

static int w_set_callbacks(const camera_module_callbacks_t* cb) {
    return ready() && g_real->set_callbacks ? g_real->set_callbacks(cb) : -ENODEV;
}

static void w_get_vendor_tag_ops(vendor_tag_ops_t* ops) {
    if (!ready() || !ops) return;
    *ops = g_ops;
}

static int w_open_legacy(const struct hw_module_t* m, const char* id, uint32_t v, struct hw_device_t** d) {
    (void)m;
    return ready() && g_real->open_legacy ? g_real->open_legacy(&g_real->common, id, v, d) : -ENOSYS;
}

static int w_set_torch_mode(const char* id, bool on) {
    char b[12];
    return ready() && g_real->set_torch_mode ? g_real->set_torch_mode(real_id(id, b, sizeof(b)), on) : -ENOSYS;
}

static int w_init(void) { return ready() ? (g_real->init ? g_real->init() : 0) : -ENODEV; }

static int w_get_physical_camera_info(int id, camera_metadata_t** md) {
    return ready() && g_real->get_physical_camera_info ? g_real->get_physical_camera_info(id, md) : -ENOSYS;
}

static int w_is_stream_combination_supported(int id, const camera_stream_combination_t* s) {
    if (is_logical(id)) id = g_logical.physical[0];
    return ready() && g_real->is_stream_combination_supported ? g_real->is_stream_combination_supported(id, s)
                                                              : -ENOSYS;
}

static void w_notify_device_state_change(uint64_t state) {
    if (ready() && g_real->notify_device_state_change) g_real->notify_device_state_change(state);
}

static int w_set_torch_mode_strength(const char* id, bool on, int32_t strength) {
    char b[12];
    return ready() && g_real->set_torch_mode_strength ? g_real->set_torch_mode_strength(real_id(id, b, sizeof(b)), on, strength)
                                                      : -ENOSYS;
}

extern camera_module_t HAL_MODULE_INFO_SYM;

static int w_open(const struct hw_module_t* m, const char* id, struct hw_device_t** d) {
    (void)m;
    if (!ready() || !g_real->common.methods || !g_real->common.methods->open) return -ENODEV;
    if (id && is_logical(atoi(id))) return logical_camera_open(g_real, &HAL_MODULE_INFO_SYM.common, d);
    return g_real->common.methods->open(&g_real->common, id, d);
}

static struct hw_module_methods_t g_methods = {.open = w_open};

/* The provider reads the optional entry points straight from this struct, so the ones the real
 * module lacks are cleared in the constructor. */
__attribute__((visibility("default"))) camera_module_t HAL_MODULE_INFO_SYM = {
        .common =
                {
                        .tag = HARDWARE_MODULE_TAG,
                        .module_api_version = CAMERA_MODULE_API_VERSION_2_5,
                        .hal_api_version = HARDWARE_HAL_API_VERSION,
                        .id = "camera.unihal",
                        .name = "HyOS990 camera wrapper",
                        .author = "At30c",
                        .methods = &g_methods,
                },
        .get_number_of_cameras = w_get_number_of_cameras,
        .get_camera_info = w_get_camera_info,
        .set_callbacks = w_set_callbacks,
        .get_vendor_tag_ops = w_get_vendor_tag_ops,
        .open_legacy = w_open_legacy,
        .set_torch_mode = w_set_torch_mode,
        .init = w_init,
        .get_physical_camera_info = w_get_physical_camera_info,
        .is_stream_combination_supported = w_is_stream_combination_supported,
        .notify_device_state_change = w_notify_device_state_change,
        .set_torch_mode_strength = w_set_torch_mode_strength,
};

__attribute__((constructor)) static void wrapper_load(void) {
    if (!ready()) return;
    camera_module_t* w = &HAL_MODULE_INFO_SYM;
    w->common.module_api_version = g_real->common.module_api_version;
    w->common.hal_api_version = g_real->common.hal_api_version;
    if (!g_real->open_legacy) w->open_legacy = NULL;
    if (!g_real->set_torch_mode) w->set_torch_mode = NULL;
    if (!g_real->init) w->init = NULL;
    if (!g_real->get_physical_camera_info) w->get_physical_camera_info = NULL;
    if (!g_real->is_stream_combination_supported) w->is_stream_combination_supported = NULL;
    if (!g_real->notify_device_state_change) w->notify_device_state_change = NULL;
    if (!g_real->set_torch_mode_strength) w->set_torch_mode_strength = NULL;
    if (!g_real->get_vendor_tag_ops && g_tag_count == 0) w->get_vendor_tag_ops = NULL;
}
