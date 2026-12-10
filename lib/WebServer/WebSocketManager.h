#ifndef TANKVIEW_WEBSOCKET_MANAGER_H
#define TANKVIEW_WEBSOCKET_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "AuthTypes.h"
#include "CommandTypes.h"
#include "HalInterfaces.h"
#include "RateLimiter.h"
#include "SecurityMiddleware.h"
#include "TelemetryService.h"
#include "WebSocketProtocol.h"
#include "app_config.h"

namespace tankview {
namespace auth { class AuthenticationManager; }
namespace ws {

// Abstract outbound WS frame delivery sink (implemented by Esp32HttpServerTransport or MockHttpTransport)
class IWsFrameSink {
public:
    virtual ~IWsFrameSink() = default;
    virtual bool sendWsTextFrame(int clientFd, const char* payload, size_t len) = 0;
    virtual void closeWsClient(int clientFd)                                    = 0;
};

struct WsServerStats {
    size_t   activeClients;
    size_t   maxClients;
    uint32_t totalConnections;
    uint32_t rejectedAuth;
    uint32_t rejectedLimit;
    uint32_t messagesPublished;
    uint32_t messagesDroppedSlowClient;
    uint32_t slowClientsEvicted;
    uint32_t idleClientsDisconnected;
    uint32_t currentSequence;
};

// Bounded WebSocket connection, subscription & telemetry hub (/ws/v1, Phase 9 Sec 23-28).
// - Enforces authentication on upgrade AND per-topic authorization on subscribe.
// - Never allows WS messages to directly energize hardware.
// - Bounds clients (<= 4), subscriptions (<= 16), frame sizes, and per-client outbound queues
//   so one slow client can never exhaust ESP32 RAM!
class WebSocketManager {
public:
    WebSocketManager(const hal::IClock& clock, security::SecurityMiddleware& security,
                     ratelimit::RateLimiter& rateLimiter);

    void attachFrameSink(IWsFrameSink* sink) { sink_ = sink; }
    void attachAuthenticationManager(auth::AuthenticationManager* authManager) {
        authManager_ = authManager;
    }

    // Authenticate & register incoming WebSocket upgrade request; returns HTTP status (101/401/403/429/503)
    uint16_t handleConnect(int clientFd, const security::RequestIdentity& id);
    void handleDisconnect(int clientFd);

    // Handle incoming client text message (subscribe, unsubscribe, ping, request_snapshot)
    void handleIncomingText(int clientFd, const char* payload, size_t len,
                            const telemetry::AggregatedTelemetrySnapshot& snap);

    // Publish scheduled & event-driven telemetry from TelemetryService mask
    void publishTelemetryMask(const telemetry::AggregatedTelemetrySnapshot& snap,
                              const telemetry::TelemetryPublishMask& mask);

    // Publish asynchronous command result (topic: command.result)
    void publishCommandResult(const commands::CommandResultRecord& rec,
                              const telemetry::AggregatedTelemetrySnapshot& snap);

    // Periodic heartbeat, idle timeout & bounded outbound flush
    void tick(const telemetry::AggregatedTelemetrySnapshot& snap);

    void disconnectAll();

    WsServerStats getStats() const;
    size_t getActiveClientCount() const;
    bool isClientConnected(int clientFd) const;
    uint32_t getClientSubscriptionMask(int clientFd) const;

private:
#if ENABLE_WEBSOCKET
    struct OutboundFrame {
        uint16_t len;
        char     data[WS_MAX_FRAME_SLOT];
    };

    struct ClientSlot {
        bool                  inUse;
        int                   fd;
        security::AuthContext auth;
        uint32_t              subMask;
        hal::TimeMs           connectedAtMs;
        hal::TimeMs           lastActivityMs;
        hal::TimeMs           lastHeartbeatMs;
        uint8_t               droppedCount;
        bool                  resyncNoticePending;
        OutboundFrame         queue[app_config::WS_OUTBOUND_QUEUE_PER_CLIENT];
        size_t                qHead;
        size_t                qCount;
    };

    ClientSlot* findClient(int clientFd);
    const ClientSlot* findClient(int clientFd) const;
    bool enqueueToClient(ClientSlot& c, const char* json, size_t len);
    void flushClient(ClientSlot& c);
    void publishTopicToSubscribers(WsTopic topic, const char* typeStr, const char* dataJson,
                                   const telemetry::AggregatedTelemetrySnapshot& snap);
    void sendEnvelopeToClient(ClientSlot& c, const char* typeStr, const char* topicStr,
                              const char* dataJson,
                              const telemetry::AggregatedTelemetrySnapshot& snap);
    void sendInitialSnapshot(ClientSlot& c, const telemetry::AggregatedTelemetrySnapshot& snap);
    size_t buildEnvelope(char* outBuf, size_t maxLen, const char* typeStr, const char* topicStr,
                         const char* dataJson, const telemetry::AggregatedTelemetrySnapshot& snap);
#endif

    const hal::IClock&            clock_;
    security::SecurityMiddleware& security_;
    ratelimit::RateLimiter&       rateLimiter_;
    IWsFrameSink*                 sink_;
    auth::AuthenticationManager*  authManager_;

#if ENABLE_WEBSOCKET
    ClientSlot                    clients_[app_config::WS_MAX_CLIENTS];
#endif
    uint32_t                      sequence_;
    uint32_t                      totalConnections_;
    uint32_t                      rejectedAuth_;
    uint32_t                      rejectedLimit_;
    uint32_t                      messagesPublished_;
    uint32_t                      messagesDropped_;
    uint32_t                      slowEvicted_;
    uint32_t                      idleDisconnected_;
};

}  // namespace ws
}  // namespace tankview

#endif  // TANKVIEW_WEBSOCKET_MANAGER_H
