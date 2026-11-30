#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Checks the real group mapping and the Xiaomi-compatible selection.
set -Eeuo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
source "$root/scripts/dependencies.sh"
mkdir -p "$HYOS_OUT_DIR/tests"
work=$(mktemp -d "$HYOS_OUT_DIR/tests/display-groups.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
cat > "$work/test.cpp" <<'EOF'
#include "display_config_groups.h"
#include <algorithm>
#include <cassert>
#include <iostream>
struct Mode { int id, width, height, vsync_period_ns, group; };
int main() {
    std::vector<Mode> modes;
    int id = 0;
    for (int width : {1440, 1080, 720}) {
        for (int period : {16666666, 20833333, 8333333, 10416666}) {
            if (width == 1440 && period < 16666666) continue;
            modes.push_back({id++, width, width * 20 / 9, period, width});
        }
    }
    const auto original = modes;
    auto reordered = modes;
    std::reverse(reordered.begin(), reordered.end());
    assert(exynos990::normalizeDisplayConfigGroups(modes));
    assert(exynos990::normalizeDisplayConfigGroups(reordered));
    assert(modes.size() == 10);
    for (size_t i = 0; i < modes.size(); ++i) {
        const auto& mode = modes[i];
        assert(mode.id == original[i].id && mode.width == original[i].width);
        assert(mode.height == original[i].height);
        assert(mode.vsync_period_ns == original[i].vsync_period_ns);
        assert(mode.group >= 0 && mode.group <= 255);
        assert(reordered[modes.size() - 1 - i].group == mode.group);
        int candidates = 0;
        for (const auto& candidate : modes) {
            if (candidate.width == mode.width && candidate.height == mode.height &&
                candidate.group == static_cast<uint8_t>(mode.group)) ++candidates;
            if (candidate.width != mode.width) assert(candidate.group != mode.group);
        }
        assert(candidates == (mode.width == 1440 ? 2 : 4));
    }
    std::vector<Mode> collision{{0,1080,2400,8333333,0}, {1,1080,2400,16666666,256}};
    assert(exynos990::normalizeDisplayConfigGroups(collision));
    assert(collision[0].group != collision[1].group);
    std::vector<Mode> fallback{{0,1080,2400,8333333,-1}, {1,1080,2400,16666666,-1},
                               {2,720,1600,16666666,-1}};
    assert(exynos990::normalizeDisplayConfigGroups(fallback));
    assert(fallback[0].group == fallback[1].group);
    assert(fallback[0].group != fallback[2].group);
    auto invalid = original;
    invalid[0].vsync_period_ns = 0;
    assert(!exynos990::normalizeDisplayConfigGroups(invalid));
    assert(invalid[0].group == original[0].group);
    std::vector<Mode> overflow;
    for (int i=0; i<257; ++i) overflow.push_back({i,1080,2400,16666666,i});
    assert(!exynos990::normalizeDisplayConfigGroups(overflow));
    std::cout << "Display groups: tests passed.\n";
}
EOF
g++ -std=c++17 -Wall -Wextra -Werror \
    -I "$root/modules/exynos990/graphics_aidl/src" "$work/test.cpp" -o "$work/test"
"$work/test"
