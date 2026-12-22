// HyOS990: device test of our SMFC hardware JPEG client (src/hwjpeg.h) against libjpeg. Builds a
// synthetic 4:2:0 image (gradients, fine stripes and noise), compresses it on the hardware and with
// the vendor libjpeg-turbo (the same quality, the same raw 4:2:0 input the MIVI photo uses), decodes
// both with libjpeg and reports time, size and PSNR per plane against the source. Fails when the
// hardware fails, its stream does not parse, or its luma PSNR is more than 1 dB below libjpeg's.
// Usage: hyos_smfc_test [WIDTH HEIGHT [QUALITY [RUNS [OUTPUT_DIR]]]]  (default 4032 3024 95 3, no files)
// Test kit only (docs/micam-adapter.md). By At30c, GPL-3.0-or-later.
#include <sys/mman.h>
#include <time.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <jpeglib.h>

#include "../src/hwjpeg.h"
#include "../src/jpeg_stream.h"

namespace {

double nowMs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

uint8_t* pages(size_t bytes) {
    void* p = mmap(nullptr, (bytes + 4095) & ~size_t{4095}, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        std::perror("mmap");
        std::exit(2);
    }
    return static_cast<uint8_t*>(p);
}

struct Planes {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> y, u, v;  // padded to whole 16x16 blocks for libjpeg's raw data
    uint32_t ys = 0, cs = 0;       // strides
    void size(uint32_t width, uint32_t height) {
        w = width;
        h = height;
        ys = (w + 15) & ~15u;
        cs = ys / 2;
        y.assign(static_cast<size_t>(ys) * ((h + 15) & ~15u), 0);
        u.assign(static_cast<size_t>(cs) * (((h + 15) & ~15u) / 2), 0);
        v.assign(u.size(), 0);
    }
};

// The source: an I420 buffer for the hardware and the same planes padded for libjpeg.
void synthesize(uint8_t* i420, Planes& p) {
    uint32_t seed = 12345;
    auto noise = [&seed]() {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<int>((seed >> 24) % 9) - 4;
    };
    const uint32_t w = p.w, h = p.h, cw = w / 2, ch = h / 2;
    for (uint32_t r = 0; r < h; ++r)
        for (uint32_t c = 0; c < w; ++c) {
            double value = 40 + 170.0 * c / w + 30 * std::sin(r * 0.02) * std::cos(c * 0.013);
            if ((r / 256 + c / 256) % 3 == 0) value += ((c / 3 + r / 5) & 1) ? 25 : -25;  // fine stripes
            int y = static_cast<int>(value) + noise();
            y = y < 0 ? 0 : y > 255 ? 255 : y;
            i420[static_cast<size_t>(r) * w + c] = static_cast<uint8_t>(y);
            p.y[static_cast<size_t>(r) * p.ys + c] = static_cast<uint8_t>(y);
        }
    uint8_t* cb = i420 + static_cast<size_t>(w) * h;
    uint8_t* cr = cb + static_cast<size_t>(cw) * ch;
    for (uint32_t r = 0; r < ch; ++r)
        for (uint32_t c = 0; c < cw; ++c) {
            const auto u = static_cast<uint8_t>(128 + 60.0 * (static_cast<double>(r) / ch - 0.5));
            const auto v = static_cast<uint8_t>(128 + 60.0 * (static_cast<double>(c) / cw - 0.5));
            cb[static_cast<size_t>(r) * cw + c] = u;
            cr[static_cast<size_t>(r) * cw + c] = v;
            p.u[static_cast<size_t>(r) * p.cs + c] = u;
            p.v[static_cast<size_t>(r) * p.cs + c] = v;
        }
}

std::vector<uint8_t> softwareEncode(const Planes& p, int quality) {
    jpeg_compress_struct c;
    jpeg_error_mgr err;
    c.err = jpeg_std_error(&err);
    jpeg_create_compress(&c);
    unsigned char* out = nullptr;
    unsigned long outSize = 0;
    jpeg_mem_dest(&c, &out, &outSize);
    c.image_width = p.w;
    c.image_height = p.h;
    c.input_components = 3;
    c.in_color_space = JCS_YCbCr;
    jpeg_set_defaults(&c);
    jpeg_set_quality(&c, quality, TRUE);
    jpeg_set_colorspace(&c, JCS_YCbCr);
    c.raw_data_in = TRUE;
    c.dct_method = JDCT_IFAST;
    c.comp_info[0].h_samp_factor = 2;
    c.comp_info[0].v_samp_factor = 2;
    for (int i = 1; i < 3; ++i) c.comp_info[i].h_samp_factor = c.comp_info[i].v_samp_factor = 1;
    jpeg_start_compress(&c, TRUE);
    JSAMPROW y[16], u[8], v[8];
    JSAMPARRAY planes[3] = {y, u, v};
    while (c.next_scanline < c.image_height) {
        for (int i = 0; i < 16; ++i)
            y[i] = const_cast<uint8_t*>(&p.y[static_cast<size_t>(c.next_scanline + i) * p.ys]);
        for (int i = 0; i < 8; ++i) {
            u[i] = const_cast<uint8_t*>(&p.u[static_cast<size_t>(c.next_scanline / 2 + i) * p.cs]);
            v[i] = const_cast<uint8_t*>(&p.v[static_cast<size_t>(c.next_scanline / 2 + i) * p.cs]);
        }
        jpeg_write_raw_data(&c, planes, 16);
    }
    jpeg_finish_compress(&c);
    jpeg_destroy_compress(&c);
    std::vector<uint8_t> result(out, out + outSize);
    std::free(out);
    return result;
}

// Decodes to native 4:2:0 planes; false if the stream is not 4:2:0 of the expected size.
bool decode(const uint8_t* data, size_t size, Planes& p) {
    jpeg_decompress_struct d;
    jpeg_error_mgr err;
    d.err = jpeg_std_error(&err);
    jpeg_create_decompress(&d);
    jpeg_mem_src(&d, data, static_cast<unsigned long>(size));
    jpeg_read_header(&d, TRUE);
    d.raw_data_out = TRUE;
    d.out_color_space = JCS_YCbCr;
    jpeg_start_decompress(&d);
    const bool ok = d.num_components == 3 && d.comp_info[0].h_samp_factor == 2 && d.comp_info[0].v_samp_factor == 2 &&
                    d.comp_info[1].h_samp_factor == 1 && d.comp_info[2].v_samp_factor == 1 &&
                    d.output_width == p.w && d.output_height == p.h;
    if (ok) {
        JSAMPROW y[16], u[8], v[8];
        JSAMPARRAY planes[3] = {y, u, v};
        while (d.output_scanline < d.output_height) {
            for (int i = 0; i < 16; ++i) y[i] = &p.y[static_cast<size_t>(d.output_scanline + i) * p.ys];
            for (int i = 0; i < 8; ++i) {
                u[i] = &p.u[static_cast<size_t>(d.output_scanline / 2 + i) * p.cs];
                v[i] = &p.v[static_cast<size_t>(d.output_scanline / 2 + i) * p.cs];
            }
            jpeg_read_raw_data(&d, planes, 16);
        }
        jpeg_finish_decompress(&d);
    }
    jpeg_destroy_decompress(&d);
    return ok;
}

double psnr(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, uint32_t stride, uint32_t w, uint32_t h) {
    double sum = 0;
    for (uint32_t r = 0; r < h; ++r)
        for (uint32_t c = 0; c < w; ++c) {
            const double d = static_cast<double>(a[static_cast<size_t>(r) * stride + c]) - b[static_cast<size_t>(r) * stride + c];
            sum += d * d;
        }
    const double mse = sum / (static_cast<double>(w) * h);
    return mse <= 0 ? 99.0 : 10 * std::log10(255.0 * 255.0 / mse);
}

void report(const char* name, const Planes& src, const Planes& got, size_t bytes, double ms, double* lumaPsnr) {
    const double py = psnr(src.y, got.y, src.ys, src.w, src.h);
    const double pu = psnr(src.u, got.u, src.cs, src.w / 2, src.h / 2);
    const double pv = psnr(src.v, got.v, src.cs, src.w / 2, src.h / 2);
    std::printf("%-8s %9zu bytes  %7.1f ms  PSNR Y %.2f dB, Cb %.2f dB, Cr %.2f dB\n", name, bytes, ms, py, pu, pv);
    *lumaPsnr = py;
}

void save(const std::string& dir, const char* name, const uint8_t* data, size_t size) {
    if (dir.empty()) return;
    const std::string path = dir + "/" + name;
    FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr || std::fwrite(data, 1, size, f) != size) std::perror(path.c_str());
    if (f != nullptr) std::fclose(f);
}

}  // namespace

