# Building on Windows (WSL2)

On 06/12/2026 the owner moved the development machine from Ubuntu 26.04 to Windows, because some
apps they need run only on Windows. The builder keeps running on Linux inside **WSL2 Ubuntu**. It
depends on Bash, erofs-utils, lpunpack, FUSE, the Linux NDK and Clang, avbroot and Heimdall, and a
native Windows port would mean rewriting most of it, with stages such as the kernel and the images
probably impossible. With WSL2, the scripts run as they are.

`scripts/wsl_check.sh` checks the environment. Under WSL, `build.sh` runs it before any stage and
stops on the problems that break the build:
- WSL1;
- the repository or `out/` on a Windows drive;
- shell scripts with CRLF line endings.

Outside WSL it does nothing.

## 0. The HyOS990 WSL distribution (installer)

`scripts/wsl_image.sh` builds our own WSL distribution. Its output goes to `out/wsl/<version>/`:

- `HyOS990-<version>.wsl`: the official Ubuntu 26.04.1 WSL image, pinned with its SHA-256 in
  `scripts/dependencies.sh` (group `wsl`), repacked with `tar`, without root. It has:
  - the `hyos` user (uid 1000; groups sudo, adm, dialout, plugdev, cdrom, dip) with a locked
    password and passwordless sudo, so **no user name or password is ever asked**;
  - `/etc/wsl.conf` with systemd, `hyos` as the default user and the Windows PATH, so `code`
    and `explorer.exe` work;
  - our `wsl-distribution.conf`, whose OOBE asks nothing. Ubuntu's asked for a user name and a
    password;
  - `hyos990-setup`, the first setup;
  - `/etc/hyos990-wsl-release`, recording the version and the base image.

  The files are in `configs/wsl/rootfs`. The version is `WSL_VERSION` in
  `configs/wsl/image.conf`.
- `HyOS990-WSL-Setup.exe` (`modules/windows/wsl-installer`, Go, built with `GOOS=windows`). Run
  it on Windows by double-clicking. It:
  1. checks WSL 2. If WSL is missing, it offers to install it (`wsl --install --no-distribution`,
     which asks for administrator rights) and asks for a reboot;
  2. finds the image: the `HyOS990-*.wsl` next to it (checked against its `.sha256`), or the
     release URL built in (checked against the built-in SHA-256);
  3. imports it with `wsl --import HyOS990 %LOCALAPPDATA%\HyOS990\WSL <image> --version 2`. It
     keeps an existing `HyOS990` distribution, unless `-reinstall` is given, which asks before
     deleting it;
  4. offers to create `%UserProfile%\.wslconfig` when it is missing, with about 80% of the RAM
     and 16 GB of swap;
  5. opens a new window (Windows Terminal, else a console) running `hyos990-setup`.

  Options: `-image`, `-dir`, `-name`, `-no-deps`, `-no-launch`, `-reinstall`, `-yes`.

`hyos990-setup` runs as `hyos` and can be repeated: every step checks what is already there. It:
1. installs the base packages (git, curl, CA certificates, build-essential, and gh when the
   archive has it), with `core.autocrlf false`;
2. clones `~/Git/HyOS990` and `~/Git/ShitStockModOrSomething`;
3. runs `scripts/wsl_check.sh`, then `./build.sh deps` (`--no-deps` skips it);
4. runs `code ~/Git/HyOS990`, which opens the Windows VS Code with the WSL extension;
5. leaves the shell open in the repository.

After that, the Windows VS Code reaches the repository through "WSL: Connect to WSL using
Distro..." → HyOS990, or through `code .` inside the distribution. New shells start in
`~/Git/HyOS990`. While the first setup has not finished, they say so.

The manual setup below (sections 1 to 3) is what the installer automates. It stays as a
reference.

## 1. WSL2 and Ubuntu

In PowerShell as administrator:

```
wsl --install -d Ubuntu-26.04     # the same Ubuntu LTS as the old machine; wsl --list --online lists them
wsl --set-default-version 2
```

Limits for WSL, in `%UserProfile%\.wslconfig`. The old machine has about 10 GB of RAM and 4 cores.
The heavy stages (kernel, images, OTA payload) need memory, and the defaults leave too little swap:

```
[wsl2]
memory=8GB
swap=16GB
processors=4
```

