#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: builds the HyOS990 WSL distribution for Windows and its installer (docs/windows-wsl2.md).
#   - HyOS990-<version>.wsl: the official Ubuntu 26.04.1 WSL image (pinned in scripts/dependencies.sh,
#     SHA-256 checked) repacked with tar, without root:
#       * the hyos user (uid/gid 1000, groups sudo adm dialout plugdev cdrom dip), locked password
#         (no password is ever asked) and passwordless sudo;
#       * /etc/wsl.conf (systemd, default user hyos, Windows PATH) and our wsl-distribution.conf,
#         whose OOBE asks nothing (Ubuntu's asked for a user name and a password);
#       * hyos990-setup (first setup: packages, ~/Git/HyOS990, ./build.sh deps, VS Code) and a
#         profile snippet; /home/hyos from /etc/skel; /etc/hyos990-wsl-release;
#       * hyos990-out-mount.service: at every WSL start, runs the Windows task of
#         mount_out_disk.bat /install so the kept out/ disk comes back after a WSL restart.
#     The files come from configs/wsl/rootfs; owners and modes are set here.
#   - HyOS990-WSL-Setup.exe: modules/windows/wsl-installer (Go, GOOS=windows); it imports the
#     image next to it, or downloads --url (the release asset) checked against the image SHA-256.
# Output: out/wsl/<version>/ with both files and SHA256SUMS.
# Usage: bash scripts/wsl_image.sh [--version V] [--url URL]
#   --version: default the WSL_VERSION of configs/wsl/image.conf;
#   --url: the URL the installer downloads the image from when it is not next to it.
# By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
fail() { echo "Error: $*" >&2; exit 1; }
version='' url=''
while (( $# )); do
    case $1 in
        --version) version=${2:?}; shift 2 ;;
        --url) url=${2:?}; shift 2 ;;
        -h|--help) sed -n '2,20s/^# \{0,1\}//p' "$0"; exit 0 ;;
        *) fail "unknown option: $1" ;;
    esac
done
hyos_check_dependencies wsl build
[[ -n $version ]] || version=$(sed -n 's/^WSL_VERSION=//p' "$root/configs/wsl/image.conf")
[[ $version =~ ^[0-9][0-9A-Za-z.-]*$ ]] || fail "invalid version: $version"
overlay="$root/configs/wsl/rootfs"
out="$HYOS_OUT_DIR/wsl/$version"

# 1. Base image.
base_dir="$HYOS_OUT_DIR/downloads/wsl"
base="$base_dir/${HYOS_WSL_BASE_URL##*/}"
mkdir -p "$base_dir"
if [[ ! -f $base ]]; then
    echo "Downloading ${HYOS_WSL_BASE_URL##*/}" >&2
    curl --fail --location --proto '=https' --proto-redir '=https' --retry 3 --continue-at - \
        --progress-bar --output "$base.part" "$HYOS_WSL_BASE_URL"
    mv -- "$base.part" "$base"
fi
echo "$HYOS_WSL_BASE_SHA256  $base" | sha256sum -c --quiet || fail "SHA-256 mismatch: $base (delete it and run again)"

work=$(mktemp -d "$HYOS_OUT_DIR/wsl/.work.XXXXXX" 2>/dev/null || { mkdir -p "$HYOS_OUT_DIR/wsl"; mktemp -d "$HYOS_OUT_DIR/wsl/.work.XXXXXX"; })
trap 'rm -rf -- "${work:?}"' EXIT
tarball="$work/rootfs.tar" stage="$work/stage"
echo 'Unpacking the base tarball...' >&2
gzip -dc -- "$base" > "$tarball"
mkdir -p "$stage/etc"

# 2. Accounts: the hyos user and its groups.
for f in passwd group shadow gshadow; do
    tar -xOf "$tarball" "etc/$f" > "$stage/etc/$f"
done
grep -q '^hyos:' "$stage/etc/passwd" && fail 'the base image already has a hyos user'
awk -F: '$3 == 1000 { found = 1 } END { exit !found }' "$stage/etc/passwd" && fail 'uid 1000 is taken in the base image'
days=$(( $(date -u +%s) / 86400 ))
printf 'hyos:x:1000:1000:HyOS990:/home/hyos:/bin/bash\n' >> "$stage/etc/passwd"
printf 'hyos:!:%d:0:99999:7:::\n' "$days" >> "$stage/etc/shadow"
groups='sudo adm dialout plugdev cdrom dip'
add_member() { # file field: appends hyos to the member list (field) of each listed group
    awk -F: -v OFS=: -v field="$2" -v list=" $groups " '
        index(list, " " $1 " ") { $field = ($field == "" ? "hyos" : $field ",hyos") } { print }' "$1" > "$1.new"
    mv -- "$1.new" "$1"
}
add_member "$stage/etc/group" 4
add_member "$stage/etc/gshadow" 4
printf 'hyos:x:1000:\n' >> "$stage/etc/group"
printf 'hyos:!::\n' >> "$stage/etc/gshadow"
for g in $groups; do grep -q "^$g:" "$stage/etc/group" || fail "group $g missing in the base image"; done