int main(int argc, char** argv) {
    const uint32_t w = argc > 2 ? static_cast<uint32_t>(std::atoi(argv[1])) : 4032;
    const uint32_t h = argc > 2 ? static_cast<uint32_t>(std::atoi(argv[2])) : 3024;
    const int quality = argc > 3 ? std::atoi(argv[3]) : 95;
    const int runs = argc > 4 ? std::atoi(argv[4]) : 3;
    const std::string dir = argc > 5 ? argv[5] : "";
    if (!hyos::smfc::sizeSupported(w, h) || quality < 1 || quality > 100 || runs < 1) {
        std::fprintf(stderr, "usage: %s [WIDTH HEIGHT [QUALITY [RUNS [OUTPUT_DIR]]]] (even sizes, 16..16368)\n", argv[0]);
        return 2;
    }
    Planes src;
    src.size(w, h);
    const size_t yuvBytes = static_cast<size_t>(w) * h * 3 / 2;
    uint8_t* i420 = pages(yuvBytes);
    synthesize(i420, src);

    hyos::smfc::Request request;
    request.yuv = i420;
    request.yuvBytes = (yuvBytes + 4095) & ~size_t{4095};
    request.width = w;
    request.height = h;
    uint8_t natural[64];
    hyos::jpegstream::scaleTable(hyos::jpegstream::kStdLuma, quality, natural);
    hyos::jpegstream::toZigzag(natural, request.qtables[0]);
    hyos::jpegstream::scaleTable(hyos::jpegstream::kStdChroma, quality, natural);
    hyos::jpegstream::toZigzag(natural, request.qtables[1]);
    request.outBytes = hyos::smfc::outputBytes(w, h);
    request.out = pages(request.outBytes);

    std::printf("%ux%u, quality %d, %d run(s)\n", w, h, quality, runs);
    size_t hwBytes = 0;
    double hwBest = 1e9;
    for (int i = 0; i < runs; ++i) {
        const double t0 = nowMs();
        hwBytes = hyos::smfc::encode(request);
        const double t = nowMs() - t0;
        if (hwBytes == 0) {
            std::printf("hardware: failed (see logcat -s HyosSmfc)\n");
            return 1;
        }
        std::printf("hardware run %d: %.1f ms\n", i + 1, t);
        if (t < hwBest) hwBest = t;
    }
    hyos::jpegstream::Body body;
    if (!hyos::jpegstream::findBody(request.out, hwBytes, &body) || body.width != w || body.height != h ||
        body.components != 3) {
        std::printf("hardware: the stream (%zu bytes) is not a baseline JPEG of %ux%u\n", hwBytes, w, h);
        save(dir, "hyos_smfc_hw.bin", request.out, hwBytes);
        return 1;
    }
    std::printf("hardware stream: SOI, %zu bytes before the tables, ends at %zu of %zu\n", body.begin - 2, body.end,
                hwBytes);
    std::vector<uint8_t> sw;
    double swBest = 1e9;
    for (int i = 0; i < runs; ++i) {
        const double t0 = nowMs();
        sw = softwareEncode(src, quality);
        const double t = nowMs() - t0;
        std::printf("libjpeg run %d: %.1f ms\n", i + 1, t);
        if (t < swBest) swBest = t;
    }
    save(dir, "hyos_smfc_hw.jpg", request.out, body.end);
    save(dir, "hyos_smfc_sw.jpg", sw.data(), sw.size());

    Planes got;
    got.size(w, h);
    double hwPsnr = 0, swPsnr = 0;
    if (!decode(request.out, body.end, got)) {
        std::printf("hardware: libjpeg cannot decode the stream as 4:2:0 %ux%u\n", w, h);
        return 1;
    }
    report("hardware", src, got, body.end, hwBest, &hwPsnr);
    got.size(w, h);
    decode(sw.data(), sw.size(), got);
    report("libjpeg", src, got, sw.size(), swBest, &swPsnr);
    const bool ok = hwPsnr + 1.0 >= swPsnr;
    std::printf("%s: hardware %.1fx faster, luma PSNR %+.2f dB against libjpeg\n", ok ? "PASS" : "FAIL",
                swBest / hwBest, hwPsnr - swPsnr);
    return ok ? 0 : 1;
}