Run `wsl --shutdown` afterwards.

Inside Ubuntu, `/etc/wsl.conf`:

```
[boot]
systemd=true
```

With systemd running, udev applies the USB rules for adb and Heimdall (section 4).

## 2. Repository and files to carry over

Clone **inside WSL**, never under `/mnt/c`. The Windows drives are 9p mounts: slow, without Unix
modes or the symlinks the images need, and a Windows checkout turns the scripts into CRLF.

```
mkdir -p ~/Git && cd ~/Git
git clone https://github.com/At30c/HyOS990.git
git clone https://github.com/At30c/ShitStockModOrSomething.git   # local android-tools source (HYOS_UN1CA_DIR)
git clone https://github.com/At30c/OrangeFox_y2s.git
git clone https://github.com/At30c/ShitBootloader.git
git -C HyOS990 config core.autocrlf false
```

Keep the same layout: `../ShitStockModOrSomething/out` is a relative link to
`../HyOS990/out/shitstockmod`.

Copy these over from the old machine. They cannot be downloaded again:

| What | Why |
|---|---|
| `~/.hyos990-keys/` (mode 700, files 600) | Private release keys: platform, OTA and AVB. Without them a build is signed with the public test keys, and devices on the release keys refuse its OTA. Move them on an offline medium, never through a cloud folder or chat. |
| `out/ota/base/<latest published version>/` | Base of the next incremental OTA. Without it the next OTA can only be a full one. |
| Commits not yet pushed | `git status` and `git log origin/main..` on the old machine. |

Log in again inside WSL with `gh auth login` and set `git config --global user.name`/`user.email`.

Everything else in `out/` is regenerated by the stages: tools, downloads, extractions, port, images.
That takes hours and about 60 GB of downloads. To keep it, there are two options:

- **Keep the `out/` disk.** The old machine has `out/` on its own ext4 disk (`sda1`, 224 GB). If
  that disk stays in the PC under Windows 11 (install Windows on the other disk only, and never let
  Disk Management "initialize" this one: Windows does not read ext4), WSL can mount it as it is.
  `modules/windows/mount-out/mount_out_disk.bat` (also attached to the `wsl-1` release) does it:
  it asks for administrator rights, finds the disk by model (the PHYSICALDRIVE number can change)
  and runs `wsl --mount \\.\PHYSICALDRIVE<n> --partition 1 --type ext4 --name hyos-out`, so the
  disk always appears at `/mnt/wsl/hyos-out`. Copy it to the Windows side and run, once:
  ```
  mount_out_disk.bat "KINGSTON SA400S37240G" /install    # the model as Get-Disk shows it
  ```
  `/install` copies it to `%LOCALAPPDATA%\HyOS990` and adds a Task Scheduler task that mounts the
  disk at every log-on (a `wsl --mount` does not survive a reboot); `/uninstall` removes the task.
  A `wsl --mount` does not survive a WSL restart either (a `usbipd attach` can restart WSL), so
  the distribution (WSL image 2) has `hyos990-out-mount.service`: at every WSL start it runs that
  task with `schtasks.exe /run` (an existing task with highest privileges runs without a UAC
  prompt) and waits up to 90 s for `/mnt/wsl/hyos-out`; without the task it does nothing. On an
  older distribution install it as root from the repository: `install -D -m 0755
  configs/wsl/rootfs/usr/lib/hyos990/mount-out.sh /usr/lib/hyos990/mount-out.sh`, the same with
  `-m 0644` for `usr/lib/systemd/system/hyos990-out-mount.service`, then `systemctl enable
  hyos990-out-mount.service`.
  Then link it inside WSL: `ln -s /mnt/wsl/hyos-out ~/Git/HyOS990/out` (or set `HYOS_OUT_DIR`). The
  files keep uid 1000, which is `hyos`. While mounted, Windows itself cannot use that disk.
- **Copy into WSL.** Copy only what is worth the time: `out/tools/`, `out/downloads/` (10 to 13 GB
  per ROM) and `out/blobs/`.

## 3. Dependencies and the first run

```
cd ~/Git/HyOS990
bash scripts/wsl_check.sh            # full report
./build.sh deps                      # apt (sudo once) and the pinned tools
./build.sh --list-devices
```

