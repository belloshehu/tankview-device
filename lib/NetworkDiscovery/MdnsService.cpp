#include "MdnsService.h"

#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <ESPmDNS.h>
#endif

#include "DeviceIdentity.h"

namespace tankview {
namespace network {

#ifdef ARDUINO
bool Esp32MdnsProvider::begin(const char* hostname) {
    return (hostname != nullptr) && MDNS.begin(hostname);
}
void Esp32MdnsProvider::end() { MDNS.end(); }
bool Esp32MdnsProvider::addService(const char* service, const char* proto, uint16_t port) {
    MDNS.addService(service, proto, port);
    return true;
}
bool Esp32MdnsProvider::addServiceTxt(const char* service, const char* proto, const char* key,
                                      const char* val) {
    MDNS.addServiceTxt(service, proto, key, val);
    return true;
}
#endif

bool MockMdnsProvider::begin(const char* hostname) {
    ++beginCalls_;
    if (hostname == nullptr || hostname[0] == '\0') {
        return false;
    }
    if (failFirstBegin_ && beginCalls_ == 1U) {
        return false;
    }
    strncpy(activeHostname_, hostname, sizeof(activeHostname_) - 1U);
    activeHostname_[sizeof(activeHostname_) - 1U] = '\0';
    running_                                      = true;
    return true;
}

bool MockMdnsProvider::addService(const char* /*service*/, const char* /*proto*/,
                                  uint16_t /*port*/) {
    if (!running_) {
        return false;
    }
    ++serviceCount_;
    return true;
}

bool MockMdnsProvider::addServiceTxt(const char* /*service*/, const char* /*proto*/,
                                     const char* /*key*/, const char* /*val*/) {
    return running_;
}

MdnsService::MdnsService(IMdnsProvider& provider) : provider_(provider), active_(false) {
    resolvedHostname_[0] = '\0';
}

bool MdnsService::start(const char* hostname, const char* deviceId, const char* fwVersion) {
    if (!identity::DeviceIdentityService::isValidHostname(hostname)) {
        active_ = false;
        return false;
    }
    if (active_) {
        provider_.end();
        active_ = false;
    }

    if (provider_.begin(hostname)) {
        strncpy(resolvedHostname_, hostname, sizeof(resolvedHostname_) - 1U);
        resolvedHostname_[sizeof(resolvedHostname_) - 1U] = '\0';
        active_                                           = true;
    } else {
        // Basic conflict fallback: append "-2" suffix
        char alt[36];
        snprintf(alt, sizeof(alt), "%.29s-2", hostname);
        if (provider_.begin(alt)) {
            strncpy(resolvedHostname_, alt, sizeof(resolvedHostname_) - 1U);
            resolvedHostname_[sizeof(resolvedHostname_) - 1U] = '\0';
            active_                                           = true;
        }
    }

    if (active_) {
        provider_.addService("tankview", "tcp", 80U);
        if (deviceId != nullptr) {
            provider_.addServiceTxt("tankview", "tcp", "id", deviceId);
        }
        if (fwVersion != nullptr) {
            provider_.addServiceTxt("tankview", "tcp", "fw", fwVersion);
        }
    }
    return active_;
}

void MdnsService::stop() {
    if (active_) {
        provider_.end();
        active_ = false;
    }
}

bool MdnsService::advertiseHttpService(uint16_t port, bool https) {
    if (!active_ || port == 0U) {
        return false;
    }
    return provider_.addService(https ? "https" : "http", "tcp", port);
}

}  // namespace network
}  // namespace tankview
