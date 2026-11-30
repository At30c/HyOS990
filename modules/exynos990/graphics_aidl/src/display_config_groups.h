// HyOS990 adaptation of the At30c graphics stack, GPL-3.0-or-later.
#pragma once

#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

namespace exynos990 {

// The Xiaomi filter reads the default group as uint8_t. Compacting without
// truncating preserves the HWC classes and keeps distinct resolutions in distinct groups.
template <typename Mode>
bool normalizeDisplayConfigGroups(std::vector<Mode>& modes) {
    using Key = std::tuple<int32_t, int32_t, int32_t>;
    std::map<Key, int32_t> groups;
    for (const auto& mode : modes) {
        if (mode.width <= 0 || mode.height <= 0 || mode.vsync_period_ns <= 0) return false;
        groups.emplace(Key{mode.width, mode.height, mode.group < 0 ? -1 : mode.group}, 0);
    }
    if (groups.size() > 256) return false;
    int32_t next = 0;
    for (auto& entry : groups) entry.second = next++;
    for (auto& mode : modes) {
        mode.group = groups.at(Key{mode.width, mode.height, mode.group < 0 ? -1 : mode.group});
    }
    return true;
}

}  // namespace exynos990
