#ifndef TANKVIEW_API_ROUTER_H
#define TANKVIEW_API_ROUTER_H

#include <stddef.h>
#include <stdint.h>

#include "ApiTypes.h"
#include "AuthTypes.h"
#include "EnergyEstimator.h"
#include "HistoricalRecord.h"
#include "feature_config.h"

namespace tankview {
namespace hal { class IClock; }
namespace identity { class DeviceIdentityService; }
namespace telemetry { class TelemetryService; }
namespace commands { class CommandGateway; }
namespace security { class SecurityMiddleware; }
namespace ratelimit {
class RateLimiter;
enum class RateLimitCategory : uint8_t;
}
namespace sensors { class SensorManager; }
namespace config { class SensorConfigurationService; }
namespace pump { class PumpController; }
namespace safety { class SafetyManager; }
namespace storage {
class StorageManager;
class FactoryResetManager;
}
namespace ota { class FirmwareUpdateManager; }
namespace prediction { class PredictionEngine; }
namespace network { class WiFiManager; }
namespace timesvc { class TimeService; }
namespace syshealth { class SystemHealthMonitor; }
namespace tasks { class TaskManager; }
namespace auth { class AuthenticationManager; }
namespace resources {
class ResourceManager;
class ApplicationCoordinator;
}
namespace ble { class BleManager; }
namespace maintenance { class PredictiveMaintenanceEngine; }
namespace display { class DisplayManager; }

namespace api {

struct ApiServiceDeps {
    const hal::IClock*                        clock;
    const identity::DeviceIdentityService*    identity;
    telemetry::TelemetryService*              telemetry;
    commands::CommandGateway*                 commandGateway;
    security::SecurityMiddleware*             security;
    ratelimit::RateLimiter*                   rateLimiter;
    const sensors::SensorManager*             sensorManager;
    const config::SensorConfigurationService* configService;
    const pump::PumpController*               pumpController;
    const safety::SafetyManager*              safetyManager;
    storage::StorageManager*                  storageManager;
    const prediction::PredictionEngine*       predictionEngine;
    const network::WiFiManager*               wifiManager;
    const timesvc::TimeService*               timeService;
    const syshealth::SystemHealthMonitor*     systemHealth;
    const tasks::TaskManager*                 taskManager;
    auth::AuthenticationManager*              authManager;
    resources::ResourceManager*               resourceManager;
    resources::ApplicationCoordinator*        appCoordinator;
    ble::BleManager*                          bleManager;
    maintenance::PredictiveMaintenanceEngine* maintenanceEngine;
    ota::FirmwareUpdateManager*               firmwareUpdate;
    storage::FactoryResetManager*             factoryReset;
    display::DisplayManager*                  displayManager;
};

// Centralized /api/v1 REST router, request validator & 41-endpoint dispatcher (Phase 9 Sec 5-22).
// Uses forward declarations in header to keep build dependency graph shallow & fast!
class ApiRouter {
public:
    explicit ApiRouter(const ApiServiceDeps& deps);

    void handleRequest(const ApiRequest& req, ApiResponse& resp);

    bool isCalibrationSessionActive() const;
#if !ENABLE_WEB_READONLY_MONITOR
    const CalibrationSession& getCalibrationSession() const { return calSession_; }
#endif

    uint32_t getTotalRequests() const { return totalRequests_; }
    uint32_t getValidationErrors() const { return validationErrors_; }

private:
    bool ensureAuthAndRate(const ApiRequest& req, ApiResponse& resp,
                           security::EndpointAccessLevel level, bool isMutation,
                           ratelimit::RateLimitCategory rlCat, security::AuthContext& outAuth);
    bool validateJsonBody(const ApiRequest& req, ApiResponse& resp, const char* reqId);
    bool checkConfigRevision(const char* body, size_t bodyLen, ApiResponse& resp,
                             const char* reqId, uint32_t& outRev) const;
    uint32_t getCurrentConfigRevision() const;

    void handleGetDevice(const ApiRequest& req, ApiResponse& resp);
    void handleGetCapabilities(const ApiRequest& req, ApiResponse& resp);
    void handleGetStatus(const ApiRequest& req, ApiResponse& resp);
    void handleGetPublicHome(const ApiRequest& req, ApiResponse& resp);
    void handleGetPublicStatus(const ApiRequest& req, ApiResponse& resp);
    void handleGetDisplayConfig(const ApiRequest& req, ApiResponse& resp);
    void handlePutDisplayConfig(const ApiRequest& req, ApiResponse& resp,
                                const security::AuthContext& auth);

