#include "WiFiManager.h"

#include <stdio.h>
#include <string.h>

#include "feature_config.h"

namespace tankview {
namespace network {

namespace {

class ScopedWiFiLock {
public:
#ifdef ARDUINO
    explicit ScopedWiFiLock(SemaphoreHandle_t mtx) : mtx_(mtx), held_(false) {
        if (mtx_ != nullptr) {
            held_ = (xSemaphoreTakeRecursive(mtx_, pdMS_TO_TICKS(50)) == pdTRUE);
        }
    }
    ~ScopedWiFiLock() {
        if (held_ && mtx_ != nullptr) {
            xSemaphoreGiveRecursive(mtx_);
        }
    }
#else
    explicit ScopedWiFiLock(void*) {}
#endif
private:
#ifdef ARDUINO
    SemaphoreHandle_t mtx_;
    bool              held_;
#endif
};

}  // namespace

#ifdef ARDUINO
#define TV_WIFI_LOCK() ScopedWiFiLock _wifiLockGuard(lock_)
#else
#define TV_WIFI_LOCK() ScopedWiFiLock _wifiLockGuard(nullptr)
#endif

WiFiManager::WiFiManager(IWiFiDriver& driver, const hal::IClock& clock,
                         identity::DeviceIdentityService& identity,
                         NetworkConfigStore& configStore)
    : driver_(driver),
      clock_(clock),
      identity_(identity),
      configStore_(configStore),
      cfg_(NetworkConfiguration::createDefault()),
      initialized_(false),
      state_(NetworkState::NET_INITIALIZING),
      staState_(StaLinkState::STA_OFF),
      apState_(ApLinkState::AP_OFF),
      availability_(NetworkAvailability::RADIO_DISABLED),
      internetKnown_(false),
      internetVerified_(false),
      mdnsActive_(false),
      provRemainingSec_(0UL),
      connectStartMs_(0UL),
      connectedSinceMs_(0UL),
      nextReconnectMs_(0UL),
      reconnectCount_(0UL),
      consecutiveFailures_(0U),
      authFailureHalted_(false),
      everConnectedWithCurrentCreds_(false),
      fallbackApActive_(false),
      lastDisconnectReason_(WiFiDisconnectReason::REASON_NONE),
      lastRawDisconnectCode_(0U),
      lastDisconnectIntentional_(false),
      lastConnectionDurationSec_(0UL),
      unexpectedDisconnectCount_(0UL),
      intentionalDisconnectCount_(0UL),
      linkMismatchStartMs_(0UL),
      candidateTestActive_(false),
      candidateTestSucceeded_(false),
      candidateTestFailed_(false),
      scanStatus_(ScanStatus::SCAN_IDLE),
      lastScanMs_(0UL),
      cachedScanCount_(0U),
      timeValidity_(timesvc::TimeValidity::UNSYNCHRONIZED),
      lastTimeSyncEpochSec_(0ULL),
      timeSyncAgeSec_(0UL),
      evtHead_(0U),
      evtCount_(0U),
      snapSeq_(0UL)
#ifdef ARDUINO
      ,
      lock_(xSemaphoreCreateRecursiveMutex())
#endif
{
    memset(candidateSsid_, 0, sizeof(candidateSsid_));
    memset(cachedScans_, 0, sizeof(cachedScans_));
    memset(events_, 0, sizeof(events_));
}

WiFiManager::~WiFiManager() {
#ifdef ARDUINO
    if (lock_ != nullptr) {
        vSemaphoreDelete(lock_);
        lock_ = nullptr;
    }
#endif
}

NetworkConfigLoadReport WiFiManager::init() {
    TV_WIFI_LOCK();
    state_ = NetworkState::NET_INITIALIZING;
    driver_.init();

    const NetworkConfigLoadReport rep = configStore_.load(cfg_, identity_.getHostname());
    if (cfg_.hostname[0] != '\0') {
        identity_.setCustomHostname(cfg_.hostname);
    }
    if (cfg_.deviceName[0] != '\0') {
        identity_.setDeviceName(cfg_.deviceName);
    }
    driver_.setHostname(identity_.getHostname());
    initialized_                  = true;
    fallbackApActive_             = false;
    everConnectedWithCurrentCreds_ =
        (cfg_.hasStaCredentials && cfg_.lastConnectedSsid[0] != '\0' &&
         strcmp(cfg_.lastConnectedSsid, cfg_.staSsid) == 0);
    linkMismatchStartMs_          = 0UL;

    const hal::TimeMs nowMs = clock_.millis();
    if (cfg_.operatingMode == WiFiOperatingMode::WIFI_DISABLED) {
        driver_.disconnectSta();
        driver_.stopSoftAp();
        driver_.setMode(WiFiOperatingMode::WIFI_DISABLED);
        state_    = NetworkState::NET_DISABLED;
        staState_ = StaLinkState::STA_OFF;
        apState_  = ApLinkState::AP_OFF;
    } else if (cfg_.operatingMode == WiFiOperatingMode::ACCESS_POINT ||
               (cfg_.operatingMode == WiFiOperatingMode::AP_STATION && !cfg_.hasStaCredentials)) {
        driver_.disconnectSta();
        startProtectedLocalAp(cfg_.operatingMode == WiFiOperatingMode::AP_STATION
                                  ? WiFiOperatingMode::AP_STATION
                                  : WiFiOperatingMode::ACCESS_POINT);
        state_    = NetworkState::NET_ACCESS_POINT_ACTIVE;
        staState_ = cfg_.operatingMode == WiFiOperatingMode::AP_STATION
                        ? StaLinkState::STA_IDLE
                        : StaLinkState::STA_OFF;
    } else if (!cfg_.hasStaCredentials) {
        driver_.stopSoftAp();
        driver_.setMode(WiFiOperatingMode::STATION);
        state_    = NetworkState::NET_UNPROVISIONED;
        staState_ = StaLinkState::STA_IDLE;
        apState_  = ApLinkState::AP_OFF;
    } else {
        // On domestic Wi-Fi-only production builds (~110 KiB free heap, no BLE), keep the
        // WPA2-protected TankView-<ID> SoftAP discoverable alongside STA (AP+STA) unless the
        // user explicitly selected STA-only (NEVER_AUTO_AP).
        const bool keepLocalAp =
            (cfg_.operatingMode == WiFiOperatingMode::AP_STATION &&
             cfg_.apPolicy == ApAvailabilityPolicy::EXPLICIT_LOCAL_AP)
#if TANKVIEW_PROD_BUILD && !ENABLE_BLE
            || (cfg_.operatingMode == WiFiOperatingMode::STATION &&
                cfg_.apPolicy == ApAvailabilityPolicy::PROVISIONING_ONLY)
#endif
            ;
        const WiFiOperatingMode targetMode =
            keepLocalAp ? WiFiOperatingMode::AP_STATION : WiFiOperatingMode::STATION;
        if (targetMode == WiFiOperatingMode::STATION) {
            driver_.stopSoftAp();
            apState_ = ApLinkState::AP_OFF;
            driver_.setMode(WiFiOperatingMode::STATION);
        } else {
            startProtectedLocalAp(WiFiOperatingMode::AP_STATION);
        }
        state_          = NetworkState::NET_CONNECTING;
        staState_       = StaLinkState::STA_CONNECTING;
        connectStartMs_ = nowMs;
        driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
    }

    refreshAvailability();
    return rep;
}

uint32_t WiFiManager::computeBackoffSec(uint8_t failureCount) const {
    uint32_t delaySec = app_config::WIFI_RECONNECT_BASE_SEC;
    const uint8_t shift = (failureCount > 6U) ? 6U : failureCount;
    for (uint8_t i = 0U; i < shift; ++i) {
        delaySec *= 2UL;
        if (delaySec >= app_config::WIFI_RECONNECT_MAX_SEC) {
            return app_config::WIFI_RECONNECT_MAX_SEC;
        }
    }
    return delaySec;
}

void WiFiManager::pushEvent(NetworkEventType type, hal::TimeMs nowMs,
                            WiFiDisconnectReason reason) {
    if (evtCount_ >= app_config::IPC_NET_EVT_QUEUE_DEPTH) {
        // Evict oldest event to preserve newest state transition
        evtHead_ = (evtHead_ + 1U) % app_config::IPC_NET_EVT_QUEUE_DEPTH;
        --evtCount_;
    }
    const size_t tail = (evtHead_ + evtCount_) % app_config::IPC_NET_EVT_QUEUE_DEPTH;
    events_[tail]     = {type, nowMs, reason, driver_.getSoftApClientCount()};
    ++evtCount_;
}

bool WiFiManager::popEvent(NetworkEvent& outEvt) {
    TV_WIFI_LOCK();
    if (evtCount_ == 0U) {
        return false;
    }
    outEvt   = events_[evtHead_];
    evtHead_ = (evtHead_ + 1U) % app_config::IPC_NET_EVT_QUEUE_DEPTH;
    --evtCount_;
    return true;
}

bool WiFiManager::startProtectedLocalAp(WiFiOperatingMode radioMode) {
    char apPass[16];
    configStore_.getOrCreateDeviceApPassword(apPass, sizeof(apPass));
    driver_.setMode(radioMode);
    const bool ok = driver_.startSoftAp(identity_.getApSsid(), apPass, cfg_.apIp, cfg_.apSubnet,
                                        cfg_.apChannel, cfg_.apMaxClients);
    volatile char* p = apPass;
    for (size_t i = 0U; i < sizeof(apPass); ++i) {
        p[i] = 0;
    }
    if (ok) {
        apState_ = ApLinkState::AP_LOCAL_ACTIVE;
    }
    return ok;
}

void WiFiManager::stopFallbackApIfIdle() {
    if (!fallbackApActive_ || cfg_.operatingMode != WiFiOperatingMode::STATION ||
        staState_ != StaLinkState::STA_CONNECTED) {
        return;
    }
    if (driver_.getSoftApClientCount() == 0U) {
        driver_.stopSoftApPreservingSta();
        apState_          = ApLinkState::AP_OFF;
        fallbackApActive_ = false;
    }
}

void WiFiManager::scheduleReconnect(hal::TimeMs nowMs, WiFiDisconnectReason reason) {
    lastDisconnectReason_ = reason;
    if (consecutiveFailures_ < 255U) {
        ++consecutiveFailures_;
    }

    if (candidateTestActive_) {
        candidateTestActive_    = false;
        candidateTestSucceeded_ = false;
        candidateTestFailed_    = true;
        state_                  = NetworkState::NET_PROVISIONING;
        staState_               = StaLinkState::STA_FAILED;
        return;
    }

    // If STA cannot reach the saved router in STATION mode, activate the unique-password
    // WPA2-protected TankView-<ID> SoftAP (NEVER an open hotspot) so the device remains
    // locally discoverable while STA continues background retries.
    if (cfg_.operatingMode == WiFiOperatingMode::STATION &&
        cfg_.apPolicy != ApAvailabilityPolicy::NEVER_AUTO_AP &&
        apState_ == ApLinkState::AP_OFF && consecutiveFailures_ >= 1U) {
        if (startProtectedLocalAp(WiFiOperatingMode::AP_STATION)) {
            fallbackApActive_ = true;
        }
    }

    // Section 14: Avoid hammering router with confirmed invalid credentials,
    // while still permitting bounded slow recovery if credentials previously connected.
    if (reason == WiFiDisconnectReason::REASON_AUTH_FAILED) {
        authFailureHalted_ = true;
        state_             = NetworkState::NET_CONNECTION_FAILED;
        staState_          = StaLinkState::STA_FAILED;
        nextReconnectMs_   = (everConnectedWithCurrentCreds_ && cfg_.autoReconnectEnabled &&
                              cfg_.hasStaCredentials)
                                 ? (nowMs + (app_config::WIFI_RECONNECT_MAX_SEC * 1000UL))
                                 : 0UL;
        return;
    }

    if (!cfg_.autoReconnectEnabled || !cfg_.hasStaCredentials) {
        state_           = NetworkState::NET_CONNECTION_FAILED;
        staState_        = StaLinkState::STA_FAILED;
        nextReconnectMs_ = 0UL;
        return;
    }

    // Bounded exponential backoff (5 s .. 300 s cap): never permanently abandons reconnection
    // during extended router restarts or signal outages (no ESP32 reboot required).
    const uint32_t backoffSec = computeBackoffSec(consecutiveFailures_ - 1U);
    nextReconnectMs_          = nowMs + (backoffSec * 1000UL);
    state_                    = NetworkState::NET_RECONNECT_WAIT;
    staState_                 = StaLinkState::STA_DISCONNECTED;
}

void WiFiManager::processDriverEvents(hal::TimeMs nowMs) {
    WiFiDriverEvent de{};
    while (driver_.popDriverEvent(de)) {
        switch (de.type) {
            case NetworkEventType::EVT_STA_CONNECTED:
                staState_            = StaLinkState::STA_ASSOCIATED_NO_IP;
                linkMismatchStartMs_ = 0UL;
                if (state_ == NetworkState::NET_RECONNECT_WAIT) {
                    // Guard against reconnect timer stomping an active association
                    state_          = NetworkState::NET_CONNECTING;
                    connectStartMs_ = nowMs;
                }
                pushEvent(de.type, nowMs);
                break;

            case NetworkEventType::EVT_STA_GOT_IP:
                staState_                  = StaLinkState::STA_CONNECTED;
                connectedSinceMs_          = nowMs;
                linkMismatchStartMs_       = 0UL;
                consecutiveFailures_       = 0U;
                authFailureHalted_         = false;
                nextReconnectMs_           = 0UL;
                lastDisconnectReason_      = WiFiDisconnectReason::REASON_NONE;
                lastRawDisconnectCode_     = 0U;
                lastDisconnectIntentional_ = false;
                if (candidateTestActive_) {
                    candidateTestActive_    = false;
                    candidateTestSucceeded_ = true;
                    candidateTestFailed_    = false;
                } else {
                    state_                         = NetworkState::NET_CONNECTED;
                    everConnectedWithCurrentCreds_ = true;
                    stopFallbackApIfIdle();
                }
                pushEvent(de.type, nowMs);
                break;

            case NetworkEventType::EVT_STA_LOST_IP: {
                const bool wasConnected = (staState_ == StaLinkState::STA_CONNECTED);
                internetKnown_          = false;
                internetVerified_       = false;
                linkMismatchStartMs_    = 0UL;
                if (wasConnected) {
                    lastConnectionDurationSec_ = (nowMs - connectedSinceMs_) / 1000UL;
                }
                lastRawDisconnectCode_     = de.rawReasonCode;
                lastDisconnectIntentional_ = false;
                ++unexpectedDisconnectCount_;
                pushEvent(de.type, nowMs, WiFiDisconnectReason::REASON_DHCP_FAILED);
                if (state_ != NetworkState::NET_DISABLED &&
                    state_ != NetworkState::NET_RECONNECT_WAIT) {
                    scheduleReconnect(nowMs, WiFiDisconnectReason::REASON_DHCP_FAILED);
                }
                break;
            }

            case NetworkEventType::EVT_STA_AUTH_FAILED: {
                const bool wasConnected = (staState_ == StaLinkState::STA_CONNECTED);
                internetKnown_          = false;
                internetVerified_       = false;
                linkMismatchStartMs_    = 0UL;
                if (wasConnected) {
                    lastConnectionDurationSec_ = (nowMs - connectedSinceMs_) / 1000UL;
                }
                lastRawDisconnectCode_     = de.rawReasonCode;
                lastDisconnectIntentional_ = false;
                ++unexpectedDisconnectCount_;
                pushEvent(de.type, nowMs, WiFiDisconnectReason::REASON_AUTH_FAILED);
                if (wasConnected && !candidateTestActive_) {
                    // Already-connected session deauthed by router (e.g., reboot/rekey): recover
                    scheduleReconnect(nowMs, WiFiDisconnectReason::REASON_ASSOC_LOST);
                } else {
                    scheduleReconnect(nowMs, WiFiDisconnectReason::REASON_AUTH_FAILED);
                }
                break;
            }

            case NetworkEventType::EVT_STA_DISCONNECTED: {
                const bool wasConnected = (staState_ == StaLinkState::STA_CONNECTED);
                internetKnown_          = false;
                internetVerified_       = false;
                linkMismatchStartMs_    = 0UL;
                if (wasConnected) {
                    lastConnectionDurationSec_ = (nowMs - connectedSinceMs_) / 1000UL;
                }
                const bool isIntentional =
                    de.intentional || (de.reason == WiFiDisconnectReason::REASON_USER_REQUESTED) ||
                    (state_ == NetworkState::NET_DISABLED);
                lastRawDisconnectCode_     = de.rawReasonCode;
                lastDisconnectIntentional_ = isIntentional;
                pushEvent(de.type, nowMs,
                          isIntentional ? WiFiDisconnectReason::REASON_USER_REQUESTED : de.reason);
                if (isIntentional) {
                    ++intentionalDisconnectCount_;
                    lastDisconnectReason_ = WiFiDisconnectReason::REASON_USER_REQUESTED;
                    if (!candidateTestActive_ && state_ != NetworkState::NET_DISABLED &&
                        state_ != NetworkState::NET_CONNECTING) {
                        staState_ = StaLinkState::STA_DISCONNECTED;
                    }
                } else {
                    ++unexpectedDisconnectCount_;
                    if (state_ != NetworkState::NET_RECONNECT_WAIT) {
                        scheduleReconnect(nowMs, de.reason);
                    }
                }
                break;
            }

            case NetworkEventType::EVT_SCAN_COMPLETE:
                cachedScanCount_ =
                    driver_.collectScanResults(cachedScans_, app_config::WIFI_MAX_SCAN_RESULTS);
                scanStatus_ = ScanStatus::SCAN_COMPLETE;
                if (state_ == NetworkState::NET_SCANNING) {
                    state_ = (apState_ == ApLinkState::AP_PROVISIONING_ACTIVE)
                                 ? NetworkState::NET_PROVISIONING
                                 : (staState_ == StaLinkState::STA_CONNECTED
                                        ? NetworkState::NET_CONNECTED
                                        : NetworkState::NET_UNPROVISIONED);
                }
                pushEvent(de.type, nowMs);
                break;

            case NetworkEventType::EVT_AP_STARTED:
            case NetworkEventType::EVT_AP_STOPPED:
            case NetworkEventType::EVT_AP_CLIENT_CONNECTED:
            case NetworkEventType::EVT_AP_CLIENT_DISCONNECTED:
                pushEvent(de.type, nowMs);
                stopFallbackApIfIdle();
                break;

            default:
                break;
        }
    }
}

void WiFiManager::tick() {
    TV_WIFI_LOCK();
    if (!initialized_) {
        return;
    }
    const hal::TimeMs nowMs = clock_.millis();
    processDriverEvents(nowMs);

    // Check async scan completion if driver didn't emit an event
    if (scanStatus_ == ScanStatus::SCAN_IN_PROGRESS && driver_.isScanComplete()) {
        cachedScanCount_ =
            driver_.collectScanResults(cachedScans_, app_config::WIFI_MAX_SCAN_RESULTS);
        scanStatus_ = ScanStatus::SCAN_COMPLETE;
        if (state_ == NetworkState::NET_SCANNING) {
            state_ = (apState_ == ApLinkState::AP_PROVISIONING_ACTIVE)
                         ? NetworkState::NET_PROVISIONING
                         : (staState_ == StaLinkState::STA_CONNECTED
                                ? NetworkState::NET_CONNECTED
                                : NetworkState::NET_UNPROVISIONED);
        }
    }

    // Check STA connection or DHCP timeout
    if ((state_ == NetworkState::NET_CONNECTING || candidateTestActive_) &&
        (staState_ == StaLinkState::STA_CONNECTING ||
         staState_ == StaLinkState::STA_ASSOCIATED_NO_IP) &&
        (nowMs - connectStartMs_) >= app_config::WIFI_STA_CONNECT_TIMEOUT_MS) {
        const WiFiDisconnectReason reason =
            (staState_ == StaLinkState::STA_ASSOCIATED_NO_IP)
                ? WiFiDisconnectReason::REASON_DHCP_FAILED
                : WiFiDisconnectReason::REASON_CONNECT_TIMEOUT;
        lastRawDisconnectCode_     = 0U;
        lastDisconnectIntentional_ = false;
        ++unexpectedDisconnectCount_;
        driver_.disconnectSta();
        scheduleReconnect(nowMs, reason);
    }

    // Debounced link-integrity reconciliation: if driver silently lost association/IP without
    // emitting an event (e.g., queue overflow or mode transition), self-heal after 3 s.
    if (state_ == NetworkState::NET_CONNECTED && staState_ == StaLinkState::STA_CONNECTED &&
        !candidateTestActive_) {
        if (!driver_.isStaAssociated() || !driver_.hasStaIp()) {
            if (linkMismatchStartMs_ == 0UL) {
                linkMismatchStartMs_ = nowMs;
            } else if ((nowMs - linkMismatchStartMs_) >= 3000UL) {
                linkMismatchStartMs_       = 0UL;
                internetKnown_             = false;
                internetVerified_          = false;
                lastConnectionDurationSec_ = (nowMs - connectedSinceMs_) / 1000UL;
                lastRawDisconnectCode_     = 0U;
                lastDisconnectIntentional_ = false;
                ++unexpectedDisconnectCount_;
                scheduleReconnect(nowMs, WiFiDisconnectReason::REASON_ASSOC_LOST);
            }
        } else {
            linkMismatchStartMs_ = 0UL;
        }
    } else {
        linkMismatchStartMs_ = 0UL;
    }

    // Execute scheduled exponential-backoff reconnection (non-blocking)
    if (state_ == NetworkState::NET_RECONNECT_WAIT && !authFailureHalted_ &&
        static_cast<int32_t>(nowMs - nextReconnectMs_) >= 0) {
        ++reconnectCount_;
        state_          = NetworkState::NET_CONNECTING;
        staState_       = StaLinkState::STA_CONNECTING;
        connectStartMs_ = nowMs;
        const bool keepApDuringRetry =
            fallbackApActive_ || (apState_ == ApLinkState::AP_LOCAL_ACTIVE) ||
            (cfg_.operatingMode == WiFiOperatingMode::AP_STATION &&
             cfg_.apPolicy == ApAvailabilityPolicy::EXPLICIT_LOCAL_AP);
        driver_.setMode(keepApDuringRetry ? WiFiOperatingMode::AP_STATION
                                          : WiFiOperatingMode::STATION);
        driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
    } else if (state_ == NetworkState::NET_CONNECTION_FAILED && authFailureHalted_ &&
               everConnectedWithCurrentCreds_ && cfg_.autoReconnectEnabled &&
               cfg_.hasStaCredentials && nextReconnectMs_ != 0UL &&
               static_cast<int32_t>(nowMs - nextReconnectMs_) >= 0) {
        // Bounded slow retry (every WIFI_RECONNECT_MAX_SEC) for previously verified credentials
        authFailureHalted_ = false;
        ++reconnectCount_;
        state_          = NetworkState::NET_CONNECTING;
        staState_       = StaLinkState::STA_CONNECTING;
        connectStartMs_ = nowMs;
        const bool keepApDuringRetry =
            fallbackApActive_ || (apState_ == ApLinkState::AP_LOCAL_ACTIVE) ||
            (cfg_.operatingMode == WiFiOperatingMode::AP_STATION &&
             cfg_.apPolicy == ApAvailabilityPolicy::EXPLICIT_LOCAL_AP);
        driver_.setMode(keepApDuringRetry ? WiFiOperatingMode::AP_STATION
                                          : WiFiOperatingMode::STATION);
        driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
    }

    refreshAvailability();
}

void WiFiManager::refreshAvailability() {
    if (state_ == NetworkState::NET_DISABLED) {
        availability_ = NetworkAvailability::RADIO_DISABLED;
        return;
    }
    if (staState_ == StaLinkState::STA_CONNECTED && driver_.hasStaIp()) {
        if (internetKnown_) {
            availability_ = internetVerified_ ? NetworkAvailability::INTERNET_VERIFIED
                                              : NetworkAvailability::INTERNET_UNAVAILABLE;
        } else {
            availability_ = NetworkAvailability::LOCAL_IP_ASSIGNED;
        }
        return;
    }
    if (apState_ == ApLinkState::AP_LOCAL_ACTIVE) {
        availability_ = NetworkAvailability::LOCAL_IP_ASSIGNED;
        return;
    }
    if (staState_ == StaLinkState::STA_ASSOCIATED_NO_IP) {
        availability_ = NetworkAvailability::ASSOCIATED_NO_IP;
        return;
    }
    availability_ = NetworkAvailability::RADIO_ENABLED_UNASSOCIATED;
}

bool WiFiManager::enterProvisioningAp(const char* wpa2Password) {
    TV_WIFI_LOCK();
    if (!initialized_ || wpa2Password == nullptr || strlen(wpa2Password) < 8U) {
        return false;
    }
    // Use AP_STATION so TankView can scan & asynchronously verify candidate STA credentials
    driver_.setMode(WiFiOperatingMode::AP_STATION);
    if (!driver_.startSoftAp(identity_.getApSsid(), wpa2Password, cfg_.apIp, cfg_.apSubnet,
                             cfg_.apChannel, cfg_.apMaxClients)) {
        return false;
    }
    apState_ = ApLinkState::AP_PROVISIONING_ACTIVE;
    state_   = NetworkState::NET_PROVISIONING;
    pushEvent(NetworkEventType::EVT_PROVISIONING_STARTED, clock_.millis());
    refreshAvailability();
    return true;
}

bool WiFiManager::exitProvisioningAp(bool preserveConnectedSta) {
    TV_WIFI_LOCK();
    if (!initialized_) {
        return false;
    }
    const hal::TimeMs nowMs = clock_.millis();
    const bool wasCandidate = candidateTestActive_;
    candidateTestActive_    = false;

    // Close SoftAP without disturbing STA channel or tearing down an active STA association.
    driver_.stopSoftApPreservingSta();
    apState_          = ApLinkState::AP_OFF;
    provRemainingSec_ = 0UL;

    // Process any immediate driver events generated while closing SoftAP.
    processDriverEvents(nowMs);

    const bool staHealthy =
        (staState_ == StaLinkState::STA_CONNECTED) && driver_.isStaAssociated() &&
        driver_.hasStaIp();

    if ((preserveConnectedSta || (!wasCandidate && cfg_.hasStaCredentials)) && staHealthy) {
        state_ = NetworkState::NET_CONNECTED;
    } else if (cfg_.hasStaCredentials && cfg_.operatingMode != WiFiOperatingMode::WIFI_DISABLED) {
        driver_.setMode(WiFiOperatingMode::STATION);
        state_          = NetworkState::NET_CONNECTING;
        staState_       = StaLinkState::STA_CONNECTING;
        connectStartMs_ = nowMs;
        driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
    } else {
        driver_.setMode(WiFiOperatingMode::STATION);
        state_    = NetworkState::NET_UNPROVISIONED;
        staState_ = StaLinkState::STA_IDLE;
    }
    refreshAvailability();
    return true;
}

bool WiFiManager::enableLocalAccessPointMode() {
    TV_WIFI_LOCK();
    if (!initialized_) {
        return false;
    }
    candidateTestActive_    = false;
    candidateTestSucceeded_ = false;
    candidateTestFailed_    = false;
    provRemainingSec_       = 0UL;

    // Keep active SoftAP alive so connected client does not drop during portal -> dashboard handoff.
    if (apState_ != ApLinkState::AP_PROVISIONING_ACTIVE &&
        apState_ != ApLinkState::AP_LOCAL_ACTIVE) {
        char apPass[16];
        configStore_.getOrCreateDeviceApPassword(apPass, sizeof(apPass));
        driver_.setMode(WiFiOperatingMode::ACCESS_POINT);
        const bool ok = driver_.startSoftAp(identity_.getApSsid(), apPass, cfg_.apIp, cfg_.apSubnet,
                                            cfg_.apChannel, cfg_.apMaxClients);
        volatile char* p = apPass;
        for (size_t i = 0U; i < sizeof(apPass); ++i) {
            p[i] = 0;
        }
        if (!ok) {
            return false;
        }
    }

    cfg_.operatingMode = WiFiOperatingMode::ACCESS_POINT;
    cfg_.apPolicy      = ApAvailabilityPolicy::EXPLICIT_LOCAL_AP;
    ++cfg_.networkConfigRevision;
    configStore_.save(cfg_);

    state_    = NetworkState::NET_ACCESS_POINT_ACTIVE;
    staState_ = StaLinkState::STA_OFF;
    apState_  = ApLinkState::AP_LOCAL_ACTIVE;
    refreshAvailability();
    return true;
}

bool WiFiManager::toggleStandaloneAp() {
    TV_WIFI_LOCK();
    if (!initialized_) {
        return false;
    }
    if (apState_ == ApLinkState::AP_LOCAL_ACTIVE) {
        // Deactivate direct AP: fall back to saved STA (with explicit NEVER_AUTO_AP) if
        // credentials exist, else Wi-Fi OFF
        cfg_.operatingMode =
            cfg_.hasStaCredentials ? WiFiOperatingMode::STATION : WiFiOperatingMode::WIFI_DISABLED;
        cfg_.apPolicy = cfg_.hasStaCredentials ? ApAvailabilityPolicy::NEVER_AUTO_AP
                                               : ApAvailabilityPolicy::PROVISIONING_ONLY;
        ++cfg_.networkConfigRevision;
        configStore_.save(cfg_);
        init();
        return true;
    }
    return enableLocalAccessPointMode();
}

bool WiFiManager::getDeviceApPasswordForGlcd(char* outBuf, size_t maxLen) {
    TV_WIFI_LOCK();
    if (outBuf == nullptr || maxLen < 11U) {
        return false;
    }
    return configStore_.getOrCreateDeviceApPassword(outBuf, maxLen) ==
           storage::StorageResult::SUCCESS;
}

bool WiFiManager::beginCandidateStaTest(const char* ssid, const char* password) {
    TV_WIFI_LOCK();
    if (!NetworkConfigStore::validateStaCredentials(ssid, password)) {
        return false;
    }
    const hal::TimeMs nowMs = clock_.millis();
    // Drain any stale pre-candidate STA events so old GOT_IP/DISCONNECT cannot spoof candidate result!
    processDriverEvents(nowMs);
    driver_.abortActiveScan();

    // Initialize timestamp BEFORE enabling candidateTestActive_ (eliminates timeout race).
    connectStartMs_         = nowMs;
    candidateTestSucceeded_ = false;
    candidateTestFailed_    = false;
    strncpy(candidateSsid_, ssid, sizeof(candidateSsid_) - 1U);
    candidateSsid_[sizeof(candidateSsid_) - 1U] = '\0';
    staState_               = StaLinkState::STA_CONNECTING;
    candidateTestActive_    = true;

    driver_.setMode(WiFiOperatingMode::AP_STATION);
    return driver_.startStaConnect(ssid, password, nullptr);
}

bool WiFiManager::commitCandidateCredentials(const char* ssid, const char* password) {
    TV_WIFI_LOCK();
    if (!candidateTestSucceeded_ || !NetworkConfigStore::validateStaCredentials(ssid, password)) {
        return false;
    }
    NetworkConfiguration updated = cfg_;
    updated.hasStaCredentials    = true;
    updated.operatingMode        = WiFiOperatingMode::STATION;
    strncpy(updated.staSsid, ssid, sizeof(updated.staSsid) - 1U);
    updated.staSsid[sizeof(updated.staSsid) - 1U] = '\0';
    strncpy(updated.staPassword, password, sizeof(updated.staPassword) - 1U);
    updated.staPassword[sizeof(updated.staPassword) - 1U] = '\0';
    strncpy(updated.lastConnectedSsid, ssid, sizeof(updated.lastConnectedSsid) - 1U);
    updated.lastConnectedSsid[sizeof(updated.lastConnectedSsid) - 1U] = '\0';
    updated.lastSuccessfulChannel = driver_.getStaChannel();
    ++updated.networkConfigRevision;

    if (configStore_.save(updated) != storage::StorageResult::SUCCESS) {
        return false;
    }
    cfg_                           = updated;
    authFailureHalted_             = false;
    everConnectedWithCurrentCreds_ = true;
    consecutiveFailures_           = 0U;
    nextReconnectMs_               = 0UL;
    pushEvent(NetworkEventType::EVT_PROVISIONING_COMPLETED, clock_.millis());
    return true;
}

void WiFiManager::abortCandidateStaTest() {
    TV_WIFI_LOCK();
    candidateTestActive_    = false;
    candidateTestSucceeded_ = false;
    candidateTestFailed_    = false;
    driver_.disconnectSta();
    staState_ = StaLinkState::STA_IDLE;
}

NetworkCommandResult WiFiManager::requestAsyncScan() {
    TV_WIFI_LOCK();
    const hal::TimeMs nowMs = clock_.millis();
    if (state_ == NetworkState::NET_DISABLED) {
        return {NetworkCommandResultCode::RES_REJECTED_STATE, "wifi_disabled"};
    }
    if (lastScanMs_ != 0UL && (nowMs - lastScanMs_) < app_config::WIFI_MIN_SCAN_INTERVAL_MS) {
        scanStatus_ = ScanStatus::SCAN_RATE_LIMITED;
        return {NetworkCommandResultCode::RES_REJECTED_RATE_LIMITED, "scan_rate_limit"};
    }
    lastScanMs_ = nowMs;
    scanStatus_ = ScanStatus::SCAN_IN_PROGRESS;
    if (!driver_.startAsyncScan()) {
        scanStatus_ = ScanStatus::SCAN_FAILED;
        return {NetworkCommandResultCode::RES_FAILED, "scan_start_err"};
    }
    if (apState_ == ApLinkState::AP_OFF && staState_ != StaLinkState::STA_CONNECTED) {
        state_ = NetworkState::NET_SCANNING;
    }
    return {NetworkCommandResultCode::RES_ACCEPTED, "scan_started"};
}

size_t WiFiManager::getCachedScanResults(ScannedNetworkInfo* outBuf, size_t maxResults) const {
    TV_WIFI_LOCK();
    if (outBuf == nullptr || maxResults == 0U) {
        return 0U;
    }
    const size_t n = (cachedScanCount_ < maxResults) ? cachedScanCount_ : maxResults;
    for (size_t i = 0U; i < n; ++i) {
        outBuf[i] = cachedScans_[i];
    }
    return n;
}

storage::StorageResult WiFiManager::resetNetworkConfiguration() {
    TV_WIFI_LOCK();
    driver_.disconnectSta();
    driver_.stopSoftAp();
    const storage::StorageResult st = configStore_.resetNetworkConfig();
    cfg_                            = NetworkConfiguration::createDefault(identity_.getHostname());
    staState_                       = StaLinkState::STA_IDLE;
    apState_                        = ApLinkState::AP_OFF;
    state_                          = NetworkState::NET_UNPROVISIONED;
    consecutiveFailures_            = 0U;
    authFailureHalted_              = false;
    everConnectedWithCurrentCreds_  = false;
    nextReconnectMs_                = 0UL;
    linkMismatchStartMs_            = 0UL;
    internetKnown_                  = false;
    internetVerified_               = false;
    refreshAvailability();
    return st;
}

NetworkCommandResult WiFiManager::executeCommand(const NetworkCommand& cmd) {
    TV_WIFI_LOCK();
    const hal::TimeMs nowMs = clock_.millis();
    if (!cmd.authorized) {
        return {NetworkCommandResultCode::RES_REJECTED_UNAUTHORIZED, "unauthorized"};
    }
    if (cmd.expiresAtMs != 0UL && static_cast<int32_t>(nowMs - cmd.expiresAtMs) > 0) {
        return {NetworkCommandResultCode::RES_REJECTED_EXPIRED, "cmd_expired"};
    }

    switch (cmd.type) {
        case NetworkCommandType::DISABLE_WIFI:
            cfg_.operatingMode = WiFiOperatingMode::WIFI_DISABLED;
            ++cfg_.networkConfigRevision;
            configStore_.save(cfg_);
            driver_.disconnectSta();
            driver_.stopSoftAp();
            driver_.setMode(WiFiOperatingMode::WIFI_DISABLED);
            state_    = NetworkState::NET_DISABLED;
            staState_ = StaLinkState::STA_OFF;
            apState_  = ApLinkState::AP_OFF;
            refreshAvailability();
            return {NetworkCommandResultCode::RES_ACCEPTED, "wifi_disabled"};

        case NetworkCommandType::ENABLE_WIFI:
            cfg_.operatingMode = cfg_.hasStaCredentials ? WiFiOperatingMode::STATION
                                                        : WiFiOperatingMode::ACCESS_POINT;
            if (cfg_.operatingMode == WiFiOperatingMode::ACCESS_POINT) {
                cfg_.apPolicy = ApAvailabilityPolicy::EXPLICIT_LOCAL_AP;
            }
            ++cfg_.networkConfigRevision;
            configStore_.save(cfg_);
            init();
            return {NetworkCommandResultCode::RES_ACCEPTED, "wifi_enabled"};

        case NetworkCommandType::SET_WIFI_MODE:
            if (cmd.ssid[0] != '\0' || cmd.password[0] != '\0') {
                if (!NetworkConfigStore::validateStaCredentials(cmd.ssid, cmd.password)) {
                    return {NetworkCommandResultCode::RES_REJECTED_INVALID_ARG, "invalid_creds"};
                }
                strncpy(cfg_.staSsid, cmd.ssid, sizeof(cfg_.staSsid) - 1U);
                cfg_.staSsid[sizeof(cfg_.staSsid) - 1U] = '\0';
                strncpy(cfg_.staPassword, cmd.password, sizeof(cfg_.staPassword) - 1U);
                cfg_.staPassword[sizeof(cfg_.staPassword) - 1U] = '\0';
                cfg_.hasStaCredentials = true;
                authFailureHalted_     = false;
                consecutiveFailures_   = 0U;
            }
            cfg_.operatingMode = cmd.targetMode;
            if (cmd.targetMode == WiFiOperatingMode::ACCESS_POINT ||
                cmd.targetMode == WiFiOperatingMode::AP_STATION) {
                cfg_.apPolicy = ApAvailabilityPolicy::EXPLICIT_LOCAL_AP;
            } else if (cmd.targetMode == WiFiOperatingMode::STATION) {
                cfg_.apPolicy = ApAvailabilityPolicy::NEVER_AUTO_AP;
            } else {
                cfg_.apPolicy = ApAvailabilityPolicy::PROVISIONING_ONLY;
            }
            ++cfg_.networkConfigRevision;
            configStore_.save(cfg_);
            init();
            return {NetworkCommandResultCode::RES_ACCEPTED, "mode_updated"};

        case NetworkCommandType::START_SCAN:
            return requestAsyncScan();

        case NetworkCommandType::CONNECT_NETWORK: {
            if (!NetworkConfigStore::validateStaCredentials(cmd.ssid, cmd.password)) {
                return {NetworkCommandResultCode::RES_REJECTED_INVALID_ARG, "invalid_creds"};
            }
            const WiFiOperatingMode nextMode =
                (cfg_.operatingMode == WiFiOperatingMode::AP_STATION)
                    ? WiFiOperatingMode::AP_STATION
                    : WiFiOperatingMode::STATION;
            strncpy(cfg_.staSsid, cmd.ssid, sizeof(cfg_.staSsid) - 1U);
            cfg_.staSsid[sizeof(cfg_.staSsid) - 1U] = '\0';
            strncpy(cfg_.staPassword, cmd.password, sizeof(cfg_.staPassword) - 1U);
            cfg_.staPassword[sizeof(cfg_.staPassword) - 1U] = '\0';
            cfg_.hasStaCredentials = true;
            cfg_.operatingMode     = nextMode;
            ++cfg_.networkConfigRevision;
            configStore_.save(cfg_);
            authFailureHalted_             = false;
            everConnectedWithCurrentCreds_ = false;
            consecutiveFailures_           = 0U;
            nextReconnectMs_               = 0UL;
            state_                         = NetworkState::NET_CONNECTING;
            staState_                      = StaLinkState::STA_CONNECTING;
            connectStartMs_                = nowMs;
            driver_.setMode(nextMode);
            driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                    cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
            return {NetworkCommandResultCode::RES_ACCEPTED, "connecting"};
        }

        case NetworkCommandType::DISCONNECT_NETWORK:
            lastDisconnectReason_      = WiFiDisconnectReason::REASON_USER_REQUESTED;
            lastDisconnectIntentional_ = true;
            driver_.disconnectSta();
            state_    = NetworkState::NET_DISCONNECTED;
            staState_ = StaLinkState::STA_DISCONNECTED;
            refreshAvailability();
            return {NetworkCommandResultCode::RES_ACCEPTED, "disconnected"};

        case NetworkCommandType::RECONNECT_NETWORK:
            if (!cfg_.hasStaCredentials) {
                return {NetworkCommandResultCode::RES_REJECTED_STATE, "no_creds"};
            }
            authFailureHalted_   = false;
            consecutiveFailures_ = 0U;
            nextReconnectMs_     = 0UL;
            state_               = NetworkState::NET_CONNECTING;
            staState_            = StaLinkState::STA_CONNECTING;
            connectStartMs_      = nowMs;
            driver_.setMode(WiFiOperatingMode::STATION);
            driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                    cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
            return {NetworkCommandResultCode::RES_ACCEPTED, "reconnecting"};

        case NetworkCommandType::RESET_NETWORK_CONFIGURATION:
            resetNetworkConfiguration();
            return {NetworkCommandResultCode::RES_ACCEPTED, "net_reset"};

        default:
            return {NetworkCommandResultCode::RES_REJECTED_INVALID_ARG, "unsupported_cmd"};
    }
}

void WiFiManager::setInternetStatus(bool verified, bool known) {
    TV_WIFI_LOCK();
    internetKnown_    = known;
    internetVerified_ = verified;
    refreshAvailability();
}

void WiFiManager::setTimeSyncTelemetry(timesvc::TimeValidity validity, uint64_t lastEpochSec,
                                       uint32_t syncAgeSec) {
    TV_WIFI_LOCK();
    timeValidity_         = validity;
    lastTimeSyncEpochSec_ = lastEpochSec;
    timeSyncAgeSec_       = syncAgeSec;
}

void WiFiManager::configureCoexistencePowerSave(bool bleActive) {
    TV_WIFI_LOCK();
    driver_.configureCoexistencePowerSave(bleActive);
}

NetworkTelemetrySnapshot WiFiManager::getTelemetrySnapshot() const {
    TV_WIFI_LOCK();
    NetworkTelemetrySnapshot t{};
    const hal::TimeMs nowMs   = clock_.millis();
    t.wifiEnabled             = (state_ != NetworkState::NET_DISABLED);
    t.configuredMode          = cfg_.operatingMode;
    t.apPolicy                = cfg_.apPolicy;
    t.networkState            = state_;
    t.staState                = staState_;
    t.apState                 = apState_;
    t.availability            = availability_;
    if (staState_ == StaLinkState::STA_CONNECTED || staState_ == StaLinkState::STA_CONNECTING ||
        staState_ == StaLinkState::STA_ASSOCIATED_NO_IP) {
        strncpy(t.connectedSsid, candidateTestActive_ ? candidateSsid_ : cfg_.staSsid,
                sizeof(t.connectedSsid) - 1U);
    }
    t.rssiDbm = driver_.getRssiDbm();
    driver_.getLocalIpStr(t.localIp, sizeof(t.localIp));
    driver_.getGatewayIpStr(t.gatewayIp, sizeof(t.gatewayIp));
    snprintf(t.apIp, sizeof(t.apIp), "%u.%u.%u.%u", cfg_.apIp[0], cfg_.apIp[1], cfg_.apIp[2],
             cfg_.apIp[3]);
    strncpy(t.hostname, identity_.getHostname(), sizeof(t.hostname) - 1U);
    strncpy(t.apSsid, identity_.getApSsid(), sizeof(t.apSsid) - 1U);

    t.apClientCount           = driver_.getSoftApClientCount();
    t.connectionDurationSec   = (staState_ == StaLinkState::STA_CONNECTED)
                                    ? ((nowMs - connectedSinceMs_) / 1000UL)
                                    : 0UL;
    t.reconnectCount          = reconnectCount_;
    t.consecutiveFailures     = consecutiveFailures_;
    t.lastDisconnectReason    = lastDisconnectReason_;
    t.provisioningActive      = (apState_ == ApLinkState::AP_PROVISIONING_ACTIVE);
    t.provisioningRemainingSec = provRemainingSec_;
    t.mdnsActive              = mdnsActive_;

    t.timeValidity            = timeValidity_;
    t.lastTimeSyncEpochSec    = lastTimeSyncEpochSec_;
    t.timeSyncAgeSec          = timeSyncAgeSec_;
    t.timezoneOffsetMinutes   = cfg_.timezoneOffsetMinutes;
    t.scanStatus              = scanStatus_;
    t.cachedScanCount         = static_cast<uint8_t>(cachedScanCount_);
    t.networkTaskHealthy      = initialized_;
    t.networkConfigRevision   = cfg_.networkConfigRevision;
    t.snapshotSequence        = ++snapSeq_;

    t.lastRawDisconnectCode      = lastRawDisconnectCode_;
    t.lastDisconnectIntentional  = lastDisconnectIntentional_;
    t.lastConnectionDurationSec  = lastConnectionDurationSec_;
    t.unexpectedDisconnectCount  = unexpectedDisconnectCount_;
    t.intentionalDisconnectCount = intentionalDisconnectCount_;
    if ((state_ == NetworkState::NET_RECONNECT_WAIT ||
         (state_ == NetworkState::NET_CONNECTION_FAILED && nextReconnectMs_ != 0UL)) &&
        static_cast<int32_t>(nextReconnectMs_ - nowMs) > 0) {
        t.nextReconnectDelaySec = (nextReconnectMs_ - nowMs) / 1000UL;
    } else {
        t.nextReconnectDelaySec = 0UL;
    }
    t.staChannel = driver_.getStaChannel();
    return t;
}

}  // namespace network
}  // namespace tankview
