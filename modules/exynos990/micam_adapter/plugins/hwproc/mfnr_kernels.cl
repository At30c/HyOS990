// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: OpenCL C kernels of the GPU multi-frame noise reduction (mfnr_cl.cpp), the two heavy
// steps of mfnr.cpp with its integer arithmetic, so the result is the CPU's bit for bit:
// - alignTiles: one work-item per tile, the full-resolution search of search() (shrunk rectangle,
//   SAD on every second pixel, cost 100 * SAD + samples * distance, first minimum in dy-major order);
// - mergeBlocks: one work-item per tile column and 2x2 block row (32 blocks), the merge of step 5
//   (Q8 weights, the reference at 256), with one atomic add per frame for the weight statistics.
// The frames are packed: luma width x height, chroma width x height/2, frame after frame.
// The file is also compiled as C++ by the host test (tests/mfnr_cl_test.cpp, with the OpenCL
// qualifiers and work-item functions defined as plain C++), so it keeps to the common subset:
// scalar types, no vectors, no local memory. CMake embeds it as a string (configs/micam-adapter).
// By At30c, GPL-3.0-or-later.

inline int imin(int a, int b) { return a < b ? a : b; }
inline int imax(int a, int b) { return a > b ? a : b; }
inline int iabs(int a) { return a < 0 ? -a : a; }

__kernel void alignTiles(__global const uchar* ref, __global const uchar* frame, int width, int height,
                         int tile, int radius, int tilesX, int tiles, __global const int* predicted,
                         __global int* aligned) {
    const int t = (int)get_global_id(0);
    if (t >= tiles) return;
    const int x0 = (t % tilesX) * tile, y0 = (t / tilesX) * tile;
    const int tw = imin(tile, width - x0), th = imin(tile, height - y0);
    const int cx = predicted[2 * t], cy = predicted[2 * t + 1], r = radius;
    const int lo = imax(0, -(cx - r)), hi = imax(0, cx + r);
    const int top = imax(0, -(cy - r)), bot = imax(0, cy + r);
    const int rx0 = imax(x0, lo), ry0 = imax(y0, top);
    const int rx1 = imin(x0 + tw, width - hi), ry1 = imin(y0 + th, height - bot);
    int bx = cx, by = cy;
    if (rx1 - rx0 >= 4 && ry1 - ry0 >= 4) {
        const ulong samples = (ulong)((ry1 - ry0 + 1) / 2) * (ulong)((rx1 - rx0 + 1) / 2);
        ulong best = ~(ulong)0;
        for (int dy = cy - r; dy <= cy + r; ++dy) {
            for (int dx = cx - r; dx <= cx + r; ++dx) {
                ulong sum = 0;
                for (int y = ry0; y < ry1; y += 2) {
                    __global const uchar* ra = ref + (size_t)y * width;
                    __global const uchar* rb = frame + (size_t)(y + dy) * width + dx;
                    for (int x = rx0; x < rx1; x += 2) sum += (ulong)iabs((int)ra[x] - (int)rb[x]);
                }
                const ulong cost = 100 * sum + samples * (ulong)(iabs(dx - cx) + iabs(dy - cy));
                if (cost < best) {
                    best = cost;
                    bx = dx;
                    by = dy;
                }
            }
        }
    }
    aligned[2 * t] = bx;
    aligned[2 * t + 1] = by;
}

// offsets: frames x tilesY x tilesX pairs (dx, dy); thresholds: t0q[8] then t1q[8]; weights: frames.
__kernel void mergeBlocks(__global const uchar* lumas, __global const uchar* chromas, int frames, int ref,
                          int width, int height, int tile, int tilesX, __global const int* offsets,
                          __global const int* thresholds, __global uchar* outY, __global uchar* outUV,
                          __global uint* weights) {
    const int tx = (int)get_global_id(0), by = (int)get_global_id(1);
    if (tx >= tilesX || by >= height / 2) return;
    const int y = 2 * by, ty = y / tile, tilesY = (height + tile - 1) / tile;
    const int x0 = tx * tile, x1 = imin(width, x0 + tile);
    const size_t plane = (size_t)width * height, chromaPlane = plane / 2;
    int dxs[16], dys[16], cdxs[16], cdys[16];
    uint wsum[16];
    for (int i = 0; i < frames; ++i) {
        const int k = (i * tilesY + ty) * tilesX + tx;
        dxs[i] = offsets[2 * k];
        dys[i] = offsets[2 * k + 1];
        // Chroma moves by half the luma offset, rounded down to the 2x2 grid (an arithmetic shift).
        cdxs[i] = dxs[i] >> 1;
        cdys[i] = dys[i] >> 1;
        wsum[i] = 0;
    }
    __global const uchar* r0 = lumas + (size_t)ref * plane + (size_t)y * width;
    __global const uchar* r1 = r0 + width;
    __global const uchar* ruv = chromas + (size_t)ref * chromaPlane + (size_t)by * width;
    __global uchar* o0 = outY + (size_t)y * width;
    __global uchar* o1 = o0 + width;
    __global uchar* ouv = outUV + (size_t)by * width;
    for (int x = x0; x < x1; x += 2) {
        const int ra = r0[x], rb = r0[x + 1], rc = r1[x], rd = r1[x + 1];
        const int rs = ra + rb + rc + rd;
        const int bin = imin(7, rs >> 7);
        const int t0 = thresholds[bin], t1 = thresholds[8 + bin];
        uint aa = 256u * ra, ab = 256u * rb, ac = 256u * rc, ad = 256u * rd;
        uint au = 256u * ruv[x], av = 256u * ruv[x + 1];
        uint wt = 256u;
        for (int i = 0; i < frames; ++i) {
            if (i == ref) continue;
            __global const uchar* q0 = lumas + (size_t)i * plane + (size_t)(y + dys[i]) * width + x + dxs[i];
            __global const uchar* q1 = q0 + width;
            const int fa = q0[0], fb = q0[1], fc = q1[0], fd = q1[1];
            const int d = iabs(rs - (fa + fb + fc + fd));
            if (d >= t1) continue;
            const uint w = d <= t0 ? 256u : (uint)((256 * (t1 - d)) / (t1 - t0));
            __global const uchar* quv =
                chromas + (size_t)i * chromaPlane + (size_t)(by + cdys[i]) * width + x + 2 * cdxs[i];
            aa += w * fa;
            ab += w * fb;
            ac += w * fc;
            ad += w * fd;
            au += w * quv[0];
            av += w * quv[1];
            wt += w;
            wsum[i] += w;
        }
        const uint rounding = wt / 2;
        o0[x] = (uchar)((aa + rounding) / wt);
        o0[x + 1] = (uchar)((ab + rounding) / wt);
        o1[x] = (uchar)((ac + rounding) / wt);
        o1[x + 1] = (uchar)((ad + rounding) / wt);
        ouv[x] = (uchar)((au + rounding) / wt);
        ouv[x + 1] = (uchar)((av + rounding) / wt);
    }
    for (int i = 0; i < frames; ++i)
        if (i != ref && wsum[i] != 0) atomic_add(&weights[i], wsum[i]);
}
