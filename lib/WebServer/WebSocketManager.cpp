#include "WebSocketManager.h"

#include <stdio.h>
#include <string.h>

#include "ApiResponse.h"
#include "AuthenticationManager.h"
#include "JsonCodec.h"

namespace tankview {
namespace ws {

#if !ENABLE_WEBSOCKET

WebSocketManager::WebSocketManager(const hal::IClock& clock, security::SecurityMiddleware& security,
                                   ratelimit::RateLimiter& rateLimiter)
    : clock_(clock),
      security_(security),
      rateLimiter_(rateLimiter),
      sink_(nullptr),
      authManager_(nullptr),
      sequence_(0UL),
      totalConnections_(0UL),
      rejectedAuth_(0UL),
      rejectedLimit_(0UL),
      messagesPublished_(0UL),
      messagesDropped_(0UL),
      slowEvicted_(0UL),
      idleDisconnected_(0UL) {}

uint16_t WebSocketManager::handleConnect(int, const security::RequestIdentity&) { return 404U; }
void WebSocketManager::handleDisconnect(int) {}
void WebSocketManager::handleIncomingText(int, const char*, size_t,
                                          const telemetry::AggregatedTelemetrySnapshot&) {}
void WebSocketManager::publishTelemetryMask(const telemetry::AggregatedTelemetrySnapshot&,
                                            const telemetry::TelemetryPublishMask&) {}
void WebSocketManager::publishCommandResult(const commands::CommandResultRecord&,
                                            const telemetry::AggregatedTelemetrySnapshot&) {}
void WebSocketManager::tick(const telemetry::AggregatedTelemetrySnapshot&) {}
void WebSocketManager::disconnectAll() {}
WsServerStats WebSocketManager::getStats() const { return WsServerStats{}; }
size_t WebSocketManager::getActiveClientCount() const { return 0U; }
bool WebSocketManager::isClientConnected(int) const { return false; }
uint32_t WebSocketManager::getClientSubscriptionMask(int) const { return 0UL; }

#else

WebSocketManager::WebSocketManager(const hal::IClock& clock, security::SecurityMiddleware& security,
                                   ratelimit::RateLimiter& rateLimiter)
    : clock_(clock),
      security_(security),
      rateLimiter_(rateLimiter),
      sink_(nullptr),
      authManager_(nullptr),
      sequence_(0UL),
      totalConnections_(0UL),
      rejectedAuth_(0UL),
      rejectedLimit_(0UL),
      messagesPublished_(0UL),
      messagesDropped_(0UL),
      slowEvicted_(0UL),
      idleDisconnected_(0UL) {
    memset(clients_, 0, sizeof(clients_));
}

WebSocketManager::ClientSlot* WebSocketManager::findClient(int clientFd) {
    for (size_t i = 0U; i < app_config::WS_MAX_CLIENTS; ++i) {
        if (clients_[i].inUse && clients_[i].fd == clientFd) {
            return &clients_[i];
        }
    }
    return nullptr;
}

const WebSocketManager::ClientSlot* WebSocketManager::findClient(int clientFd) const {
    for (size_t i = 0U; i < app_config::WS_MAX_CLIENTS; ++i) {
        if (clients_[i].inUse && clients_[i].fd == clientFd) {
            return &clients_[i];
        }
    }
    return nullptr;
}

uint16_t WebSocketManager::handleConnect(int clientFd, const security::RequestIdentity& id) {
    const ratelimit::RateLimitResult rl =
        rateLimiter_.checkAndConsume(id.clientIp, ratelimit::RateLimitCategory::RL_WS_CONNECT);
    if (!rl.allowed) {
        ++rejectedLimit_;
        security_.logSecurityEvent(security::SecurityEventType::SEC_EVT_RATE_LIMITED, id.clientIp,
                                   "/ws/v1", "ws_connect_rate_limit");
        return 429U;
    }

    if (!security_.isOriginAllowed(id.origin, security::EndpointAccessLevel::ACCESS_PUBLIC)) {
        ++rejectedAuth_;
        security_.logSecurityEvent(security::SecurityEventType::SEC_EVT_WS_AUTH_DENIED, id.clientIp,
                                   "/ws/v1", "origin_rejected");
        if (authManager_ != nullptr) {
            authManager_->getAuditService().recordEvent(
                auth::SecurityAuditEventType::AUDIT_UNAUTHORIZED_WS, 0UL, "ws", false,
                "origin_rejected");
        }
        return 403U;
    }

    // Authenticate session when TLS permits authenticated sessions; otherwise connect strictly
    // as an unauthenticated read-only public monitoring viewer (ROLE_NONE, public topics only).
    security::AuthContext ctx = security::AuthContext::unauthenticated(id.clientIp, id.requestId);
    if (authManager_ == nullptr ||
        authManager_->getTransportSecurity().areAuthenticatedEndpointsPermitted()) {
        ctx = security_.authenticateRequest(id);
    }

    // Re-use slot if fd already registered, otherwise allocate free slot
    ClientSlot* slot = findClient(clientFd);
    if (slot == nullptr) {
        for (size_t i = 0U; i < app_config::WS_MAX_CLIENTS; ++i) {
            if (!clients_[i].inUse) {
                slot = &clients_[i];
                break;
            }
        }
    }
    if (slot == nullptr) {
        ++rejectedLimit_;
        return 503U;  // Max 4 simultaneous clients reached
    }

    const hal::TimeMs nowMs = clock_.millis();
    memset(slot, 0, sizeof(*slot));
    slot->inUse           = true;
    slot->fd              = clientFd;
    slot->auth            = ctx;
    slot->subMask         = 0UL;
    slot->connectedAtMs   = nowMs;
    slot->lastActivityMs  = nowMs;
    slot->lastHeartbeatMs = nowMs;
    ++totalConnections_;
    return 101U;  // Switching Protocols (Authorized)
}

void WebSocketManager::handleDisconnect(int clientFd) {
    ClientSlot* c = findClient(clientFd);
    if (c != nullptr) {
        memset(c, 0, sizeof(*c));
    }
}

void WebSocketManager::disconnectAll() {
    for (size_t i = 0U; i < app_config::WS_MAX_CLIENTS; ++i) {
        if (clients_[i].inUse) {
            if (sink_ != nullptr) {
                sink_->closeWsClient(clients_[i].fd);
            }
            memset(&clients_[i], 0, sizeof(clients_[i]));
        }
    }
}

size_t WebSocketManager::buildEnvelope(char* outBuf, size_t maxLen, const char* typeStr,
                                       const char* topicStr, const char* dataJson,
                                       const telemetry::AggregatedTelemetrySnapshot& snap) {
    api::JsonWriter w(outBuf, maxLen);
    w.beginObject();
    w.keyUInt("version", WS_PROTOCOL_VERSION);
    w.keyString("type", typeStr);
    w.keyString("topic", topicStr);
    w.keyUInt("sequence", ++sequence_);
    char bootStr[20];
    snprintf(bootStr, sizeof(bootStr), "boot-%03lu", static_cast<unsigned long>(snap.bootId));
    w.keyString("bootId", bootStr);
    if (snap.timeValidity == timesvc::TimeValidity::VALID_SYNCED && snap.wallClockEpochSec > 0ULL) {
        w.keyUInt64("timestamp", snap.wallClockEpochSec);
    } else {
        w.keyNull("timestamp");
    }
    w.keyUInt("uptimeMs", snap.uptimeMs);
    w.keyRawJson("data", dataJson);
    w.endObject();
    return w.overflowed() ? 0U : w.length();
}

bool WebSocketManager::enqueueToClient(ClientSlot& c, const char* json, size_t len) {
    if (len == 0U || len >= WS_MAX_FRAME_SLOT) {
        return false;
    }
    if (c.qCount >= app_config::WS_OUTBOUND_QUEUE_PER_CLIENT) {
        ++c.droppedCount;
        ++messagesDropped_;
        c.resyncNoticePending = true;
        return false;
    }
    const size_t idx = (c.qHead + c.qCount) % app_config::WS_OUTBOUND_QUEUE_PER_CLIENT;
    c.queue[idx].len = static_cast<uint16_t>(len);
    memcpy(c.queue[idx].data, json, len);
    c.queue[idx].data[len] = '\0';
    ++c.qCount;
    ++messagesPublished_;
    return true;
}

void WebSocketManager::flushClient(ClientSlot& c) {
    if (sink_ == nullptr) {
        return;
    }
    while (c.qCount > 0U) {
        const OutboundFrame& f = c.queue[c.qHead];
        if (!sink_->sendWsTextFrame(c.fd, f.data, f.len)) {
            ++c.droppedCount;
            ++messagesDropped_;
            c.resyncNoticePending = true;
            break;
        }
        c.qHead = (c.qHead + 1U) % app_config::WS_OUTBOUND_QUEUE_PER_CLIENT;
        --c.qCount;
    }

    if (c.droppedCount >= app_config::WS_MAX_DROPPED_BEFORE_EVICT) {
        ++slowEvicted_;
        const int fd = c.fd;
        memset(&c, 0, sizeof(c));
        sink_->closeWsClient(fd);
    }
}

void WebSocketManager::sendEnvelopeToClient(ClientSlot& c, const char* typeStr,
                                            const char* topicStr, const char* dataJson,
                                            const telemetry::AggregatedTelemetrySnapshot& snap) {
    char frameBuf[WS_MAX_FRAME_SLOT];
    const size_t n = buildEnvelope(frameBuf, sizeof(frameBuf), typeStr, topicStr, dataJson, snap);
    if (n > 0U) {
        enqueueToClient(c, frameBuf, n);
        flushClient(c);
    }
}

void WebSocketManager::sendInitialSnapshot(ClientSlot& c,
                                           const telemetry::AggregatedTelemetrySnapshot& snap) {
    char dataBuf[192];
    api::JsonWriter dw(dataBuf, sizeof(dataBuf));
    dw.beginObject();
    dw.keyUInt("snapshotRevision", snap.snapshotRevision);
    dw.keyUInt("configRevision", snap.configRevision);
    dw.keyString("pumpState",
                 snap.hasControl
                     ? api::ApiResponseHelper::pumpStateToApiStr(snap.control.pumpTelemetry.pumpState)
                     : "OFF");
    dw.keyString("safetyState",
                 snap.hasControl ? api::ApiResponseHelper::safetyStateToApiStr(
                                       snap.control.safetyTelemetry.safetyState)
                                 : "NORMAL");
    dw.keyUInt("activeFaultCount",
               snap.hasControl ? static_cast<uint32_t>(snap.control.safetyTelemetry.activeFaultCount)
                               : 0UL);
    dw.endObject();
    sendEnvelopeToClient(c, "snapshot", "device.status", dw.c_str(), snap);
}

void WebSocketManager::handleIncomingText(int clientFd, const char* payload, size_t len,
                                          const telemetry::AggregatedTelemetrySnapshot& snap) {
    ClientSlot* c = findClient(clientFd);
    if (c == nullptr) {
        return;
    }
    c->lastActivityMs = clock_.millis();

    if (payload == nullptr || len == 0U || len > app_config::WS_MAX_MESSAGE_BYTES) {
        sendEnvelopeToClient(*c, "error", "device.status",
                             "{\"code\":\"INVALID_FRAME_SIZE\"}", snap);
        return;
    }
    if (api::JsonParser::validateObject(payload, len) != api::JsonParser::ParseStatus::JSON_OK) {
        sendEnvelopeToClient(*c, "error", "device.status",
                             "{\"code\":\"MALFORMED_JSON\"}", snap);
        return;
    }

    char action[24] = {0};
    if (api::JsonParser::getString(payload, len, "action", action, sizeof(action)) !=
        api::JsonParser::ParseStatus::JSON_OK) {
        sendEnvelopeToClient(*c, "error", "device.status",
                             "{\"code\":\"MISSING_ACTION\"}", snap);
        return;
    }

    if (strcmp(action, "ping") == 0) {
        sendEnvelopeToClient(*c, "heartbeat", "device.status", "{\"pong\":true}", snap);
        return;
    }
    if (strcmp(action, "request_snapshot") == 0) {
        c->resyncNoticePending = false;
        sendInitialSnapshot(*c, snap);
        return;
    }
    if (strcmp(action, "subscribe") == 0 || strcmp(action, "unsubscribe") == 0) {
        const ratelimit::RateLimitResult rl =
            rateLimiter_.checkAndConsume(c->auth.clientIp, ratelimit::RateLimitCategory::RL_WS_SUBSCRIBE);
        if (!rl.allowed) {
            sendEnvelopeToClient(*c, "error", "device.status",
                                 "{\"code\":\"RATE_LIMITED\"}", snap);
            return;
        }
        char topics[app_config::WS_MAX_SUBS_PER_CLIENT][32];
        size_t count = 0U;
        if (api::JsonParser::getStringArray(payload, len, "topics", topics,
                                            app_config::WS_MAX_SUBS_PER_CLIENT, count) !=
            api::JsonParser::ParseStatus::JSON_OK) {
            sendEnvelopeToClient(*c, "error", "device.status",
                                 "{\"code\":\"INVALID_TOPICS\"}", snap);
            return;
        }
        const bool isSub = (strcmp(action, "subscribe") == 0);
        for (size_t i = 0U; i < count; ++i) {
            WsTopic t = WsTopic::TOPIC_DEVICE_STATUS;
            if (!parseWsTopic(topics[i], t)) {
                sendEnvelopeToClient(*c, "error", "device.status",
                                     "{\"code\":\"UNKNOWN_TOPIC\"}", snap);
                continue;
            }
            if (isSub) {
#if TANKVIEW_PROD_BUILD
                // Phase 18.1: Trim non-essential high-churn WebSocket topics in domestic prod
                const bool prodAllowedTopic =
                    (t == WsTopic::TOPIC_DEVICE_STATUS ||
                     t == WsTopic::TOPIC_SENSOR_MEASUREMENT ||
                     t == WsTopic::TOPIC_SENSOR_HEALTH ||
                     t == WsTopic::TOPIC_PUMP_STATUS ||
                     t == WsTopic::TOPIC_SAFETY_STATUS ||
                     t == WsTopic::TOPIC_FAULT_ACTIVE ||
                     t == WsTopic::TOPIC_COMMAND_RESULT ||
                     t == WsTopic::TOPIC_PREDICTION_ESTIMATE);
                if (!prodAllowedTopic) {
                    sendEnvelopeToClient(*c, "error", wsTopicToStr(t),
                                         "{\"code\":\"TOPIC_DISABLED_IN_PROD\"}", snap);
                    continue;
                }
#endif
                bool allowed = false;
                if (!c->auth.authenticated) {
                    allowed = auth::AuthorizationManager::isPublicWsTopic(t);
                } else if (authManager_ != nullptr && !c->auth.isMockAuth) {
                    const auth::UserRole ur =
                        auth::AuthenticationManager::mapSecurityRoleToUserRole(c->auth.role);
                    const auth::Permission perm =
                        auth::AuthorizationManager::lookupWsTopicPermission(t);
                    allowed = auth::AuthorizationManager::hasPermission(ur, perm);
                } else {
                    const security::AuthDecision dec = security_.authorize(
                        c->auth, wsTopicAccessLevel(t), false, wsTopicToStr(t), nullptr);
                    allowed = dec.allowed;
                }
                if (!allowed) {
                    if (authManager_ != nullptr) {
                        authManager_->getAuditService().recordEvent(
                            auth::SecurityAuditEventType::AUDIT_UNAUTHORIZED_WS, c->auth.userId,
                            "ws", false, wsTopicToStr(t));
                    }
                    sendEnvelopeToClient(*c, "error", wsTopicToStr(t),
                                         "{\"code\":\"TOPIC_FORBIDDEN\"}", snap);
                    continue;
                }
                c->subMask |= (1UL << static_cast<uint8_t>(t));
            } else {
                c->subMask &= ~(1UL << static_cast<uint8_t>(t));
            }
        }
        if (isSub && c->subMask != 0UL) {
            sendInitialSnapshot(*c, snap);
        }
        return;
    }

    // Reject direct hardware manipulation or unsupported actions via WebSocket!
    sendEnvelopeToClient(*c, "error", "device.status",
                         "{\"code\":\"ACTION_NOT_PERMITTED_USE_REST\"}", snap);
}

void WebSocketManager::publishTopicToSubscribers(WsTopic topic, const char* typeStr,
                                                 const char* dataJson,
                                                 const telemetry::AggregatedTelemetrySnapshot& snap) {
    const uint32_t bit = (1UL << static_cast<uint8_t>(topic));
    char frameBuf[WS_MAX_FRAME_SLOT];
    size_t frameLen = 0U;

    for (size_t i = 0U; i < app_config::WS_MAX_CLIENTS; ++i) {
        if (!clients_[i].inUse || (clients_[i].subMask & bit) == 0UL) {
            continue;
        }
        if (frameLen == 0U) {
            frameLen = buildEnvelope(frameBuf, sizeof(frameBuf), typeStr, wsTopicToStr(topic),
                                     dataJson, snap);
            if (frameLen == 0U) {
                return;
            }
        }
        enqueueToClient(clients_[i], frameBuf, frameLen);
        flushClient(clients_[i]);
    }
}

void WebSocketManager::publishTelemetryMask(const telemetry::AggregatedTelemetrySnapshot& snap,
                                            const telemetry::TelemetryPublishMask& mask) {
    char d[180];
    if (mask.pumpStatus && snap.hasControl) {
        api::JsonWriter w(d, sizeof(d));
        w.beginObject();
        w.keyString("state",
                    api::ApiResponseHelper::pumpStateToApiStr(snap.control.pumpTelemetry.pumpState));
        w.keyString("commandedRelayState",
                    snap.control.pumpTelemetry.commandedRelayOn ? "ON" : "OFF");
        w.keyString("verifiedPumpState",
                    snap.control.pumpTelemetry.physicalFeedbackAvailable
                        ? (snap.control.pumpTelemetry.physicalPumpVerifiedRunning ? "RUNNING"
                                                                                  : "OFF")
                        : "UNKNOWN");
        w.keyUInt("runtimeSec", snap.control.pumpTelemetry.currentRuntimeSec);
        w.endObject();
        publishTopicToSubscribers(WsTopic::TOPIC_PUMP_STATUS, "telemetry", w.c_str(), snap);
    }

    if (mask.sensorMeasurement && snap.hasControl) {
        api::JsonWriter w(d, sizeof(d));
        w.beginObject();
        w.keyString("sensorType",
                    api::ApiResponseHelper::sensorTypeToApiStr(snap.control.liveObs.activeSensorType));
        w.keyBool("valid", snap.control.liveObs.directMeasurementValid);
        if (snap.control.liveObs.isFloatOnly) {
            w.keyNull("waterLevelPct");
            w.keyBool("highLevelActive", snap.control.liveObs.highLevelSafetyActive);
        } else {
            w.keyOptionalFloat("waterLevelPct", snap.control.liveObs.hasLevelPct,
                               snap.control.liveObs.measuredLevelPct, 2U);
        }
        w.endObject();
        publishTopicToSubscribers(WsTopic::TOPIC_SENSOR_MEASUREMENT, "telemetry", w.c_str(), snap);
    }

    if (mask.safetyStatus && snap.hasControl) {
        api::JsonWriter w(d, sizeof(d));
        w.beginObject();
        w.keyString("safetyState", api::ApiResponseHelper::safetyStateToApiStr(
                                       snap.control.safetyTelemetry.safetyState));
        w.keyBool("lockoutActive", snap.control.safetyTelemetry.lockoutActive);
        w.keyUInt("activeFaultCount",
                  static_cast<uint32_t>(snap.control.safetyTelemetry.activeFaultCount));
        w.endObject();
        publishTopicToSubscribers(WsTopic::TOPIC_SAFETY_STATUS, "event", w.c_str(), snap);
    }

    if (mask.faultActive && snap.hasControl) {
        api::JsonWriter w(d, sizeof(d));
        w.beginObject();
        w.keyUInt("activeFaultCount",
                  static_cast<uint32_t>(snap.control.safetyTelemetry.activeFaultCount));
        w.keyString("highestSeverity",
                    fault::faultSeverityToStr(snap.control.safetyTelemetry.highestFaultSeverity));
        w.endObject();
        publishTopicToSubscribers(WsTopic::TOPIC_FAULT_ACTIVE, "event", w.c_str(), snap);
    }

    if (mask.networkStatus && snap.hasNetwork) {
        api::JsonWriter w(d, sizeof(d));
        w.beginObject();
        w.keyString("state", network::networkStateToStr(snap.network.networkState));
        w.keyString("availability", network::availabilityToStr(snap.network.availability));
        w.keyInt("rssiDbm", snap.network.rssiDbm);
        w.endObject();
        publishTopicToSubscribers(WsTopic::TOPIC_NETWORK_STATUS, "telemetry", w.c_str(), snap);
    }

    if (mask.predictionStatus && snap.hasPrediction) {
        api::JsonWriter w(d, sizeof(d));
        w.beginObject();
        w.keyUInt("samples", snap.prediction.completedLearningSamples);
        w.keyBool("physicalPredictiveEnabled", false);
        w.endObject();
        publishTopicToSubscribers(WsTopic::TOPIC_PREDICTION_STATUS, "telemetry", w.c_str(), snap);
    }

    if (mask.configurationChanged) {
        api::JsonWriter w(d, sizeof(d));
        w.beginObject();
        w.keyUInt("configurationRevision", snap.configRevision);
        w.endObject();
        publishTopicToSubscribers(WsTopic::TOPIC_CONFIGURATION_CHANGED, "event", w.c_str(), snap);
    }
}

void WebSocketManager::publishCommandResult(const commands::CommandResultRecord& rec,
                                            const telemetry::AggregatedTelemetrySnapshot& snap) {
    char d[180];
    api::JsonWriter w(d, sizeof(d));
    w.beginObject();
    w.keyString("commandId", rec.commandId);
    w.keyString("commandType", commands::gatewayCommandTypeToStr(rec.type));
    w.keyString("status", commands::gatewayCommandStateToStr(rec.state));
    if (rec.rejectionReason[0] != '\0') {
        w.keyString("rejectionReason", rec.rejectionReason);
    } else {
        w.keyNull("rejectionReason");
    }
    w.endObject();
    publishTopicToSubscribers(WsTopic::TOPIC_COMMAND_RESULT, "command_result", w.c_str(), snap);
}

void WebSocketManager::tick(const telemetry::AggregatedTelemetrySnapshot& snap) {
    const hal::TimeMs nowMs = clock_.millis();
    for (size_t i = 0U; i < app_config::WS_MAX_CLIENTS; ++i) {
        if (!clients_[i].inUse) {
            continue;
        }
        // Phase 10: revalidate active authenticated session on every tick WITHOUT extending idle
        // timeout! Public read-only viewers (authenticated == false) have no session to revalidate.
        if (authManager_ != nullptr && clients_[i].auth.authenticated &&
            !clients_[i].auth.isMockAuth) {
            const auth::SessionValidationResult vr =
                authManager_->revalidateSessionId(clients_[i].auth.sessionId, false);
            const security::AuthRole liveRole =
                auth::AuthenticationManager::mapUserRoleToSecurityRole(vr.session.role);
            if (!vr.valid || vr.session.credentialRevision != clients_[i].auth.credentialRevision ||
                liveRole != clients_[i].auth.role) {
                sendEnvelopeToClient(clients_[i], "error", "device.status",
                                     "{\"code\":\"SESSION_EXPIRED_OR_REVOKED\"}", snap);
                const int fd = clients_[i].fd;
                memset(&clients_[i], 0, sizeof(clients_[i]));
                if (sink_ != nullptr) {
                    sink_->closeWsClient(fd);
                }
                continue;
            }
        }
        // Idle timeout eviction
        if ((nowMs - clients_[i].lastActivityMs) >= app_config::WS_IDLE_TIMEOUT_MS) {
            ++idleDisconnected_;
            const int fd = clients_[i].fd;
            memset(&clients_[i], 0, sizeof(clients_[i]));
            if (sink_ != nullptr) {
                sink_->closeWsClient(fd);
            }
            continue;
        }
        // Flush pending frames & emit resync notice if sequence gap occurred
        flushClient(clients_[i]);
        if (!clients_[i].inUse) {
            continue;
        }
        if (clients_[i].resyncNoticePending &&
            clients_[i].qCount < app_config::WS_OUTBOUND_QUEUE_PER_CLIENT) {
            clients_[i].resyncNoticePending = false;
            sendEnvelopeToClient(clients_[i], "error", "device.status",
                                 "{\"code\":\"SEQUENCE_GAP_RESYNC_REQUIRED\"}", snap);
        }
        // Periodic heartbeat
        if ((nowMs - clients_[i].lastHeartbeatMs) >= app_config::WS_HEARTBEAT_INTERVAL_MS) {
            clients_[i].lastHeartbeatMs = nowMs;
            sendEnvelopeToClient(clients_[i], "heartbeat", "device.status", "{\"alive\":true}",
                                 snap);
        }
    }
}

WsServerStats WebSocketManager::getStats() const {
    WsServerStats s{};
    s.activeClients             = getActiveClientCount();
    s.maxClients                = app_config::WS_MAX_CLIENTS;
    s.totalConnections          = totalConnections_;
    s.rejectedAuth              = rejectedAuth_;
    s.rejectedLimit             = rejectedLimit_;
    s.messagesPublished         = messagesPublished_;
    s.messagesDroppedSlowClient = messagesDropped_;
    s.slowClientsEvicted        = slowEvicted_;
    s.idleClientsDisconnected   = idleDisconnected_;
    s.currentSequence           = sequence_;
    return s;
}

size_t WebSocketManager::getActiveClientCount() const {
    size_t n = 0U;
    for (size_t i = 0U; i < app_config::WS_MAX_CLIENTS; ++i) {
        if (clients_[i].inUse) {
            ++n;
        }
    }
    return n;
}

bool WebSocketManager::isClientConnected(int clientFd) const {
    return findClient(clientFd) != nullptr;
}

uint32_t WebSocketManager::getClientSubscriptionMask(int clientFd) const {
    const ClientSlot* c = findClient(clientFd);
    return (c != nullptr) ? c->subMask : 0UL;
}

#endif  // ENABLE_WEBSOCKET

}  // namespace ws
}  // namespace tankview
