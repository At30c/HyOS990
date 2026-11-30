# Fixed AVB inputs

Kept here on 29/11/2026, when the build stopped downloading and extracting the Samsung firmware
(SM-G986B G986BXXSNHYB2, shared by y2s and y2slte):

- `vbmeta-SM-G986B.img`: the factory vbmeta. `scripts/package.sh` patches only byte 123 to flags 3
  (`scripts/patch_vbmeta.sh`, verification disabled, original signature left as is); the result is
  identical to the vbmeta flashed on the y2slte on 15/11/2026.
- `boot.toml`, `dtbo.toml`: AVB footer templates of the factory boot and dtbo (partition size,
  algorithm, salt), produced with `avbroot avb unpack --output-info`; `scripts/avb.sh sign` gives
  byte-identical results with these templates and with the factory images (checked).
- `odm.toml`: AVB template of the factory odm, used for the LineageOS `vendor/odm` extracted as
  its own partition (`scripts/lineage_vendor.sh`; LineageOS has no odm.img).
