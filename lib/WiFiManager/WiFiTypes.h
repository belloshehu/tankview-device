#ifndef TANKVIEW_WIFI_TYPES_H
#define TANKVIEW_WIFI_TYPES_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "NetworkConfiguration.h"
#include "TimeTypes.h"
#include "app_config.h"

namespace tankview {
namespace network {

// Prefixed enumerators prevent Arduino/ESP-IDF macro collisions.
enum class NetworkState : uint8_t {
    NET_DISABLED = 0,
    NET_INITIALIZING,
    NET_UNPROVISIONED,
    NET_PROVISIONING,
    NET_SCANNING,
    NET_CONNECTING,
    NET_CONNECTED,
    NET_DISCONNECTED,
    NET_RECONNECT_WAIT,
    NET_ACCESS_POINT_ACTIVE,
    NET_CONNECTION_FAILED
};

enum class StaLinkState : uint8_t {
    STA_OFF = 0,
    STA_IDLE,
    STA_CONNECTING,
    STA_ASSOCIATED_NO_IP,
    STA_CONNECTED,
    STA_DISCONNECTED,
    STA_FAILED
};

enum class ApLinkState : uint8_t {
    AP_OFF = 0,
    AP_PROVISIONING_ACTIVE,
    AP_LOCAL_ACTIVE
};

inline const char* apStateToStr(ApLinkState s) {
    switch (s) {
        case ApLinkState::AP_OFF:
            return "OFF";
        case ApLinkState::AP_PROVISIONING_ACTIVE:
            return "PROVISIONING";
        case ApLinkState::AP_LOCAL_ACTIVE:
            return "LOCAL_ACTIVE";
        default:
            return "UNKNOWN";
    }
}

// 7-level network availability classification (Phase 8 Section 15).
// Wi-Fi association does NOT imply internet availability.
enum class NetworkAvailability : uint8_t {
    RADIO_DISABLED = 0,
    RADIO_ENABLED_UNASSOCIATED,
    ASSOCIATED_NO_IP,
    LOCAL_IP_ASSIGNED,
    LAN_REACHABLE,
    INTERNET_VERIFIED,
    INTERNET_UNAVAILABLE,
    INTERNET_UNKNOWN
};

enum class WiFiSecurityType : uint8_t {
    SEC_OPEN = 0,
    SEC_WEP,
    SEC_WPA_PSK,
    SEC_WPA2_PSK,
    SEC_WPA_WPA2_PSK,
    SEC_WPA3_PSK,
    SEC_UNKNOWN
};

enum class WiFiDisconnectReason : uint8_t {
    REASON_NONE = 0,
    REASON_USER_REQUESTED,
    REASON_AUTH_FAILED,
    REASON_AP_NOT_FOUND,
    REASON_CONNECT_TIMEOUT,
    REASON_DHCP_FAILED,
    REASON_BEACON_LOST,
    REASON_ASSOC_LOST,
    REASON_RADIO_ERROR,
    REASON_HANDSHAKE_TIMEOUT
};

inline const char* networkStateToStr(NetworkState s) {
    switch (s) {
        case NetworkState::NET_DISABLED:
            return "DISABLED";
        case NetworkState::NET_INITIALIZING:
            return "INIT";
        case NetworkState::NET_UNPROVISIONED:
            return "UNPROV";
        case NetworkState::NET_PROVISIONING:
            return "PROVISION";
        case NetworkState::NET_SCANNING:
            return "SCANNING";
        case NetworkState::NET_CONNECTING:
            return "CONNECTING";
        case NetworkState::NET_CONNECTED:
            return "CONNECTED";
        case NetworkState::NET_DISCONNECTED:
            return "DISCONN";
        case NetworkState::NET_RECONNECT_WAIT:
            return "RECON_WAIT";
        case NetworkState::NET_ACCESS_POINT_ACTIVE:
            return "AP_ACTIVE";
        case NetworkState::NET_CONNECTION_FAILED:
            return "CONN_FAIL";
        default:
            return "UNKNOWN";
    }
}

inline const char* availabilityToStr(NetworkAvailability a) {
    switch (a) {
        case NetworkAvailability::RADIO_DISABLED:
            return "RADIO_OFF";
        case NetworkAvailability::RADIO_ENABLED_UNASSOCIATED:
            return "NO_LINK";
        case NetworkAvailability::ASSOCIATED_NO_IP:
            return "NO_IP";
        case NetworkAvailability::LOCAL_IP_ASSIGNED:
            return "LOCAL_IP";
        case NetworkAvailability::LAN_REACHABLE:
            return "LAN_OK";
        case NetworkAvailability::INTERNET_VERIFIED:
            return "INET_OK";
        case NetworkAvailability::INTERNET_UNAVAILABLE:
            return "NO_INET";
        case NetworkAvailability::INTERNET_UNKNOWN:
        default:
            return "INET_UNK";
    }
}

inline const char* disconnectReasonToStr(WiFiDisconnectReason r) {
    switch (r) {
        case WiFiDisconnectReason::REASON_NONE:
            return "NONE";
        case WiFiDisconnectReason::REASON_USER_REQUESTED:
            return "USER";
        case WiFiDisconnectReason::REASON_AUTH_FAILED:
            return "AUTH_FAIL";
        case WiFiDisconnectReason::REASON_AP_NOT_FOUND:
            return "AP_NOT_FND";
        case WiFiDisconnectReason::REASON_CONNECT_TIMEOUT:
            return "TIMEOUT";
        case WiFiDisconnectReason::REASON_DHCP_FAILED:
            return "DHCP_FAIL";
        case WiFiDisconnectReason::REASON_BEACON_LOST:
            return "SIGNAL_LOST";
        case WiFiDisconnectReason::REASON_ASSOC_LOST:
            return "LINK_LOST";
        case WiFiDisconnectReason::REASON_RADIO_ERROR:
            return "RADIO_ERR";
        case WiFiDisconnectReason::REASON_HANDSHAKE_TIMEOUT:
            return "HS_TIMEOUT";
        default:
            return "UNKNOWN";
    }
}

// Secret-free human-readable description for raw ESP-IDF / IEEE 802.11 reason codes.
inline const char* espWifiReasonToStr(uint8_t rawReason) {
    switch (rawReason) {
        case 0U:
            return "NONE";
        case 1U:
            return "UNSPECIFIED";
        case 2U:
            return "AUTH_EXPIRE";
        case 3U:
            return "AUTH_LEAVE";
        case 4U:
            return "ASSOC_EXPIRE";
        case 5U:
            return "ASSOC_TOOMANY";
        case 6U:
            return "NOT_AUTHED";
        case 7U:
            return "NOT_ASSOCED";
        case 8U:
            return "ASSOC_LEAVE";
        case 9U:
            return "ASSOC_NOT_AUTHED";
        case 14U:
            return "MIC_FAILURE";
        case 15U:
            return "4WAY_HS_TIMEOUT";
        case 16U:
            return "GTK_UPDATE_TIMEOUT";
        case 17U:
            return "IE_4WAY_DIFFERS";
        case 23U:
            return "802_1X_AUTH_FAIL";
        case 200U:
            return "BEACON_TIMEOUT";
        case 201U:
            return "NO_AP_FOUND";
        case 202U:
            return "AUTH_FAIL";
        case 203U:
            return "ASSOC_FAIL";
        case 204U:
            return "HANDSHAKE_TIMEOUT";
        case 205U:
            return "CONNECTION_FAIL";
        case 206U:
            return "AP_TSF_RESET";
        case 207U:
            return "ROAMING";
        default:
            return "OTHER";
    }
}

struct ScannedNetworkInfo {
    char             ssid[33];
    int8_t           rssiDbm;
    WiFiSecurityType security;
    uint8_t          channel;
    bool             hidden;
};

enum class ScanStatus : uint8_t {
    SCAN_IDLE = 0,
    SCAN_IN_PROGRESS,
    SCAN_COMPLETE,
    SCAN_FAILED,
    SCAN_RATE_LIMITED
};

// All 12 structured network commands (Phase 8 Section 21)
enum class NetworkCommandType : uint8_t {
    CMD_NONE = 0,
    ENABLE_WIFI,
    DISABLE_WIFI,
    SET_WIFI_MODE,
    START_SCAN,
    START_PROVISIONING,
    STOP_PROVISIONING,
    CONNECT_NETWORK,
    DISCONNECT_NETWORK,
    RECONNECT_NETWORK,
    UPDATE_NETWORK_CONFIGURATION,
    RESET_NETWORK_CONFIGURATION,
    SYNCHRONIZE_TIME
};

enum class NetworkCommandSource : uint8_t {
    SRC_SYSTEM = 0,
    SRC_GLCD_BUTTON,
    SRC_PROVISIONING_PORTAL,
    SRC_FUTURE_WEB_API
};

enum class NetworkCommandResultCode : uint8_t {
    RES_ACCEPTED = 0,
    RES_REJECTED_UNAUTHORIZED,
    RES_REJECTED_INVALID_ARG,
    RES_REJECTED_EXPIRED,
    RES_REJECTED_RATE_LIMITED,
    RES_REJECTED_STATE,
    RES_FAILED
};

struct NetworkCommand {
    uint32_t             commandId;
    NetworkCommandType   type;
    NetworkCommandSource source;
    hal::TimeMs          createdAtMs;
    hal::TimeMs          expiresAtMs;
    bool                 authorized;
    WiFiOperatingMode    targetMode;
    char                 ssid[33];
    char                 password[65];  // Never logged!
};

struct NetworkCommandResult {
    NetworkCommandResultCode code;
    const char*              detail;
};

enum class NetworkEventType : uint8_t {
    EVT_NONE = 0,
    EVT_STA_CONNECTED,
    EVT_STA_GOT_IP,
    EVT_STA_DISCONNECTED,
    EVT_STA_AUTH_FAILED,
    EVT_AP_STARTED,
    EVT_AP_STOPPED,
    EVT_AP_CLIENT_CONNECTED,
    EVT_AP_CLIENT_DISCONNECTED,
    EVT_SCAN_COMPLETE,
    EVT_PROVISIONING_STARTED,
    EVT_PROVISIONING_COMPLETED,
    EVT_PROVISIONING_TIMEOUT,
    EVT_NTP_SYNCED,
    EVT_NTP_FAILED,
    EVT_STA_LOST_IP
};

struct NetworkEvent {
    NetworkEventType     type;
    hal::TimeMs          timestampMs;
    WiFiDisconnectReason reason;
    uint8_t              apClients;
};

// Read-only network telemetry snapshot (Phase 8 Section 24).
// STRICTLY EXCLUDES STA passwords and AP provisioning secrets!
struct NetworkTelemetrySnapshot {
    bool                  wifiEnabled;
    WiFiOperatingMode     configuredMode;
    ApAvailabilityPolicy  apPolicy;
    NetworkState          networkState;
    StaLinkState          staState;
    ApLinkState           apState;
    NetworkAvailability   availability;

