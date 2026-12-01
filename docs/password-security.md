# TankView 2.0 Password Security & Credential Storage

## 1. Password Hashing (`DEC-SEC-02`)
`PasswordHasher` (`lib/Authentication/PasswordHasher.h`):
- **Algorithm**: `PBKDF2-HMAC-SHA256` (`mbedtls_pkcs5_pbkdf2_hmac` with `MBEDTLS_MD_SHA256` backed by ESP32 hardware SHA acceleration `CONFIG_MBEDTLS_HARDWARE_SHA = 1` on target; RFC 2898 / FIPS 180-4 matched implementation on host native).
- **Known-Answer Verification**: Verified byte-for-byte against RFC 6070 PBKDF2-HMAC-SHA256 test vectors (`c = 1`, `c = 2`, `c = 4096`) in `test_auth_hashing_and_credentials`.
- **Salt**: Unique `128-bit` (`16 B`) hardware CSPRNG salt (`esp_fill_random()`) per password.
- **Derived Key**: `256-bit` (`32 B`) derived key.
- **Iterations**: Production default **`50,000` iterations** (`AUTH_PBKDF2_PROD_ITERATIONS = 50000`, schema-versioned per record so future hardware-benchmarked tuning triggers transparent `needsRehash()` upgrades). Production mode enforces a strict floor of `>= 10,000` iterations (`AUTH_PBKDF2_MIN_PROD_ITERATIONS`).
- **Timing Safety & Zeroization**: Constant-time byte comparison (`CryptoRng::constantTimeEquals`), dummy PBKDF2 execution on missing username to equalize login timing, and `mbedtls_platform_zeroize()` (`CryptoRng::secureZero()`) on plaintext passwords and intermediate buffers immediately after hashing.

## 2. NIST SP 800-63B Aligned Password Policy
`PasswordPolicy` (`lib/Authentication/PasswordPolicy.h`):
- **Length**: Minimum **`15` characters**, maximum **`64` characters** (supports long passphrases, NEVER silently truncates!).
- **Composition**: Printable ASCII/UTF-8 permitted without arbitrary special-character gymnastics; ASCII control chars rejected.
- **Blocklist & Context Checks**: Rejects all-identical characters, known default/common passwords (`password1234567`, `tankview1234567`, `tankviewdefault`, etc.), passwords containing the username (`>= 3` chars, case-insensitive), and passwords containing the device ID (`>= 5` chars, case-insensitive).

## 3. Dual-Slot A/B Credential Persistence & Honest At-Rest Disclosure
`CredentialStore` (`lib/Authentication/CredentialStore.h`):
- Persists portable little-endian binary records + IEEE 802.3 CRC32 alternating between `tv_auth/auth_a` and `tv_auth/auth_b`, plus `tv_auth/auth_init`.
- **Power-loss resilience**: If a brownout corrupts the newly written slot, the previous intact slot loads cleanly on reboot (`recoveredFromBackupSlot = true`).
- **Honest Hardware Limitation**: Plaintext passwords are **never** stored anywhere in NVS, LittleFS, logs, or firmware. However, standard ESP32 NVS partitions are **not encrypted at rest** until ESP-IDF NVS Encryption + Flash Encryption eFuses are explicitly approved and provisioned during Phase 17/20 manufacturing (`CredentialStore::isNvsEncryptionActive() == false`).
- **Pending Silicon Benchmark**: Exact wall-clock latency of `50,000` PBKDF2-HMAC-SHA256 iterations on physical ESP32-WROOM-32 silicon with hardware SHA acceleration is **not yet measured** and will be benchmarked on bench hardware in Phase 18.
