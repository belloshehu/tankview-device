#ifndef TANKVIEW_MOCK_HTTP_TRANSPORT_H
#define TANKVIEW_MOCK_HTTP_TRANSPORT_H

#include <string.h>

#include "ApiRouter.h"
#include "IHttpTransport.h"

namespace tankview {
namespace webserver {

// Deterministic host-native HTTP & WebSocket transport for Phase 9 contract testing.
class MockHttpTransport : public IHttpTransport {
public:
    MockHttpTransport()
        : running_(false),
          simulateStartFail_(false),
          simulateSlowWsClient_(false),
          httpRequests_(0UL),
          wsSentCount_(0UL),
          wsClosedCount_(0UL),
          lastClosedFd_(-1),
          handlers_{} {
        memset(lastWsFrame_, 0, sizeof(lastWsFrame_));
    }

    void setSimulateStartFailure(bool fail) { simulateStartFail_ = fail; }
    void setSimulateSlowWsClient(bool slow) { simulateSlowWsClient_ = slow; }

    bool start(uint16_t /*port*/, const HttpTransportHandlers& handlers) override {
        if (simulateStartFail_) {
            running_ = false;
            return false;
        }
        handlers_ = handlers;
        running_  = true;
        return true;
    }

    void stop() override { running_ = false; }
    bool isRunning() const override { return running_; }
    uint32_t getHttpRequestCount() const override { return httpRequests_; }

    bool sendWsTextFrame(int /*clientFd*/, const char* payload, size_t len) override {
        if (!running_ || simulateSlowWsClient_) {
            return false;
        }
        const size_t cp = (len < sizeof(lastWsFrame_) - 1U) ? len : (sizeof(lastWsFrame_) - 1U);
        memcpy(lastWsFrame_, payload, cp);
        lastWsFrame_[cp] = '\0';
        ++wsSentCount_;
        return true;
    }

    void closeWsClient(int clientFd) override {
        lastClosedFd_ = clientFd;
        ++wsClosedCount_;
    }

    // Direct test dispatch helper
    void dispatchApi(const api::ApiRequest& req, api::ApiResponse& resp) {
        ++httpRequests_;
        if (handlers_.apiRouter != nullptr) {
            handlers_.apiRouter->handleRequest(req, resp);
        }
    }

    uint32_t getWsSentCount() const { return wsSentCount_; }
    uint32_t getWsClosedCount() const { return wsClosedCount_; }
    int getLastClosedFd() const { return lastClosedFd_; }
    const char* getLastWsFrame() const { return lastWsFrame_; }

private:
    bool                  running_;
    bool                  simulateStartFail_;
    bool                  simulateSlowWsClient_;
    uint32_t              httpRequests_;
    uint32_t              wsSentCount_;
    uint32_t              wsClosedCount_;
    int                   lastClosedFd_;
    char                  lastWsFrame_[ws::WS_MAX_FRAME_SLOT];
    HttpTransportHandlers handlers_;
};

}  // namespace webserver
}  // namespace tankview

#endif  // TANKVIEW_MOCK_HTTP_TRANSPORT_H
