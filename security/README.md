# Signing keys

| File | Origin |
|---|---|
| `aosp_platform.x509.pem`, `aosp_platform.pk8` | AOSP `platform` test key |
| `aosp_testkey.x509.pem`, `aosp_testkey.pk8` | AOSP `testkey` test key |

Downloaded on 14/11/2026 from `platform/build`, commit `045a3d6a3e35`, directory
`target/product/security/` (Apache-2.0). They are identical to the ones in `security/` of the
user's UN1CA fork (`At30c/ShitStockModOrSomething`).

These are **public test keys**: anyone can sign with them. They are enough for now (user
decision: "generic AOSP key"); for distribution, replace them with a private key using the same
file names and rebuild the port.

Usage (14/11/2026): `scripts/sign_apk.sh` signs with `aosp_platform` (change it with
`HYOS_SIGN_KEY=<name>`), and the `port/system/Platform signature` module embeds the
certificate in `services.jar`. See `docs/signing.md`.

## AVB key

| File | Origin |
|---|---|
| `avb/testkey_rsa4096.pem` | AOSP AVB `testkey_rsa4096` test key |

Downloaded on 14/11/2026 from `platform/external/avb`, tag `android-15.0.0_r1`, file
`test/data/testkey_rsa4096.pem` (Apache-2.0); identical to `security/avb/` of the UN1CA fork
(SHA-256 `6a224754…24121`), which uses it for the AVB footers (`scripts/build_fs_image.sh`).
The AVB key format requires exponent 65537; the APK platform key (`aosp_platform`) uses
exponent 3 and does not work for AVB. It is also a **public test key**.
Used by `scripts/avb.sh` (change it with `HYOS_AVB_KEY=<file>`); the PKCS#8 copy and the
AVB public key are kept in `out/tools/avb/keys/`.

## Private release keys (since 29/11/2026)

`scripts/release_keys.sh generate` creates the private keys outside the project, in
`HYOS_KEYS_DIR` (default `~/.hyos990-keys`, mode 700, files 600, no password by user decision):
`platform.pk8`/`.x509.pem` (APK/JAR/APEX and the services.jar certificate), `releasekey.pk8`/`.x509.pem`
(OTA payload and `otacerts.zip`) and `avb.pem` (AVB), all RSA 4096 with exponent 65537.
`scripts/sign_apk.sh`, `scripts/ota_payload.sh`, `scripts/avb.sh` and the
`port/system/OTA payload certificate` module use them when present and fall back to the test
keys above otherwise (`HYOS_SIGN_KEY`, `HYOS_OTA_KEY`, `HYOS_OTA_CERT`, `HYOS_AVB_KEY` still
override). `scripts/release_keys.sh status` lists them. Never commit them; keep an encrypted
backup: without them installed devices no longer accept OTA updates. A key change needs the port
redone from base and a Format Data on devices installed with the old keys (user decision,
29/11/2026, before any public release).