    char                  connectedSsid[33];
    int8_t                rssiDbm;
    char                  localIp[16];
    char                  gatewayIp[16];
    char                  apIp[16];
    char                  hostname[32];
    char                  apSsid[33];

    uint8_t               apClientCount;
    uint32_t              connectionDurationSec;
    uint32_t              reconnectCount;
    uint8_t               consecutiveFailures;
    WiFiDisconnectReason  lastDisconnectReason;

    bool                  provisioningActive;
    uint32_t              provisioningRemainingSec;
    bool                  mdnsActive;

    timesvc::TimeValidity timeValidity;
    uint64_t              lastTimeSyncEpochSec;
    uint32_t              timeSyncAgeSec;
    int16_t               timezoneOffsetMinutes;

    ScanStatus            scanStatus;
    uint8_t               cachedScanCount;
    bool                  networkTaskHealthy;
    uint32_t              networkConfigRevision;
    uint32_t              snapshotSequence;

    uint8_t               lastRawDisconnectCode;
    bool                  lastDisconnectIntentional;
    uint32_t              lastConnectionDurationSec;
    uint32_t              unexpectedDisconnectCount;
    uint32_t              intentionalDisconnectCount;
    uint32_t              nextReconnectDelaySec;
    uint8_t               staChannel;
};

}  // namespace network
}  // namespace tankview

#endif  // TANKVIEW_WIFI_TYPES_H
