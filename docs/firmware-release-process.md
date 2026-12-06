# TankView 2.0 — Reproducible Firmware Release Process

## 1. End-to-End Release Workflow (`scripts/package_firmware_release.mjs`)

```bash
# 1. Build dashboard & verify <= 144 KiB webui budget (zero CDNs, zero mocks)
node scripts/build_dashboard.mjs
mklittlefs -c data -s 196608 -p 256 -b 4096 .pio/build/esp32dev/webui.bin

# 2. Build deterministic production firmware (external prod pubkey outside Git)
TANKVIEW_BUILD_ID=202612051200 pio run -e esp32dev_prod

# 3. Validate Flash/RAM/LittleFS resource budgets
node scripts/resource_budget.mjs

# 4. Sign & package cleanly separated Factory + OTA release artifacts
node scripts/package_firmware_release.mjs \
  --package --env esp32dev_prod --channel prod \
  --build-id 202612051200 --key /secure/path/prod_ota_key.priv.pem

# 5. Independently verify signed release package offline
node scripts/package_firmware_release.mjs \
  --verify releases/tankview-2.0.0-p17-prod-202612051200 \
  --pubkey /secure/path/prod_ota_key.pub.pem
```

## 2. Package Separation & Hygiene Guarantees
- **`factory/` (Initial / USB Recovery)**: `bootloader.bin`, `partitions.bin`, `firmware.bin`, `webui.bin`, `SHA256SUMS.txt`, `INSTALL_AND_RECOVERY.md` (explicit `esptool.py` offsets).
- **`ota/` (Signed Field Update)**: `firmware.bin`, signed `release-manifest.json` (ECDSA P-256 + SHA-256 + `minSecurityVersion` + `webuiAssetManifestSha256`), `build-metadata.json`, `SHA256SUMS.txt`, `RELEASE_NOTES.md`.
- **Zero Secret Leakage**: `--verify` fails immediately if any `BEGIN ... PRIVATE KEY` string appears inside any output file; `.keys/`, `releases/`, `*.priv.pem`, and `include/ota_keys_prod.h` are gitignored.
