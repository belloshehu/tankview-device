#ifndef TANKVIEW_SESSION_MANAGER_H
#define TANKVIEW_SESSION_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "HalInterfaces.h"
#include "UserManager.h"
#include "UserTypes.h"
#include "app_config.h"

namespace tankview {
namespace auth {

enum class SessionAuthMethod : uint8_t {
    SESS_COOKIE_BROWSER = 0,
    SESS_BEARER_API
};

enum class SessionStatus : uint8_t {
    SESS_ACTIVE = 0,
    SESS_EXPIRED_IDLE,
    SESS_EXPIRED_ABSOLUTE,
    SESS_REVOKED,
    SESS_INVALID_CRED_REV,
    SESS_INVALID_USER
};

struct SessionRecord {
    bool              inUse;
    char              sessionId[20];
    uint8_t           tokenHash[32];  // SHA-256 of opaque 256-bit token (raw token never stored!)
    char              csrfToken[app_config::AUTH_CSRF_BYTES * 2U + 1U];
    uint32_t          userId;
    UserRole          role;
    uint32_t          credentialRevision;
    bool              mustChangePassword;
    SessionAuthMethod method;
    hal::TimeMs       createdAtMs;
    hal::TimeMs       lastActivityMs;
    hal::TimeMs       idleExpiresAtMs;
    hal::TimeMs       absExpiresAtMs;
    char              clientIp[40];
};

struct SessionCreateResult {
    bool        ok;
    char        sessionId[20];
    char        rawTokenHex[app_config::AUTH_TOKEN_BYTES * 2U + 1U];  // Return once, zero after!
    char        csrfTokenHex[app_config::AUTH_CSRF_BYTES * 2U + 1U];
    const char* errorReason;
};

struct SessionValidationResult {
    bool          valid;
    SessionStatus status;
    SessionRecord session;
};

struct WsTicketRecord {
    bool        inUse;
    uint8_t     ticketHash[32];
    char        sessionId[20];
    hal::TimeMs expiresAtMs;
};

// Bounded RAM-only session manager (<= 8 sessions, wiped automatically on reboot — Phase 10 Sec 13-16).
// - Uses 256-bit CSPRNG opaque tokens stored strictly as SHA-256 hashes.
// - Enforces monotonic idle (30 min) and absolute (8 h) expiry (unaffected by wall-clock jumps!).
// - WS heartbeats do NOT extend session idle timeouts (pass extendIdle = false).
class SessionManager {
public:
    SessionManager(const hal::IClock& clock, const UserManager& users);

    void setTimeouts(uint32_t idleSec, uint32_t absSec);

    SessionCreateResult createSession(const UserRecord& user, SessionAuthMethod method,
                                      const char* clientIp, const char* oldSessionIdToRotate = nullptr);

    // Phase 18.1: Restricted temporary-credential session before initial admin password change
    SessionCreateResult createFactorySetupSession(SessionAuthMethod method, const char* clientIp,
                                                  const char* oldSessionIdToRotate = nullptr);

    SessionValidationResult validateToken(const char* rawTokenHex, SessionAuthMethod expectedMethod,
                                          bool extendIdle = true);

    // Revalidate an existing sessionId (used by CommandGateway & live WebSocket checks!)
    SessionValidationResult validateSessionId(const char* sessionId, bool extendIdle = false);

    bool validateCsrfForSession(const char* sessionId, const char* suppliedCsrf) const;

    // Short-lived single-use WebSocket ticket bound to an active session
    bool issueSingleUseWsTicket(const char* sessionId, char* outTicketHex, size_t maxLen);
    SessionValidationResult consumeWsTicket(const char* rawTicketHex);

    bool revokeSessionById(const char* sessionId);
    size_t revokeSessionsForUser(uint32_t userId);
    size_t revokeAllSessions();
    void purgeExpired();

    size_t getActiveSessionCount() const;
    const SessionRecord* getSessionAtSlot(size_t idx) const;

private:
    SessionRecord* findMutableById(const char* sessionId);
    SessionValidationResult evaluateSlot(SessionRecord& s, bool extendIdle);

    const hal::IClock& clock_;
    const UserManager& users_;
    uint32_t           idleTimeoutMs_;
    uint32_t           absTimeoutMs_;
    uint32_t           nextSessSeq_;
    SessionRecord      sessions_[app_config::AUTH_MAX_SESSIONS];
    WsTicketRecord     wsTickets_[4];
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_SESSION_MANAGER_H
