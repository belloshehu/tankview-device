#include "BleSecurityManager.h"

#include <stdio.h>
#include <string.h>

#include "CryptoRng.h"

namespace tankview {
namespace ble {

BleSecurityManager::BleSecurityManager(const hal::IClock& clock,
                                       auth::AuthenticationManager* authManager,
                                       auth::PhysicalAuthorizationService* physicalAuth,
                                       auth::SecurityAuditService* auditService)
    : clock_(clock),
      authManager_(authManager),
      physicalAuth_(physicalAuth),
      auditService_(auditService),
      connected_(false),
      activeConnHandle_(0xFFFFU),
      connectedAtMs_(0U),
      linkEncrypted_(false),
      linkLeSecure_(false),
      pairingWindowActive_(false),
      pairingExpiresAtMs_(0U),
      activePasskey_(0UL),
      challengeIssued_(false),
      challengeExpiresAtMs_(0U),
      authFailures_(0UL) {
    memset(activePeerAddr_, 0, sizeof(activePeerAddr_));
    memset(challengeNonce_, 0, sizeof(challengeNonce_));
    memset(&session_, 0, sizeof(session_));
    memset(bonds_, 0, sizeof(bonds_));
}

bool BleSecurityManager::addrEquals(const uint8_t a[6], const uint8_t b[6]) {
    return memcmp(a, b, 6U) == 0;
}

void BleSecurityManager::formatPeerId(const uint8_t addr[6], char* out, size_t outCap) {
    snprintf(out, outCap, "ble:%02X%02X%02X", addr[3], addr[4], addr[5]);
}

int BleSecurityManager::findBondIndex(const uint8_t peerAddr[6]) const {
    for (size_t i = 0U; i < app_config::BLE_MAX_BONDS; ++i) {
        if (bonds_[i].inUse && !bonds_[i].revoked && addrEquals(bonds_[i].peerAddr, peerAddr)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool BleSecurityManager::openPairingWindow(uint32_t ttlSec) {
    if (ttlSec == 0UL || ttlSec > 300UL) {
        ttlSec = app_config::BLE_PAIRING_WINDOW_SEC;
    }
    if (physicalAuth_) {
        if (!physicalAuth_->grantPhysicalAuthorization(
                auth::PhysicalAuthOperation::PHYS_OP_BLE_PAIRING, ttlSec)) {
            return false;
        }
    }
    uint8_t rnd[4] = {0, 0, 0, 0};
    auth::CryptoRng::fillRandom(rnd, sizeof(rnd));
    const uint32_t raw = (static_cast<uint32_t>(rnd[0]) << 24U) |
                         (static_cast<uint32_t>(rnd[1]) << 16U) |
                         (static_cast<uint32_t>(rnd[2]) << 8U) |
                         static_cast<uint32_t>(rnd[3]);
    // 6-digit numeric passkey [100000..999999] for MITM LE Secure Connections
    activePasskey_       = 100000UL + (raw % 900000UL);
    pairingWindowActive_ = true;
    pairingExpiresAtMs_  = clock_.millis() + (ttlSec * 1000UL);
    if (auditService_) {
        auditService_->recordEvent(auth::SecurityAuditEventType::AUDIT_PHYSICAL_AUTH, 0UL, "ble",
                                   true, "ble_pairing_window_opened", true);
    }
    return true;
}

void BleSecurityManager::closePairingWindow() {
    pairingWindowActive_ = false;
    pairingExpiresAtMs_  = 0U;
    activePasskey_       = 0UL;
    if (physicalAuth_ &&
        physicalAuth_->getActiveOperation() == auth::PhysicalAuthOperation::PHYS_OP_BLE_PAIRING) {
        physicalAuth_->cancel();
    }
}

bool BleSecurityManager::isPairingWindowOpen() const {
    if (!pairingWindowActive_) {
        return false;
    }
    return clock_.millis() < pairingExpiresAtMs_;
}

uint32_t BleSecurityManager::getPairingRemainingSec() const {
    if (!isPairingWindowOpen()) {
        return 0UL;
    }
    const hal::TimeMs remMs = pairingExpiresAtMs_ - clock_.millis();
    return static_cast<uint32_t>((remMs + 999UL) / 1000UL);
}

void BleSecurityManager::onClientConnected(uint16_t connHandle, const uint8_t peerAddr[6]) {
    connected_        = true;
    activeConnHandle_ = connHandle;
    memcpy(activePeerAddr_, peerAddr, 6U);
    connectedAtMs_    = clock_.millis();
    linkEncrypted_    = false;
    linkLeSecure_     = false;
    challengeIssued_  = false;
    auth::CryptoRng::secureZero(challengeNonce_, sizeof(challengeNonce_));
    // A newly connected (even previously bonded) device MUST still complete app-level auth!
    logoutCurrentSession("ble_new_connection");
}

void BleSecurityManager::onClientDisconnected(uint16_t connHandle) {
    if (connected_ && connHandle == activeConnHandle_) {
        logoutCurrentSession("ble_disconnected");
        connected_        = false;
        activeConnHandle_ = 0xFFFFU;
        linkEncrypted_    = false;
        linkLeSecure_     = false;
        challengeIssued_  = false;
        auth::CryptoRng::secureZero(challengeNonce_, sizeof(challengeNonce_));
        memset(activePeerAddr_, 0, sizeof(activePeerAddr_));
    }
}

bool BleSecurityManager::canAcceptNewPairing(const uint8_t peerAddr[6], BleErrorCode& outErr) const {
    outErr = BleErrorCode::ERR_OK;
    // Already bonded non-revoked peers may re-establish encryption without re-opening pairing window
    if (findBondIndex(peerAddr) >= 0) {
        return true;
    }
    if (!isPairingWindowOpen()) {
        outErr = BleErrorCode::ERR_PAIRING_CLOSED;
        return false;
    }
    if (getBondCount() >= app_config::BLE_MAX_BONDS) {
        // NEVER silently erase existing trusted bonds when storage is full!
        outErr = BleErrorCode::ERR_BOND_STORAGE_FULL;
        return false;
    }
    return true;
}

BleErrorCode BleSecurityManager::onLinkEncrypted(uint16_t connHandle, const uint8_t peerAddr[6],
                                                 uint8_t addrType, bool leSecureConnections,
                                                 bool bonded, const char* peerLabel) {
    if (!connected_ || connHandle != activeConnHandle_) {
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }
    if (!leSecureConnections) {
        // Reject weak unauthenticated Just Works / legacy non-SC links for sensitive operations
        if (auditService_) {
            auditService_->recordEvent(auth::SecurityAuditEventType::AUDIT_UNAUTHORIZED_API, 0UL,
                                       "ble", false, "ble_non_sc_link_rejected");
        }
        return BleErrorCode::ERR_LINK_NOT_ENCRYPTED;
    }

    const int existingIdx = findBondIndex(peerAddr);
    if (existingIdx < 0) {
        BleErrorCode pairErr = BleErrorCode::ERR_OK;
        if (!canAcceptNewPairing(peerAddr, pairErr)) {
            if (auditService_) {
                auditService_->recordEvent(auth::SecurityAuditEventType::AUDIT_UNAUTHORIZED_API,
                                           0UL, "ble", false, bleErrorCodeToStr(pairErr));
            }
            return pairErr;
        }
        if (bonded) {
            for (size_t i = 0U; i < app_config::BLE_MAX_BONDS; ++i) {
                if (!bonds_[i].inUse || bonds_[i].revoked) {
                    bonds_[i].inUse               = true;
                    bonds_[i].revoked             = false;
                    memcpy(bonds_[i].peerAddr, peerAddr, 6U);
                    bonds_[i].addrType            = addrType;
                    bonds_[i].bondedAtUptimeSec   = static_cast<uint32_t>(clock_.millis() / 1000UL);
                    bonds_[i].leSecureConnections = leSecureConnections;
                    if (peerLabel && peerLabel[0] != '\0') {
                        snprintf(bonds_[i].label, sizeof(bonds_[i].label), "%s", peerLabel);
                    } else {
                        formatPeerId(peerAddr, bonds_[i].label, sizeof(bonds_[i].label));
                    }
                    break;
                }
            }
            // Close pairing window immediately upon successful new bond creation
            closePairingWindow();
        }
    }

    linkEncrypted_ = true;
    linkLeSecure_  = leSecureConnections;
    return BleErrorCode::ERR_OK;
}

bool BleSecurityManager::generateChallenge(uint16_t connHandle, uint8_t outNonce[16],
                                           BleErrorCode& outErr) {
    outErr = BleErrorCode::ERR_OK;
    if (!connected_ || connHandle != activeConnHandle_ || !linkEncrypted_ || !linkLeSecure_) {
        outErr = BleErrorCode::ERR_LINK_NOT_ENCRYPTED;
        return false;
    }
    auth::CryptoRng::fillRandom(challengeNonce_, sizeof(challengeNonce_));
    memcpy(outNonce, challengeNonce_, 16U);
    challengeIssued_      = true;
    challengeExpiresAtMs_ = clock_.millis() + app_config::BLE_AUTH_TIMEOUT_MS;
    return true;
}

BleErrorCode BleSecurityManager::authenticateUser(uint16_t connHandle, const char* username,
                                                  const char* password,
                                                  BleSessionState& outSession,
                                                  const uint8_t* optionalChallengeEcho) {
    memset(&outSession, 0, sizeof(outSession));
    if (!connected_ || connHandle != activeConnHandle_ || !linkEncrypted_ || !linkLeSecure_) {
        ++authFailures_;
        return BleErrorCode::ERR_LINK_NOT_ENCRYPTED;
    }
    if (!authManager_ || !username || !password || username[0] == '\0' || password[0] == '\0') {
        ++authFailures_;
        return BleErrorCode::ERR_INVALID_CREDENTIALS;
    }
    // Replay protection: if a challenge nonce was issued, enforce freshness (and verify echo if supplied).
    if (challengeIssued_) {
        if (clock_.millis() >= challengeExpiresAtMs_) {
            challengeIssued_ = false;
            auth::CryptoRng::secureZero(challengeNonce_, sizeof(challengeNonce_));
            ++authFailures_;
            return BleErrorCode::ERR_INVALID_CREDENTIALS;
        }
        if (optionalChallengeEcho != nullptr &&
            !auth::CryptoRng::constantTimeEqual(optionalChallengeEcho, challengeNonce_, 16U)) {
            ++authFailures_;
            return BleErrorCode::ERR_INVALID_CREDENTIALS;
        }
    } else if (optionalChallengeEcho != nullptr) {
        ++authFailures_;
        return BleErrorCode::ERR_INVALID_CREDENTIALS;
    }

    char peerId[20];
    formatPeerId(activePeerAddr_, peerId, sizeof(peerId));

    // Reuse authoritative Phase 10 AuthenticationManager (PBKDF2 + rate limiter + audit) via
    // BLE-scoped entrypoint so LESC+MITM encrypted BLE works even when HTTP tv_tls is unprovisioned.
    auth::AuthOutcome outcome = authManager_->authenticateCredentialsForBle(
        username, password, peerId, session_.active ? session_.sessionId : nullptr);

    auth::CryptoRng::secureZero(outcome.rawTokenHex, sizeof(outcome.rawTokenHex));
    auth::CryptoRng::secureZero(outcome.csrfTokenHex, sizeof(outcome.csrfTokenHex));

    if (!outcome.ok) {
        ++authFailures_;
        if (outcome.code == auth::AuthResultCode::AUTH_RATE_LIMITED) {
            return BleErrorCode::ERR_RATE_LIMITED;
        }
        return BleErrorCode::ERR_INVALID_CREDENTIALS;
    }

    const hal::TimeMs nowMs = clock_.millis();
    memset(&session_, 0, sizeof(session_));
    session_.active              = true;
    session_.connHandle          = connHandle;
    session_.userId              = outcome.userId;
    session_.role                = outcome.role;
    snprintf(session_.username, sizeof(session_.username), "%s", outcome.username);
    snprintf(session_.sessionId, sizeof(session_.sessionId), "%s", outcome.sessionId);
    session_.createdAtMs         = nowMs;
    session_.expiresAtMs         = nowMs + app_config::BLE_SESSION_TTL_MS;
    memcpy(session_.peerAddr, activePeerAddr_, 6U);
    session_.linkEncrypted       = true;
    session_.leSecureConnections = true;

    challengeIssued_ = false;
    auth::CryptoRng::secureZero(challengeNonce_, sizeof(challengeNonce_));
    outSession = session_;
    return BleErrorCode::ERR_OK;
}

void BleSecurityManager::logoutCurrentSession(const char* reason) {
    if (session_.active) {
        if (authManager_ && session_.sessionId[0] != '\0') {
            authManager_->logoutSession(session_.sessionId, "ble");
        }
        if (auditService_) {
            auditService_->recordEvent(auth::SecurityAuditEventType::AUDIT_LOGOUT, session_.userId,
                                       "ble", true, reason ? reason : "ble_logout");
        }
    }
    auth::CryptoRng::secureZero(&session_, sizeof(session_));
}

BleErrorCode BleSecurityManager::checkAccess(uint16_t connHandle,
                                             auth::Permission requiredPerm) const {
    if (!connected_ || connHandle != activeConnHandle_ || !linkEncrypted_ || !linkLeSecure_) {
        return BleErrorCode::ERR_LINK_NOT_ENCRYPTED;
    }
    if (!session_.active || session_.connHandle != connHandle) {
        return BleErrorCode::ERR_UNAUTHENTICATED;
    }
    if (clock_.millis() >= session_.expiresAtMs) {
        return BleErrorCode::ERR_SESSION_EXPIRED;
    }
    // Check if peer bond was revoked while connected
    if (findBondIndex(activePeerAddr_) < 0 && getBondCount() > 0U) {
        // Non-bonded ephemeral encrypted link is allowed only while actively authenticated,
        // unless its bond slot was explicitly revoked.
        for (size_t i = 0U; i < app_config::BLE_MAX_BONDS; ++i) {
            if (bonds_[i].inUse && bonds_[i].revoked &&
                addrEquals(bonds_[i].peerAddr, activePeerAddr_)) {
                return BleErrorCode::ERR_UNAUTHORIZED;
            }
        }
    }
    if (requiredPerm != auth::Permission::PERM_NONE &&
        !auth::AuthorizationManager::hasPermission(session_.role, requiredPerm)) {
        return BleErrorCode::ERR_UNAUTHORIZED;
    }
    return BleErrorCode::ERR_OK;
}

bool BleSecurityManager::isLinkEncrypted(uint16_t connHandle) const {
    return connected_ && connHandle == activeConnHandle_ && linkEncrypted_ && linkLeSecure_;
}

bool BleSecurityManager::isSessionAuthenticated(uint16_t connHandle) const {
    return checkAccess(connHandle, auth::Permission::PERM_NONE) == BleErrorCode::ERR_OK;
}

bool BleSecurityManager::hasAuthTimedOut(hal::TimeMs nowMs) const {
    if (!connected_ || session_.active) {
        return false;
    }
    return (nowMs - connectedAtMs_) >= app_config::BLE_AUTH_TIMEOUT_MS;
}

void BleSecurityManager::tick() {
    const hal::TimeMs nowMs = clock_.millis();
    if (pairingWindowActive_ && nowMs >= pairingExpiresAtMs_) {
        closePairingWindow();
    }
    if (challengeIssued_ && nowMs >= challengeExpiresAtMs_) {
        challengeIssued_ = false;
        auth::CryptoRng::secureZero(challengeNonce_, sizeof(challengeNonce_));
    }
    if (session_.active && nowMs >= session_.expiresAtMs) {
        logoutCurrentSession("ble_session_expired");
    }
}

uint8_t BleSecurityManager::getBondCount() const {
    uint8_t count = 0U;
    for (size_t i = 0U; i < app_config::BLE_MAX_BONDS; ++i) {
        if (bonds_[i].inUse && !bonds_[i].revoked) {
            ++count;
        }
    }
    return count;
}

const BleBondRecord* BleSecurityManager::getBondAt(size_t idx) const {
    if (idx >= app_config::BLE_MAX_BONDS || !bonds_[idx].inUse || bonds_[idx].revoked) {
        return nullptr;
    }
    return &bonds_[idx];
}

bool BleSecurityManager::isPeerBonded(const uint8_t peerAddr[6]) const {
    return findBondIndex(peerAddr) >= 0;
}

BleErrorCode BleSecurityManager::revokeBond(const uint8_t peerAddr[6], bool authorized) {
    if (!authorized) {
        return BleErrorCode::ERR_UNAUTHORIZED;
    }
    const int idx = findBondIndex(peerAddr);
    if (idx < 0) {
        return BleErrorCode::ERR_BOND_NOT_FOUND;
    }
    bonds_[idx].revoked = true;
    bonds_[idx].inUse   = false;
    if (connected_ && addrEquals(activePeerAddr_, peerAddr)) {
        logoutCurrentSession("ble_bond_revoked");
    }
    if (auditService_) {
        auditService_->recordEvent(auth::SecurityAuditEventType::AUDIT_SESSION_REVOKED,
                                   session_.userId, "ble", true, "ble_bond_revoked", true);
    }
    return BleErrorCode::ERR_OK;
}

BleErrorCode BleSecurityManager::clearAllBondsForOwnershipTransfer(bool physicalAuthorized) {
    if (!physicalAuthorized) {
        return BleErrorCode::ERR_UNAUTHORIZED;
    }
    memset(bonds_, 0, sizeof(bonds_));
    logoutCurrentSession("ble_ownership_transfer");
    closePairingWindow();
    if (auditService_) {
        auditService_->recordEvent(auth::SecurityAuditEventType::AUDIT_OWNERSHIP_TRANSFER, 0UL,
                                   "ble", true, "ble_all_bonds_cleared", true);
    }
    return BleErrorCode::ERR_OK;
}

}  // namespace ble
}  // namespace tankview
