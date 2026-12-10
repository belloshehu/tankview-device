#ifndef TANKVIEW_BLE_TYPES_H
#define TANKVIEW_BLE_TYPES_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "UserTypes.h"
#include "app_config.h"

namespace tankview {
namespace ble {

enum class BleLifecycleState : uint8_t {
    BLE_DISABLED = 0,
    BLE_INITIALIZING,
    BLE_IDLE,
    BLE_ADVERTISING,
    BLE_CONNECTED,
    BLE_AUTHENTICATING,
    BLE_AUTHORIZED,
    BLE_DISCONNECTING,
    BLE_RESOURCE_RESTRICTED,
    BLE_FAULT
};

inline const char* bleLifecycleStateToStr(BleLifecycleState s) {
    switch (s) {
        case BleLifecycleState::BLE_DISABLED:            return "DISABLED";
        case BleLifecycleState::BLE_INITIALIZING:        return "INITIALIZING";
        case BleLifecycleState::BLE_IDLE:                return "IDLE";
        case BleLifecycleState::BLE_ADVERTISING:         return "ADVERTISING";
        case BleLifecycleState::BLE_CONNECTED:           return "CONNECTED";
        case BleLifecycleState::BLE_AUTHENTICATING:      return "AUTHENTICATING";
        case BleLifecycleState::BLE_AUTHORIZED:          return "AUTHORIZED";
        case BleLifecycleState::BLE_DISCONNECTING:       return "DISCONNECTING";
        case BleLifecycleState::BLE_RESOURCE_RESTRICTED: return "RESOURCE_RESTRICTED";
        case BleLifecycleState::BLE_FAULT:               return "FAULT";
        default:                                         return "UNKNOWN";
    }
}

// Subscription bitmask for Telemetry & Events Service (Section 13)
enum BleSubscriptionMask : uint16_t {
    BLE_SUB_NONE          = 0x0000U,
    BLE_SUB_LIVE_SENSOR   = 0x0001U,
    BLE_SUB_PUMP_STATUS   = 0x0002U,
    BLE_SUB_SAFETY_EVENTS = 0x0004U,
    BLE_SUB_FAULT_EVENTS  = 0x0008U,
    BLE_SUB_PREDICTIONS   = 0x0010U,
    BLE_SUB_CONFIG_CHANGE = 0x0020U,
    BLE_SUB_NETWORK       = 0x0040U,
    BLE_SUB_DIAGNOSTICS   = 0x0080U,
    BLE_SUB_OTA_EVENTS    = 0x0100U,
    BLE_SUB_ALL           = 0x01FFU
};

// Public device capability bitmask exposed in Device Info & Advertising (Section 8, 11)
enum BleCapabilityFlags : uint32_t {
    BLE_CAP_NONE              = 0x00000000UL,
    BLE_CAP_FLOAT_SWITCH      = 0x00000001UL,
    BLE_CAP_RESISTIVE_REED    = 0x00000002UL,
    BLE_CAP_PRESSURE_HX710    = 0x00000004UL,
    BLE_CAP_WIFI_PROVISIONING = 0x00000008UL,
    BLE_CAP_LOCAL_WEB         = 0x00000010UL,
    BLE_CAP_HISTORY_TRANSFER  = 0x00000020UL,
    BLE_CAP_PREDICTIVE_ADVISORY = 0x00000040UL,
    BLE_CAP_LE_SECURE_CONN    = 0x00000080UL,
    BLE_CAP_PHYSICAL_PAIRING  = 0x00000100UL,
    BLE_CAP_CALIBRATION       = 0x00000200UL,
    BLE_CAP_SIGNED_OTA        = 0x00000400UL,
    BLE_CAP_OTA_ROLLBACK      = 0x00000800UL
};

// Priority levels for BLE outbound flow control (Section 18 — smaller = higher priority)
enum class BleQueuePriority : uint8_t {
    PRIO_COMMAND_SAFETY = 0,  // 1. Command results & critical safety/fault indications
    PRIO_CONFIG         = 1,  // 2. Configuration / security / provisioning responses
    PRIO_TELEMETRY      = 2,  // 3. Live telemetry notifications
    PRIO_HISTORY        = 3,  // 4. Historical transfer chunks
    PRIO_DIAGNOSTICS    = 4   // 5. Nonessential diagnostics
};

// Protocol message types (explicit uint8_t IDs — never compiler-dependent enums)
enum class BleMsgType : uint8_t {
    MSG_UNKNOWN             = 0x00U,
    // Security & Session (0x01..0x0F)
    MSG_AUTH_CHALLENGE_REQ  = 0x01U,
    MSG_AUTH_CHALLENGE_RSP  = 0x02U,
    MSG_AUTH_LOGIN_REQ      = 0x03U,
    MSG_AUTH_LOGIN_RSP      = 0x04U,
    MSG_AUTH_LOGOUT_REQ     = 0x05U,
    MSG_AUTH_SESSION_STATUS = 0x06U,
    MSG_BOND_LIST_REQ       = 0x07U,
    MSG_BOND_LIST_RSP       = 0x08U,
    MSG_BOND_REVOKE_REQ     = 0x09U,
    MSG_BOND_REVOKE_RSP     = 0x0AU,
    // Device Info & Subscriptions (0x10..0x1F)
    MSG_DEVICE_INFO_RSP     = 0x10U,
    MSG_SUB_UPDATE_REQ      = 0x11U,
    MSG_SUB_UPDATE_RSP      = 0x12U,
    MSG_SNAPSHOT_SYNC_REQ   = 0x13U,
    // Telemetry & Events (0x20..0x2F)
    MSG_TELEMETRY_LIVE      = 0x20U,
    MSG_TELEMETRY_PUMP      = 0x21U,
    MSG_TELEMETRY_PREDICT   = 0x22U,
    MSG_TELEMETRY_SAFETY    = 0x23U,
    MSG_TELEMETRY_FAULT     = 0x24U,
    MSG_TELEMETRY_CONFIG_EV = 0x25U,
    MSG_TELEMETRY_NETWORK   = 0x26U,
    MSG_TELEMETRY_DIAG      = 0x27U,
    // Commands (0x30..0x3F)
    MSG_COMMAND_REQ         = 0x30U,
    MSG_COMMAND_RESULT      = 0x31U,
    // Configuration & Calibration (0x40..0x4F)
    MSG_CONFIG_GET_REQ      = 0x40U,
    MSG_CONFIG_SNAPSHOT_RSP = 0x41U,
    MSG_CONFIG_PATCH_REQ    = 0x42U,
    MSG_CONFIG_PATCH_RSP    = 0x43U,
    MSG_CALIB_START_REQ     = 0x44U,
    MSG_CALIB_SAMPLE_REQ    = 0x45U,
    MSG_CALIB_PREVIEW_REQ   = 0x46U,
    MSG_CALIB_COMMIT_REQ    = 0x47U,
    MSG_CALIB_CANCEL_REQ    = 0x48U,
    MSG_CALIB_STATUS_RSP    = 0x49U,
    // Historical Data Transfer (0x50..0x5F)
    MSG_HISTORY_START_REQ   = 0x50U,
    MSG_HISTORY_CHUNK_RSP   = 0x51U,
    MSG_HISTORY_CANCEL_REQ  = 0x52U,
    MSG_HISTORY_DONE_RSP    = 0x53U,
    // Wi-Fi Provisioning (0x60..0x6F)
    MSG_WIFI_STATUS_REQ     = 0x60U,
    MSG_WIFI_STATUS_RSP     = 0x61U,
    MSG_WIFI_SCAN_REQ       = 0x62U,
    MSG_WIFI_SCAN_RSP       = 0x63U,
    MSG_WIFI_PROV_SET_REQ   = 0x64U,
    MSG_WIFI_PROV_STATUS    = 0x65U,
    MSG_WIFI_PROV_CANCEL    = 0x66U,
    // Phase 16 Predictive Maintenance & Diagnostics over existing GATT services (0x70..0x76)
    MSG_DIAG_SUMMARY_REQ    = 0x70U,
    MSG_DIAG_SUMMARY_RSP    = 0x71U,
    MSG_DIAG_ACK_REQ        = 0x72U,
    MSG_DIAG_ACK_RSP        = 0x73U,
    MSG_MAINT_RECORD_REQ    = 0x74U,
    MSG_MAINT_RECORD_RSP    = 0x75U,
    // Phase 17 Firmware Management & Recovery Status over existing GATT services (0x76..0x78)
    MSG_OTA_STATUS_REQ      = 0x76U,
    MSG_OTA_STATUS_RSP      = 0x77U,
    MSG_OTA_PROGRESS_EV     = 0x78U,
    // Generic Error (0x7F)
    MSG_ERROR_RSP           = 0x7FU
};

// Explicit structured error codes (Section 15, 20, 46)
enum class BleErrorCode : uint8_t {
    ERR_OK                   = 0x00U,
    ERR_UNSUPPORTED_VERSION  = 0x01U,
    ERR_MALFORMED_FRAME      = 0x02U,
    ERR_OVERSIZED_PAYLOAD    = 0x03U,
    ERR_BAD_FRAGMENT         = 0x04U,
    ERR_REASSEMBLY_TIMEOUT   = 0x05U,
    ERR_LINK_NOT_ENCRYPTED   = 0x06U,
    ERR_UNAUTHENTICATED      = 0x07U,
    ERR_UNAUTHORIZED         = 0x08U,
    ERR_SESSION_EXPIRED      = 0x09U,
    ERR_PAIRING_CLOSED       = 0x0AU,
    ERR_BOND_STORAGE_FULL    = 0x0BU,
    ERR_BOND_NOT_FOUND       = 0x0CU,
    ERR_INVALID_CREDENTIALS  = 0x0DU,
    ERR_RATE_LIMITED         = 0x0EU,
    ERR_DUPLICATE_COMMAND    = 0x0FU,
    ERR_COMMAND_EXPIRED      = 0x10U,
    ERR_CONFIG_CONFLICT      = 0x11U,
    ERR_SAFETY_REJECTED      = 0x12U,
    ERR_RESOURCE_RESTRICTED  = 0x13U,
    ERR_TRANSFER_BUSY        = 0x14U,
    ERR_NOT_FOUND            = 0x15U,
    ERR_INVALID_PARAM        = 0x16U,
    ERR_INTERNAL             = 0x17U
};

inline const char* bleErrorCodeToStr(BleErrorCode e) {
    switch (e) {
        case BleErrorCode::ERR_OK:                  return "OK";
        case BleErrorCode::ERR_UNSUPPORTED_VERSION: return "UNSUPPORTED_VERSION";
        case BleErrorCode::ERR_MALFORMED_FRAME:     return "MALFORMED_FRAME";
        case BleErrorCode::ERR_OVERSIZED_PAYLOAD:   return "OVERSIZED_PAYLOAD";
        case BleErrorCode::ERR_BAD_FRAGMENT:        return "BAD_FRAGMENT";
        case BleErrorCode::ERR_REASSEMBLY_TIMEOUT:  return "REASSEMBLY_TIMEOUT";
        case BleErrorCode::ERR_LINK_NOT_ENCRYPTED:  return "LINK_NOT_ENCRYPTED";
        case BleErrorCode::ERR_UNAUTHENTICATED:     return "UNAUTHENTICATED";
        case BleErrorCode::ERR_UNAUTHORIZED:        return "UNAUTHORIZED";
        case BleErrorCode::ERR_SESSION_EXPIRED:     return "SESSION_EXPIRED";
        case BleErrorCode::ERR_PAIRING_CLOSED:      return "PAIRING_CLOSED";
        case BleErrorCode::ERR_BOND_STORAGE_FULL:   return "BOND_STORAGE_FULL";
        case BleErrorCode::ERR_BOND_NOT_FOUND:      return "BOND_NOT_FOUND";
        case BleErrorCode::ERR_INVALID_CREDENTIALS: return "INVALID_CREDENTIALS";
        case BleErrorCode::ERR_RATE_LIMITED:        return "RATE_LIMITED";
        case BleErrorCode::ERR_DUPLICATE_COMMAND:   return "DUPLICATE_COMMAND";
        case BleErrorCode::ERR_COMMAND_EXPIRED:     return "COMMAND_EXPIRED";
        case BleErrorCode::ERR_CONFIG_CONFLICT:     return "CONFIG_CONFLICT";
        case BleErrorCode::ERR_SAFETY_REJECTED:     return "SAFETY_REJECTED";
        case BleErrorCode::ERR_RESOURCE_RESTRICTED: return "RESOURCE_RESTRICTED";
        case BleErrorCode::ERR_TRANSFER_BUSY:       return "TRANSFER_BUSY";
        case BleErrorCode::ERR_NOT_FOUND:           return "NOT_FOUND";
        case BleErrorCode::ERR_INVALID_PARAM:       return "INVALID_PARAM";
        default:                                    return "INTERNAL";
    }
}

// Characteristic channels inside consolidated 5-service GATT layout
enum class BleChannel : uint8_t {
    CHAN_DEVICE_INFO = 0,
    CHAN_TELEMETRY_NOTIFY,
    CHAN_EVENT_INDICATE,
    CHAN_CONTROL_RX,
    CHAN_CONTROL_RESULT_IND,
    CHAN_HISTORY_DATA_NOTIFY,
    CHAN_SECURITY_RX,
    CHAN_SECURITY_RSP_IND
};

// Bounded bond record (max BLE_MAX_BONDS = 4)
struct BleBondRecord {
    bool        inUse;
    uint8_t     peerAddr[6];
    uint8_t     addrType;
    char        label[20];
    uint32_t    bondedAtUptimeSec;
    bool        leSecureConnections;
    bool        revoked;
};

// Bounded runtime diagnostics snapshot exposed to GLCD, REST, and ResourceManager (zero secrets!)
struct BleDiagnosticsSnapshot {
    bool              compiledEnabled;
    bool              initialized;
    bool              advertising;
    bool              connected;
    bool              linkEncrypted;
    bool              sessionAuthenticated;
    bool              pairingWindowOpen;
    bool              resourceRestricted;
    BleLifecycleState state;
    uint8_t           connectedCount;
    uint8_t           bondCount;
    uint8_t           maxBonds;
    uint16_t          negotiatedMtu;
    uint16_t          activeSubscriptions;
    uint32_t          pairingRemainingSec;
    uint32_t          rxFrames;
    uint32_t          txFrames;
    uint32_t          rxErrors;
    uint32_t          txDropped;
    uint32_t          authFailures;
    uint32_t          rejectedConnections;
    uint32_t          disconnectCount;
    char              advertisingName[24];
    char              authenticatedUser[24];
    auth::UserRole    authenticatedRole;
};

}  // namespace ble
}  // namespace tankview

#endif  // TANKVIEW_BLE_TYPES_H
