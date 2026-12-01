#include "TransportSecurityManager.h"

#include <stdint.h>

namespace tankview {
namespace auth {

TransportSecurityManager::TransportSecurityManager(storage::IKeyValueStore* kv,
                                                   bool allowIsolatedMockHttp)
    : kv_(kv),
      allowMockHttp_(allowIsolatedMockHttp),
      certPresent_(false),
      keyPresent_(false),
      mode_(allowIsolatedMockHttp ? TransportSecurityMode::TRANS_MOCK_ISOLATED_TEST
                                  : TransportSecurityMode::TRANS_TLS_REQUIRED_UNPROVISIONED) {}

void TransportSecurityManager::evaluateProvisioningStatus() {
    if (allowMockHttp_) {
        mode_ = TransportSecurityMode::TRANS_MOCK_ISOLATED_TEST;
        return;
    }
    certPresent_ = false;
    keyPresent_  = false;
    if (kv_ != nullptr && kv_->isInitialized()) {
        certPresent_ = kv_->hasKey(kKvNamespace, kKeyCertPem);
        keyPresent_  = kv_->hasKey(kKvNamespace, kKeyPrivPem);
    }
    mode_ = (certPresent_ && keyPresent_)
                ? TransportSecurityMode::TRANS_TLS_ACTIVE
                : TransportSecurityMode::TRANS_TLS_REQUIRED_UNPROVISIONED;
}

void TransportSecurityManager::reportTlsInitResult(bool startedOk) {
    if (allowMockHttp_) {
        return;
    }
    if (certPresent_ && keyPresent_) {
        mode_ = startedOk ? TransportSecurityMode::TRANS_TLS_ACTIVE
                          : TransportSecurityMode::TRANS_TLS_INIT_FAILED;
    } else {
        mode_ = TransportSecurityMode::TRANS_TLS_REQUIRED_UNPROVISIONED;
    }
}

bool TransportSecurityManager::areAuthenticatedEndpointsPermitted() const {
    return mode_ == TransportSecurityMode::TRANS_TLS_ACTIVE ||
           mode_ == TransportSecurityMode::TRANS_MOCK_ISOLATED_TEST;
}

bool TransportSecurityManager::shouldSetSecureCookieFlag() const {
    return mode_ == TransportSecurityMode::TRANS_TLS_ACTIVE;
}

TransportSecurityStatus TransportSecurityManager::getStatus() const {
    TransportSecurityStatus s{};
    s.mode                            = mode_;
#ifdef CONFIG_ESP_HTTPS_SERVER_ENABLE
    s.espHttpsServerSupported         = true;
#else
    s.espHttpsServerSupported         = false;
#endif
    s.perDeviceCertProvisioned        = (certPresent_ && keyPresent_);
    s.authenticatedEndpointsPermitted = areAuthenticatedEndpointsPermitted();
    s.secureCookiesRequired           = shouldSetSecureCookieFlag();
    s.maxConcurrentTlsSockets         = app_config::TLS_MAX_CONCURRENT_SOCKETS;
    s.estimatedHeapPerTlsSocketBytes  = 40960UL;  // ~40 KiB mbedTLS server session on ESP32
    return s;
}

}  // namespace auth
}  // namespace tankview
