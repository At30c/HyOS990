#!/usr/bin/env bash
# HyOS990: prepares the NPU model converter environment (outside the builder; owner's Python
# exception of 09/12/2026). By At30c, GPL-3.0-or-later.
#   bash modules/exynos990/npu/convert/setup.sh           # install from requirements.lock
#   bash modules/exynos990/npu/convert/setup.sh --relock  # resolve requirements.in again
# Everything goes to $HYOS_TOOLS_DIR/npu-convert (uv, its Python, the cache and the venv).
set -Eeuo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
root=$(cd -- "$here/../../../.." && pwd)
source "$root/scripts/dependencies.sh"
relock=0
[[ ${1:-} == --relock ]] && relock=1
base="$HYOS_TOOLS_DIR/npu-convert"
mkdir -p "$base/bin"
export UV_CACHE_DIR="$base/cache" UV_PYTHON_INSTALL_DIR="$base/python" UV_NO_CONFIG=1
uv="$base/bin/uv"
if [[ ! -x $uv || $("$uv" --version 2>/dev/null) != "uv $HYOS_NPU_UV_VERSION"* ]]; then
    tmp=$(mktemp -d "$base/.uv.XXXXXX")
    trap 'rm -rf -- "$tmp"' EXIT
    curl -fsSL -o "$tmp/uv.tar.gz" "$HYOS_NPU_UV_URL"
    echo "$HYOS_NPU_UV_SHA256  $tmp/uv.tar.gz" | sha256sum -c --quiet -
    tar -xzf "$tmp/uv.tar.gz" -C "$tmp"
    install -m 0755 "$tmp"/uv-*/uv "$uv"
fi
"$uv" python install "$HYOS_NPU_PYTHON"
[[ -x $base/venv/bin/python ]] || "$uv" venv --python "$HYOS_NPU_PYTHON" "$base/venv"
if (( relock )) || [[ ! -f $here/requirements.lock ]]; then
    "$uv" pip compile --python "$base/venv/bin/python" --generate-hashes \
        -o "$here/requirements.lock" "$here/requirements.in"
fi
"$uv" pip sync --python "$base/venv/bin/python" --require-hashes "$here/requirements.lock"
echo "Environment ready: $base/venv"
