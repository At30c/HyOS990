# Galaxy S20 LTE (x1slte, SM-G980F): device guide and record

Read this file and `devices/x1s/AGENTS.md` before working on `x1slte`, and add an entry here for every delivery. The rules of
`devices/x1s/AGENTS.md` apply: device work stays in `devices/x1slte/`, the base belongs to the repository owner.

## How it relates to x1s

The phone is the Galaxy S20 5G with another modem, and LineageOS publishes one `x1s` build for both. `SHARED_DEVICES=x1s`: the
ROM built here (`./build.sh x1slte`, `HyOS990_S20_<date>.zip`) also serves the x1s, as y2slte does for y2s.

- Both inherit `y2s`, since only one `INHERITS` level is supported. The vendor, AVB, fingerprint and face keys are copies of the
  x1s ones: a change to them in `devices/x1s/device.conf` must be repeated here, or `scripts/device.sh` refuses this build
  (`x1s` alone still builds). A `port/` layer in only one of the two is refused too.
- Own values: names, model, `x1slte.config` and the two LTE overlays of `configs/kernel/lineage/x1slte.cfg`.

## Not known yet

- Nothing was tested on a phone with this builder; see also "Not known yet" in `devices/x1s/AGENTS.md`.
- Second physical SIM: a tester of the separate HyOS990-Unofficial port (bbeguinstl, December 2026) reported that the ROM boots
  on the SM-G980F and the second SIM does not work. No radio log yet.
- OrangeFox: no `x1slte` variant.

## Record

- 02/01/2027 — **Device added** (bbeguinstl), on top of the x1s of the same day.
  - Kernel built with `scripts/lineage_kernel.sh` in a container (LineageOS `1a781d0`, platform series `1db37acc…`): one Image
    of 43,575,312 bytes, `dtbo.img` with the 2 LTE overlays and `dtbo-x1s.img` with the 5 of the x1s. The five are byte-identical
    to those of the LineageOS nightly of 18/12/2026, whose `dtbo.img` has no LTE overlay to compare. The configurations of
    both models differ only in `CONFIG_MODEL_X1SLTE`/`CONFIG_MODEL_X1S`.
  - Checks: `port.sh plan` lists the same modules for both; `tests/test_shared_devices.sh` covers the pair;
    `tests/test_package.sh` with the names changed to the S20 pair (not committed) passes: one ZIP, the DTBO chosen by model,
    other models refused before any write.
  - Pending: the ROM build, OrangeFox, a tester.
