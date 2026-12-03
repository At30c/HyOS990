/*
 * HyOS990 logical (SAT) camera of the camera module wrapper. By At30c, GPL-3.0-or-later.
 */
#pragma once

#include <hardware/camera3.h>
#include <hardware/camera_common.h>

#define LOGICAL_MAX_PHYSICAL 4

struct logical_def {
    int id;                              // camera id published by the wrapper
    int count;                           // physical cameras, main first
    int physical[LOGICAL_MAX_PHYSICAL];  // Samsung camera ids
};

/* Configuration from hyos_camera.conf ("logical <id> <main> <other...>"). */
extern struct logical_def g_logical;

/* Static characteristics of the logical camera (owned by the caller, before the wrapper's own
 * tags are added), built from the physical cameras. 0 on success. */
int logical_camera_info(camera_module_t* real, struct camera_info* info, camera_metadata_t** out);

/* Opens the logical camera device. */
int logical_camera_open(camera_module_t* real, const hw_module_t* wrapper, hw_device_t** out);
