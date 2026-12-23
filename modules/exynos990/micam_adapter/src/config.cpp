// HyOS990: configuration parser of the Exynos MIVI adapter. By At30c, GPL-3.0-or-later.
#include "config.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

#include "log.h"

#include <system/camera_metadata.h>

namespace hyos::micam {
namespace {

int parseType(const char* s) {
    static const std::map<std::string, int> types = {
        {"byte", TYPE_BYTE}, {"int32", TYPE_INT32}, {"float", TYPE_FLOAT},
        {"int64", TYPE_INT64}, {"double", TYPE_DOUBLE}, {"rational", TYPE_RATIONAL},
    };
    auto it = types.find(s);
    return it != types.end() ? it->second : -1;
}

bool parseInt(const char* s, long long& value) {
    errno = 0;
    char* end = nullptr;
    value = strtoll(s, &end, 0);
    return errno == 0 && end != s && *end == '\0';
}

bool parseCamera(const char* s, int& camera) {
    if (!strcmp(s, "*")) {
        camera = -1;
        return true;
    }
    long long value;
    if (!parseInt(s, value) || value < 0 || value > 0xffff) return false;
    camera = static_cast<int>(value);
    return true;
}

template <typename T>
void append(std::vector<uint8_t>& data, T value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    data.insert(data.end(), bytes, bytes + sizeof(value));
}

// Packs the values of one "set" statement; count is in tag elements.
bool packValues(int type, const std::vector<const char*>& values, std::vector<uint8_t>& data,
                size_t& count) {
    if (values.empty()) return false;
    for (const char* v : values) {
        char* end = nullptr;
        errno = 0;
        switch (type) {
            case TYPE_BYTE:
            case TYPE_INT32:
            case TYPE_INT64:
            case TYPE_RATIONAL: {
                long long value;
                if (!parseInt(v, value)) return false;
                if (type == TYPE_BYTE) append<uint8_t>(data, static_cast<uint8_t>(value));
                else if (type == TYPE_INT64) append<int64_t>(data, value);
                else append<int32_t>(data, static_cast<int32_t>(value));
                break;
            }
            case TYPE_FLOAT:
                append<float>(data, strtof(v, &end));
                if (errno != 0 || end == v || *end != '\0') return false;
                break;
            case TYPE_DOUBLE:
                append<double>(data, strtod(v, &end));
                if (errno != 0 || end == v || *end != '\0') return false;
                break;
            default:
                return false;
        }
    }
    count = values.size();
    if (type == TYPE_RATIONAL) {
        if (count % 2 != 0) return false;
        count /= 2;
    }
    return true;
}

// A vendor tag id a declaration may fix: vendor range, below the MIVI core's own 0xF000xxxx.
bool parseVendorId(const char* s, uint32_t& id) {
    long long value;
    if (!parseInt(s, value) || value < 0x80000000LL || value >= 0xF0000000LL) return false;
    id = static_cast<uint32_t>(value);
    return true;
}

}  // namespace

bool packConfigValues(int type, const std::vector<const char*>& values, std::vector<uint8_t>& data,
                      size_t& count) {
    return packValues(type, values, data, count);
}

bool loadConfig(const char* path, Config& config) {
    FILE* file = fopen(path, "re");
    if (file == nullptr) {
        ALOGE("cannot read %s: %s", path, strerror(errno));
        return false;
    }
    std::vector<std::string> lines;
    char* read = nullptr;  // any length: a lens shading map "result" line holds ~900 values
    size_t size = 0;
    while (getline(&read, &size, file) != -1) lines.emplace_back(read);
    free(read);
    fclose(file);
    // Two passes: the tags first, so set/copy may name a tag declared further down.
    std::map<std::string, int> declared;
    for (size_t step = 0; step < 2 * lines.size(); ++step) {
        const size_t pass = step / lines.size(), index = step % lines.size();
        const int line = static_cast<int>(index) + 1;
        std::vector<char> text(lines[index].begin(), lines[index].end());
        text.push_back('\0');
        char* buffer = text.data();
        if (char* hash = strchr(buffer, '#')) *hash = '\0';
        std::vector<const char*> words;
        char* save = nullptr;
        for (char* w = strtok_r(buffer, " \t\r\n", &save); w != nullptr;
             w = strtok_r(nullptr, " \t\r\n", &save)) {
            words.push_back(w);
        }
        if (words.empty()) continue;
        const std::string keyword = words[0];
        if ((keyword == "tag") != (pass == 0)) continue;
        bool ok = false;
        if (keyword == "module" && words.size() == 2) {
            config.module = words[1];
            ok = true;
        } else if (keyword == "camera" && (words.size() == 3 || words.size() == 4)) {
            long long id, role, as;
            if (parseInt(words[1], id) && parseInt(words[2], role) && id >= 0 && id <= 0xffff) {
                as = id;
                if (words.size() == 3 || (parseInt(words[3], as) && as >= 0 && as <= 0xffff)) {
                    config.cameras.push_back(
                            {static_cast<int>(id), static_cast<int>(role), static_cast<int>(as)});
                    ok = true;
                }
            }
        } else if (keyword == "tag" && (words.size() == 3 || words.size() == 4)) {
            int type = parseType(words[2]);
            const char* dot = strrchr(words[1], '.');
            uint32_t id = 0;
            if (type >= 0 && dot != nullptr && dot != words[1] && dot[1] != '\0' &&
                (words.size() == 3 || parseVendorId(words[3], id))) {
                if (declared.emplace(words[1], type).second) config.tags.push_back({words[1], type, id});
                ok = true;
            }
        } else if (keyword == "reserve" && words.size() == 2) {
            uint32_t id;
            if (parseVendorId(words[1], id)) {
                config.reserved.push_back(id >> 16);
                ok = true;
            }
        } else if (keyword == "result" && words.size() >= 4) {
            Config::Result result;
            if (parseCamera(words[1], result.camera)) {
                result.tag = words[2];
                result.values.assign(words.begin() + 3, words.end());
                ok = result.values.size() == 1 || result.values[0][0] != '@';
                if (ok) config.results.push_back(std::move(result));
            }
        } else if (keyword == "derive" && words.size() == 5) {
            Config::Derive derive;
            char* end = nullptr;
            errno = 0;
            derive.factor = strtod(words[4], &end);
            if (parseCamera(words[1], derive.camera) && errno == 0 && end != words[4] && *end == '\0') {
                derive.tag = words[2];
                derive.source = words[3];
                config.derives.push_back(std::move(derive));
                ok = true;
            }
        } else if (keyword == "set" && words.size() >= 4) {
            Config::Set set;
            auto tag = declared.find(words[2]);
            if (parseCamera(words[1], set.camera) && tag != declared.end()) {
                set.tag = tag->first;
                set.type = tag->second;
                ok = packValues(set.type, {words.begin() + 3, words.end()}, set.data, set.count);
                if (ok) config.sets.push_back(std::move(set));
            }
        } else if (keyword == "copy" && words.size() == 4) {
            Config::Copy copy;
            if (parseCamera(words[1], copy.camera) && declared.count(words[2]) != 0) {
                copy.tag = words[2];
                copy.source = words[3];
                config.copies.push_back(std::move(copy));
                ok = true;
            }
        } else if (keyword == "request" && words.size() == 2) {
            if (declared.count(words[1]) != 0) {
                config.requestKeys.push_back(words[1]);
                ok = true;
            }
        } else if (keyword == "night" && words.size() >= 4 && words.size() <= 13) {
            Config::Night night;
            long long ms;
            char* end = nullptr;
            errno = 0;
            night.enter = strtod(words[2], &end);
            if (parseCamera(words[1], night.camera) && errno == 0 && end != words[2] && *end == '\0' &&
                night.enter > 0.0 && parseInt(words[3], ms) && ms > 0 && ms <= 60000) {
                night.captureMs = static_cast<int>(ms);
                ok = true;
                long long v;
                if (words.size() >= 5) {
                    ok = parseInt(words[4], v) && v >= 1 && v <= 8;
                    if (ok) night.frames = static_cast<int>(v);
                }
                for (size_t i = 5; ok && i < words.size(); ++i) {
                    ok = parseInt(words[i], v) && v >= -100 && v <= 100;
                    if (ok) night.ev[i - 5] = static_cast<int>(v);
                }
                if (ok) config.nights.push_back(night);
            }
        } else if (keyword == "params" && words.size() == 3) {
            long long id;
            if (parseInt(words[1], id) && id >= 0 && id <= 0xffff) {
                config.params.push_back({static_cast<int>(id), words[2]});
                ok = true;
            }
        } else if (keyword == "fusion" && words.size() == 4) {
            long long id;
            char* halEnd = nullptr;
            char* appEnd = nullptr;
            const float halMax = strtof(words[2], &halEnd), appMax = strtof(words[3], &appEnd);
            if (parseInt(words[1], id) && id >= 0 && id <= 0xffff && halEnd != words[2] &&
                *halEnd == '\0' && appEnd != words[3] && *appEnd == '\0' && halMax >= 1.0f &&
                appMax >= halMax) {
                config.fusions.push_back({static_cast<int>(id), halMax, appMax});
                ok = true;
            }
        } else if (keyword == "rawscale" && words.size() == 5) {
            Config::RawScale scale;
            long long mul, add, max;
            if (parseCamera(words[1], scale.camera) && parseInt(words[2], mul) && mul >= 1 && mul <= 64 &&
                parseInt(words[3], add) && add >= 0 && add <= 65535 && parseInt(words[4], max) &&
                max > add && max <= 65535) {
                scale.mul = static_cast<int>(mul);
                scale.add = static_cast<int>(add);
                scale.max = static_cast<int>(max);
                config.rawScales.push_back(scale);
                ok = true;
            }
        } else if (keyword == "nightexp" && (words.size() == 5 || (words.size() == 6 && strcmp(words[5], "yuv") == 0))) {
            Config::NightExposure exposure;
            exposure.yuv = words.size() == 6;
            char* gainEnd = nullptr;
            char* msEnd = nullptr;
            errno = 0;
            exposure.gain = strtod(words[2], &gainEnd);
            exposure.maxMs = strtod(words[3], &msEnd);
            long long iso;
            if (parseCamera(words[1], exposure.camera) && errno == 0 && gainEnd != words[2] && *gainEnd == '\0' &&
                msEnd != words[3] && *msEnd == '\0' && exposure.gain >= 1.0 && exposure.gain <= 64.0 &&
                exposure.maxMs >= 1.0 && exposure.maxMs <= 1000.0 && parseInt(words[4], iso) && iso >= 50 &&
                iso <= 51200) {
                exposure.maxIso = static_cast<int>(iso);
                config.nightExposures.push_back(exposure);
                ok = true;
            }
        } else if (keyword == "hdr" && words.size() >= 3 && words.size() <= 10) {
            Config::Hdr hdr;
            long long v;
            size_t count = words.size();
            if (count > 3 && strcmp(words[count - 1], "yuv") == 0) {
                hdr.yuv = true;
                --count;
            }
            if (count <= 9 && parseCamera(words[1], hdr.camera) && parseInt(words[2], v) && v >= 1 && v <= 6) {
                hdr.frames = static_cast<int>(v);
                ok = true;
                for (size_t i = 3; ok && i < count; ++i) {
                    ok = parseInt(words[i], v) && v >= -96 && v <= 96;
                    if (ok) hdr.ev[i - 3] = static_cast<int>(v);
                }
                if (ok) config.hdrs.push_back(hdr);
            }
        } else if (keyword == "logical" && words.size() == 5) {
            long long as, role, master, slave;
            if (parseInt(words[1], as) && as >= 0 && as <= 0xffff && parseInt(words[2], role) &&
                parseInt(words[3], master) && master >= 0 && master <= 0xffff && parseInt(words[4], slave) &&
                slave >= 0 && slave <= 0xffff && slave != master) {
                config.logicals.push_back({static_cast<int>(as), static_cast<int>(role),
                                           static_cast<int>(master), static_cast<int>(slave)});
                ok = true;
            }
        }
        if (!ok) ALOGW("%s:%d: bad or unknown statement '%s'; ignored", path, line, keyword.c_str());
    }
    ALOGI("%s: module %s, %zu cameras, %zu tags, %zu values, %zu copies, %zu params, %zu fusion, "
          "%zu reserved, %zu result values, %zu derived, %zu night, %zu hdr, %zu request keys, %zu logical",
          path, config.module.c_str(), config.cameras.size(), config.tags.size(), config.sets.size(),
          config.copies.size(), config.params.size(), config.fusions.size(), config.reserved.size(),
          config.results.size(), config.derives.size(), config.nights.size(), config.hdrs.size(),
          config.requestKeys.size(), config.logicals.size());
    return true;
}

}  // namespace hyos::micam
