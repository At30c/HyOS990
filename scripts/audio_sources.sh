#!/usr/bin/env bash
# Prepares the LineageOS/AOSP audio sources; preserves the originals and their licenses.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
action=${1:-prepare}
[[ $# -le 1 && $action =~ ^(prepare|check|plan|check-deps|check-build-deps|deps)$ ]] || {
    printf 'Usage: bash scripts/audio_sources.sh [prepare|check|plan|check-deps|check-build-deps|deps]\n' >&2
    exit 2
}
case $action in
    check-deps) hyos_check_dependencies audio check; exit ;;
    check-build-deps)
        status=0
        hyos_check_dependencies audio check || status=1
        bash "$root/scripts/audio_sources.sh" check || status=1
        bash "$root/scripts/audio_dependencies.sh" || status=1
        exit "$status" ;;
    deps)
        # Only the central installer may use sudo for the apt packages.
        bash "$root/scripts/dependencies.sh" install audio
        bash "$root/scripts/audio_sources.sh" check-build-deps
        exit ;;
esac
hyos_check_dependencies audio-sources "$action"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
if [[ $action != plan ]]; then
    mkdir -p "$base"
    exec 9> "$base/.sources.lock"
    lock_flags=(-n)
    [[ $action != check ]] || lock_flags+=(-s)
    flock "${lock_flags[@]}" 9 || { printf 'Error: another audio preparation is running.\n' >&2; exit 1; }
fi
for reference in "${HYOS_AUDIO_SOURCE_PROJECTS[@]}"; do
    IFS='|' read -r path url commit selection <<< "$reference"
    read -ra dirs <<< "$selection"
    dest="$base/$path"
    if [[ $action == plan ]]; then
        printf '%s\n  Origin: %s\n  Commit: %s\n  Directories: %s\n' "$dest" "$url" "$commit" "$selection"
        continue
    fi
    if [[ -d $dest/.git ]]; then
        [[ $(git -C "$dest" rev-parse HEAD) == "$commit" &&
           $(git -C "$dest" remote get-url origin) == "$url" &&
           -z $(git -C "$dest" status --porcelain --untracked-files=all) ]] || {
            printf 'Error: diverging sources in %s; files preserved.\n' "$dest" >&2
            exit 1
        }
        if [[ $action == prepare ]]; then
            git -C "$dest" sparse-checkout set -- "${dirs[@]}"
        fi
    elif [[ $action == check ]]; then
        printf 'Error: sources missing in %s.\n' "$dest" >&2
        exit 1
    else
        [[ ! -e $dest ]] || { printf 'Error: existing destination without a Git receipt: %s\n' "$dest" >&2; exit 1; }
        temporary="$dest.preparing"
        [[ ! -e $temporary ]] || {
            printf 'Error: previous preparation preserved in %s.\n' "$temporary" >&2
            exit 1
        }
        printf 'Fetching sources of %s...\n' "$path"
        mkdir -p "$temporary"
        git -C "$temporary" init -q
        git -C "$temporary" remote add origin "$url"
        git -C "$temporary" config remote.origin.promisor true
        git -C "$temporary" config remote.origin.partialclonefilter blob:none
        git -C "$temporary" fetch -q --depth=1 --filter=blob:none origin "$commit"
        git -C "$temporary" sparse-checkout init --cone
        git -C "$temporary" sparse-checkout set -- "${dirs[@]}"
        git -C "$temporary" checkout -q --detach "$commit"
        mv -- "$temporary" "$dest"
    fi
    for dir in "${dirs[@]}"; do
        [[ -d $dest/$dir ]] || {
            printf 'Error: required directory missing: %s/%s.\n' "$dest" "$dir" >&2
            exit 1
        }
    done
    printf 'Sources checked: %s (%s).\n' "$path" "$commit"
done
printf 'Source base: %s\n' "$base"
printf 'Use check-build-deps to audit the inputs and audio_build.sh to build the HAL for ARM32.\n'
