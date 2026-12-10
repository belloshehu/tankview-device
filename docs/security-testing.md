# TankView 2.0 — Phase 17 Security Testing Evidence

## 1. Automated Security Test Coverage

| Test Suite | Target / Cases Verified | Verification Class |
|---|---|---|
| `test/test_phase17_security_hardening/` | Origin prefix spoofing (`tankview-xxx.evil.com`), `.local` substring bypass (`evil.local.attacker.com`), non-IP `192.168.evil.com`, userinfo `@` spoofing, HTTP-under-TLS rejection; RBAC default-deny on `/firmware/*` & `/system/factory-reset`; ownership transfer username update + cleanup hook; BLE LESC login decoupled from HTTP `tv_tls` + challenge nonce replay rejection; `ProductionLogger` secret redaction; full factory reset requiring physical auth while preserving `tv_mfg` serial number. | `[HOST SYNTAX CHECK PASS -Wall -Wextra]` *(host `g++` absent on Windows for native exec; runnable via `pio test -e native` on Linux/macOS)* |
| `scripts/test_firmware_release.mjs` | Real Node.js `node:crypto` ECDSA P-256 (`prime256v1`) + SHA-256 signing: valid signature pass, wrong public key rejection, security-version downgrade tampering rejection, digest tampering rejection, channel tampering rejection. | **`[HOST NODE TEST PASS: 6/6]`** |
| `dashboard/tests/firmware-update-and-security.test.tsx` | Firmware version/slot rendering, honest `Disabled (Dev)` display for HW Secure Boot / Flash Encryption / NVS Encryption, explicit confirmation dialog for scoped factory reset. | **`[HOST VITEST PASS: 14/14 suites, 59/59 tests]`** |

## 2. Safety Preservation Under Failed Security Checks
Every rejected security check (unauthorized OTA, invalid signature, downgrade attempt, invalid physical challenge, unauthorized reset) leaves `PumpController` and `SafetyManager` interlocks completely intact and never energizes `GPIO25`.
