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
- `vbmeta-SM-G988B.img` (Galaxy S20 Ultra, devices/z3s, 01/01/2027): the `vbmeta.img` the official LineageOS 24.0
  z3s nightly of 20/12/2026 publishes next to its ZIP (SHA-256 `bb5395b3…`), not a factory one: the owner chose not
  to download the SM-G988B firmware. It is signed with the LineageOS key, carries only property descriptors and
  already has flags 3 (what LineageOS flashes on the S20 family); `scripts/package.sh` patches byte 123 to 3 as for
  the factory vbmeta. The boot and dtbo templates are shared: the S20 family has the same boot and dtbo partitions
  (LineageOS universal9830-common).
- `vbmeta-SM-G981B.img` (Galaxy S20 5G, devices/x1s, 02/01/2027): the `vbmeta.img` the official LineageOS 24.0 x1s
  nightly of 18/12/2026 publishes next to its ZIP (SHA-256 `c9873fdb…`), as for the z3s: LineageOS key, property
  descriptors only, flags 3 already.
