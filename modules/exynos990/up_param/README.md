# up_param: the HyperOS boot splash for the Samsung bootloader

`up_param` is the Samsung partition (8 MiB on the S20+) that holds a plain tar of the JPEG files the
bootloader (S-Boot) draws: `logo.jpg` (the boot splash), the warning screens, the download mode screens.
This directory has the tool that edits it and the splash HyOS990 puts in it. See
[docs/splash-logo.md](../../../docs/splash-logo.md) for the findings and the install flow.

## `hyos_up_param.c`

By At30c, GPL-3.0-or-later. Static arm64 build with the NDK (`scripts/up_param_build.sh`), host build for
the checks and the tests (`tests/test_up_param.sh`).

```
hyos_up_param check JPEG [--expect WxH]
hyos_up_param list FILE
hyos_up_param apply FILE [--set NAME=JPEG]... [--remove NAME]... [--expect WxH] [--backup PATH] [--output OUT]
```

`apply` replaces and removes members of the tar in place of writing a new archive: every other member
keeps its header and data byte for byte and its place in the order (the set of files differs between
models and bootloader versions). It refuses a header with a bad checksum, a non-regular member (pax or
long-name headers included), a `--set` of a member that is not there, a JPEG that is not baseline
(SOF0, 8-bit) or not `--expect` in size, and a result that does not fit. The new archive is parsed again
before anything is written; the bytes after it are zeroed (an older, longer archive left data there on
the owner's phone). Nothing is written when the partition already holds the result. `--backup` keeps
the first original. After the write the partition is read back; on a mismatch the previous contents
are written back.

## `splash/`

`splash.svg` (1440x3200, by At30c, GPL-3.0-or-later) lays out the Xiaomi splash: the MI logo at the
center, "Powered by", the Android wordmark and the robot head at the bottom, on black. Its parts:

| File | Source | License | Change |
|---|---|---|---|
| `xiaomi_logo_2021.svg` | [File:Xiaomi logo (2021-).svg](https://commons.wikimedia.org/wiki/File:Xiaomi_logo_(2021-).svg), Wikimedia Commons, by Xiaomi (SHA-1 `e4f1eadd…`) | Public domain | Colors of the splash: white shape, black letters |
| `android_head_2023.svg` | [File:Android Robot Head 2023.svg](https://commons.wikimedia.org/wiki/File:Android_Robot_Head_2023.svg), Wikimedia Commons, by Google LLC (SHA-1 `9aa16d95…`) | Public domain | Eyes black (`#202124` to `#000000`) |
| `android_wordmark_2023.svg` | [File:Android 2023 3D logo and wordmark.svg](https://commons.wikimedia.org/wiki/File:Android_2023_3D_logo_and_wordmark.svg), Wikimedia Commons, by Android (via Logopedia; SHA-1 `b98f1c0c…`) | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) | Only the wordmark path, white |
| `powered_by.svg` | The text "Powered by" set in [Google Sans](https://github.com/googlefonts/googlesans) Medium, 48 px (Copyright 2025 The Google Sans Project Authors) | [SIL OFL 1.1](https://openfontlicense.org) | Turned into outlines by `rsvg-convert -f svg` (cairo); the font itself is not here |

The Android robot is reproduced or modified from work created and shared by Google and used according to
terms described in the Creative Commons 3.0 Attribution License. Xiaomi, MI and Android are trademarks
of their owners; HyOS990 is not affiliated with them.
