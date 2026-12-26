#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Tests scripts/windows_share.sh (the Windows folder for packages and artifacts) with stand-ins for the
# Windows tools (cmd.exe, wslpath, fsutil.exe, tar.exe, certutil.exe) and a fake drive root, so it runs
# on any Linux host, GitHub Actions included. Also checks that scripts/actions_artifact.sh answers --help.
set -Eeuo pipefail
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
fail() { echo "FAILED: $*" >&2; exit 1; }

mnt=$work/mnt bin=$work/bin log=$work/calls.log
mkdir -p "$mnt/c/Users/tester" "$bin" "$work/linux"
: > "$log"
cat > "$bin/wslpath" <<'EOF'
#!/usr/bin/env bash
case $1 in
    -u) d=$(printf %s "${2:0:1}" | tr A-Z a-z); rest=${2:2}; printf '%s/%s%s\n' "$HYOS_WINDOWS_MNT" "$d" "${rest//\\//}" ;;
    -w) rel=${2#"$HYOS_WINDOWS_MNT"/}; d=${rel%%/*}; rest=${rel#"$d"}; printf '%s:%s\n' "$(printf %s "$d" | tr a-z A-Z)" "${rest//\//\\}" ;;
esac
EOF
cat > "$bin/cmd.exe" <<'EOF'
#!/usr/bin/env bash
printf 'C:\\Users\\tester\r\n'
EOF
cat > "$bin/fsutil.exe" <<'EOF'
#!/usr/bin/env bash
echo "fsutil $*" >> "$TEST_LOG"
EOF
cat > "$bin/tar.exe" <<'EOF'
#!/usr/bin/env bash
echo "tar.exe $*" >> "$TEST_LOG"
[[ $1 == -xf && $3 == -C ]] || exit 2
a=$(wslpath -u "$2") d=$(wslpath -u "$4")
if [[ $a == *.zip ]]; then unzip -q -o "$a" -d "$d"; else tar -xf "$a" -C "$d"; fi
EOF
cat > "$bin/certutil.exe" <<'EOF'
#!/usr/bin/env bash
cat > /dev/null   # like the real certutil.exe, it reads whatever stdin it gets
echo "certutil $*" >> "$TEST_LOG"
f=$(wslpath -u "$2")
printf 'SHA256 hash of %s:\r\n%s\r\nCertUtil: -hashfile command completed successfully.\r\n' "$2" \
    "$(sha256sum "$f" | cut -d' ' -f1 | tr a-f A-F)"
EOF
chmod +x "$bin"/*
# A decoy tar.exe first on the PATH, like Git for Windows' GNU tar.exe on the owner's PC: the System32
# copy (HYOS_WINDOWS_SYSTEM32 here) must be the one used.
mkdir -p "$work/decoy"; printf '#!/bin/sh\necho "decoy tar.exe" >> "$TEST_LOG"; exit 3\n' > "$work/decoy/tar.exe"; chmod +x "$work/decoy/tar.exe"
export PATH="$work/decoy:$bin:$PATH" HYOS_WINDOWS_SYSTEM32=$bin HYOS_WINDOWS_MNT=$mnt TEST_LOG=$log HYOS_OUT_DIR=$work/out
unset HYOS_WINDOWS_DIR
source "$ROOT/scripts/windows_share.sh"

# 1. Outside WSL: publish does nothing and succeeds, dir fails.
export HYOS_WINDOWS_FAKE_WSL=0
echo one > "$work/linux/a.zip"
hyos_windows_publish packages/y2slte "$work/linux/a.zip" || fail 'publish outside WSL must succeed'
[[ -z $(find "$mnt" -name a.zip) ]] || fail 'publish outside WSL copied a file'
! hyos_windows_dir 2> /dev/null || fail 'dir outside WSL must fail'

# 2. Under WSL: the default folder comes from %USERPROFILE% and is made case sensitive once.
export HYOS_WINDOWS_FAKE_WSL=1
dir=$(hyos_windows_dir)
[[ $dir == "$mnt/c/Users/tester/HyOS990" && -d $dir ]] || fail "default folder: $dir"
grep -q -F 'fsutil file setCaseSensitiveInfo C:\Users\tester\HyOS990 enable' "$log" || fail 'fsutil not called'
hyos_windows_dir > /dev/null
[[ $(grep -c fsutil "$log") == 1 ]] || fail 'fsutil called again for an existing folder'

# 3. publish copies, checks through certutil and keeps one SHA256SUMS line per name.
echo two > "$work/linux/b.zip"
hyos_windows_publish packages/y2slte "$work/linux/a.zip" "$work/linux/b.zip" 2> /dev/null
cmp -s "$work/linux/a.zip" "$dir/packages/y2slte/a.zip" && cmp -s "$work/linux/b.zip" "$dir/packages/y2slte/b.zip" ||
    fail 'published copies differ'
grep -q certutil "$log" || fail 'certutil not used for a file on the Windows drive'
(cd "$dir/packages/y2slte" && sha256sum --quiet -c SHA256SUMS) || fail 'SHA256SUMS wrong'
echo changed > "$work/linux/a.zip"
hyos_windows_publish packages/y2slte "$work/linux/a.zip" 2> /dev/null
[[ $(wc -l < "$dir/packages/y2slte/SHA256SUMS") == 2 ]] || fail 'SHA256SUMS got a duplicate line'
(cd "$dir/packages/y2slte" && sha256sum --quiet -c SHA256SUMS) || fail 'SHA256SUMS not updated'
[[ ! -e $dir/packages/y2slte/a.zip.part ]] || fail 'temporary copy left behind'
! hyos_windows_publish ../escape "$work/linux/a.zip" 2> /dev/null || fail 'publish accepted a SUBDIR with ..'

# 4. HYOS_WINDOWS_DIR=none turns the folder off; a folder off the Windows drives is refused.
HYOS_WINDOWS_DIR=none hyos_windows_publish packages/x "$work/linux/a.zip" || fail 'publish with none must succeed'
[[ ! -d $dir/packages/x ]] || fail 'publish with none copied'
! HYOS_WINDOWS_DIR=none hyos_windows_dir 2> /dev/null || fail 'dir with none must fail'
! HYOS_WINDOWS_DIR=$work/linux/share hyos_windows_dir 2> /dev/null || fail 'a folder off the Windows drives was accepted'

# 5. extract: tar.exe on the Windows drive, unzip elsewhere.
mkdir -p "$work/src/sub"; echo upper > "$work/src/sub/A"; echo lower > "$work/src/sub/a"
(cd "$work/src" && zip -q -r "$dir/art.zip" sub && zip -q -r "$work/linux/art.zip" sub)
hyos_windows_extract "$dir/art.zip" "$dir/out"
grep -q '^tar.exe -xf C:' "$log" || fail 'tar.exe not used on the Windows drive'
! grep -q 'decoy tar.exe' "$log" || fail 'the tar.exe found first on the PATH was used'
[[ $(cat "$dir/out/sub/A") == upper && $(cat "$dir/out/sub/a") == lower ]] || fail 'extract on the drive'
calls=$(grep -c '^tar.exe' "$log")
hyos_windows_extract "$work/linux/art.zip" "$work/linux/out"
[[ $(grep -c '^tar.exe' "$log") == "$calls" ]] || fail 'tar.exe used off the Windows drive'
[[ -f $work/linux/out/sub/A ]] || fail 'extract off the drive'

# 6. sha256: certutil on the drive, sha256sum elsewhere, the same value.
calls=$(grep -c certutil "$log")
[[ $(hyos_windows_sha256 "$work/linux/b.zip") == "$(hyos_windows_sha256 "$dir/packages/y2slte/b.zip")" ]] || fail 'sha256 differs'
[[ $(grep -c certutil "$log") == $((calls + 1)) ]] || fail 'certutil used off the drive, or not on it'

# 8. check: every file of SHA256SUMS, even with a Windows tool that reads stdin (it ate the list once).
mkdir -p "$dir/art"; for n in 1 2 3; do echo "file $n" > "$dir/art/f$n"; done
(cd "$dir/art" && sha256sum f1 f2 f3 > SHA256SUMS)
[[ $(hyos_windows_check "$dir/art" 2>&1 | grep -c '^  OK ') == 3 ]] || fail 'check did not go through every file'
echo bad > "$dir/art/f2"
! hyos_windows_check "$dir/art" 2> /dev/null || fail 'check accepted a changed file'

# 7. The artifact downloader answers --help without network.
bash "$ROOT/scripts/actions_artifact.sh" --help | grep -q 'actions_artifact.sh' || fail 'actions_artifact.sh --help'

echo 'test_windows_share: OK'
