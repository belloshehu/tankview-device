#include "SessionManager.h"

#include <stdio.h>
#include <string.h>

#include "CryptoRng.h"
#include "PasswordHasher.h"

namespace tankview {
namespace auth {

SessionManager::SessionManager(const hal::IClock& clock, const UserManager& users)
    : clock_(clock),
      users_(users),
      idleTimeoutMs_(app_config::AUTH_SESSION_IDLE_SEC * 1000UL),
      absTimeoutMs_(app_config::AUTH_SESSION_ABS_SEC * 1000UL),
      nextSessSeq_(1UL) {
    memset(sessions_, 0, sizeof(sessions_));
    memset(wsTickets_, 0, sizeof(wsTickets_));
}

void SessionManager::setTimeouts(uint32_t idleSec, uint32_t absSec) {
    idleTimeoutMs_ = (idleSec < 60UL ? 60UL : idleSec) * 1000UL;
    absTimeoutMs_  = (absSec < idleSec ? idleSec : absSec) * 1000UL;
}

SessionRecord* SessionManager::findMutableById(const char* sessionId) {
    if (sessionId == nullptr || sessionId[0] == '\0') {
        return nullptr;
    }
    for (size_t i = 0U; i < app_config::AUTH_MAX_SESSIONS; ++i) {
        if (sessions_[i].inUse && strcmp(sessions_[i].sessionId, sessionId) == 0) {
            return &sessions_[i];
        }
    }
    return nullptr;
}

SessionCreateResult SessionManager::createSession(const UserRecord& user, SessionAuthMethod method,
                                                  const char* clientIp,
                                                  const char* oldSessionIdToRotate) {
    SessionCreateResult res{};
    if (!user.inUse || user.status != AccountStatus::ACCT_ACTIVE) {
        res.errorReason = "account_not_active";
        return res;
    }

    // Session fixation prevention: always destroy any old session before minting a fresh token
    if (oldSessionIdToRotate != nullptr && oldSessionIdToRotate[0] != '\0') {
        revokeSessionById(oldSessionIdToRotate);
    }

    purgeExpired();
    size_t freeIdx = app_config::AUTH_MAX_SESSIONS;
    for (size_t i = 0U; i < app_config::AUTH_MAX_SESSIONS; ++i) {
        if (!sessions_[i].inUse) {
            freeIdx = i;
            break;
        }
    }
    if (freeIdx >= app_config::AUTH_MAX_SESSIONS) {
        res.errorReason = "max_sessions_reached";
        return res;
    }

    if (!CryptoRng::generateHexToken(res.rawTokenHex, sizeof(res.rawTokenHex),
                                     app_config::AUTH_TOKEN_BYTES) ||
        !CryptoRng::generateHexToken(res.csrfTokenHex, sizeof(res.csrfTokenHex),
                                     app_config::AUTH_CSRF_BYTES)) {
        CryptoRng::secureZero(&res, sizeof(res));
        res.errorReason = "entropy_unavailable";
        return res;
    }

    SessionRecord& s = sessions_[freeIdx];
    memset(&s, 0, sizeof(s));
    const hal::TimeMs nowMs = clock_.millis();
    s.inUse                 = true;
    snprintf(s.sessionId, sizeof(s.sessionId), "sess-%lu",
             static_cast<unsigned long>(nextSessSeq_++));
    PasswordHasher::sha256(reinterpret_cast<const uint8_t*>(res.rawTokenHex),
                           strlen(res.rawTokenHex), s.tokenHash);
    strncpy(s.csrfToken, res.csrfTokenHex, sizeof(s.csrfToken) - 1U);
    s.userId             = user.userId;
    s.role               = user.role;
    s.credentialRevision = user.credentialRevision;
    s.mustChangePassword = false;
    s.method             = method;
    s.createdAtMs        = nowMs;
    s.lastActivityMs     = nowMs;
    s.idleExpiresAtMs    = nowMs + idleTimeoutMs_;
    s.absExpiresAtMs     = nowMs + absTimeoutMs_;
    if (clientIp != nullptr) {
        strncpy(s.clientIp, clientIp, sizeof(s.clientIp) - 1U);
    }

    res.ok = true;
    strncpy(res.sessionId, s.sessionId, sizeof(res.sessionId) - 1U);
    return res;
}

SessionCreateResult SessionManager::createFactorySetupSession(SessionAuthMethod method,
                                                              const char* clientIp,
                                                              const char* oldSessionIdToRotate) {
    SessionCreateResult res{};
    if (users_.isInitialSetupCompleted() || users_.isCorrupted()) {
        res.errorReason = "factory_setup_not_active";
        return res;
    }

    if (oldSessionIdToRotate != nullptr && oldSessionIdToRotate[0] != '\0') {
        revokeSessionById(oldSessionIdToRotate);
    }

    purgeExpired();
    size_t freeIdx = app_config::AUTH_MAX_SESSIONS;
    for (size_t i = 0U; i < app_config::AUTH_MAX_SESSIONS; ++i) {
        if (!sessions_[i].inUse) {
            freeIdx = i;
            break;
        }
    }
    if (freeIdx >= app_config::AUTH_MAX_SESSIONS) {
        res.errorReason = "max_sessions_reached";
        return res;
    }

    if (!CryptoRng::generateHexToken(res.rawTokenHex, sizeof(res.rawTokenHex),
                                     app_config::AUTH_TOKEN_BYTES) ||
        !CryptoRng::generateHexToken(res.csrfTokenHex, sizeof(res.csrfTokenHex),
                                     app_config::AUTH_CSRF_BYTES)) {
        CryptoRng::secureZero(&res, sizeof(res));
        res.errorReason = "entropy_unavailable";
        return res;
    }

    SessionRecord& s = sessions_[freeIdx];
    memset(&s, 0, sizeof(s));
    const hal::TimeMs nowMs = clock_.millis();
    s.inUse                 = true;
    snprintf(s.sessionId, sizeof(s.sessionId), "sess-%lu",
             static_cast<unsigned long>(nextSessSeq_++));
    PasswordHasher::sha256(reinterpret_cast<const uint8_t*>(res.rawTokenHex),
                           strlen(res.rawTokenHex), s.tokenHash);
    strncpy(s.csrfToken, res.csrfTokenHex, sizeof(s.csrfToken) - 1U);
    s.userId             = 1UL;
    s.role               = UserRole::UROLE_ADMINISTRATOR;
    s.credentialRevision = 0UL;
    s.mustChangePassword = true;
    s.method             = method;
    s.createdAtMs        = nowMs;
    s.lastActivityMs     = nowMs;
    s.idleExpiresAtMs    = nowMs + idleTimeoutMs_;
    s.absExpiresAtMs     = nowMs + absTimeoutMs_;
    if (clientIp != nullptr) {
        strncpy(s.clientIp, clientIp, sizeof(s.clientIp) - 1U);
    }

    res.ok = true;
    strncpy(res.sessionId, s.sessionId, sizeof(res.sessionId) - 1U);
    return res;
}

SessionValidationResult SessionManager::evaluateSlot(SessionRecord& s, bool extendIdle) {
    SessionValidationResult out{};
    const hal::TimeMs nowMs = clock_.millis();

    if (static_cast<int32_t>(nowMs - s.absExpiresAtMs) >= 0) {
        CryptoRng::secureZero(&s, sizeof(s));
        out.status = SessionStatus::SESS_EXPIRED_ABSOLUTE;
        return out;
    }
    if (static_cast<int32_t>(nowMs - s.idleExpiresAtMs) >= 0) {
        CryptoRng::secureZero(&s, sizeof(s));
        out.status = SessionStatus::SESS_EXPIRED_IDLE;
        return out;
    }

    if (s.mustChangePassword) {
        // Factory temporary-credential session is invalidated immediately once admin is persisted!
        if (users_.isInitialSetupCompleted() || users_.isCorrupted()) {
            CryptoRng::secureZero(&s, sizeof(s));
            out.status = SessionStatus::SESS_INVALID_CRED_REV;
            return out;
        }
    } else {
        const UserRecord* user = users_.findById(s.userId);
        if (user == nullptr || user->status != AccountStatus::ACCT_ACTIVE) {
            CryptoRng::secureZero(&s, sizeof(s));
            out.status = SessionStatus::SESS_INVALID_USER;
            return out;
        }
        if (user->credentialRevision != s.credentialRevision || user->role != s.role) {
            CryptoRng::secureZero(&s, sizeof(s));
            out.status = SessionStatus::SESS_INVALID_CRED_REV;
            return out;
        }
    }

    if (extendIdle) {
        s.lastActivityMs  = nowMs;
        s.idleExpiresAtMs = nowMs + idleTimeoutMs_;
    }

    out.valid   = true;
    out.status  = SessionStatus::SESS_ACTIVE;
    out.session = s;
    return out;
}

SessionValidationResult SessionManager::validateToken(const char* rawTokenHex,
                                                      SessionAuthMethod expectedMethod,
                                                      bool extendIdle) {
    SessionValidationResult out{};
    out.status = SessionStatus::SESS_REVOKED;
    if (rawTokenHex == nullptr || strlen(rawTokenHex) != (app_config::AUTH_TOKEN_BYTES * 2U)) {
        return out;
    }

    uint8_t suppliedHash[32];
    PasswordHasher::sha256(reinterpret_cast<const uint8_t*>(rawTokenHex), strlen(rawTokenHex),
                           suppliedHash);

    for (size_t i = 0U; i < app_config::AUTH_MAX_SESSIONS; ++i) {
        if (!sessions_[i].inUse || sessions_[i].method != expectedMethod) {
            continue;
        }
        if (CryptoRng::constantTimeEqual(sessions_[i].tokenHash, suppliedHash, 32U)) {
            CryptoRng::secureZero(suppliedHash, sizeof(suppliedHash));
            return evaluateSlot(sessions_[i], extendIdle);
        }
    }
    CryptoRng::secureZero(suppliedHash, sizeof(suppliedHash));
    return out;
}

SessionValidationResult SessionManager::validateSessionId(const char* sessionId, bool extendIdle) {
    SessionValidationResult out{};
    out.status       = SessionStatus::SESS_REVOKED;
    SessionRecord* s = findMutableById(sessionId);
    if (s == nullptr) {
        return out;
    }
    return evaluateSlot(*s, extendIdle);
}

bool SessionManager::validateCsrfForSession(const char* sessionId, const char* suppliedCsrf) const {
    if (sessionId == nullptr || suppliedCsrf == nullptr || suppliedCsrf[0] == '\0') {
        return false;
    }
    for (size_t i = 0U; i < app_config::AUTH_MAX_SESSIONS; ++i) {
        if (sessions_[i].inUse && strcmp(sessions_[i].sessionId, sessionId) == 0) {
            return CryptoRng::constantTimeEqualStr(sessions_[i].csrfToken, suppliedCsrf);
        }
    }
    return false;
}

bool SessionManager::issueSingleUseWsTicket(const char* sessionId, char* outTicketHex,
                                            size_t maxLen) {
    if (outTicketHex == nullptr || maxLen < 33U || !validateSessionId(sessionId, false).valid) {
        return false;
    }
    if (!CryptoRng::generateHexToken(outTicketHex, maxLen, 16U)) {
        return false;
    }
    const hal::TimeMs nowMs = clock_.millis();
    size_t slot             = 0U;
    for (size_t i = 0U; i < 4U; ++i) {
        if (!wsTickets_[i].inUse ||
            static_cast<int32_t>(nowMs - wsTickets_[i].expiresAtMs) >= 0) {
            slot = i;
            break;
        }
    }
    memset(&wsTickets_[slot], 0, sizeof(wsTickets_[slot]));
    wsTickets_[slot].inUse = true;
    PasswordHasher::sha256(reinterpret_cast<const uint8_t*>(outTicketHex), strlen(outTicketHex),
                           wsTickets_[slot].ticketHash);
    strncpy(wsTickets_[slot].sessionId, sessionId, sizeof(wsTickets_[slot].sessionId) - 1U);
    wsTickets_[slot].expiresAtMs = nowMs + (app_config::AUTH_WS_TICKET_TTL_SEC * 1000UL);
    return true;
}

SessionValidationResult SessionManager::consumeWsTicket(const char* rawTicketHex) {
    SessionValidationResult out{};
    out.status = SessionStatus::SESS_REVOKED;
    if (rawTicketHex == nullptr || strlen(rawTicketHex) != 32U) {
        return out;
    }
    uint8_t h[32];
    PasswordHasher::sha256(reinterpret_cast<const uint8_t*>(rawTicketHex), 32U, h);
    const hal::TimeMs nowMs = clock_.millis();

    for (size_t i = 0U; i < 4U; ++i) {
        if (!wsTickets_[i].inUse) {
            continue;
        }
        if (CryptoRng::constantTimeEqual(wsTickets_[i].ticketHash, h, 32U)) {
            char sid[20];
            strncpy(sid, wsTickets_[i].sessionId, sizeof(sid) - 1U);
            sid[sizeof(sid) - 1U] = '\0';
            const bool expired = static_cast<int32_t>(nowMs - wsTickets_[i].expiresAtMs) >= 0;
            // Single-use: immediately destroy ticket regardless of outcome!
            CryptoRng::secureZero(&wsTickets_[i], sizeof(wsTickets_[i]));
            CryptoRng::secureZero(h, sizeof(h));
            if (expired) {
                out.status = SessionStatus::SESS_EXPIRED_IDLE;
                return out;
            }
            return validateSessionId(sid, false);
        }
    }
    CryptoRng::secureZero(h, sizeof(h));
    return out;
}

bool SessionManager::revokeSessionById(const char* sessionId) {
    SessionRecord* s = findMutableById(sessionId);
    if (s == nullptr) {
        return false;
    }
    CryptoRng::secureZero(s, sizeof(*s));
    return true;
}

size_t SessionManager::revokeSessionsForUser(uint32_t userId) {
    size_t count = 0U;
    for (size_t i = 0U; i < app_config::AUTH_MAX_SESSIONS; ++i) {
        if (sessions_[i].inUse && sessions_[i].userId == userId) {
            CryptoRng::secureZero(&sessions_[i], sizeof(sessions_[i]));
            ++count;
        }
    }
    return count;
}

size_t SessionManager::revokeAllSessions() {
    size_t count = 0U;
    for (size_t i = 0U; i < app_config::AUTH_MAX_SESSIONS; ++i) {
        if (sessions_[i].inUse) {
            CryptoRng::secureZero(&sessions_[i], sizeof(sessions_[i]));
            ++count;
        }
    }
    CryptoRng::secureZero(wsTickets_, sizeof(wsTickets_));
    return count;
}

void SessionManager::purgeExpired() {
    const hal::TimeMs nowMs = clock_.millis();
    for (size_t i = 0U; i < app_config::AUTH_MAX_SESSIONS; ++i) {
        if (!sessions_[i].inUse) {
            continue;
        }
        if (static_cast<int32_t>(nowMs - sessions_[i].absExpiresAtMs) >= 0 ||
            static_cast<int32_t>(nowMs - sessions_[i].idleExpiresAtMs) >= 0) {
            CryptoRng::secureZero(&sessions_[i], sizeof(sessions_[i]));
        }
    }
}

size_t SessionManager::getActiveSessionCount() const {
    size_t n = 0U;
    for (size_t i = 0U; i < app_config::AUTH_MAX_SESSIONS; ++i) {
        if (sessions_[i].inUse) {
            ++n;
        }
    }
    return n;
}

const SessionRecord* SessionManager::getSessionAtSlot(size_t idx) const {
    if (idx >= app_config::AUTH_MAX_SESSIONS || !sessions_[idx].inUse) {
        return nullptr;
    }
    return &sessions_[idx];
}

}  // namespace auth
}  // namespace tankview
