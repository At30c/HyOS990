# ODM data of the Nezha and the y2s

The ODM partition still comes from Samsung. Its `etc/build.prop` starts
from the file of the HyperOS ODM `OS4.0.5.0.XPACNXM`, filtered by the module
`odm/HyperOS ODM properties` before the ABI and identification modules.

| Field or feature | Nezha | y2s |
|---|---|---|
| `ro.product.odm.marketname` | Xiaomi 17 Ultra | Preserved from the HyperOS ODM |
| Platform and SoC | Qualcomm SM8850 | `universal990` and `Exynos 990`, published by the Samsung vendor |
| Power profile | 6800 mAh | 4370 mAh reference capacity and 4500 mAh typical in the Samsung profile |
| CPU clusters | Donor profile | 4+2+2 topology in the Samsung profile |
| Default overlay peak | 240 Hz | The stock framework indicates 120 Hz. The port uses the current 60 Hz profile and the collection at 1440 × 3200 confirmed an active 60 Hz mode. |
| Cutout geometry | Nezha panel | Samsung profile center cutout, applied in Product by the existing calibration |

The query on the device resolves `android:xml/power_profile` to
`/vendor/overlay/framework-res__auto_generated_rro_vendor.apk`.
That APK's hash in the port matches the one from the Samsung extraction. Therefore,
the correct power profile already comes in through Vendor.

The donor ODM's `etc/build.prop` has 515 lines, 445 assignments and
imports that depend on SKU, region and hardware revision. The
Qualcomm, AON, LTPO, satellite, sensor calibration, charging and
thermal protection blocks belong to the donor. Xiaomi's attestation/certification
keys are also left out. The port already finds
`ro.telephony.default_network=33,33` in the System build.prop. Removing
that value would require validating the port's telephony.

The filter removes the donor's imports, Qualcomm references in keys and
values and groups tied to Xiaomi peripherals, including the display,
touch, FOD, audio, camera, NFC, thermal protection and TEE settings. Physical
platform data and first API level stay in the partitions that already
declare them. The Samsung base provides the other ODM files.

The identification modules keep using the selected HyperOS fields and fingerprints.
The `Remove Qualcomm properties` modules
remove nine assignments from System and Product on both targets. This
covers AAC, multimedia parser, VA, CNE, netmgrd, Qualcomm Bluetooth options
and the platform task monitor. The revision acts on the build
files. Persistent properties written by earlier installations may
remain in `/data`.

The former per-partition Nezha identification module, which forced the
five values into the other namespaces, was removed at the user's request.
The ODM keeps the five fields from its own HyperOS file, including
`ro.product.odm.device=nezha`. On the device with the previous file,
`mivendor` won through the order that prioritizes the ODM and FeatureParser was left
without a matching XML.