    void handleGetSensors(const ApiRequest& req, ApiResponse& resp);
    void handleGetSensorsStatus(const ApiRequest& req, ApiResponse& resp);
    void handleGetSensorsSelection(const ApiRequest& req, ApiResponse& resp);
    void handlePutSensorsSelection(const ApiRequest& req, ApiResponse& resp,
                                   const security::AuthContext& auth);

    void handleGetPumpStatus(const ApiRequest& req, ApiResponse& resp);
    void handleGetPumpConfig(const ApiRequest& req, ApiResponse& resp);
    void handlePostPumpStart(const ApiRequest& req, ApiResponse& resp,
                             const security::AuthContext& auth);
    void handlePostPumpStop(const ApiRequest& req, ApiResponse& resp,
                            const security::AuthContext& auth);
    void handlePutPumpMode(const ApiRequest& req, ApiResponse& resp,
                           const security::AuthContext& auth);
    void handlePatchPumpConfig(const ApiRequest& req, ApiResponse& resp,
                               const security::AuthContext& auth);
    void handleGetCommandById(const ApiRequest& req, ApiResponse& resp, const char* cmdId);

    void handleGetConfig(const ApiRequest& req, ApiResponse& resp);
    void handleGetConfigBackup(const ApiRequest& req, ApiResponse& resp);
    void handlePatchConfig(const ApiRequest& req, ApiResponse& resp,
                           const security::AuthContext& auth);
    void handleGetEnergyConfig(const ApiRequest& req, ApiResponse& resp);
    void handlePatchEnergyConfig(const ApiRequest& req, ApiResponse& resp);
    void handleGetAnalyticsSummary(const ApiRequest& req, ApiResponse& resp);
    void handleGetExport(const ApiRequest& req, ApiResponse& resp,
                         storage::HistoricalRecordType type);
    void handleGetCalibrationAll(const ApiRequest& req, ApiResponse& resp);
    void handleGetCalibrationPreview(const ApiRequest& req, ApiResponse& resp);
    void handleGetCalibrationSensor(const ApiRequest& req, ApiResponse& resp, const char* sensor);
    void handlePostCalibrationStart(const ApiRequest& req, ApiResponse& resp);
    void handlePostCalibrationSample(const ApiRequest& req, ApiResponse& resp);
    void handlePostCalibrationCommit(const ApiRequest& req, ApiResponse& resp);
    void handlePostCalibrationCancel(const ApiRequest& req, ApiResponse& resp);

    void handleGetSafetyStatus(const ApiRequest& req, ApiResponse& resp);
    void handleGetSafetyCapabilities(const ApiRequest& req, ApiResponse& resp);
    void handleGetFaults(const ApiRequest& req, ApiResponse& resp);
    void handleGetFaultById(const ApiRequest& req, ApiResponse& resp, uint32_t faultId);
    void handlePostFaultAck(const ApiRequest& req, ApiResponse& resp,
                            const security::AuthContext& auth);
    void handlePostFaultReset(const ApiRequest& req, ApiResponse& resp,
                              const security::AuthContext& auth);

    void handleGetHistory(const ApiRequest& req, ApiResponse& resp,
                          storage::HistoricalRecordType type);
    void handleGetStatistics(const ApiRequest& req, ApiResponse& resp, const char* category);
    void handleGetPredictions(const ApiRequest& req, ApiResponse& resp, const char* subPath);
    void handlePostPredictionsReset(const ApiRequest& req, ApiResponse& resp,
                                    const security::AuthContext& auth);
    void handleGetNetworkStatus(const ApiRequest& req, ApiResponse& resp);
    void handleGetNetworkConfig(const ApiRequest& req, ApiResponse& resp);
    void handleGetNetworkScan(const ApiRequest& req, ApiResponse& resp);
    void handlePostNetworkScan(const ApiRequest& req, ApiResponse& resp,
                               const security::AuthContext& auth);
    void handlePostNetworkReconnect(const ApiRequest& req, ApiResponse& resp,
                                    const security::AuthContext& auth);
    void handlePutNetworkMode(const ApiRequest& req, ApiResponse& resp,
                              const security::AuthContext& auth);
    void handleGetSystemHealth(const ApiRequest& req, ApiResponse& resp);
    void handleGetSystemTasks(const ApiRequest& req, ApiResponse& resp);
    void handleGetSystemStorage(const ApiRequest& req, ApiResponse& resp);
    void handleGetSystemTime(const ApiRequest& req, ApiResponse& resp);
    void handleGetSystemResources(const ApiRequest& req, ApiResponse& resp);
    void handleGetSystemProfile(const ApiRequest& req, ApiResponse& resp);
    void handlePutSystemProfile(const ApiRequest& req, ApiResponse& resp);

