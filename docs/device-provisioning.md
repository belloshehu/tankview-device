# TankView 2.0 — Secure Device Provisioning Specification (Phase 8)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 8 Implemented (Host Mock Verified — Physical Phone/Captive-Portal Interop Pending Phase 18)  
**Primary Implementation**: `lib/Provisioning/ProvisioningSession.*`, `ProvisioningManager.*`, `CaptivePortal.*`

---

## 1. Provisioning Policy & First-Boot Behavior

TankView balances straightforward out-of-box setup with strict security against unauthorized AP exposure:
1. **First Boot With No Stored STA Credentials**:
   - Core 1 sensing, safety supervision, and GLCD startup proceed immediately without waiting on Wi-Fi.
   - Core 0 `NetworkTask` automatically starts a **time-limited** (`600 s` max duration / `300 s` inactivity timeout) WPA2-PSK provisioning AP (`TankView-XXXXXX`, `192.168.4.1`, max `2` clients).
   - If the user does not provision within the timeout window, TankView cleanly stops the SoftAP and captive portal and continues operating **100% offline**. Provisioning can be re-triggered anytime via GLCD `Main Menu -> Connectivity -> Start Provisioning`.
2. **Existing Valid Credentials Encountering Router Outage**:
   - TankView uses bounded exponential backoff (`5 s -> 300 s`, halting on `AUTH_FAILED`) and **never** automatically opens an unrestricted AP. Re-provisioning requires explicit physical user action via GLCD/buttons.
3. **Per-Device Unique WPA2-PSK Provisioning Secret**:
   - Generated once using hardware CSPRNG (`esp_fill_random()`) as a **10-character unambiguous alphanumeric password** (excluding `0/O`, `1/I/L`) stored in NVS `tv_net/ap_sec`.
   - Displayed **exclusively** on the GLCD `Provisioning Active` screen while provisioning is explicitly active. Never hardcoded, never shared across units, never logged to Serial, never exposed in `NetworkTelemetrySnapshot`, and never rendered inside portal HTML or status JSON.

---

## 2. First-Time Provisioning Workflow (12 Steps)

```mermaid
flowchart TD
    S1["1. Trigger Provisioning\n(First-Boot Unprovisioned OR GLCD Connectivity Menu)"] --> S2["2. Fetch/Generate Per-Device 10-Char CSPRNG WPA2 AP Secret"]
    S2 --> S3["3. Start AP_STATION SoftAP (TankView-XXXXXX, 192.168.4.1)\n+ Start CaptivePortal (esp_http_server + UDP:53 DNS)\n+ Generate 16-Hex CSPRNG Session Token"]
    S3 --> S4["4. Display SSID, Unique WPA2 Pass, 192.168.4.1 & Timer\nONLY on GLCD Provisioning Active Screen"]
    S4 --> S5["5. Run Async Non-Blocking Wi-Fi Scan (<= 16 Networks)"]
    S5 --> S6["6. User Connects Phone & Opens Portal (Captive Popup or 192.168.4.1)"]
    S6 --> S7["7. User Submits SSID + Password + Session Token\n(Rate-Limited <= 10/min + Strict Validation)"]
    S7 --> S8["8. Asynchronous STA Candidate Verification\n(WiFiManager::beginCandidateStaTest in AP_STATION)"]
    S8 --> S9{"9. STA Connected &\nValid Local IP?"}
    S9 -- Yes --> S10["10. Verify-Before-Commit:\nAtomic Dual-Slot A/B NVS Save"]
    S10 --> S11["11. Return STA IP Confirmation JSON\n+ 15 s Browser Grace Window"]
    S11 --> S12["12. Stop SoftAP & Portal Cleanly\nTransition to Pure STATION + Start mDNS & Async NTP"]
    S9 -- No --> FAIL["Report Clear Reason (auth_failed / timeout / dhcp_failed)\nPRESERVE Previous Working Credentials Untouched\nStay in PROV_FAILED Until Retry or Timeout"]
```

---

## 3. Verify-Before-Commit & Credential Preservation Guarantee

When re-provisioning a unit that already holds working credentials (`KnownGoodNet`), `ProvisioningManager` stores candidate credentials strictly in temporary RAM (`pendingSsid_`, `pendingPassword_`) during `PROV_VERIFYING_STA`:
- If candidate STA verification **fails** (`AUTH_FAILED`, `CONNECT_TIMEOUT`, `DHCP_FAILED`), `pendingPassword_` is immediately zeroed in RAM, NVS is **never** written, and `KnownGoodNet` remains intact.
- If the user cancels provisioning or the session times out, `WiFiManager::exitProvisioningAp(false)` restores normal `STATION` reconnection to `KnownGoodNet`.
- Only after `WiFiManager::didCandidateTestSucceed()` confirms `EVT_STA_GOT_IP` does `commitCandidateCredentials()` persist the new configuration atomically to the alternate NVS slot and zero `pendingPassword_`.

---

## 4. Session Security Controls (`ProvisioningSession`)

| Control | Enforcement |
|---|---|
| **Absolute Timeout** | `600 s` (`10 min`) default; auto-stops SoftAP & captive portal |
| **Inactivity Timeout** | `300 s` (`5 min`) default; refreshes on valid authorized requests |
| **Session Token** | 64-bit (`16` lowercase hex chars) generated per session via `esp_fill_random()`; constant-time comparison prevents timing leaks |
| **Rate Limiting** | Sliding `60 s` window rejecting requests above `10 / min` (`REQ_RATE_LIMITED`) |
| **Input Validation** | Rejects empty/oversized SSID (`> 32 B`), control characters, short (`< 8 B`) or oversized (`> 63 B`) WPA2 passphrases, and malformed form bodies |
