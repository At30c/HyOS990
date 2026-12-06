#!/bin/bash
# HyOS990 WSL OOBE (wsl-distribution.conf; run by WSL as root on the first start of a distribution
# installed with wsl --install --from-file). Nothing to ask: the hyos user is in the image.
set -eu
if ! getent passwd hyos > /dev/null; then
    echo 'HyOS990: the hyos user is missing from the image.' >&2
    exit 1
fi
exit 0
