#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Checks the transitive closure, the missing-dependency diagnosis and the NDK integrity.
set -Eeuo pipefail
export HYOS_DOWNLOAD_ARIA2=0  # the mocked transfer is curl (hyos_download prefers aria2c)
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
mkdir -p "$HYOS_OUT_DIR/tests"
work=$(mktemp -d "$HYOS_OUT_DIR/tests/audio-dependencies.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/sources"
cat > "$work/sources/Android.bp" <<'BP'
// This text declares no dependencies: shared_libs: ["fake"]
cc_library_shared {
    name: "android.hardware.audio@6.0-impl",
    defaults: ["audio-defaults"],
    static_libs: ["types-V1-cpp"],
}
cc_defaults {
    name: "audio-defaults",
    shared_libs: ["intermediate"],
}
cc_library_shared {
    name: "intermediate",
    header_libs: ["missing-header"],
    srcs: [":generated-sources"],
}
aidl_interface {
    name: "types",
    imports: ["other-types-V1"],
}
aidl_interface { name: "other-types", }
cc_library_shared { name: "android.hardware.audio.effect@6.0-impl", }
cc_binary { name: "android.hardware.audio.service", }
cc_binary { name: "hidl-gen", }
BP
cat > "$work/sources/sources.bp" <<'BP'
filegroup { name: "generated-sources", srcs: ["example.cpp"], }
BP
if bash "$root/scripts/audio_dependencies.sh" "$work/sources" > "$work/missing" 2>&1; then
    printf 'FAILED: missing transitive dependency was accepted.\n' >&2; exit 1
fi
grep -q $'\[MISSING\]\tmissing-header' "$work/missing"
[[ $(grep -c '^\[MISSING\]' "$work/missing") -eq 1 ]]
printf 'cc_library_headers { name: "missing-header", }\n' >> "$work/sources/Android.bp"
bash "$root/scripts/audio_dependencies.sh" "$work/sources" > "$work/closed" 2>&1
grep -q 'without an available definition: 0' "$work/closed"
grep -q $'\[SOURCE\]\tgenerated-sources\tsources.bp' "$work/closed"
if bash "$root/scripts/audio_dependencies.sh" --sources intermediate "$work/sources" > "$work/source-list" 2>&1; then
    printf 'FAILED: missing source file accepted in the compiler query.\n' >&2; exit 1
fi
printf 'int example;\n' > "$work/sources/example.cpp"
bash "$root/scripts/audio_dependencies.sh" --sources intermediate "$work/sources" > "$work/source-list"
mapfile -d '' -t source_list < "$work/source-list"
[[ ${#source_list[@]} -eq 1 && ${source_list[0]} == "$work/sources/example.cpp" ]]

# The diagnostic count includes tools and apt development packages.
if (
    export HYOS_DEPS_FORCE=1 HYOS_OUT_DIR="$work/diagnosis-out"
    source "$root/scripts/dependencies.sh"
    hyos_command_ok() { [[ $1 != android-ndk && $1 != libjsoncpp-dev ]]; }
    hyos_audio_aidl_ok() { return 0; }
    hyos_check_dependencies audio check
) > "$work/diagnosis" 2>&1; then
    printf 'FAILED: missing dependencies did not return an error.\n' >&2; exit 1
fi
grep -q '2 missing, 0 incompatible' "$work/diagnosis"

# The installer must reject a corrupted download before extracting/running.
if (
    export HYOS_TOOLS_DIR="$work/tools"
    source "$root/scripts/dependencies.sh"
    curl() { printf 'corrupted package' > "$HYOS_STAGING/asset.zip"; }
    unzip() { printf 'ERROR: improper extraction\n' >&2; return 99; }
    hyos_install_audio_ndk x86_64
) > "$work/corrupted" 2>&1; then
    printf 'FAILED: corrupted NDK accepted.\n' >&2; exit 1
fi
grep -q 'Wrong SHA-256 for the audio NDK' "$work/corrupted"
! grep -q 'improper extraction' "$work/corrupted"
hyos_dependency_asset android-aidl x86_64
[[ $HYOS_ASSET_URL == "$HYOS_AUDIO_AIDL_URL" && $HYOS_ASSET_HASH == "$HYOS_AUDIO_AIDL_SHA256" ]]
hyos_apk_files android-aidl > "$work/aidl-files"
grep -qx "build-tools-$HYOS_AUDIO_AIDL_VERSION/aidl" "$work/aidl-files"
! grep -q "build-tools-$HYOS_BUILD_TOOLS_VERSION/" "$work/aidl-files"
hyos_plan audio
[[ " ${HYOS_PLAN_APT[*]} ${HYOS_PLAN_LOCAL[*]} " == *'libjsoncpp-dev'* ||
   $(dpkg-query -W -f='${Status}' libjsoncpp-dev 2>/dev/null || true) == 'install ok installed' ]]
printf 'Audio dependencies: tests passed.\n'
