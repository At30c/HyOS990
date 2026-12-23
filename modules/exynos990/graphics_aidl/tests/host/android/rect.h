// HyOS990: host stand-in for the NDK <android/rect.h> (ARect only), for tests/gralloc4_test.cpp.
#pragma once
// The NDK header brings these to IMapper.h (size_t, max_align_t).
#include <stddef.h>
#include <stdint.h>
typedef struct ARect {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} ARect;
