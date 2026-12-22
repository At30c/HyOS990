// HyOS990: host test of src/jpeg_stream.h, the stream and table helpers of the hardware JPEG path.
// By At30c, GPL-3.0-or-later.
#include "../src/jpeg_stream.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

void segment(std::vector<uint8_t>& s, uint8_t marker, std::vector<uint8_t> payload) {
    const size_t length = payload.size() + 2;
    s.insert(s.end(), {0xFF, marker, static_cast<uint8_t>(length >> 8), static_cast<uint8_t>(length)});
    s.insert(s.end(), payload.begin(), payload.end());
}

// A stream shaped like the hardware's: SOI, [APP0, COM], DQT, SOF0 4032x3024, DHT, SOS, data, EOI.
std::vector<uint8_t> stream(bool applications, uint8_t frame = 0xC0, bool eoi = true, size_t padding = 0) {
    std::vector<uint8_t> s = {0xFF, 0xD8};
    if (applications) {
        segment(s, 0xE0, {'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0});
        segment(s, 0xFE, {'h', 'i'});
    }
    segment(s, 0xDB, std::vector<uint8_t>(65, 1));
    segment(s, frame, {8, 0x0B, 0xD0, 0x0F, 0xC0, 3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1});
    segment(s, 0xC4, std::vector<uint8_t>(29, 0));
    segment(s, 0xDA, {3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0});
    s.insert(s.end(), {0x12, 0xFF, 0x00, 0x34, 0xFF, 0xD0, 0x56});  // stuffed byte and a restart marker
    if (eoi) s.insert(s.end(), {0xFF, 0xD9});
    s.insert(s.end(), padding, 0);
    return s;
}

}  // namespace

int main() {
    using namespace hyos::jpegstream;

    // The zig-zag order is a permutation, and K.1 scaled to quality 50 in zig-zag order is the
    // driver's own default luma table (smfc-regs.c), which the driver says is zig-zag.
    bool seen[64] = {};
    bool permutation = true;
    for (uint8_t i : kNaturalOrder) {
        permutation = permutation && i < 64 && !seen[i];
        if (i < 64) seen[i] = true;
    }
    check(permutation, "zig-zag order is a permutation of 0..63");
    const uint8_t driverLuma[16] = {16, 11, 12, 14, 12, 10, 16, 14, 13, 14, 18, 17, 16, 19, 24, 40};
    uint8_t zz[64];
    check(toZigzag(kStdLuma, zz), "K.1 converts");
    bool same = true;
    for (int i = 0; i < 16; ++i) same = same && zz[i] == driverLuma[i];
    check(same, "K.1 in zig-zag order matches the SMFC default luma table");
    const uint8_t driverChroma[16] = {17, 18, 18, 24, 21, 24, 47, 26, 26, 47, 99, 66, 56, 66, 99, 99};
    check(toZigzag(kStdChroma, zz), "K.2 converts");
    same = true;
    for (int i = 0; i < 16; ++i) same = same && zz[i] == driverChroma[i];
    check(same, "K.2 in zig-zag order matches the SMFC default chroma table");
    const uint16_t zero[64] = {};
    check(!toZigzag(zero, zz), "a zero step is refused");
    uint16_t big[64];
    for (auto& v : big) v = 256;
    check(!toZigzag(big, zz), "a step above 255 is refused (not baseline)");

    // libjpeg quality scaling: 50 keeps the base, 100 gives ones, 95 gives K.1 / 10.
    uint8_t scaled[64];
    scaleTable(kStdLuma, 50, scaled);
    check(scaled[0] == 16 && scaled[63] == 99, "quality 50 keeps the base table");
    scaleTable(kStdLuma, 100, scaled);
    bool ones = true;
    for (uint8_t v : scaled) ones = ones && v == 1;
    check(ones, "quality 100 gives steps of 1");
    scaleTable(kStdLuma, 95, scaled);
    check(scaled[0] == 2 && scaled[1] == 1 && scaled[63] == 10, "quality 95 scales by 10%");
    scaleTable(kStdLuma, 1, scaled);
    check(scaled[0] == 255, "quality 1 clamps at 255");

    Body body;
    std::vector<uint8_t> s = stream(true);
    check(findBody(s.data(), s.size(), &body), "stream with APP0 and COM parses");
    check(s[body.begin] == 0xFF && s[body.begin + 1] == 0xDB, "body starts at the DQT");
    check(body.end == s.size() && s[body.end - 1] == 0xD9, "body ends with the EOI");
    check(body.width == 4032 && body.height == 3024 && body.components == 3, "frame size and components");
    s = stream(false, 0xC0, true, 40);
    check(findBody(s.data(), s.size(), &body) && body.begin == 2 && body.end == s.size() - 40,
          "stream without APPn starts after the SOI; padding after the EOI is left out");
    s = stream(false, 0xC2);
    check(!findBody(s.data(), s.size(), &body), "progressive frame is refused");
    s = stream(false, 0xC0, false);
    check(!findBody(s.data(), s.size(), &body), "missing EOI is refused");
    s = stream(true);
    s[0] = 0x00;
    check(!findBody(s.data(), s.size(), &body), "missing SOI is refused");
    s = stream(true);
    check(!findBody(s.data(), 30, &body), "truncated stream is refused");
    s = {0xFF, 0xD8, 0xFF, 0xDA, 0x00, 0x02, 0xFF, 0xD9};
    check(!findBody(s.data(), s.size(), &body), "scan without a frame is refused");

    if (failures != 0) {
        std::printf("%d failure(s)\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("jpeg_stream: all checks passed\n");
    return EXIT_SUCCESS;
}
