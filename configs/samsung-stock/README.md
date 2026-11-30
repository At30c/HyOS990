# Samsung stock reference data

Small reference files from the factory Samsung SM-G986B firmware (G986BXXSNHYB2), kept here on
29/11/2026 when the build stopped downloading and extracting the Samsung firmware:

- `values/`: the resources of the vendor overlay `framework-res__auto_generated_rro_vendor.apk`,
  decoded with apktool (brightness curve and backlight arrays, panel dimensions, cutout). Read by
  `port/product/Stock display calibration` and `port/product/Samsung brightness compatibility`.
- `permissions/android.hardware.fingerprint.xml`: the stock fingerprint feature declaration,
  installed by `port/system/Samsung fingerprint feature`.

Related: `configs/avb/` (factory vbmeta and the boot/dtbo/odm AVB templates).
