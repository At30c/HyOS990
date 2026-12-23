#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: Surface::disconnect no longer clears the cached generation number (30/11/2026).
#
# Pinterest froze for ~2.5 s every time a video left the screen (and when the post-download menu
# went away). The main thread waited in TextureView.onSurfaceTextureDestroyed for ExoPlayer, whose
# playback thread was recreating the decoder: switching the output surface of the Exynos OMX
# decoder (OMX.Exynos.hevc.dec, through ACodec) failed with
#   BufferQueueProducer: attachBuffer: generation number mismatch [buffer 0] [queue N]
#   ACodec: failed to attach buffer ... to the new surface: Invalid argument (22)
# MediaCodec::connectToSurface sets a new generation (Surface::setGenerationNumber, stored in the
# Surface at offset 1008 and in the BufferQueue), then disconnects and reconnects the surface to
# install its listener. In the HyperOS libgui, Surface::disconnect resets the Surface copy of the
# generation to 0 while the BufferQueue keeps N, so every Surface::attachBuffer in
# ACodec::handleSetSurface stamps buffers with 0. Codec2 decoders do not use that path, which is
# why only OMX (the only hardware video decoders of the LineageOS vendor) is affected.
#
# The single store "str wzr, [x19, #1008]" in Surface::disconnect (system/lib64/libgui.so,
# 0x13d1b8) becomes a nop: the Surface keeps the same generation as its BufferQueue. Validated
# live on 30/11/2026 with a bind mount: no attach failure and no freeze in Pinterest.
# Only the exact HyperOS OS4.0.5.0.XPACNXM library is patched (SHA-256 checked; OS4.0.7.0.XPACNXM
# ships the same libgui.so byte for byte, checked on 23/12/2026); another version stops the build
# so the offset can be checked again. The 32-bit libgui is left alone
# (64-bit-only zygote).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
lib="$HYOS_PARTITION_DIR/system/lib64/libgui.so"
[[ -f $lib ]] || fail "libgui.so missing: $lib"
expected=f2aabdd6abeac740aba0dfde78d060a47463c22d36fcc3950dfec489574a0dfa
off=$((0x13d1b8))
read -r sum _ < <(sha256sum -- "$lib")
[[ $sum == "$expected" ]] || fail "unexpected libgui.so ($sum): check Surface::disconnect again."
[[ $(od -An -tx1 -j "$off" -N4 -- "$lib" | tr -d ' \n') == 7ff203b9 ]] || fail 'expected "str wzr, [x19, #1008]" not found.'
# Surface::setGenerationNumber stores the generation at the same offset ("str w20, [x19, #1008]").
[[ $(od -An -tx1 -j $((0x15a514)) -N4 -- "$lib" | tr -d ' \n') == 74f203b9 ]] || fail 'mGenerationNumber offset check failed.'
printf '\x1f\x20\x03\xd5' | dd of="$lib" bs=1 seek="$off" conv=notrunc status=none
[[ $(od -An -tx1 -j "$off" -N4 -- "$lib" | tr -d ' \n') == 1f2003d5 ]] || fail 'patch not written.'
printf -- '- libgui: Surface::disconnect keeps the generation number.\n' >&2
