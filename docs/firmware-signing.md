# TankView 2.0 — Firmware Signing & Verification Workflow

## 1. Cryptographic Mechanism (Built-In `mbedtls` + Node `node:crypto`)
- **Algorithm**: **ECDSA over NIST P-256 (`secp256r1` / `prime256v1`) + SHA-256** (DER-encoded signature, Base64-encoded in `release-manifest.json`).
- **Zero Custom Cryptography**: Uses ESP-IDF `v4.4.7` built-in `mbedtls_sha256_*`, `mbedtls_pk_parse_public_key`, and `mbedtls_pk_verify` on device (`CONFIG_MBEDTLS_ECDSA_C=1`, `CONFIG_MBEDTLS_ECP_DP_SECP256R1_ENABLED=1`), paired with Node.js built-in `node:crypto` on host.

## 2. Canonical Binding (Manifest + Binary)
Every release signature covers the canonical pipe-delimited string built identically by `scripts/package_firmware_release.mjs` and `FirmwareSignatureVerifier::buildCanonicalSigningString`:

```text
TV2-MANIFEST-V1|<productId>|<hardwareCompat>|<firmwareVersion>|<buildId>|<imageSizeBytes>|<imageSha256>|<minBootloaderVersion>|<configSchemaVersion>|<storageSchemaVersion>|<releaseChannel>|<minSecurityVersion>
```

Because `imageSha256`, `imageSizeBytes`, `hardwareCompat`, `releaseChannel`, and `minSecurityVersion` are signed together, any single-bit modification to the firmware binary OR manifest metadata invalidates verification.

## 3. Key Separation & Fail-Closed Production Enforcement
- **Development/Staging Key**: Public verification key committed in `include/ota_keys_dev.h` (`kDevOtaVerifyKeyId = "tv2-dev-ecdsa-p256-v1"`). Private signing key lives strictly in gitignored `.keys/dev_ota_signing_key.priv.pem`.
- **Production Key (`esp32dev_prod`)**: Compiles with `-DTANKVIEW_PROD_BUILD=1`, which **excludes `ota_keys_dev.h` completely**. Production signing requires injecting an external gitignored `include/ota_keys_prod.h` (`TANKVIEW_HAS_PROD_OTA_KEY`). If omitted, `FirmwareSignatureVerifier::isSigningKeyConfigured()` fails closed (`ERR_SIGNING_KEY_UNCONFIGURED`) and rejects every OTA attempt.
- **Boundary**: Application-level signing authenticates OTA packages inside running firmware; it is explicitly distinct from ROM-enforced hardware Secure Boot V2 (`secureBootEnabled: false`).
