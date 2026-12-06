#ifndef TANKVIEW_BLE_SECURITY_MANAGER_H
#define TANKVIEW_BLE_SECURITY_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "AuthenticationManager.h"
#include "AuthorizationManager.h"
#include "BleTypes.h"
#include "HalInterfaces.h"
#include "PhysicalAuthorizationService.h"
#include "SecurityAuditService.h"
#include "app_config.h"

namespace tankview {
namespace ble {

struct BleSessionState {
    bool           active;
    uint16_t       connHandle;
    uint32_t       userId;
    auth::UserRole role;
    char           username[24];
    char           sessionId[20];
    uint32_t       credentialRevision;
    hal::TimeMs    createdAtMs;
    hal::TimeMs    expiresAtMs;
    uint8_t        peerAddr[6];
    bool           linkEncrypted;
    bool           leSecureConnections;
};

// Dual-layer BLE security, physical pairing gate, RBAC session manager & bounded bond store.
// - Layer 1: BLE link encryption (LE Secure Connections + MITM 6-digit passkey inside
//   deliberate GLCD PhysicalAuthorizationService window). Never accepts Just Works for control!
// - Layer 2: Application-level user login via AuthenticationManager + AuthorizationManager RBAC.
//   A bonded device NEVER automatically receives administrator privileges.
// - Bounded bond store (BLE_MAX_BONDS = 4): refuses silent overwrite when full.
class BleSecurityManager {
public:
    BleSecurityManager(const hal::IClock& clock,
                       auth::AuthenticationManager* authManager,
                       auth::PhysicalAuthorizationService* physicalAuth,
                       auth::SecurityAuditService* auditService);

    // Physical pairing authorization window (deliberate GLCD action)
    bool openPairingWindow(uint32_t ttlSec = app_config::BLE_PAIRING_WINDOW_SEC);
    void closePairingWindow();
    bool isPairingWindowOpen() const;
    uint32_t getPairingRemainingSec() const;
    uint32_t getCurrentPasskey() const { return activePasskey_; }  // GLCD display only; never logged!

    // Link-layer callbacks from NimBleTransport / mock transport
    void onClientConnected(uint16_t connHandle, const uint8_t peerAddr[6]);
    void onClientDisconnected(uint16_t connHandle);
    bool canAcceptNewPairing(const uint8_t peerAddr[6], BleErrorCode& outErr) const;
    BleErrorCode onLinkEncrypted(uint16_t connHandle, const uint8_t peerAddr[6], uint8_t addrType,
                                 bool leSecureConnections, bool bonded, const char* peerLabel = nullptr);

    // Application-layer authentication (requires encrypted link; NEVER reuses browser cookies)
    bool generateChallenge(uint16_t connHandle, uint8_t outNonce[16], BleErrorCode& outErr);
    BleErrorCode authenticateUser(uint16_t connHandle, const char* username, const char* password,
                                  BleSessionState& outSession,
                                  const uint8_t* optionalChallengeEcho = nullptr);
    void logoutCurrentSession(const char* reason = "ble_logout");

    // Authorization & monotonic expiry checks (works 100% offline without NTP)
    BleErrorCode checkAccess(uint16_t connHandle, auth::Permission requiredPerm) const;
    bool isLinkEncrypted(uint16_t connHandle) const;
    bool isSessionAuthenticated(uint16_t connHandle) const;
    bool hasAuthTimedOut(hal::TimeMs nowMs) const;
    void tick();

    // Bounded persistent bond management (no silent auto-eviction when full!)
    uint8_t getBondCount() const;
    const BleBondRecord* getBondAt(size_t idx) const;
    bool isPeerBonded(const uint8_t peerAddr[6]) const;
    BleErrorCode revokeBond(const uint8_t peerAddr[6], bool authorized);
    BleErrorCode clearAllBondsForOwnershipTransfer(bool physicalAuthorized);

    const BleSessionState& getSession() const { return session_; }
    uint32_t getAuthFailureCount() const { return authFailures_; }

private:
    int findBondIndex(const uint8_t peerAddr[6]) const;
    static bool addrEquals(const uint8_t a[6], const uint8_t b[6]);
    static void formatPeerId(const uint8_t addr[6], char* out, size_t outCap);

    const hal::IClock&                  clock_;
    auth::AuthenticationManager*        authManager_;
    auth::PhysicalAuthorizationService* physicalAuth_;
    auth::SecurityAuditService*         auditService_;

    bool            connected_;
    uint16_t        activeConnHandle_;
    uint8_t         activePeerAddr_[6];
    hal::TimeMs     connectedAtMs_;
    bool            linkEncrypted_;
    bool            linkLeSecure_;

    bool            pairingWindowActive_;
    hal::TimeMs     pairingExpiresAtMs_;
    uint32_t        activePasskey_;

    bool            challengeIssued_;
    uint8_t         challengeNonce_[16];
    hal::TimeMs     challengeExpiresAtMs_;

    BleSessionState session_;
    BleBondRecord   bonds_[app_config::BLE_MAX_BONDS];
    uint32_t        authFailures_;
};

}  // namespace ble
}  // namespace tankview

#endif  // TANKVIEW_BLE_SECURITY_MANAGER_H