# 3. Our files and the home directory.
cp -a -- "$overlay/." "$stage/"
mkdir -p "$stage/home/hyos/.config/hyos990"
for f in .bashrc .profile .bash_logout; do tar -xOf "$tarball" "etc/skel/$f" > "$stage/home/hyos/$f"; done
cat > "$stage/etc/hyos990-wsl-release" <<EOF
NAME=HyOS990 WSL
VERSION=$version
BASE=${HYOS_WSL_BASE_URL##*/}
BASE_SHA256=$HYOS_WSL_BASE_SHA256
USER=hyos
DOCS=https://github.com/At30c/HyOS990/blob/main/docs/windows-wsl2.md
EOF

# 4. Repack: replaced entries deleted, then appended with root (or hyos) ownership.
tar --delete -f "$tarball" etc/passwd etc/group etc/shadow etc/gshadow etc/wsl.conf etc/wsl-distribution.conf
mtime=$(stat -c %Y -- "$root/configs/wsl/image.conf")
add() { # add OWNER GROUP MODE PATH... (paths relative to the stage)
    local owner=$1 group=$2 mode=$3; shift 3
    tar --append -f "$tarball" -C "$stage" --no-recursion --owner="$owner" --group="$group" --mode="$mode" \
        --mtime="@$mtime" -- "$@"
}
add root:0 root:0 0644 etc/passwd etc/group etc/wsl.conf etc/wsl-distribution.conf etc/hyos990-wsl-release \
    etc/profile.d/hyos990.sh
add root:0 shadow:42 0640 etc/shadow etc/gshadow
add root:0 root:0 0440 etc/sudoers.d/hyos
add root:0 root:0 0755 usr/lib/hyos990
add root:0 root:0 0755 usr/lib/hyos990/oobe.sh usr/lib/hyos990/mount-out.sh usr/local/bin/hyos990-setup
# The out/ disk mount at every WSL start (mount-out.sh): the unit, enabled for multi-user.target.
add root:0 root:0 0644 usr/lib/systemd/system/hyos990-out-mount.service
mkdir -p "$stage/etc/systemd/system/multi-user.target.wants"
ln -sfn /usr/lib/systemd/system/hyos990-out-mount.service \
    "$stage/etc/systemd/system/multi-user.target.wants/hyos990-out-mount.service"
add root:0 root:0 0777 etc/systemd/system/multi-user.target.wants/hyos990-out-mount.service
add hyos:1000 hyos:1000 0750 home/hyos
add hyos:1000 hyos:1000 0755 home/hyos/.config home/hyos/.config/hyos990
add hyos:1000 hyos:1000 0644 home/hyos/.bashrc home/hyos/.profile home/hyos/.bash_logout

# 5. Checks on the result.
listing=$(tar -tvf "$tarball")
for want in 'r--r----- root/root .* etc/sudoers.d/hyos$' 'rw-r----- root/shadow .* etc/shadow$' \
            'rwxr-x--- hyos/hyos .* home/hyos/$' 'rwxr-xr-x root/root .* usr/local/bin/hyos990-setup$' \
            'rwxr-xr-x root/root .* usr/lib/hyos990/mount-out.sh$' \
            'multi-user.target.wants/hyos990-out-mount.service -> /usr/lib/systemd/system/hyos990-out-mount.service$'; do
    grep -qE -- "$want" <<< "$listing" || fail "repacked image: no entry matching $want"
done
[[ $(grep -cE ' etc/passwd$' <<< "$listing") == 1 ]] || fail 'repacked image: etc/passwd twice'
tar -xOf "$tarball" etc/passwd | grep -qx 'hyos:x:1000:1000:HyOS990:/home/hyos:/bin/bash' || fail 'hyos missing'
tar -xOf "$tarball" etc/group | grep -qE '^sudo:x:27:(.*,)?hyos$' || fail 'hyos not in sudo'

# 6. Image and installer.
mkdir -p "$out"
image="$out/HyOS990-$version.wsl"
echo 'Compressing the image...' >&2
gzip -n -6 -c -- "$tarball" > "$image.part"
mv -- "$image.part" "$image"
sum=$(sha256sum -- "$image" | cut -c1-64)
printf '%s  %s\n' "$sum" "${image##*/}" > "$image.sha256"
[[ -n $url ]] || url="https://github.com/At30c/HyOS990/releases/download/wsl-$version/${image##*/}"
echo 'Building the Windows installer...' >&2
(cd "$root/modules/windows/wsl-installer" &&
    GOOS=windows GOARCH=amd64 CGO_ENABLED=0 GOCACHE="$HYOS_OUT_DIR/.cache/go-build" GOPATH="$HYOS_TOOLS_DIR/go" \
    go build -trimpath -ldflags "-s -w -X main.version=$version -X main.imageURL=$url -X main.imageSHA256=$sum" \
        -o "$out/HyOS990-WSL-Setup.exe" .)
(cd "$out" && sha256sum -- "${image##*/}" HyOS990-WSL-Setup.exe > SHA256SUMS)
printf 'HyOS990 WSL %s:\n  %s (%s)\n  %s\n  installer URL: %s\n' "$version" "$image" "$(du -h -- "$image" | cut -f1)" \
    "$out/HyOS990-WSL-Setup.exe" "$url" >&2
