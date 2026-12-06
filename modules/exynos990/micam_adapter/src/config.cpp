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

}  // namespace

bool loadConfig(const char* path, Config& config) {
    FILE* file = fopen(path, "re");
    if (file == nullptr) {
        ALOGE("cannot read %s: %s", path, strerror(errno));
        return false;
    }
    std::vector<std::string> lines;
    char read[1024];
    while (fgets(read, sizeof(read), file) != nullptr) lines.emplace_back(read);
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
        } else if (keyword == "camera" && words.size() == 3) {
            long long id, role;
            if (parseInt(words[1], id) && parseInt(words[2], role) && id >= 0 && id <= 0xffff) {
                config.cameras.push_back({static_cast<int>(id), static_cast<int>(role)});
                ok = true;
            }
        } else if (keyword == "tag" && words.size() == 3) {
            int type = parseType(words[2]);
            const char* dot = strrchr(words[1], '.');
            if (type >= 0 && dot != nullptr && dot != words[1] && dot[1] != '\0') {
                if (declared.emplace(words[1], type).second) config.tags.push_back({words[1], type});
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
        }
        if (!ok) ALOGW("%s:%d: bad or unknown statement '%s'; ignored", path, line, keyword.c_str());
    }
    ALOGI("%s: module %s, %zu cameras, %zu tags, %zu values, %zu copies", path,
          config.module.c_str(), config.cameras.size(), config.tags.size(), config.sets.size(),
          config.copies.size());
    return true;
}

}  // namespace hyos::micam
