#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Checks that the published service stayed strictly HIDL in the real ARM32 object.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/dependencies.sh"
device=${1:-y2slte}
base="$HYOS_OUT_DIR/audio/$device"
[[ -f $base/patched-service/service.cpp ]] || { echo 'Error: build the fixed audio before this test.' >&2; exit 1; }
mkdir -p "$HYOS_OUT_DIR/tests"
work=$(mktemp -d "$HYOS_OUT_DIR/tests/audio-binder.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
object=''
while IFS= read -r -d '' f; do object=$f; done < <(find "$base/arm32/CMakeFiles/audio_service.dir" -path '*/patched-service/service.cpp.o' -print0)
[[ -n $object ]] || { echo 'Error: fixed service object missing.' >&2; exit 1; }
"$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-objdump" -dr "$object" > "$work/object.txt"
! grep -q 'ABinderProcess_' "$work/object.txt"
grep -Eq 'R_ARM_CALL[[:space:]]+.*ProcessState.*startThreadPool' "$work/object.txt"
grep -q 'ProcessState::self()->startThreadPool' "$base/patched-service/service.cpp"
! grep -q 'ABinderProcess_' "$base/patched-service/service.cpp"
! grep -q 'android/binder_process.h' "$base/patched-service/service.cpp"
[[ -f $base/patched-core/Device.cpp ]] || { echo 'Error: prepared Device.cpp missing.' >&2; exit 1; }
! grep -q 'dumpMemoryAddresses' "$base/patched-core/Device.cpp"
grep -q 'unavailable in this port' "$base/patched-core/Device.cpp"
grep -q 'AUDIO_DEVICE_SOURCE' "$ROOT/configs/audio/device/CMakeLists.txt"
for relpath in "${HYOS_AUDIO_BUILD_ARTIFACTS[@]}"; do
    dynamic=$(readelf -d "$base/current/$relpath")
    [[ $dynamic != *'libbinder_ndk.so'* ]] || {
        echo "Error: audio artifact still depends on libbinder_ndk.so: $relpath" >&2; exit 1;
    }
    [[ $dynamic != *'libmediautils.so'* ]] || {
        echo "Error: audio artifact still depends on libmediautils.so: $relpath" >&2; exit 1;
    }
done
! grep -q '/libbinder_ndk.so$' "$base/current/LINK-INPUTS.sha256"
! grep -q '/libmediautils.so$' "$base/current/LINK-INPUTS.sha256"
sha256sum --status -c "$base/current/BUILD-INPUTS.sha256"
echo 'Audio: the ARM32 service and dependencies use only C++/HIDL Binder, without Binder NDK.'