    // Phase 10 Authentication, User Management, Recovery & Audit routes (ApiAuthRoutes.cpp)
    bool dispatchAuthAndUserRoutes(const char* sub, const ApiRequest& req, ApiResponse& resp);
    bool dispatchDiagnosticsAndMaintenanceRoutes(const char* sub, const ApiRequest& req,
                                                 ApiResponse& resp);
    bool dispatchFirmwareAndSecurityRoutes(const char* sub, const ApiRequest& req,
                                           ApiResponse& resp);
public:
    // Called by Esp32HttpServerTransport dedicated streaming handler for POST /api/v1/firmware/upload
    bool handleStreamingFirmwareChunk(const security::RequestIdentity& id, size_t totalBytes,
                                      const uint8_t* chunk, size_t chunkLen, bool isFirst,
                                      bool isLast, uint16_t& outHttpStatus, char* outJson,
                                      size_t outJsonCap);
private:
    void handleGetAuthStatus(const ApiRequest& req, ApiResponse& resp);
    void handleGetAuthSetupStatus(const ApiRequest& req, ApiResponse& resp);
    void handlePostAuthSetup(const ApiRequest& req, ApiResponse& resp);
    void handlePostAuthLogin(const ApiRequest& req, ApiResponse& resp);
    void handlePostAuthLogout(const ApiRequest& req, ApiResponse& resp,
                              const security::AuthContext& auth);
    void handleGetAuthSession(const ApiRequest& req, ApiResponse& resp,
                              const security::AuthContext& auth);
    void handleGetAuthMe(const ApiRequest& req, ApiResponse& resp,
                         const security::AuthContext& auth);
    void handleGetAuthCsrf(const ApiRequest& req, ApiResponse& resp,
                           const security::AuthContext& auth);
    void handlePostAuthWsTicket(const ApiRequest& req, ApiResponse& resp,
                                const security::AuthContext& auth);
    void handlePostAuthPasswordChange(const ApiRequest& req, ApiResponse& resp,
                                      const security::AuthContext& auth);
    void handleGetAuthSessions(const ApiRequest& req, ApiResponse& resp,
                               const security::AuthContext& auth);
    void handleDeleteAuthSession(const ApiRequest& req, ApiResponse& resp,
                                 const security::AuthContext& auth, const char* targetSessionId);
    void handlePostAuthRecovery(const ApiRequest& req, ApiResponse& resp);
    void handlePostAuthOwnershipTransfer(const ApiRequest& req, ApiResponse& resp);
#if ENABLE_MULTI_USER_MANAGEMENT
    void handleGetUsers(const ApiRequest& req, ApiResponse& resp);
    void handlePostUsers(const ApiRequest& req, ApiResponse& resp,
                         const security::AuthContext& auth);
    void handleGetUserById(const ApiRequest& req, ApiResponse& resp, uint32_t targetId);
    void handlePatchUserById(const ApiRequest& req, ApiResponse& resp,
                             const security::AuthContext& auth, uint32_t targetId);
    void handleDeleteUserById(const ApiRequest& req, ApiResponse& resp,
                              const security::AuthContext& auth, uint32_t targetId);
    void handlePostUserPasswordReset(const ApiRequest& req, ApiResponse& resp,
                                     const security::AuthContext& auth, uint32_t targetId);
    void handlePostUserSessionsRevoke(const ApiRequest& req, ApiResponse& resp,
                                      const security::AuthContext& auth, uint32_t targetId);
#endif
    void handleGetSecurityAudit(const ApiRequest& req, ApiResponse& resp);

    ApiServiceDeps                    deps_;
#if !ENABLE_WEB_READONLY_MONITOR
    CalibrationSession                calSession_;
    uint32_t                          calSessionSeq_;
    stats::EnergyEstimationConfig     energyConfig_;
    storage::HistoricalRecordEnvelope histChunk_[5];
#endif
    uint32_t                          totalRequests_;
    uint32_t                          validationErrors_;
};

}  // namespace api
}  // namespace tankview

#endif  // TANKVIEW_API_ROUTER_H
