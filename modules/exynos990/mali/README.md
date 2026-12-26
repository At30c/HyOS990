# Mali driver tools

Tools for the Mali driver update work ([docs/mali-driver-update.md](../../../docs/mali-driver-update.md)).
Nothing here goes into the port.

`tests/vkprobe.c` prints what the Mali driver offers (Vulkan version, driver info, 1.2/1.3 features,
device extensions; EGL/GLES strings) and runs three small GPU jobs: a buffer fill, a clear of an
AHardwareBuffer allocated through gralloc and read back on the CPU, and a GLES clear read back with
`glReadPixels`. With `--bind SRC:DST` it first enters a private mount namespace (`/` made rprivate) and
bind-mounts SRC over DST, so only the probe process sees a replacement driver; the rest of the system
keeps the installed one.

```bash
ndk=out/tools/audio/ndk-r25c/toolchains/llvm/prebuilt/linux-x86_64/bin
$ndk/aarch64-linux-android30-clang -O2 -Wall -o vkprobe modules/exynos990/mali/tests/vkprobe.c \
    -lvulkan -lEGL -lGLESv3 -lnativewindow
# on the phone, as root:
./vkprobe vk; ./vkprobe gl
./vkprobe --bind /data/local/tmp/x/libGLES_mali.so:/vendor/lib64/egl/libGLES_mali.so \
          --bind /data/local/tmp/x/vulkan.mali.so:/vendor/lib64/hw/vulkan.mali.so vk
```

Label replacement libraries `u:object_r:same_process_hal_file:s0` first (`chcon`).
