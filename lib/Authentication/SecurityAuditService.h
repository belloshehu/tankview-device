#ifndef TANKVIEW_SECURITY_AUDIT_SERVICE_H
#define TANKVIEW_SECURITY_AUDIT_SERVICE_H

#include <stddef.h>
#include <stdint.h>

#include "HalInterfaces.h"
#include "TimeService.h"
#include "app_config.h"

namespace tankview {
namespace auth {

// All 16 required Phase 10 Section 32 security audit event types
enum class SecurityAuditEventType : uint8_t {
    AUDIT_INITIAL_ADMIN_SETUP = 0,
    AUDIT_LOGIN_SUCCESS,
    AUDIT_LOGIN_FAILED,
    AUDIT_RATE_LIMITED,
    AUDIT_LOGOUT,
    AUDIT_SESSION_REVOKED,
    AUDIT_PASSWORD_CHANGED,
    AUDIT_PASSWORD_RECOVERY,
    AUDIT_USER_CREATED,
    AUDIT_USER_DELETED,
    AUDIT_ROLE_CHANGED,
    AUDIT_UNAUTHORIZED_API,
    AUDIT_UNAUTHORIZED_WS,
    AUDIT_PHYSICAL_AUTH,
    AUDIT_OWNERSHIP_TRANSFER,
    AUDIT_CREDENTIAL_CORRUPTION,
    AUDIT_FIRMWARE_UPDATE,
    AUDIT_FIRMWARE_ROLLBACK,
    AUDIT_FIRMWARE_DOWNGRADE_BLOCKED,
    AUDIT_FACTORY_RESET,
    AUDIT_RECOVERY_MODE,
    AUDIT_TLS_CONFIGURED
};

inline const char* securityAuditTypeToStr(SecurityAuditEventType t) {
    switch (t) {
        case SecurityAuditEventType::AUDIT_INITIAL_ADMIN_SETUP:
            return "INITIAL_ADMIN_SETUP";
        case SecurityAuditEventType::AUDIT_LOGIN_SUCCESS:
            return "LOGIN_SUCCESS";
        case SecurityAuditEventType::AUDIT_LOGIN_FAILED:
            return "LOGIN_FAILED";
        case SecurityAuditEventType::AUDIT_RATE_LIMITED:
            return "RATE_LIMITED";
        case SecurityAuditEventType::AUDIT_LOGOUT:
            return "LOGOUT";
        case SecurityAuditEventType::AUDIT_SESSION_REVOKED:
            return "SESSION_REVOKED";
        case SecurityAuditEventType::AUDIT_PASSWORD_CHANGED:
            return "PASSWORD_CHANGED";
        case SecurityAuditEventType::AUDIT_PASSWORD_RECOVERY:
            return "PASSWORD_RECOVERY";
        case SecurityAuditEventType::AUDIT_USER_CREATED:
            return "USER_CREATED";
        case SecurityAuditEventType::AUDIT_USER_DELETED:
            return "USER_DELETED";
        case SecurityAuditEventType::AUDIT_ROLE_CHANGED:
            return "ROLE_CHANGED";
        case SecurityAuditEventType::AUDIT_UNAUTHORIZED_API:
            return "UNAUTHORIZED_API";
        case SecurityAuditEventType::AUDIT_UNAUTHORIZED_WS:
            return "UNAUTHORIZED_WS";
        case SecurityAuditEventType::AUDIT_PHYSICAL_AUTH:
            return "PHYSICAL_AUTH";
        case SecurityAuditEventType::AUDIT_OWNERSHIP_TRANSFER:
            return "OWNERSHIP_TRANSFER";
        case SecurityAuditEventType::AUDIT_FIRMWARE_UPDATE:
            return "FIRMWARE_UPDATE";
        case SecurityAuditEventType::AUDIT_FIRMWARE_ROLLBACK:
            return "FIRMWARE_ROLLBACK";
        case SecurityAuditEventType::AUDIT_FIRMWARE_DOWNGRADE_BLOCKED:
            return "FIRMWARE_DOWNGRADE_BLOCKED";
        case SecurityAuditEventType::AUDIT_FACTORY_RESET:
            return "FACTORY_RESET";
        case SecurityAuditEventType::AUDIT_RECOVERY_MODE:
            return "RECOVERY_MODE";
        case SecurityAuditEventType::AUDIT_TLS_CONFIGURED:
            return "TLS_CONFIGURED";
        case SecurityAuditEventType::AUDIT_CREDENTIAL_CORRUPTION:
        default:
            return "CREDENTIAL_CORRUPTION";
    }
}

struct SecurityAuditRecord {
    uint32_t               eventId;
    SecurityAuditEventType type;
    uint32_t               userId;     // 0 if unknown
    uint32_t               bootId;
    hal::TimeMs            monotonicMs;
    uint64_t               wallEpochSec;  // 0 if unsynced
    timesvc::TimeValidity  timeValidity;
    char                   sourceInterface[16];
    bool                   success;
    char                   detail[48];    // NEVER contains passwords, hashes, tokens, or codes!
};

// Rate-limited security audit service (Phase 10 Section 32).
// - Strictly redacts / prohibits passwords, hashes, salts, session/CSRF tokens, and recovery codes.
// - Rate-limits repetitive non-critical failure events to prevent flash/log exhaustion.
class SecurityAuditService {
public:
    SecurityAuditService(const hal::IClock& clock, const timesvc::TimeService* timeSvc = nullptr);

    void recordEvent(SecurityAuditEventType type, uint32_t userId, const char* sourceIf,
                     bool success, const char* detail, bool bypassRateLimit = false);

    size_t getCount() const { return count_; }
    uint32_t getTotalRecorded() const { return totalRecorded_; }
    uint32_t getSuppressedByRateLimit() const { return suppressed_; }
    const SecurityAuditRecord* getLatest(size_t indexFromNewest = 0U) const;

private:
    const hal::IClock&          clock_;
    const timesvc::TimeService* timeSvc_;
    SecurityAuditRecord         ring_[app_config::AUTH_AUDIT_CAPACITY];
    size_t                      head_;
    size_t                      count_;
    uint32_t                    nextId_;
    uint32_t                    totalRecorded_;
    uint32_t                    suppressed_;
    SecurityAuditEventType      lastRateLimitedType_;
    hal::TimeMs                 lastRateLimitedMs_;
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_SECURITY_AUDIT_SERVICE_H
