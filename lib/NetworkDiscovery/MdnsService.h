#ifndef TANKVIEW_MDNS_SERVICE_H
#define TANKVIEW_MDNS_SERVICE_H

#include <stddef.h>
#include <stdint.h>

namespace tankview {
namespace network {

// Hardware-independent mDNS provider interface (ESPmDNS on ESP32, MockMdnsProvider on host).
class IMdnsProvider {
public:
    virtual ~IMdnsProvider() = default;
    virtual bool begin(const char* hostname) = 0;
    virtual void end() = 0;
    virtual bool addService(const char* service, const char* proto, uint16_t port) = 0;
    virtual bool addServiceTxt(const char* service, const char* proto, const char* key,
                               const char* val) = 0;
};

#ifdef ARDUINO
class Esp32MdnsProvider : public IMdnsProvider {
public:
    bool begin(const char* hostname) override;
    void end() override;
    bool addService(const char* service, const char* proto, uint16_t port) override;
    bool addServiceTxt(const char* service, const char* proto, const char* key,
                       const char* val) override;
};
#endif

class MockMdnsProvider : public IMdnsProvider {
public:
    MockMdnsProvider()
        : running_(false), failFirstBegin_(false), beginCalls_(0U), serviceCount_(0U) {
        activeHostname_[0] = '\0';
    }

    bool begin(const char* hostname) override;
    void end() override { running_ = false; }
    bool addService(const char* service, const char* proto, uint16_t port) override;
    bool addServiceTxt(const char* service, const char* proto, const char* key,
                       const char* val) override;

    void setFailFirstBegin(bool fail) { failFirstBegin_ = fail; }
    bool isRunning() const { return running_; }
    const char* getActiveHostname() const { return activeHostname_; }
    uint32_t getBeginCalls() const { return beginCalls_; }
    uint8_t getServiceCount() const { return serviceCount_; }

private:
    bool     running_;
    bool     failFirstBegin_;
    uint32_t beginCalls_;
    uint8_t  serviceCount_;
    char     activeHostname_[36];
};

// mDNS Discovery & Phase 9 Service Advertisement Coordinator (Phase 8 Section 16).
// Handles hostname validation, conflict suffixing (-2), and prepares _http._tcp hooks for Phase 9.
class MdnsService {
public:
    explicit MdnsService(IMdnsProvider& provider);

    bool start(const char* hostname, const char* deviceId, const char* fwVersion);
    void stop();

    // Reusable hook for Phase 9 embedded web server (not advertised until server is active)
    bool advertiseHttpService(uint16_t port, bool https = false);

    bool isActive() const { return active_; }
    const char* getResolvedHostname() const { return resolvedHostname_; }

private:
    IMdnsProvider& provider_;
    bool           active_;
    char           resolvedHostname_[36];
};

}  // namespace network
}  // namespace tankview

#endif  // TANKVIEW_MDNS_SERVICE_H