`bash scripts/blobs.sh fetch rodin` already avoids downloading the 10 GB rodin ROM: GitHub Actions
does it (docs/blobs.md). The nezha donor and the LineageOS vendor are still downloaded and
extracted locally by the download and extract stages.

## 4. USB: adb and Heimdall

WSL2 does not see the USB devices by itself. [usbipd-win](https://github.com/dorssel/usbipd-win)
passes them through. In PowerShell:

```
winget install usbipd
usbipd list                                   # the phone in Android (adb), recovery or Download mode
usbipd bind --busid <BUSID>                   # once per device and mode, as administrator
usbipd attach --wsl --busid <BUSID> --auto-attach
```

The phone shows up as a different USB device in each mode: Android with adb, recovery, fastbootd,
and Download (Heimdall, Samsung `04e8:685d`). Bind each one. `--auto-attach` keeps re-attaching it
after a reboot into another mode. Without it, the device disappears from WSL when Heimdall or adb
reboots the phone.

Inside WSL, with systemd on, udev rules give the user access, for example a
`/etc/udev/rules.d/51-android.rules` file with `SUBSYSTEM=="usb", ATTR{idVendor}=="04e8",
MODE="0660", GROUP="plugdev"`, plus `sudo usermod -aG plugdev $USER`. Then `adb devices` and
`heimdall detect` work as before.

Keep flashing with Heimdall, never odin4 (it times out on the PIT and hangs Download mode). As a
fallback, the Windows build of Heimdall needs the WinUSB driver (Zadig) on the Download-mode
device. That driver then conflicts with Samsung's own driver.

## 5. Editor and Claude Code

Open the repository through VS Code's WSL extension (`code .` inside WSL), so the editor, the
terminal and Claude Code run in Linux on the WSL files. The memory notes of Claude Code are stored
per path. A clone at a different path (for example `/home/<user>/Git/HyOS990` with another user
name) starts with an empty memory, unless the memory folder is copied from
`~/.claude/projects/-home-ats0c-Git-HyOS990/`.

## 6. The Windows folder (NTFS)

Since 26/12/2026 the builder's work stays on the ext4 `out/`, and the finished files also go to a
folder on a Windows drive, where Windows tools (Explorer, 7-Zip, the Google Drive app) use them
directly. The owner asked whether the whole `out/` could live on NTFS, as the CRB kitchen does;
measured on the owner's PC first:

| On the owner's PC | Time |
|---|---|
| 3000 small files, WSL2 on NTFS (`/mnt/c`, 9P) | 7.5 s |
| 3000 small files, WSL ext4 | 0.05 s |
| 1 GiB written, WSL2 on NTFS | 15.5 s |
| ext4 image of 5000 files unpacked to NTFS: `debugfs` in WSL2 / Windows 7-Zip | 63 s / 13 s |

NTFS works (case-sensitive folders, Unix modes through `metadata`, symlinks, hard links, `:` in
names, FIFOs, `flock`), but it is far slower, and 7-Zip loses what the images need (symlinks,
modes, owners, SELinux labels). So only finished files go there:

- Folder: `%USERPROFILE%\HyOS990` by default; `HYOS_WINDOWS_DIR=/mnt/<drive>/...` picks another
  one on a Windows drive, `HYOS_WINDOWS_DIR=none` turns it off. A new folder is made case sensitive
  (`fsutil.exe file setCaseSensitiveInfo`, no administrator needed), which new subfolders inherit.
- `scripts/package.sh` copies the installation ZIPs to `packages/<device>/`, `scripts/ota_payload.sh`
  the OTA packages to `ota/<device>/`. Each copy is checked by SHA-256 (`certutil.exe`, native) and
  listed in that folder's `SHA256SUMS`. Outside WSL (GitHub Actions, a Linux PC) nothing is copied.
- `bash scripts/actions_artifact.sh [RUN_ID]` downloads a GitHub Actions build artifact (default the
  newest successful `build.yml` run of the current branch) into `builds/<artifact>/`: aria2c with
  16 connections on the signed URL (one connection gave ~0.4 MB/s on 25/12, 16 gave ~32 MB/s),
  unpacked by the Windows `tar.exe`, checked against the artifact's `SHA256SUMS` by `certutil.exe`.
- `bash scripts/windows_share.sh dir|publish|extract|sha256|check` does the same steps by hand.
- Windows tools are taken from `%SystemRoot%\System32`, not the PATH: Git for Windows put its GNU
  `tar.exe` first, which reads `C:\...` as a remote host. They also run without the WSL stdin: inside a
  `while read` loop, `certutil.exe` read the rest of the `SHA256SUMS` it was checking.
- Dependencies: catalog groups `windows-share` (the Windows tools, reached through WSL interop and
  declared in `HYOS_WINDOWS`) and `actions-artifact`. Test: `tests/test_windows_share.sh` (stand-ins
  for the Windows tools, runs on any Linux host).

## State

- 06/12/2026: transition decided and recorded. `scripts/wsl_check.sh` and the `build.sh` check were
  added; outside WSL they do nothing (checked on the Ubuntu machine). The 0.2.9 OTA, the push and
  the first blobs Actions run are finished on Ubuntu first (the blobs run passed on 07/12, 8 min).
- 06/12/2026: HyOS990 WSL distribution 1 and its installer built. The image was checked (tar
  listing: the hyos user, groups, shadow, sudoers mode 0440, home owner). The installer was run
  under wine: without WSL it offers the install; with a fake `wsl.exe` it called `--status`,
  `--version`, `--list --quiet`, `--import HyOS990 ... --version 2` and opened
  `-d HyOS990 --cd ~ -- hyos990-setup`. Not yet run on a real Windows. Published the same day as the pre-release `wsl-1` on At30c/HyOS990 (image, installer, SHA256SUMS); the installer's built-in URL answers.
- 21/12/2026: while the images stage and payload generation ran, `wsl.exe -d HyOS990 -- ...` calls from Windows timed
  out a few times (`Wsl/Service/WSAETIMEDOUT`); the build kept running and a retry a minute later worked. Long jobs run in a
  window of their own (`Start-Process wsl.exe -d HyOS990 -- bash -l <script>`) that writes a log and an exit status file.
- Not yet tested on Windows. The first WSL session should run `scripts/wsl_check.sh`, then
  `./build.sh deps` and an incremental build, and should check adb and Heimdall through usbipd.
  Record what breaks here.
- 26/12/2026: the Windows folder (section 6) added after the NTFS measurements; checked on the owner's PC: the folder
  `C:\Users\Ats0c\HyOS990` was created case sensitive (`A` and `a` side by side) and the rebuilt 0.4.4 artifact was
  downloaded into it by `scripts/actions_artifact.sh` (12.5 GB zip in ~9 min; unpacked by the Windows tar.exe and
  its 8 files checked by certutil.exe in ~2 min). That first run found the two problems in section 6 (the PATH
  tar.exe, certutil reading stdin), both fixed and covered by the test.
- 26/12/2026: the owner formatted the Kingston out/ disk as NTFS (`D:`) for Windows use, so `out/` is now a plain
  folder inside the distribution's own ext4 disk (the old link to `/mnt/wsl/hyos-out` was removed; its unique files had
  been copied to `C:\Users\Ats0c\HyOS990-out-backup` first). `hyos990-out-mount.service` was disabled and the copy of
  `mount_out_disk.bat` that the log-on task runs was replaced by a no-op (the task itself needs an administrator to be
  deleted), so nothing tries to attach `D:` to WSL. `%USERPROFILE%\.wslconfig` got `vmIdleTimeout=1800000` (30 min,
  owner's choice): with the 60 s default the VM stopped between short commands, and every stop had detached the disk.
- 26/12/2026: at the owner's request (the Kingston is now nearly reserved for the project), the whole distribution was
  moved to it: `wsl --shutdown` then `wsl --manage HyOS990 --move D:\WSL\HyOS990` (19.7 GB `ext4.vhdx`, BasePath
  updated). The repository and `out/` stay on the distribution's ext4, so the speed is the same, nothing has to be
  mounted at log-on, and C: got 18 GB back. The first two tries failed (`ERROR_SHARING_VIOLATION`, then
  `WSL_E_DISTRO_NOT_STOPPED`): `--terminate` leaves the VM holding the disk, and an editor open on
  `\\wsl.localhost\HyOS990` files restarted the distribution between the commands; `--shutdown` immediately followed by
  `--move` worked. Checked afterwards: the clone, `out/`, the release keys and `scripts/wsl_check.sh` (no errors).
