# Samsung stock reference data

Small reference files from the factory Samsung SM-G986B firmware (G986BXXSNHYB2), kept here on
29/11/2026 when the build stopped downloading and extracting the Samsung firmware:

- `values/`: the resources of the vendor overlay `framework-res__auto_generated_rro_vendor.apk`,
  decoded with apktool (brightness curve and backlight arrays, panel dimensions, cutout). Read by
  `devices/y2s/port/product/Stock display calibration` and `devices/y2s/port/product/Samsung brightness compatibility`.
- `permissions/android.hardware.fingerprint.xml`: the stock fingerprint feature declaration,
  installed by `platforms/exynos990/port/system/Samsung fingerprint feature`.

Related: `configs/avb/` (factory vbmeta and the boot/dtbo/odm AVB templates).
