#ifndef TANKVIEW_TRANSPORT_SECURITY_MANAGER_H
#define TANKVIEW_TRANSPORT_SECURITY_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "IKeyValueStore.h"
#include "app_config.h"

namespace tankview {
namespace auth {

enum class TransportSecurityMode : uint8_t {
    TRANS_TLS_REQUIRED_UNPROVISIONED = 0,  // Production default without per-device cert -> fail closed!
    TRANS_TLS_ACTIVE,                      // Per-device cert+key provisioned & esp_https_server active
    TRANS_TLS_INIT_FAILED,                 // TLS startup failed -> sensitive endpoints stay disabled
    TRANS_MOCK_ISOLATED_TEST               // Host-only mock tests (NEVER used in production!)
};

inline const char* transportModeToStr(TransportSecurityMode m) {
    switch (m) {
        case TransportSecurityMode::TRANS_TLS_ACTIVE:
            return "TLS_ACTIVE";
        case TransportSecurityMode::TRANS_TLS_INIT_FAILED:
            return "TLS_INIT_FAILED";
        case TransportSecurityMode::TRANS_MOCK_ISOLATED_TEST:
            return "MOCK_ISOLATED_TEST";
        case TransportSecurityMode::TRANS_TLS_REQUIRED_UNPROVISIONED:
        default:
            return "TLS_REQUIRED_UNPROVISIONED";
    }
}

struct TransportSecurityStatus {
    TransportSecurityMode mode;
    bool                  espHttpsServerSupported;
    bool                  perDeviceCertProvisioned;
    bool                  authenticatedEndpointsPermitted;
    bool                  secureCookiesRequired;
    uint8_t               maxConcurrentTlsSockets;
    uint32_t              estimatedHeapPerTlsSocketBytes;
    bool                  secureBootEnabled;
    bool                  flashEncryptionEnabled;
    bool                  nvsEncryptionEnabled;
    char                  certFingerprintSha256[65];
};

// Evaluates ESP32 HTTPS/WSS readiness & enforces strict no-downgrade rule (Phase 10 Sec 28).
// - NEVER embeds a universal private key in firmware!
// - Loads per-device cert + private key ONLY from protected NVS namespace `tv_tls`.
// - If TLS is unavailable in production, refuses sensitive authenticated endpoints (503) rather
//   than silently downgrading authenticated production traffic to plaintext HTTP!
class TransportSecurityManager {
public:
    static constexpr const char* kKvNamespace = "tv_tls";
    static constexpr const char* kKeyCertPem  = "dev_cert";
    static constexpr const char* kKeyPrivPem  = "dev_key";

    explicit TransportSecurityManager(storage::IKeyValueStore* kv = nullptr,
                                      bool allowIsolatedMockHttp = false);

    void evaluateProvisioningStatus();
    void reportTlsInitResult(bool startedOk);

    // Provisions or rotates per-device PEM certificate + private key into tv_tls (never universal!).
    bool provisionTlsCredentials(const char* certPem, size_t certLen,
                                 const char* privKeyPem, size_t keyLen);
    bool clearTlsCredentials();

    // Returns true ONLY if TLS is active OR explicitly running inside isolated host mock test!
    bool areAuthenticatedEndpointsPermitted() const;
    bool shouldSetSecureCookieFlag() const;

    TransportSecurityStatus getStatus() const;

private:
    storage::IKeyValueStore* kv_;
    bool                     allowMockHttp_;
    bool                     certPresent_;
    bool                     keyPresent_;
    TransportSecurityMode    mode_;
    char                     certFingerprint_[65];
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_TRANSPORT_SECURITY_MANAGER_H
