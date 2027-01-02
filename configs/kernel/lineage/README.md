# mkdtimg tables for the LineageOS kernel

- `exynos990.cfg`, `y2s.cfg`, `z3s.cfg` (added on 01/01/2027) and `x1s.cfg` (02/01/2027): LineageOS `android_device_samsung_universal9830-common`
  (`lineage-24.0`, `f8db0251…`), `configs/kernel/`, Apache-2.0 (The LineageOS Project).
- `x1slte.cfg` (02/01/2027): same LineageOS source and revision as `x1s.cfg`.
- `y2slte.cfg`: the LineageOS device tree has no LTE table; copied from the ExtremeKRNL tree
  (`build/dtconfigs/y2slte.cfg`, ExtremeXT), whose overlay names match the DTBOs the LineageOS
  kernel builds for y2slte (`exynos990-y2slte_eur_open_00/21.dtbo`).
