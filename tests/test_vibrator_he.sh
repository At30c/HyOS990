#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Host test of the HyperOS dynamic effect parser of the vibrator HAL
# (modules/exynos990/vibrator/HePattern.cpp, tests/he_test.cpp).
set -Eeuo pipefail
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
src="$ROOT/modules/exynos990/vibrator"
c++ -std=c++17 -O2 -Wall -Wextra -Werror -o "$work/he_test" "$src/HePattern.cpp" "$src/tests/he_test.cpp"
"$work/he_test"
echo 'All vibrator dynamic effect tests passed.'
