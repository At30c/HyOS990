// HyOS990 Wi-Fi Display source session: logging. By At30c, GPL-3.0-or-later.
#pragma once
#include <android/log.h>

#define WFD_TAG "hyos_wfd"
#define ALOGV(...) __android_log_print(ANDROID_LOG_VERBOSE, WFD_TAG, __VA_ARGS__)
#define ALOGD(...) __android_log_print(ANDROID_LOG_DEBUG, WFD_TAG, __VA_ARGS__)
#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO, WFD_TAG, __VA_ARGS__)
#define ALOGW(...) __android_log_print(ANDROID_LOG_WARN, WFD_TAG, __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, WFD_TAG, __VA_ARGS__)
