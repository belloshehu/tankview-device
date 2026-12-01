#ifndef TANKVIEW_BLE_UUID_REGISTRY_H
#define TANKVIEW_BLE_UUID_REGISTRY_H

// ============================================================================
// TankView 2.0 — Centralized Fixed 128-Bit BLE GATT UUID Registry (Phase 15)
//
// Base TankView 2.0 128-bit UUID Namespace (NEVER randomly regenerated):
//   7a6bXXXX-8e4c-4d91-9b3e-010203040500
//
// Consolidated 5-Service GATT Architecture to minimize NimBLE attribute table RAM:
//   1. Device Information Service (Standard SIG 0x180A + TankView Discovery char)
//   2. Telemetry & Events Service (7a6b0100-...)
//   3. Control & Configuration Service (7a6b0200-...)
//   4. Historical Data Transfer Service (7a6b0300-...)
//   5. Security & Session Service (7a6b0400-...)
// ============================================================================

namespace tankview {
namespace ble {
namespace uuids {

// 1. Standard Device Information Service (SIG 0x180A)
static constexpr const char* SVC_DEVICE_INFO        = "180A";
static constexpr const char* CHR_MANUFACTURER_NAME  = "2A29";
static constexpr const char* CHR_MODEL_NUMBER       = "2A24";
static constexpr const char* CHR_SERIAL_NUMBER      = "2A25";
static constexpr const char* CHR_HARDWARE_REV       = "2A27";
static constexpr const char* CHR_FIRMWARE_REV       = "2A26";
// TankView Public Discovery Info (protocol versions, capabilities, supported profiles)
static constexpr const char* CHR_TANKVIEW_DISCOVERY = "7a6b0001-8e4c-4d91-9b3e-010203040500";

// 2. Telemetry & Events Service (Advertised Primary TankView Service UUID)
static constexpr const char* SVC_TELEMETRY          = "7a6b0100-8e4c-4d91-9b3e-010203040500";
static constexpr const char* CHR_TELEMETRY_NOTIFY   = "7a6b0101-8e4c-4d91-9b3e-010203040500"; // Notify: live/pump/pred/net/diag
static constexpr const char* CHR_EVENT_INDICATE     = "7a6b0102-8e4c-4d91-9b3e-010203040500"; // Indicate: safety/fault/config rev
static constexpr const char* CHR_SUB_CONTROL        = "7a6b0103-8e4c-4d91-9b3e-010203040500"; // Write+Read: subscription mask & sync

// 3. Control & Configuration Service (Pump, Sensors, Calibration, Tank/Pump Config, Wi-Fi Prov)
static constexpr const char* SVC_CONTROL            = "7a6b0200-8e4c-4d91-9b3e-010203040500";
static constexpr const char* CHR_CONTROL_RX         = "7a6b0201-8e4c-4d91-9b3e-010203040500"; // Write-with-Rsp (Encrypted + Auth)
static constexpr const char* CHR_CONTROL_RESULT_IND = "7a6b0202-8e4c-4d91-9b3e-010203040500"; // Indicate: async command & config results

// 4. Historical Data Transfer Service (Single Active Bounded Cursor Stream)
static constexpr const char* SVC_HISTORY            = "7a6b0300-8e4c-4d91-9b3e-010203040500";
static constexpr const char* CHR_HISTORY_CTRL       = "7a6b0301-8e4c-4d91-9b3e-010203040500"; // Write-with-Rsp: start/cancel transfer
static constexpr const char* CHR_HISTORY_DATA       = "7a6b0302-8e4c-4d91-9b3e-010203040500"; // Notify: bounded paginated chunks

// 5. Security & Session Service (App-Level RBAC Session + Bond Management)
static constexpr const char* SVC_SECURITY           = "7a6b0400-8e4c-4d91-9b3e-010203040500";
static constexpr const char* CHR_SECURITY_RX        = "7a6b0401-8e4c-4d91-9b3e-010203040500"; // Write-with-Rsp (Encrypted link required)
static constexpr const char* CHR_SECURITY_RSP_IND   = "7a6b0402-8e4c-4d91-9b3e-010203040500"; // Indicate: challenge/session/bond replies

}  // namespace uuids
}  // namespace ble
}  // namespace tankview

#endif  // TANKVIEW_BLE_UUID_REGISTRY_H
