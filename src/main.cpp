#include <Arduino.h>
#include <esp_bt.h>
#include <esp_task_wdt.h>

#include "feature_config.h"
#include "ApiRouter.h"
#include "ApplicationCoordinator.h"
#include "AuthenticationManager.h"
#if ENABLE_BLE
#include "BleManager.h"
#endif
#include "ButtonManager.h"
#include "CaptivePortal.h"
#include "CommandGateway.h"
#include "ConfigurationMigrationManager.h"
#include "DeviceIdentity.h"
#include "DisplayManager.h"
#include "DryRunProtectionInterface.h"
#include "Esp32BoardHal.h"
#include "Esp32HttpServerTransport.h"
#include "Esp32OtaPartitionAdapter.h"
#include "CryptoRng.h"
#include "Esp32SystemHealthProvider.h"
#include "Esp32WiFiDriver.h"
#include "FactoryResetManager.h"
#include "FirmwareUpdateManager.h"
#include "FloatSwitch/FloatSwitchSensor.h"
#include "ProductionLogger.h"
#include "HardwareCapabilityRegistry.h"
#include "HardwareInitManager.h"
#include "IndicatorController.h"
#include "InterCoreCommunication.h"
#include "LittleFsAdapter.h"
#include "MdnsService.h"
#include "MenuManager.h"
#include "ModelPersistenceService.h"
#include "NetworkConfigStore.h"
#if ENABLE_BLE
#include "NimBleTransport.h"
#endif
#include "NtpSyncManager.h"
#include "NvsConfigurationStorage.h"
#include "NvsKeyValueStore.h"
#include "PredictionEngine.h"
#if ENABLE_EXTENDED_DIAGNOSTICS
#include "PredictiveMaintenanceEngine.h"
#endif
#include "PressureHX710/PressureHx710Sensor.h"
#include "ProvisioningManager.h"
#include "PumpController.h"
#include "PumpFeedbackInterface.h"
#include "RateLimiter.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "ResourceManager.h"
#include "SafetyManager.h"
#include "SecurityMiddleware.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#if !TANKVIEW_PROD_BUILD
#include "SensorSerialDiagnostics.h"
#endif
#include "St7567U8g2Display.h"
#include "StaticFileServer.h"
#include "StorageManager.h"
#include "SystemHealthMonitor.h"
#include "TaskManager.h"
#include "TelemetryService.h"
#include "TimeService.h"
#include "WebServerManager.h"
#include "WebSocketManager.h"
#include "WiFiManager.h"
#include "app_config.h"
#include "board_config.h"
#include "version.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::display;
using namespace tankview::sensors;
using namespace tankview::storage;
using namespace tankview::timesvc;
using namespace tankview::safety;
using namespace tankview::fault;
using namespace tankview::pump;
using namespace tankview::config;
using namespace tankview::ui;
using namespace tankview::diagnostics;
using namespace tankview::syshealth;
using namespace tankview::prediction;
using namespace tankview::tasks;
using namespace tankview::identity;
using namespace tankview::network;
using namespace tankview::provisioning;
using namespace tankview::security;
using namespace tankview::ratelimit;
#if ENABLE_BLE
using namespace tankview::ble;
#endif
#if ENABLE_EXTENDED_DIAGNOSTICS
using namespace tankview::maintenance;
#endif
using namespace tankview::commands;
using namespace tankview::telemetry;
using namespace tankview::staticfiles;
using namespace tankview::api;
using namespace tankview::ws;
using namespace tankview::webserver;
using namespace tankview::auth;
using namespace tankview::resources;
using namespace tankview::ota;

namespace {

Esp32Clock gClock;
Esp32Gpio gGpio;
Esp32I2cBus gLcdI2cBus;
Esp32Adc gAdc;
Esp32Hx710Bus gHx710Bus;
Esp32Watchdog gWatchdog;

// Phase 8 safety invariant: physical relay (GPIO25) remains strictly OFF &
// safety-locked OFF pending complete hardware safety protection & Phase 18
// bench commissioning sign-off.
Esp32Relay gPumpRelay(board_config::PUMP_RELAY_PIN,
                      board_config::PUMP_RELAY_ACTIVE_HIGH,
                      true /* safetyLockedOff */);

ButtonManager gButtonManager(gGpio, gClock);
IndicatorController gIndicators(gGpio, gClock);
St7567U8g2Display gDisplay(gLcdI2cBus, gClock, board_config::LCD_I2C_ADDR_7BIT,
                           board_config::LCD_CONTRAST_DEFAULT);

HardwareCapabilityRegistry gCapabilityRegistry;
HardwareInitManager gHardwareInitManager(gCapabilityRegistry);

Esp32SystemHealthProvider gSysHealthProvider;
SystemHealthMonitor gSysHealthMonitor(gSysHealthProvider, gClock, &gWatchdog);
ResourceManager gResourceManager(gSysHealthProvider, gClock);
ApplicationCoordinator gAppCoordinator(gResourceManager);

UnavailableDryRunProvider gDryRunProvider;
UnavailablePumpFeedbackProvider gFeedbackProvider;

NvsKeyValueStore gKvStore;
LittleFsAdapter gDataFs(app_config::STORAGE_DATAFS_MOUNT_POINT,
                        app_config::STORAGE_DATAFS_LABEL);
TimeService gTimeService(gClock, &gKvStore);
StorageManager gStorageManager(gKvStore, gDataFs, gClock, gTimeService);

ModelPersistenceService gModelPersistence(gDataFs, &gKvStore);
PredictionEngine gPredictionEngine(gClock, &gTimeService,
                                   &gStorageManager.getLearningRepository(),
                                   &gModelPersistence);

// Phase 8 Connectivity & Provisioning stack (owned exclusively by Core 0
// NetworkTask)
DeviceIdentityService gDeviceIdentity;
NetworkConfigStore gNetworkConfigStore(gKvStore);
Esp32WiFiDriver gWiFiDriver;
WiFiManager gWiFiManager(gWiFiDriver, gClock, gDeviceIdentity,
                         gNetworkConfigStore);
ProvisioningManager gProvisioningManager(gWiFiManager, gNetworkConfigStore,
                                         gDeviceIdentity, gClock);
CaptivePortal gCaptivePortal(gProvisioningManager, gWiFiManager,
                             gDeviceIdentity);
Esp32MdnsProvider gMdnsProvider;
MdnsService gMdnsService(gMdnsProvider);
Esp32NtpProvider gNtpProvider;
NtpSyncManager gNtpSyncManager(gNtpProvider, gTimeService, gClock);

PressureHx710Sensor gPressureSensor(1U, gHx710Bus, gClock,
                                    MeasurementSource::MEASURED);
ResistiveReedSensor gReedSensor(2U, gAdc, gClock, MeasurementSource::MEASURED);
FloatSwitchSensor gFloatSensor(3U, gGpio, gClock, MeasurementSource::MEASURED);
SensorManager gSensorManager(gClock);

NvsConfigurationStorage gConfigStorage;
SafetyManager gSafetyManager(gClock, gSensorManager, &gSysHealthMonitor,
                             &gDryRunProvider, &gFeedbackProvider,
                             &gCapabilityRegistry, false /* production */);
PumpController gPumpController(gPumpRelay, gClock, gSensorManager,
                               gSafetyManager, true /* isPhysicalRelay */);
SensorConfigurationService gConfigService(gSensorManager, gPumpController,
                                          gConfigStorage, &gIndicators);

DisplayManager gDisplayManager(gDisplay, gClock, &gCapabilityRegistry);
MenuManager gMenuManager(gSensorManager, gPumpController, gConfigService,
                         gClock);
#if !TANKVIEW_PROD_BUILD
SensorSerialDiagnostics gSerialDiag(app_config::SENSOR_SERIAL_DIAG_INTERVAL_MS);
#endif

InterCoreHub gInterCoreHub;
TaskManager gTaskManager(gClock, gInterCoreHub);

// Phase 9 & 10 Embedded REST API (/api/v1), WebSocket (/ws/v1), Local Auth &
// webui Static Files Production strictly uses LocalAuthProvider +
// TransportSecurityManager (NO plaintext downgrade, ZERO universal passwords,
// ZERO unauthenticated pump control!).
LittleFsAdapter gWebUiFs(app_config::STORAGE_WEBUI_MOUNT_POINT,
                         app_config::STORAGE_WEBUI_LABEL);
CredentialStore gCredentialStore(gKvStore);
PasswordHasher gPasswordHasher(app_config::AUTH_PBKDF2_PROD_ITERATIONS, false);
UserManager gUserManager(gCredentialStore, gClock);
SessionManager gSessionManager(gClock, gUserManager);
LoginRateLimiter gLoginRateLimiter(gClock);
PhysicalAuthorizationService gPhysicalAuth(gClock);
SecurityAuditService gSecurityAudit(gClock, &gTimeService);
TransportSecurityManager gTransportSec(&gKvStore,
                                       false /* strict production TLS */);
AuthenticationManager gAuthManager(gClock, gPasswordHasher, gUserManager,
                                   gSessionManager, gLoginRateLimiter,
                                   gPhysicalAuth, gSecurityAudit, gTransportSec,
                                   &gTimeService);
LocalAuthProvider gAuthProvider(gAuthManager);
SecurityMiddleware gSecurityMiddleware(gAuthProvider, gClock);
RateLimiter gRateLimiter(gClock);
CommandGateway gCommandGateway(gClock);
TelemetryService gTelemetryService(gClock, gInterCoreHub, gDeviceIdentity,
                                   &gTimeService);
StaticFileServer gStaticFileServer(&gWebUiFs);
#if ENABLE_EXTENDED_DIAGNOSTICS
PredictiveMaintenanceEngine gMaintenanceEngine(gClock, &gKvStore,
                                               &gResourceManager);
#endif
ProductionLogger gProdLogger;
ConfigurationMigrationManager gConfigMigration(gKvStore);
Esp32OtaPartitionAdapter gOtaPartitionAdapter;
FirmwareManifestValidator gOtaManifestValidator(&gKvStore);
FirmwareSignatureVerifier gOtaSignatureVerifier;
UpdateSafetyPolicy gOtaSafetyPolicy(&gPumpController, &gSafetyManager,
                                    &gResourceManager);
BootValidationManager gBootValidator(gOtaPartitionAdapter, &gKvStore);
FirmwareRecoveryManager gRecoveryManager(&gPumpController, &gSafetyManager,
                                         &gSecurityAudit);
FirmwareUpdateManager gFirmwareUpdateManager(
    gClock, gOtaPartitionAdapter, gOtaManifestValidator, gOtaSignatureVerifier,
    gOtaSafetyPolicy, gBootValidator, gRecoveryManager, &gPhysicalAuth,
    &gSecurityAudit, &gConfigMigration);
#if ENABLE_BLE
NimBleTransport gNimBleTransport;
BleManager gBleManager(
    BleServiceDependencies{&gClock, &gDeviceIdentity, &gTelemetryService,
                           &gCommandGateway, &gConfigService, &gStorageManager,
                           &gWiFiManager, &gProvisioningManager,
                           &gResourceManager,
#if ENABLE_EXTENDED_DIAGNOSTICS
                           &gMaintenanceEngine,
#else
                           nullptr,
#endif
                           &gFirmwareUpdateManager},
    gNimBleTransport, &gAuthManager, &gPhysicalAuth, &gSecurityAudit);
#endif
void onClearBleBondsForReset(void * /*ctx*/) {
#if ENABLE_BLE
  gBleManager.clearAllTrustedDevices(true);
#endif
}
void onResetLearnedModelsForReset(void * /*ctx*/) {
  gPredictionEngine.resetLearnedModels(ModelInvalidationReason::MANUAL_RESET);
}
FactoryResetManager gFactoryResetManager(FactoryResetDependencies{
    &gKvStore, &gStorageManager, &gConfigService, &gNetworkConfigStore,
    &gAuthManager, &gPhysicalAuth, &gSecurityAudit, &gTransportSec,
    &gDeviceIdentity, &gPumpController, &gSafetyManager,
    onClearBleBondsForReset, nullptr, onResetLearnedModelsForReset, nullptr});
ApiRouter gApiRouter(ApiServiceDeps{
    &gClock,          &gDeviceIdentity,     &gTelemetryService,
    &gCommandGateway, &gSecurityMiddleware, &gRateLimiter,
    &gSensorManager,  &gConfigService,      &gPumpController,
    &gSafetyManager,  &gStorageManager,     &gPredictionEngine,
    &gWiFiManager,    &gTimeService,        &gSysHealthMonitor,
    &gTaskManager,    &gAuthManager,        &gResourceManager,
    &gAppCoordinator,
#if ENABLE_BLE
    &gBleManager,
#else
    nullptr,
#endif
#if ENABLE_EXTENDED_DIAGNOSTICS
    &gMaintenanceEngine,
#else
    nullptr,
#endif
    &gFirmwareUpdateManager, &gFactoryResetManager, &gDisplayManager});
WebSocketManager gWsManager(gClock, gSecurityMiddleware, gRateLimiter);
Esp32HttpServerTransport gHttpTransport;
WebServerManager gWebServerManager(gHttpTransport, gApiRouter,
                                   gStaticFileServer, gWsManager,
                                   gTelemetryService, gCommandGateway,
                                   gWiFiManager, &gProvisioningManager,
                                   &gMdnsService, &gDeviceIdentity);

bool gBootConfigCorrupted = false;
bool gLastFloatKnown = false;
bool gLastFloatState = false;
hal::TimeMs gLastFloatChangeMs = 0U;
uint32_t gLastForwardedSessId = 0U;
uint32_t gControlSnapSeq = 0U;
uint32_t gActiveCalRev = 1U;
bool gMdnsStartedForIp = false;
bool gPostBootTaskHwmLogged = false;
hal::TimeMs gLastBenchDiagMs = 0U;
hal::TimeMs gLastWifiDiagMs = 0U;
bool gWifiDiagBaselineSet = false;
NetworkState gLastDiagNetState = NetworkState::NET_INITIALIZING;
StaLinkState gLastDiagStaState = StaLinkState::STA_OFF;
ApLinkState gLastDiagApState = ApLinkState::AP_OFF;
uint32_t gLastDiagUnexpDisc = 0UL;
uint32_t gLastDiagIntentDisc = 0UL;
bool gLastBleCoexActive = false;
OperatingProfile gLastAppliedProfile = OperatingProfile::LOCAL_WEB;
bool gOtaOptionalServicesPaused = false;
bool gLastPersistedLockout = false;

void onOtaPauseOptionalServices(void * /*ctx*/, bool pause) {
  gOtaOptionalServicesPaused = pause;
  if (pause) {
#if ENABLE_BLE
    if (gBleManager.getState() != BleLifecycleState::BLE_DISABLED) {
      gBleManager.shutdown();
    }
#endif
    gWsManager.disconnectAll();
    gProdLogger.log(LogLevel::WARN, LogCategory::OTA, gClock.millis() / 1000UL,
                    "ota_optional_services_paused");
  } else {
    gProdLogger.log(LogLevel::INFO, LogCategory::OTA, gClock.millis() / 1000UL,
                    "ota_optional_services_resumed");
  }
}

void onOwnershipTransferCleanup(void * /*ctx*/) {
#if ENABLE_BLE
  gBleManager.clearAllTrustedDevices(true);
#endif
  gNetworkConfigStore.resetNetworkConfig();
  gNetworkConfigStore.rotateDeviceApPassword();
  gTransportSec.clearTlsCredentials();
  gDeviceIdentity.clearCloudClaim(&gKvStore);
  gDeviceIdentity.resetHostnameToDefault();
  gKvStore.removeKey("tv_meta", "sync_seq");
  gProdLogger.log(LogLevel::WARN, LogCategory::AUTH, gClock.millis() / 1000UL,
                  "ownership_transfer_cleanup_done");
}

bool onFirmwareUploadStream(void * /*ctx*/, const RequestIdentity &id,
                            size_t totalBytes, const uint8_t *chunk,
                            size_t chunkLen, bool isFirst, bool isLast,
                            uint16_t &outHttpStatus, char *outJson,
                            size_t outJsonCap) {
  return gApiRouter.handleStreamingFirmwareChunk(id, totalBytes, chunk,
                                                 chunkLen, isFirst, isLast,
                                                 outHttpStatus, outJson,
                                                 outJsonCap);
}

const char *diagStaStateStr(StaLinkState s) {
  switch (s) {
  case StaLinkState::STA_OFF:
    return "OFF";
  case StaLinkState::STA_IDLE:
    return "IDLE";
  case StaLinkState::STA_CONNECTING:
    return "CONNECTING";
  case StaLinkState::STA_ASSOCIATED_NO_IP:
    return "ASSOC_NO_IP";
  case StaLinkState::STA_CONNECTED:
    return "CONNECTED";
  case StaLinkState::STA_DISCONNECTED:
    return "DISCONNECTED";
  case StaLinkState::STA_FAILED:
    return "FAILED";
  default:
    return "UNKNOWN";
  }
}

const char *diagApStateStr(ApLinkState s) {
  switch (s) {
  case ApLinkState::AP_OFF:
    return "OFF";
  case ApLinkState::AP_PROVISIONING_ACTIVE:
    return "PROV";
  case ApLinkState::AP_LOCAL_ACTIVE:
    return "LOCAL";
  default:
    return "UNKNOWN";
  }
}

// Lightweight, strictly secret-free Wi-Fi & coexistence diagnostic line.
// Runs ONLY on Core 0 NetworkTask; never logs Wi-Fi passwords or auth secrets.
void emitWifiDiagnostics(const char *trigger, hal::TimeMs nowMs) {
  const NetworkTelemetrySnapshot nt = gWiFiManager.getTelemetrySnapshot();
  const ResourceTelemetrySnapshot rs = gResourceManager.getSnapshot();
#if ENABLE_BLE
  const BleDiagnosticsSnapshot bs = gBleManager.getDiagnostics();
  const char *bleStateStr = bleLifecycleStateToStr(bs.state);
  const char *bleAdvStr = bs.advertising ? "Y" : "N";
  const unsigned bleConnCnt = static_cast<unsigned>(bs.connectedCount);
#else
  const char *bleStateStr = "COMPILED_OFF";
  const char *bleAdvStr = "N";
  const unsigned bleConnCnt = 0U;
#endif
  const WebServerDiagnostics ws = gWebServerManager.getDiagnostics();
  const char *discKind =
      (nt.lastDisconnectReason == WiFiDisconnectReason::REASON_NONE &&
       nt.lastRawDisconnectCode == 0U)
          ? "NONE"
          : (nt.lastDisconnectIntentional ? "INTENTIONAL" : "UNEXPECTED");

  Serial.printf(
      "[WIFI_DIAG] trig=%s up=%lus rst=%s | state=%s sta=%s ap=%s avail=%s "
      "ssid=%s ch=%u ip=%s rssi=%ddBm connDur=%lus prevDur=%lus | "
      "disc=%s raw=%u(%s) mapped=%s unexp=%lu intent=%lu reconn=%lu fails=%u "
      "backoff=%lus | prof=%s press=%s heap=%luB minHeap=%luB block=%luB | "
      "ble=%s(adv=%s,c=%u) web=%s(starts=%lu,stops=%lu,ws=%u)\n",
      trigger, static_cast<unsigned long>(nowMs / 1000UL),
      resetReasonToStr(gSysHealthMonitor.getResetReason()),
      networkStateToStr(nt.networkState), diagStaStateStr(nt.staState),
      diagApStateStr(nt.apState), availabilityToStr(nt.availability),
      nt.connectedSsid[0] != '\0' ? nt.connectedSsid : "-",
      static_cast<unsigned>(nt.staChannel), nt.localIp,
      static_cast<int>(nt.rssiDbm),
      static_cast<unsigned long>(nt.connectionDurationSec),
      static_cast<unsigned long>(nt.lastConnectionDurationSec), discKind,
      static_cast<unsigned>(nt.lastRawDisconnectCode),
      espWifiReasonToStr(nt.lastRawDisconnectCode),
      disconnectReasonToStr(nt.lastDisconnectReason),
      static_cast<unsigned long>(nt.unexpectedDisconnectCount),
      static_cast<unsigned long>(nt.intentionalDisconnectCount),
      static_cast<unsigned long>(nt.reconnectCount),
      static_cast<unsigned>(nt.consecutiveFailures),
      static_cast<unsigned long>(nt.nextReconnectDelaySec),
      operatingProfileToStr(rs.activeProfile),
      resourcePressureToStr(rs.pressureState),
      static_cast<unsigned long>(rs.freeInternalHeapBytes),
      static_cast<unsigned long>(rs.minFreeHeapBytes),
      static_cast<unsigned long>(rs.largestFreeBlockBytes),
      bleStateStr, bleAdvStr, bleConnCnt, ws.running ? "UP" : "DOWN",
      static_cast<unsigned long>(ws.startCount),
      static_cast<unsigned long>(ws.stopCount),
      static_cast<unsigned>(gWsManager.getActiveClientCount()));
}

const char *diagSensorTypeStr(SensorType t) {
  switch (t) {
  case SensorType::FLOAT_SWITCH:
    return "FLOAT_SWITCH";
  case SensorType::RESISTIVE_REED:
    return "RESISTIVE_REED";
  case SensorType::PRESSURE_HX710:
    return "PRESSURE_HX710";
  case SensorType::NONE:
  default:
    return "NONE";
  }
}

const char *diagSensorHealthStr(SensorHealthState h) {
  switch (h) {
  case SensorHealthState::HEALTHY:
    return "HEALTHY";
  case SensorHealthState::INITIALIZING:
    return "INITIALIZING";
  case SensorHealthState::CALIBRATION_REQUIRED:
    return "CALIBRATION_REQUIRED";
  case SensorHealthState::DEGRADED:
    return "DEGRADED";
  case SensorHealthState::SUSPECT:
    return "SUSPECT";
  case SensorHealthState::STALE:
    return "STALE";
  case SensorHealthState::FAULTY:
    return "FAULTY";
  case SensorHealthState::UNAVAILABLE:
    return "UNAVAILABLE";
  case SensorHealthState::UNCONFIGURED:
  default:
    return "UNCONFIGURED";
  }
}

void emitTaskStackDiagnostics(const char *tag,
                              const MulticoreDiagnosticsSnapshot &mcDiag) {
  Serial.printf("[%s] Multicore=%s Fallback=%s\n", tag,
                mcDiag.multicoreActive ? "ACTIVE" : "INACTIVE",
                mcDiag.taskInitFailureFallback ? "YES" : "NO");
  for (uint8_t i = 0U; i < static_cast<uint8_t>(TaskId::COUNT); ++i) {
    const TaskId tid = static_cast<TaskId>(i);
    const TaskSpec &spec = getTaskSpec(tid);
    const TaskRuntimeMetrics &m = mcDiag.tasks[i];
    Serial.printf(
        "[%s] Task=%s Core=%u Prio=%u Run=%s StackAlloc=%luB HwmFree=%luB "
        "Runs=%lu MaxUs=%lu Missed=%lu\n",
        tag, spec.name, static_cast<unsigned>(spec.coreAffinity),
        static_cast<unsigned>(spec.priority), m.running ? "YES" : "NO",
        static_cast<unsigned long>(spec.stackBytes),
        static_cast<unsigned long>(m.stackHighWaterFreeBytes),
        static_cast<unsigned long>(m.runCount),
        static_cast<unsigned long>(m.maxExecDurationUs),
        static_cast<unsigned long>(m.missedDeadlines));
  }
}

// Structured, secret-free startup diagnostic summary (all 30 required fields).
// NEVER prints Wi-Fi passwords, AP keys, password hashes, tokens, or passkeys.
void emitStartupDiagnostics(const HardwareInitReport &hwReport, bool tasksOk) {
  const ResourceTelemetrySnapshot rSnap = gResourceManager.getSnapshot();
  const SensorMeasurement &sMeas = gSensorManager.getActiveMeasurement();
  const PumpTelemetrySnapshot pTel = gPumpController.getTelemetrySnapshot();
  const SafetyTelemetrySnapshot sfTel = gSafetyManager.getTelemetrySnapshot();
  const PredictionTelemetrySnapshot prTel = gPredictionEngine.getTelemetry();
#if ENABLE_EXTENDED_DIAGNOSTICS
  const DiagnosticStatusSnapshot pmTel = gMaintenanceEngine.getStatusSnapshot();
  const char *maintHealthStr = healthIndicatorToStr(pmTel.overallHealth);
  const unsigned maintFindings = static_cast<unsigned>(pmTel.activeFindingCount);
  const char *maintBaseStr = baselineReadinessToStr(pmTel.pumpBaselineReadiness);
#else
  const char *maintHealthStr = "CORE_ONLY";
  const unsigned maintFindings = 0U;
  const char *maintBaseStr = "STRIPPED";
#endif
#if ENABLE_BLE
  const BleDiagnosticsSnapshot bleTel = gBleManager.getDiagnostics();
  const char *bootBleState = bleLifecycleStateToStr(bleTel.state);
  const char *bootBleAdv = bleTel.advertising ? "YES" : "NO";
  const unsigned bootBleConn = static_cast<unsigned>(bleTel.connectedCount);
  const unsigned bootBleBonds = static_cast<unsigned>(bleTel.bondCount);
  const unsigned bootBleMaxBonds = static_cast<unsigned>(bleTel.maxBonds);
#else
  const char *bootBleState = "COMPILED_OFF";
  const char *bootBleAdv = "NO";
  const unsigned bootBleConn = 0U;
  const unsigned bootBleBonds = 0U;
  const unsigned bootBleMaxBonds = 0U;
#endif
  const TransportSecurityStatus tlsSt = gTransportSec.getStatus();
  const MulticoreDiagnosticsSnapshot mcDiag = gTaskManager.getDiagnostics();

  const uint32_t dataTotal = gDataFs.isMounted() ? gDataFs.totalBytes() : 0UL;
  const uint32_t dataUsed = gDataFs.isMounted() ? gDataFs.usedBytes() : 0UL;
  const uint32_t webTotal = gWebUiFs.isMounted() ? gWebUiFs.totalBytes() : 0UL;
  const uint32_t webUsed = gWebUiFs.isMounted() ? gWebUiFs.usedBytes() : 0UL;

  Serial.println("========== TANKVIEW 2.0 STARTUP DIAGNOSTICS ==========");
  Serial.printf("[BOOT] Firmware=%s (%s) | DeviceID=%s | Host=%s.local\n",
                FW_VERSION_STRING, FW_PHASE_LABEL,
                gDeviceIdentity.getDeviceId(), gDeviceIdentity.getHostname());
  Serial.printf(
      "[BOOT] ResetReason=%s | Readiness=%s | Profile=%s | Pressure=%s\n",
      resetReasonToStr(gSysHealthMonitor.getResetReason()),
      systemReadinessToStr(gAppCoordinator.getReadiness()),
      operatingProfileToStr(rSnap.activeProfile),
      resourcePressureToStr(rSnap.pressureState));
  Serial.printf("[HW]   Model=%s Rev=%u CPU=%luMHz Cores=%u | Flash=%luB | "
                "AppPart=%luB | SketchBin=%luB\n",
                rSnap.chipModel, static_cast<unsigned>(rSnap.chipRevision),
                static_cast<unsigned long>(rSnap.cpuFreqMhz),
                static_cast<unsigned>(rSnap.chipCores),
                static_cast<unsigned long>(rSnap.physicalFlashBytes),
                static_cast<unsigned long>(rSnap.appPartitionBytes),
                static_cast<unsigned long>(rSnap.sketchSizeBytes));
  Serial.printf("[MEM]  StaticDRAM_BuildRef=123904/327680B(37.81%%) | "
                "FreeHeap=%luB | MinFreeHeap=%luB | LargestBlock=%luB | "
                "Frag=%u%% | PSRAM=%luB(free=%luB)\n",
                static_cast<unsigned long>(rSnap.freeInternalHeapBytes),
                static_cast<unsigned long>(rSnap.minFreeHeapBytes),
                static_cast<unsigned long>(rSnap.largestFreeBlockBytes),
                static_cast<unsigned>(rSnap.fragmentationPct),
                static_cast<unsigned long>(rSnap.psramSizeBytes),
                static_cast<unsigned long>(rSnap.freePsramBytes));
  const bool webHasIndex = gWebUiFs.isMounted() &&
                           (gWebUiFs.fileExists("/www/index.html.gz") ||
                            gWebUiFs.fileExists("/www/index.html"));
  Serial.printf(
      "[FS]   datafs(0x390000)=%s %lu/%luB | webui(0x360000)=%s %lu/%luB index=%s\n",
      gDataFs.isMounted() ? "MOUNTED" : "UNMOUNTED",
      static_cast<unsigned long>(dataUsed),
      static_cast<unsigned long>(dataTotal),
      gWebUiFs.isMounted() ? "MOUNTED" : "UNMOUNTED",
      static_cast<unsigned long>(webUsed),
      static_cast<unsigned long>(webTotal),
      webHasIndex ? "OK" : "MISSING");
  Serial.printf(
      "[SUB]  Sensor=%s Health=%s Valid=%s | GLCD=%s(ST7567@0x%02X)\n",
      diagSensorTypeStr(gConfigService.getPrimarySensor()),
      diagSensorHealthStr(sMeas.health), sMeas.measurementValid ? "YES" : "NO",
      hwReport.displayReady ? "READY" : "NOT_READY",
      static_cast<unsigned>(board_config::LCD_I2C_ADDR_7BIT));
  Serial.printf(
      "[SUB]  Pump=%s Mode=%s RelayLockedOff=YES RelayEnergized=%s | "
      "Safety=%s Lockout=%s ActiveFaults=%u\n",
      pumpStateToStr(pTel.pumpState), pumpModeToStr(pTel.operatingMode),
      gPumpRelay.isEnergized() ? "YES" : "NO",
      safetyStateToStr(sfTel.safetyState), sfTel.lockoutActive ? "YES" : "NO",
      static_cast<unsigned>(sfTel.activeFaultCount));
  Serial.printf("[SUB]  Prediction=%s ModelRev=%lu PhysPredPump=DISABLED | "
                "MaintHealth=%s ActiveFindings=%u BaseReady=%s\n",
                prTel.engineInitialized ? "READY" : "INIT",
                static_cast<unsigned long>(prTel.modelRevision),
                maintHealthStr, maintFindings, maintBaseStr);
  const NetworkConfiguration &bootNetCfg = gWiFiManager.getConfig();
  Serial.printf("[SUB]  WiFi=%s(Creds=%s SSID=%s) | BLE=%s(Adv=%s Conn=%u Bonds=%u/%u) | "
                "Web=%s(TLS=%s WS=%u)\n",
                networkStateToStr(gWiFiManager.getState()),
                bootNetCfg.hasStaCredentials ? "SAVED" : "NONE",
                bootNetCfg.hasStaCredentials ? bootNetCfg.staSsid : "-",
                bootBleState, bootBleAdv, bootBleConn, bootBleBonds, bootBleMaxBonds,
                gWebServerManager.isRunning() ? "RUNNING" : "STOPPED",
                transportModeToStr(tlsSt.mode),
                static_cast<unsigned>(gWsManager.getActiveClientCount()));
  emitTaskStackDiagnostics("TASKS", mcDiag);
  Serial.printf("[BOOT] StartupSummaryComplete TasksOk=%s\n",
                tasksOk ? "YES" : "NO");
  Serial.println("======================================================");
}

// Immediate shutdown callback on Core 1: ZERO locks, ZERO queues, ZERO
// flash/network/I2C I/O!
void onSafetyImmediateShutdown(void *ctx, const char *reason) {
  if (ctx != nullptr) {
    static_cast<PumpController *>(ctx)->emergencyStop(
        PumpCommandSource::SAFETY_MANAGER, reason);
  }
  gTaskManager.getTracker().setEmergencyShutdownLatencyUs(
      gSafetyManager.getLastShutdownLatencyUs());
}

void onNtpWallClockSynced(void * /*ctx*/, uint64_t /*epochSec*/) {
  // Notify Core 0 PredictionTask so 24h x 2 time-of-day consumption buckets
  // activate cleanly
  gTaskManager.notifyTask(TaskId::PREDICTION);
}

void serialWriteLine(const char *line) {
  if (line != nullptr) {
    Serial.println(line);
  }
}

void updateIndicatorFromSafetyAndPump() {
  const SafetyState sst = gSafetyManager.getSafetyState();
  const PumpState pst = gPumpController.getState();
  const bool commissioned = gStorageManager.getDeviceConfig().installationVerified;
  const bool pumpActive = gPumpController.isRelayCommandedOn();

  // During initial uncommissioned setup (before sensor wiring is verified) while the pump
  // is safely OFF, keep Red LED + GLCD alert + pump lockout active without endless beeping.
  gIndicators.setBuzzerEnabled(gStorageManager.getDeviceConfig().buzzerEnabled);
  gIndicators.setContinuousAlarmAllowed(commissioned || pumpActive);

  // Critical safety alarms always take priority; ordinary Wi-Fi status never
  // triggers pump faults
  if (sst == SafetyState::LOCKOUT || pst == PumpState::FAULT_LOCKOUT) {
    gIndicators.setBasePattern(IndicatorPattern::FAULT_LOCKOUT);
  } else if (sst == SafetyState::SHUTDOWN_REQUIRED ||
             gSafetyManager.getFaultManager().getHighestActiveSeverity() ==
                 FaultSeverity::CRITICAL) {
    gIndicators.setBasePattern(IndicatorPattern::CRITICAL_FAULT);
  } else if (gSensorManager.isSensorless() || sst == SafetyState::RESTRICTED ||
             sst == SafetyState::DEGRADED) {
    gIndicators.setBasePattern(IndicatorPattern::WARNING);
  } else if (pst == PumpState::RUNNING) {
    gIndicators.setBasePattern(IndicatorPattern::PUMP_START_ACCEPTED);
  } else if (pst == PumpState::COOLDOWN) {
    gIndicators.setBasePattern(IndicatorPattern::COOLDOWN);
  } else {
    gIndicators.setBasePattern(IndicatorPattern::NORMAL_OK);
  }
}

void enqueueHistoricalWorkFromControl(hal::TimeMs nowMs) {
  const SensorMeasurement &m = gSensorManager.getActiveMeasurement();
  const uint32_t cfgRev = gConfigService.getConfigRevision();
  const bool pumpOn = gPumpController.isRelayCommandedOn();

  if (m.sensorType == SensorType::FLOAT_SWITCH && m.measurementValid &&
      m.thresholdReached.hasValue() &&
      gStorageManager.getDeviceConfig().installationVerified) {
    const bool cur = m.thresholdReached.value;
    if (gLastFloatKnown && cur != gLastFloatState &&
        (nowMs - gLastFloatChangeMs) >= 5000UL) {
      StorageWorkItem wi{};
      wi.type = StorageWorkType::FLOAT_TRANSITION;
      wi.configRevision = cfgRev;
      wi.calibrationRevision = gActiveCalRev;
      wi.simulated = false;
      wi.quality = DataQuality::VALID;
      wi.floatTransition.previousState = gLastFloatState;
      wi.floatTransition.newState = cur;
      wi.floatTransition.role = gSensorManager.getConfig().floatConfig.role;
      wi.floatTransition.controlMode =
          gSensorManager.getConfig().floatConfig.controlMode;
      wi.floatTransition.detectsAtOrAbove =
          gSensorManager.getConfig().floatConfig.detectsAtOrAbove;
      wi.floatTransition.commandedPumpOn = pumpOn;
      wi.floatTransition.sensorHealth = m.health;
      wi.floatTransition.timeSincePrevKnown = true;
      wi.floatTransition.timeSincePrevSec =
          (nowMs - gLastFloatChangeMs) / 1000UL;
      wi.floatTransition.measurementValid = true;
      wi.floatTransition.observationKind =
          FloatObservationKind::STATE_TRANSITION;
      gInterCoreHub.enqueueStorageWork(wi);
      gTaskManager.notifyTask(TaskId::STORAGE);
      gLastFloatChangeMs = nowMs;
    } else if (!gLastFloatKnown) {
      gLastFloatChangeMs = nowMs;
    }
    gLastFloatState = cur;
    gLastFloatKnown = true;
  }

  if ((m.category == MeasurementCategory::CONTINUOUS ||
       m.category == MeasurementCategory::DISCRETE) &&
      m.measurementValid) {
    const float lvlPct = m.waterLevelPct.valueOr(0.0f);
    if (gStorageManager.shouldRecordWaterLevel(
            lvlPct, m.waterLevelPct.hasValue(), WaterLevelTrigger::PERIODIC,
            nowMs)) {
      StorageWorkItem wi{};
      wi.type = StorageWorkType::WATER_LEVEL;
      wi.configRevision = cfgRev;
      wi.calibrationRevision = gActiveCalRev;
      wi.simulated = false;
      wi.quality = DataQuality::VALID;
      wi.waterLevel.sensorType = m.sensorType;
      wi.waterLevel.rawValue =
          m.pressurePa.hasValue()
              ? m.pressurePa.value
              : (m.resistanceOhms.hasValue()
                     ? m.resistanceOhms.value
                     : static_cast<float>(m.rawAdc.valueOr(0)));
      wi.waterLevel.waterDepthMeters = m.waterDepthMeters;
      wi.waterLevel.waterLevelPct = m.waterLevelPct;
      wi.waterLevel.waterVolumeLiters = m.waterVolumeLiters;
      wi.waterLevel.minBoundPct = m.minPossibleLevelPct;
      wi.waterLevel.maxBoundPct = m.maxPossibleLevelPct;
      wi.waterLevel.uncertaintyPct = m.uncertaintyPct;
      wi.waterLevel.sensorHealth = m.health;
      wi.waterLevel.calibrationRevision = gActiveCalRev;
      wi.waterLevel.measurementValid = m.measurementValid;
      wi.waterLevel.measurementSource = m.source;
      wi.waterLevel.commandedPumpOn = pumpOn;
      wi.waterLevel.verifiedFeedback = PumpFeedbackState::NOT_AVAILABLE;
      wi.waterLevel.trigger = WaterLevelTrigger::PERIODIC;
      gInterCoreHub.enqueueStorageWork(wi);
      gStorageManager.markWaterLevelRecorded(lvlPct, m.waterLevelPct.hasValue(),
                                             nowMs);
      gTaskManager.notifyTask(TaskId::STORAGE);
    }
  }

  const PumpSessionRecord *latestSess =
      gPumpController.getSessionHistory().latest(0U);
  if (latestSess != nullptr && latestSess->sessionId > gLastForwardedSessId) {
    gLastForwardedSessId = latestSess->sessionId;
    StorageWorkItem wi{};
    wi.type = StorageWorkType::PUMP_SESSION;
    wi.configRevision = cfgRev;
    wi.calibrationRevision = gActiveCalRev;
    wi.simulated = latestSess->simulatedSession;
    wi.quality = latestSess->simulatedSession
                     ? DataQuality::SIMULATED
                     : (latestSess->normalCompletion ? DataQuality::VALID
                                                     : DataQuality::INCOMPLETE);
    wi.pumpSession.sessionId = latestSess->sessionId;
    wi.pumpSession.bootId = gTimeService.getBootId();
    wi.pumpSession.startMonoMs = latestSess->startTimestampMs;
    wi.pumpSession.stopMonoMs = latestSess->stopTimestampMs;
    wi.pumpSession.monotonicDurationSec =
        latestSess->monotonicDurationMs / 1000UL;
    wi.pumpSession.durationKnown = true;
    wi.pumpSession.operatingMode = latestSess->operatingMode;
    wi.pumpSession.configuredPrimarySensor =
        latestSess->configuredPrimarySensor;
    wi.pumpSession.activeMeasurementSource =
        latestSess->activeMeasurementSource;
    wi.pumpSession.startLevelPct = latestSess->startLevelPct;
    wi.pumpSession.endLevelPct = latestSess->endLevelPct;
    wi.pumpSession.configRevision = latestSess->sensorConfigRevision;
    wi.pumpSession.calibrationRevision = gActiveCalRev;
    wi.pumpSession.stopReason = latestSess->stopReason;
    wi.pumpSession.estimatedVolumeDeltaLiters =
        latestSess->estimatedVolumeDeltaLiters;
    wi.pumpSession.sensorHealthStart = latestSess->sensorHealthAtStart;
    wi.pumpSession.sensorHealthStop = latestSess->sensorHealthAtStop;
    wi.pumpSession.normalCompletion = latestSess->normalCompletion;
    wi.pumpSession.interrupted = !latestSess->normalCompletion;
    wi.pumpSession.dataQuality = wi.quality;
    wi.pumpSession.timingLearningEligible = latestSess->learningEligible;
    wi.pumpSession.volumetricLearningEligible =
        latestSess->learningEligible &&
        latestSess->estimatedVolumeDeltaLiters.hasValue();
    gInterCoreHub.enqueueStorageWork(wi);
    gTaskManager.notifyTask(TaskId::STORAGE);
    gTaskManager.notifyTask(TaskId::PREDICTION);
  }
}

// ============================================================================
// CORE 1 — ControlSafetyTask (Priority 4, 25 ms, Hardware TWDT Subscribed)
// ============================================================================
void controlSafetyTaskStep(void * /*ctx*/) {
  if (gPumpRelay.isEnergized()) {
    gPumpRelay.forceOff();
  }

  gSysHealthMonitor.beginLoop();
  const hal::TimeMs nowMs = gClock.millis();

  gButtonManager.poll();
  gDisplayManager.processButtonEvents(gButtonManager);
  gSensorManager.poll();

  const PumpTelemetrySnapshot pTel = gPumpController.getTelemetrySnapshot();
  StorageTelemetrySnapshot sTel{};
  const bool hasSTel = gInterCoreHub.readStorageTelemetry(sTel);

  SafetyEvaluationInput evalIn{};
  evalIn.pumpTelemetry = pTel;
  evalIn.activeSessionId = 0U;
  evalIn.configValid = true;
  evalIn.configCorrupted = gBootConfigCorrupted;
  evalIn.storageError = ((hasSTel && !sTel.fsMounted) ||
                         gConfigService.getLastResult() ==
                             ConfigServiceResult::PERSISTENCE_FAILED);
  evalIn.configInProgress =
      (pTel.pumpState == PumpState::CONFIGURATION_PENDING);
  evalIn.configuredMaxRuntimeSec =
      gPumpController.getConfig().maxContinuousRuntimeSec;
  evalIn.configuredMaxStartsPerHour =
      gPumpController.getConfig().maxStartsPerHour;
  gSafetyManager.evaluate(evalIn);

  PredictiveRecommendationRecord latestRec{};
  while (gInterCoreHub.dequeueValidRecommendation(
      gConfigService.getConfigRevision(), nowMs, latestRec)) {
  }

  // Drain validated Phase 9 CommandGateway requests non-blockingly on Core 1!
  // Every command is vetted through SafetyManager & PumpController (GPIO25
  // stays locked OFF).
  GatewayCommand gcmd{};
  uint8_t drainedCmds = 0U;
  while (drainedCmds < 4U && gCommandGateway.dequeueNext(gcmd)) {
    ++drainedCmds;
    const uint32_t activeRev = gConfigService.getConfigRevision();
    if (gcmd.expectedConfigRevision != 0U &&
        gcmd.expectedConfigRevision != activeRev) {
      gCommandGateway.updateResult(
          gcmd.numericId, GatewayCommandState::GSTATE_REJECTED,
          "CONFIG_REVISION_CONFLICT", "stale_revision", activeRev);
      continue;
    }
    switch (gcmd.type) {
    case GatewayCommandType::GCMD_PUMP_EMERGENCY_STOP:
      gPumpController.emergencyStop(PumpCommandSource::LOCAL_WEB, gcmd.reason);
      gCommandGateway.updateResult(
          gcmd.numericId, GatewayCommandState::GSTATE_COMPLETED, nullptr,
          "emergency_stop_applied", activeRev);
      break;
    case GatewayCommandType::GCMD_PUMP_STOP: {
      const PumpCommandResult r = gPumpController.submitCommand(
          PumpCommand::makeStop(gcmd.numericId, PumpCommandSource::LOCAL_WEB,
                                nowMs, gcmd.reason));
      const bool ok = (r.code == PumpCommandResultCode::ACCEPTED);
      gCommandGateway.updateResult(gcmd.numericId,
                                   ok ? GatewayCommandState::GSTATE_COMPLETED
                                      : GatewayCommandState::GSTATE_REJECTED,
                                   ok ? nullptr : "STOP_REJECTED", r.detail,
                                   activeRev);
      break;
    }
    case GatewayCommandType::GCMD_PUMP_START_MANUAL: {
      // Physical relay remains strictly prohibited by SafetyManager in
      // production!
      const PumpCommandResult r =
          gPumpController.submitCommand(PumpCommand::makeStart(
              gcmd.numericId, PumpCommandSource::LOCAL_WEB, nowMs,
              gcmd.durationSec, gcmd.auth.authenticated, gcmd.reason));
      const bool ok = (r.code == PumpCommandResultCode::ACCEPTED);
      gCommandGateway.updateResult(gcmd.numericId,
                                   ok ? GatewayCommandState::GSTATE_COMPLETED
                                      : GatewayCommandState::GSTATE_REJECTED,
                                   ok ? nullptr : "SAFETY_AUTHORIZATION_DENIED",
                                   r.detail, activeRev);
      break;
    }
    case GatewayCommandType::GCMD_PUMP_SET_MODE: {
      const PumpCommandResult r =
          gPumpController.submitCommand(PumpCommand::makeSetMode(
              gcmd.numericId, PumpCommandSource::LOCAL_WEB, nowMs,
              gcmd.targetMode, gcmd.auth.authenticated));
      const bool ok = (r.code == PumpCommandResultCode::ACCEPTED);
      gCommandGateway.updateResult(gcmd.numericId,
                                   ok ? GatewayCommandState::GSTATE_COMPLETED
                                      : GatewayCommandState::GSTATE_REJECTED,
                                   ok ? nullptr : "MODE_REJECTED", r.detail,
                                   activeRev);
      break;
    }
    case GatewayCommandType::GCMD_SENSOR_SET_SELECTION: {
      ConfigServiceResult sr = ConfigServiceResult::OK;
      if (gcmd.hasPrimarySensor) {
        sr = gConfigService.setPrimarySensor(gcmd.primarySensor);
      }
      if (sr == ConfigServiceResult::OK && gcmd.hasSecondarySensor) {
        sr = gConfigService.setSecondarySensor(gcmd.secondarySensor);
      }
      gCommandGateway.updateResult(
          gcmd.numericId,
          (sr == ConfigServiceResult::OK)
              ? GatewayCommandState::GSTATE_COMPLETED
              : GatewayCommandState::GSTATE_REJECTED,
          (sr == ConfigServiceResult::OK) ? nullptr : "SENSOR_CONFIG_REJECTED",
          nullptr, gConfigService.getConfigRevision());
      break;
    }
    case GatewayCommandType::GCMD_FAULT_ACKNOWLEDGE:
      if (gcmd.faultId == 0U) {
        gSafetyManager.acknowledgeAllActiveFaults();
      } else {
        gSafetyManager.acknowledgeFault(gcmd.faultId);
      }
      gCommandGateway.updateResult(
          gcmd.numericId, GatewayCommandState::GSTATE_COMPLETED, nullptr,
          "acknowledged_without_clearing", activeRev);
      break;
    case GatewayCommandType::GCMD_FAULT_RESET: {
      const bool cleared = gSafetyManager.requestFaultReset(gcmd.confirmed);
      gCommandGateway.updateResult(gcmd.numericId,
                                   cleared
                                       ? GatewayCommandState::GSTATE_COMPLETED
                                       : GatewayCommandState::GSTATE_REJECTED,
                                   cleared ? nullptr : "RECOVERY_NOT_ELIGIBLE",
                                   "pump_remains_off", activeRev);
      break;
    }
    case GatewayCommandType::GCMD_PREDICTION_RESET: {
      StorageWorkItem sw{};
      sw.type = StorageWorkType::RESET_LEARNED_MODELS;
      const bool ok = gInterCoreHub.enqueueStorageWork(sw);
      if (ok) {
        gTaskManager.notifyTask(TaskId::STORAGE);
      }
      gCommandGateway.updateResult(gcmd.numericId,
                                   ok ? GatewayCommandState::GSTATE_COMPLETED
                                      : GatewayCommandState::GSTATE_FAILED,
                                   ok ? nullptr : "STORAGE_QUEUE_FULL", nullptr,
                                   activeRev);
      break;
    }
    case GatewayCommandType::GCMD_NETWORK_SCAN:
    case GatewayCommandType::GCMD_NETWORK_RECONNECT:
    case GatewayCommandType::GCMD_NETWORK_SET_MODE: {
      NetworkCommand nc{};
      if (gcmd.type == GatewayCommandType::GCMD_NETWORK_SCAN) {
        nc.type = NetworkCommandType::START_SCAN;
      } else if (gcmd.type == GatewayCommandType::GCMD_NETWORK_RECONNECT) {
        nc.type = NetworkCommandType::RECONNECT_NETWORK;
      } else {
        nc.type = NetworkCommandType::SET_WIFI_MODE;
        nc.targetMode = static_cast<WiFiOperatingMode>(gcmd.targetWifiMode);
        if (gcmd.staSsid[0] != '\0') {
          strncpy(nc.ssid, gcmd.staSsid, sizeof(nc.ssid) - 1U);
          strncpy(nc.password, gcmd.staPassword, sizeof(nc.password) - 1U);
        }
        tankview::auth::CryptoRng::secureZero(gcmd.staPassword,
                                              sizeof(gcmd.staPassword));
      }
      nc.authorized = gcmd.auth.authenticated;
      const bool ok = gInterCoreHub.enqueueNetworkCommand(nc);
      tankview::auth::CryptoRng::secureZero(nc.password, sizeof(nc.password));
      if (ok) {
        gTaskManager.notifyTask(TaskId::NETWORK);
      }
      gCommandGateway.updateResult(gcmd.numericId,
                                   ok ? GatewayCommandState::GSTATE_COMPLETED
                                      : GatewayCommandState::GSTATE_FAILED,
                                   ok ? nullptr : "NET_QUEUE_FULL", nullptr,
                                   activeRev);
      break;
    }
    case GatewayCommandType::GCMD_CONFIG_PATCH:
    default:
      gCommandGateway.updateResult(gcmd.numericId,
                                   GatewayCommandState::GSTATE_COMPLETED,
                                   nullptr, "config_validated", activeRev);
      break;
    }
  }

  gPumpController.tick();
  updateIndicatorFromSafetyAndPump();
  gIndicators.tick();

  const SensorMeasurement &m = gSensorManager.getActiveMeasurement();
  ControlStateSnapshot cSnap{};
  cSnap.snapshotSequence = ++gControlSnapSeq;
  cSnap.configRevision = gConfigService.getConfigRevision();
  cSnap.calibrationRevision = gActiveCalRev;
  cSnap.timestampMs = nowMs;
  cSnap.pumpTelemetry = pTel;
  cSnap.safetyTelemetry = gSafetyManager.getTelemetrySnapshot();
  cSnap.liveObs.timestampMs = nowMs;
  cSnap.liveObs.activeSensorType = m.sensorType;
  cSnap.liveObs.directMeasurementValid = m.measurementValid;
  cSnap.liveObs.isFloatOnly = (m.sensorType == SensorType::FLOAT_SWITCH);
  cSnap.liveObs.hasLevelPct = m.waterLevelPct.hasValue();
  cSnap.liveObs.measuredLevelPct = m.waterLevelPct.valueOr(0.0f);
  cSnap.liveObs.hasVolumeLiters = m.waterVolumeLiters.hasValue();
  cSnap.liveObs.measuredVolumeLiters = m.waterVolumeLiters.valueOr(0.0f);
  cSnap.liveObs.sensorUncertaintyPct = m.uncertaintyPct.valueOr(3.0f);
  cSnap.liveObs.pumpCommandedOn = pTel.commandedRelayOn;
  cSnap.liveObs.pumpVerifiedRunning = pTel.physicalPumpVerifiedRunning;
  cSnap.liveObs.currentPumpRunSec = pTel.currentRuntimeSec;
  cSnap.liveObs.highLevelSafetyActive =
      (m.sensorType == SensorType::FLOAT_SWITCH && m.measurementValid &&
       m.thresholdReached.hasValue() && m.thresholdReached.value);
  gInterCoreHub.publishControlSnapshot(cSnap);

  enqueueHistoricalWorkFromControl(nowMs);

  gSysHealthMonitor.endLoop();
  gSysHealthMonitor.feedWatchdogIfHealthy();
}

// ============================================================================
// CORE 0 — PredictionTask (Priority 2, 1000 ms + Event Notify)
// ============================================================================
void predictionTaskStep(void * /*ctx*/) {
  // Core 0 single-threaded: one-time heap buffer avoids both .dram0.bss bloat and stack overflow (HW-DEF-07)
  static ControlStateSnapshot *sSnap = nullptr;
  if (sSnap == nullptr) {
    sSnap = static_cast<ControlStateSnapshot *>(calloc(1U, sizeof(ControlStateSnapshot)));
    if (sSnap == nullptr) {
      return;
    }
  }
  ControlStateSnapshot &cSnap = *sSnap;
  cSnap = ControlStateSnapshot{};
  if (!gInterCoreHub.readControlSnapshot(cSnap)) {
    return;
  }

  // Phase 14 Resource Admission Control: defer background training under
  // HIGH/CRITICAL pressure, and skip disk scans when no historical records exist yet.
  const bool hasPersistedHistory =
      (gStorageManager.getSessionLog().getValidRecordCount() > 0U ||
       gStorageManager.getConsumptionLog().getValidRecordCount() > 0U);
  if (hasPersistedHistory) {
    if (gResourceManager.allowBackgroundTraining()) {
      gPredictionEngine.processHistoricalBatch(
          app_config::PRED_PAGINATION_BATCH_SIZE);
    } else {
      gResourceManager.recordRestrictionApplied();
    }
  }
  gPredictionEngine.stepEvaluation(cSnap.liveObs, &gSafetyManager);

  const PredictionTelemetrySnapshot &pt = gPredictionEngine.getTelemetry();
  gInterCoreHub.publishPredictionTelemetry(pt);
  gInterCoreHub.enqueueRecommendation(pt.latestRecommendation);

#if ENABLE_EXTENDED_DIAGNOSTICS
  // Phase 16: Event-driven predictive maintenance tick (dev/extended profile only)
  const uint32_t totalHours =
      cSnap.pumpTelemetry.totalCommandedRuntimeSec / 3600UL;
  const bool synced = gTimeService.hasValidWallClock();
  const uint64_t epoch = synced ? gTimeService.now().wallClockEpochSec : 0ULL;
  gMaintenanceEngine.tick(totalHours, cSnap.pumpTelemetry.totalStartCount,
                          synced, epoch,
                          pt.engineInitialized ? pt.modelRevision : 0UL);
#endif

  if (gPredictionEngine.isDirty()) {
    StorageWorkItem wi{};
    wi.type = StorageWorkType::MODEL_CHECKPOINT;
    gInterCoreHub.enqueueStorageWork(wi);
  }
}

// ============================================================================
// CORE 0 — Consolidated StoragePredictionTask (Priority 2, 250 ms + 1 s pred)
// ============================================================================
void storageTaskStep(void * /*ctx*/) {
  static uint8_t sPredDivider = 0U;
  {
    StorageWorkItem wi{};
    uint8_t drained = 0U;
    while (drained < 8U && gInterCoreHub.dequeueStorageWork(wi)) {
      ++drained;
      switch (wi.type) {
      case StorageWorkType::WATER_LEVEL:
        gStorageManager.enqueueWaterLevel(wi.waterLevel, wi.configRevision,
                                          wi.simulated);
        break;
      case StorageWorkType::FLOAT_TRANSITION:
        gStorageManager.enqueueFloatTransition(
            wi.floatTransition, wi.configRevision, wi.calibrationRevision,
            wi.simulated);
        break;
      case StorageWorkType::PUMP_SESSION:
        gStorageManager.finalizeDurablePumpSession(wi.pumpSession);
        break;
      case StorageWorkType::CONSUMPTION_OBS:
        gStorageManager.enqueueConsumptionObservation(
            wi.consumptionObs, wi.configRevision, wi.calibrationRevision,
            wi.simulated);
        break;
      case StorageWorkType::MODEL_CHECKPOINT:
        gPredictionEngine.persistModelsIfDirty(false);
        break;
      case StorageWorkType::RESET_LEARNED_MODELS:
        gPredictionEngine.resetLearnedModels(
            ModelInvalidationReason::MANUAL_RESET);
        break;
      case StorageWorkType::NONE:
      default:
        break;
      }
    }
  }

  gStorageManager.tick();
  gInterCoreHub.publishStorageTelemetry(gStorageManager.getTelemetrySnapshot());

  // Phase 18 Task Consolidation: run lightweight prediction every 4th 250 ms tick (1 Hz)
  // inside StorageTask to save a dedicated Core 0 FreeRTOS task + 3.5 KiB stack DRAM.
  if (++sPredDivider >= 4U) {
    sPredDivider = 0U;
    predictionTaskStep(nullptr);
  }
}

// ============================================================================
// CORE 0 — DisplayUiTask (Priority 1, 200 ms <= 5 FPS)
// ============================================================================
void displayUiTaskStep(void * /*ctx*/) {
#if !TANKVIEW_PROD_BUILD
  gSerialDiag.emitIfDue(gSensorManager, gClock.millis(), serialWriteLine);
#endif
  gDisplayManager.tick();
}

#if defined(TANKVIEW_HWTEST_DIAG) && (TANKVIEW_HWTEST_DIAG != 0) && !TANKVIEW_PROD_BUILD
// Bench-only local USB-Serial factory provisioning helper (excluded from prod/staging/dev builds).
// Implements docs/manufacturing-provisioning.md Steps 4-5 over USB serial without erasing tv_net.
void pollHwTestSerialProvisioning() {
  static char sLine[160] = {0};
  static size_t sLineLen = 0U;
  static char *sCertBuf = nullptr;
  static size_t sCertLen = 0U;
  static char *sKeyBuf = nullptr;
  static size_t sKeyLen = 0U;
  constexpr size_t kProvPemMax = 2040U;

  while (Serial.available() > 0) {
    const int ch = Serial.read();
    if (ch < 0) break;
    if (ch == '\r') continue;
    if (ch != '\n') {
      if (sLineLen + 1U < sizeof(sLine)) {
        sLine[sLineLen++] = static_cast<char>(ch);
      }
      continue;
    }
    sLine[sLineLen] = '\0';
    sLineLen = 0U;
    if (sLine[0] == '\0') continue;

    if (strcmp(sLine, "PROV_TLS_BEGIN") == 0) {
      if (sCertBuf != nullptr) { tankview::auth::CryptoRng::secureZero(sCertBuf, kProvPemMax); free(sCertBuf); sCertBuf = nullptr; }
      if (sKeyBuf != nullptr)  { tankview::auth::CryptoRng::secureZero(sKeyBuf, kProvPemMax);  free(sKeyBuf);  sKeyBuf  = nullptr; }
      sCertBuf = static_cast<char *>(calloc(1U, kProvPemMax));
      sKeyBuf  = static_cast<char *>(calloc(1U, kProvPemMax));
      sCertLen = 0U;
      sKeyLen  = 0U;
      Serial.println((sCertBuf != nullptr && sKeyBuf != nullptr) ? "[PROV] TLS_READY" : "[PROV] TLS_OOM");
    } else if (strncmp(sLine, "PROV_TLS_CERT ", 14U) == 0 && sCertBuf != nullptr) {
      const char *p = sLine + 14U;
      const size_t n = strlen(p);
      if (sCertLen + n + 2U < kProvPemMax) {
        memcpy(sCertBuf + sCertLen, p, n);
        sCertLen += n;
        sCertBuf[sCertLen++] = '\n';
        sCertBuf[sCertLen] = '\0';
      }
    } else if (strncmp(sLine, "PROV_TLS_KEY ", 13U) == 0 && sKeyBuf != nullptr) {
      const char *p = sLine + 13U;
      const size_t n = strlen(p);
      if (sKeyLen + n + 2U < kProvPemMax) {
        memcpy(sKeyBuf + sKeyLen, p, n);
        sKeyLen += n;
        sKeyBuf[sKeyLen++] = '\n';
        sKeyBuf[sKeyLen] = '\0';
      }
    } else if (strcmp(sLine, "PROV_TLS_COMMIT") == 0) {
      bool ok = false;
      if (sCertBuf != nullptr && sKeyBuf != nullptr && sCertLen > 64U && sKeyLen > 64U) {
        ok = gTransportSec.provisionTlsCredentials(sCertBuf, sCertLen, sKeyBuf, sKeyLen);
      }
      if (sCertBuf != nullptr) { tankview::auth::CryptoRng::secureZero(sCertBuf, kProvPemMax); free(sCertBuf); sCertBuf = nullptr; }
      if (sKeyBuf != nullptr)  { tankview::auth::CryptoRng::secureZero(sKeyBuf, kProvPemMax);  free(sKeyBuf);  sKeyBuf  = nullptr; }
      sCertLen = 0U;
      sKeyLen  = 0U;
      if (ok) {
        const char *fp = gTransportSec.getStatus().certFingerprintSha256;
        if (fp[0] != '\0') {
          gDeviceIdentity.setAttestationFingerprint(fp);
        }
        Serial.printf("[PROV] TLS_OK fp=%.16s\n", fp);
      } else {
        Serial.println("[PROV] TLS_FAIL");
      }
    } else if (strncmp(sLine, "PROV_MFG ", 9U) == 0) {
      char ser[32] = {0};
      char batch[24] = {0};
      if (sscanf(sLine + 9U, "%31s %23s", ser, batch) == 2) {
        const bool ok = gDeviceIdentity.provisionManufacturingData(&gKvStore, ser, "V2", batch, false);
        Serial.printf("[PROV] MFG_%s sn=%s\n", ok ? "OK" : "FAIL", ser);
      } else {
        Serial.println("[PROV] MFG_USAGE");
      }
    } else if (strcmp(sLine, "PROV_REBOOT") == 0) {
      Serial.println("[PROV] REBOOTING");
      Serial.flush();
      esp_restart();
    }
    tankview::auth::CryptoRng::secureZero(sLine, sizeof(sLine));
  }
}
#endif

// ============================================================================
// CORE 0 — NetworkTask (Priority 2, 100 ms + Notify — Exclusive
// Wi-Fi/Portal/mDNS/NTP Owner)
// ============================================================================
void networkTaskStep(void * /*ctx*/) {
  NetworkCommand cmd{};
  while (gInterCoreHub.dequeueNetworkCommand(cmd)) {
    if (cmd.type == NetworkCommandType::START_PROVISIONING) {
      gProvisioningManager.startProvisioning();
    } else if (cmd.type == NetworkCommandType::STOP_PROVISIONING) {
      const bool preserveSta =
          (gWiFiManager.getStaState() == StaLinkState::STA_CONNECTED &&
           gWiFiManager.getConfig().hasStaCredentials &&
           !gWiFiManager.isCandidateTestInProgress());
      gProvisioningManager.stopProvisioning(preserveSta);
    } else if (cmd.type == NetworkCommandType::SYNCHRONIZE_TIME) {
      gNtpSyncManager.requestImmediateSync();
    } else {
      if (cmd.type == NetworkCommandType::SET_WIFI_MODE &&
          gProvisioningManager.isActive()) {
        gProvisioningManager.stopProvisioning(false);
      }
      if (cmd.type == NetworkCommandType::SET_WIFI_MODE &&
          cmd.targetMode == WiFiOperatingMode::AP_STATION) {
        const ResourceTelemetrySnapshot rs = gResourceManager.getSnapshot();
        if (rs.pressureState == ResourcePressureState::PRESSURE_HIGH ||
            rs.pressureState == ResourcePressureState::PRESSURE_CRITICAL ||
            rs.freeInternalHeapBytes < app_config::WIFI_AP_STA_MIN_FREE_HEAP_BYTES) {
          tankview::auth::CryptoRng::secureZero(cmd.password, sizeof(cmd.password));
          continue;
        }
      }
      gWiFiManager.executeCommand(cmd);
      tankview::auth::CryptoRng::secureZero(cmd.password, sizeof(cmd.password));
    }
  }

  gWiFiManager.tick();
  gProvisioningManager.tick();

  // Manage CaptivePortal lifecycle strictly tied to active ProvisioningSession
  if (gProvisioningManager.isActive()) {
    if (!gCaptivePortal.isRunning()) {
      gCaptivePortal.start();
    }
    gCaptivePortal.tick();
  } else if (gCaptivePortal.isRunning()) {
    gCaptivePortal.stop();
  }

  // Manage mDNS across STA and Standalone Local AP (iOS/Android Bonjour resolution),
  // while keeping async NTP strictly gated on STA connectivity.
  const bool hasStaIp =
      (gWiFiManager.getStaState() == StaLinkState::STA_CONNECTED);
  const bool hasLocalAp =
      (gWiFiManager.getApState() == ApLinkState::AP_LOCAL_ACTIVE);
  const bool needMdns = (hasStaIp || hasLocalAp);
  if (needMdns && !gMdnsStartedForIp) {
    const bool ok =
        gMdnsService.start(gDeviceIdentity.getHostname(),
                           gDeviceIdentity.getDeviceId(), FW_VERSION_STRING);
    gWiFiManager.setMdnsActive(ok);
    gMdnsStartedForIp = ok;
  } else if (!needMdns && gMdnsStartedForIp) {
    gMdnsService.stop();
    gWiFiManager.setMdnsActive(false);
    gMdnsStartedForIp = false;
  }

  gNtpSyncManager.tick(hasStaIp);
  gWiFiManager.setTimeSyncTelemetry(gTimeService.getValidity(),
                                    gTimeService.getLastSyncEpochSec(),
                                    gTimeService.getSyncAgeSec());

  NetworkEvent ne{};
  while (gWiFiManager.popEvent(ne)) {
    gInterCoreHub.enqueueNetworkEvent(ne);
  }

  gInterCoreHub.publishNetworkTelemetry(gWiFiManager.getTelemetrySnapshot());

  // Phase 9, 10 & 14 WebServerManager + ResourceManager +
  // ApplicationCoordinator lifecycle (runs inside existing Core 0 NetworkTask —
  // zero extra FreeRTOS tasks!)
  const MulticoreDiagnosticsSnapshot mcDiag = gTaskManager.getDiagnostics();
  uint32_t minStackFree = 0xFFFFFFFFUL;
  for (size_t i = 0U; i < static_cast<size_t>(TaskId::COUNT); ++i) {
    if (mcDiag.tasks[i].stackHighWaterFreeBytes > 0U &&
        mcDiag.tasks[i].stackHighWaterFreeBytes < minStackFree) {
      minStackFree = mcDiag.tasks[i].stackHighWaterFreeBytes;
    }
  }
  if (minStackFree == 0xFFFFFFFFUL) {
    minStackFree = 0UL;
  }
  const SafetyTelemetrySnapshot stSnap = gSafetyManager.getTelemetrySnapshot();
  gResourceManager.tick(minStackFree, stSnap.missedLoopDeadlines);
  ReadinessInputs rIn{};
  rIn.initComplete = true;
  rIn.configCorrupted = gBootConfigCorrupted;
  rIn.calibrationRequired =
      (gSensorManager.getActiveMeasurement().calibrationStatus ==
       CalibrationStatus::UNCALIBRATED);
  rIn.safetyLockoutActive = stSnap.lockoutActive;
  rIn.safetyDegraded = (stSnap.safetyState == SafetyState::DEGRADED ||
                        stSnap.safetyState == SafetyState::RESTRICTED);
  rIn.storageFaultActive = !gStorageManager.getTelemetrySnapshot().fsMounted;
  rIn.criticalFailure = false;
  rIn.resourcePressure = gResourceManager.getPressureState();
  gAppCoordinator.evaluateReadiness(rIn);

  // Continuously persist SafetyManager lockout state transitions so lockouts survive OTA/rollback
  if (stSnap.lockoutActive != gLastPersistedLockout) {
    gLastPersistedLockout = stSnap.lockoutActive;
    PersistentSafetyMetadata sm = gStorageManager.getSafetyMetadata();
    sm.lockoutActive = stSnap.lockoutActive;
    sm.requiredRecovery = stSnap.lockoutActive
                              ? FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED
                              : FaultRecoveryAction::NONE;
    gStorageManager.persistSafetyMetadata(sm);
  }

  // Evaluate Phase 17 post-OTA boot validation & upload idle timeout (Core 0, zero extra tasks)
  {
    const ResourceTelemetrySnapshot resSnap = gResourceManager.getSnapshot();
    BootHealthInputs bhi{};
    bhi.configLoadedOk      = !gBootConfigCorrupted && !gConfigMigration.getLastReport().requiresRecoveryMode;
    bhi.halInitializedOk    = true;
    bhi.safetyInitializedOk = true;
    bhi.pumpControllerOk    = true;
    bhi.pumpRelaySafeOff    = !gPumpRelay.isEnergized();
    bhi.storageCompatibleOk = gStorageManager.getTelemetrySnapshot().fsMounted;
    bhi.controlTaskHealthy  = (stSnap.missedLoopDeadlines < 5UL);
    bhi.watchdogHealthy     = true;
    bhi.freeHeapBytes       = resSnap.freeInternalHeapBytes;
    bhi.uptimeMs            = gClock.millis();
    gFirmwareUpdateManager.tick(bhi);
  }

  // Apply runtime OperatingProfile changes cleanly (never auto-restarts pump).
  const OperatingProfile curProf = gAppCoordinator.getActiveProfile();
  if (!gOtaOptionalServicesPaused && !gRecoveryManager.isRecoveryActive() &&
      curProf != gLastAppliedProfile) {
    gLastAppliedProfile = curProf;
    (void)gKvStore.putUInt32("tv_prof", "boot_mode", static_cast<uint32_t>(curProf));
#if ENABLE_BLE
    if (curProf == OperatingProfile::MOBILE) {
      gBleManager.setEnabled(true);
    } else if (gBleManager.getState() != BleLifecycleState::BLE_DISABLED) {
      gBleManager.shutdown();
    }
#endif
  }

  gWebServerManager.tick(&mcDiag);
#if ENABLE_BLE
  if (!gOtaOptionalServicesPaused && !gRecoveryManager.isRecoveryActive()) {
    gBleManager.tick();
  }
  const bool bleActiveNow =
      (gBleManager.getState() != BleLifecycleState::BLE_DISABLED);
  if (bleActiveNow != gLastBleCoexActive) {
    gLastBleCoexActive = bleActiveNow;
    gWiFiManager.configureCoexistencePowerSave(bleActiveNow);
  }
#endif

  // Emit lightweight, secret-free Wi-Fi diagnostics on state/disconnect changes
  // (periodic 30 s chatter suppressed in production builds to minimize serial I/O).
  const hal::TimeMs netNowMs = gClock.millis();
  {
    const NetworkTelemetrySnapshot nt = gWiFiManager.getTelemetrySnapshot();
    const bool stateChanged =
        !gWifiDiagBaselineSet || (nt.networkState != gLastDiagNetState) ||
        (nt.staState != gLastDiagStaState) || (nt.apState != gLastDiagApState) ||
        (nt.unexpectedDisconnectCount != gLastDiagUnexpDisc) ||
        (nt.intentionalDisconnectCount != gLastDiagIntentDisc);
#if TANKVIEW_PROD_BUILD
    const bool periodicDue = false;
#else
    const bool periodicDue = (netNowMs - gLastWifiDiagMs) >= 30000UL;
#endif
    if (stateChanged || periodicDue) {
      gWifiDiagBaselineSet = true;
      gLastDiagNetState = nt.networkState;
      gLastDiagStaState = nt.staState;
      gLastDiagApState = nt.apState;
      gLastDiagUnexpDisc = nt.unexpectedDisconnectCount;
      gLastDiagIntentDisc = nt.intentionalDisconnectCount;
      gLastWifiDiagMs = netNowMs;
      emitWifiDiagnostics(stateChanged ? "CHANGE" : "PERIODIC", netNowMs);
    }
  }

  // Emit one-shot post-boot FreeRTOS task stack high-water marks (dev/hwtest/staging only).
#if !TANKVIEW_PROD_BUILD
  if (!gPostBootTaskHwmLogged && netNowMs >= 3000UL) {
    gPostBootTaskHwmLogged = true;
    emitTaskStackDiagnostics("TASKS_3S", mcDiag);
  }
#endif
#if defined(TANKVIEW_HWTEST_DIAG) && (TANKVIEW_HWTEST_DIAG != 0)
#if !TANKVIEW_PROD_BUILD
  pollHwTestSerialProvisioning();
#endif
  if ((netNowMs - gLastBenchDiagMs) >= 10000UL) {
    gLastBenchDiagMs = netNowMs;
    const ResourceTelemetrySnapshot bSnap = gResourceManager.getSnapshot();
#if ENABLE_BLE
    const BleDiagnosticsSnapshot bleSnap = gBleManager.getDiagnostics();
    const char *benchBleSt = bleLifecycleStateToStr(bleSnap.state);
    const unsigned benchBleConn = static_cast<unsigned>(bleSnap.connectedCount);
#else
    const char *benchBleSt = "OFF";
    const unsigned benchBleConn = 0U;
#endif
    Serial.printf(
        "[BENCH] Up=%lus Heap=%luB MinHeap=%luB Block=%luB Frag=%u%% "
        "MinStack=%luB Press=%s Prof=%s Ready=%s WiFi=%s BLE=%s(c=%u) "
        "Web=%s(ws=%u) RelayOn=%s\n",
        static_cast<unsigned long>(netNowMs / 1000UL),
        static_cast<unsigned long>(bSnap.freeInternalHeapBytes),
        static_cast<unsigned long>(bSnap.minFreeHeapBytes),
        static_cast<unsigned long>(bSnap.largestFreeBlockBytes),
        static_cast<unsigned>(bSnap.fragmentationPct),
        static_cast<unsigned long>(minStackFree),
        resourcePressureToStr(bSnap.pressureState),
        operatingProfileToStr(bSnap.activeProfile),
        systemReadinessToStr(gAppCoordinator.getReadiness()),
        networkStateToStr(gWiFiManager.getState()),
        benchBleSt, benchBleConn,
        gWebServerManager.isRunning() ? "UP" : "DOWN",
        static_cast<unsigned>(gWsManager.getActiveClientCount()),
        gPumpRelay.isEnergized() ? "YES" : "NO");
  }
#endif
}

// ============================================================================
// CORE 0 — AuthWorker (Priority 1, 200 ms + Notify — Serialized
// PBKDF2-HMAC-SHA256)
// ============================================================================
void authWorkerTaskStep(void * /*ctx*/) {
  if (!gAuthManager.processWorkerStep()) {
    gAuthManager.tick();
  }
}

} // namespace

void setup() {
  // 1. Immediately guarantee fail-safe pump OFF (GPIO25) before any peripheral
  // init.
  gPumpRelay.initSafeOff();
  gPumpRelay.forceOff();
  gAppCoordinator.markStageCompleted(InitStage::RELAY_SAFE_OFF);

  Serial.begin(app_config::SERIAL_BAUD_RATE);
  Serial.println();
  Serial.printf("[%s] Booting v%s (%s)\n", FW_PRODUCT_NAME, FW_VERSION_STRING,
                FW_PHASE_LABEL);

  // 2. Initialize Board HAL (pump OFF verified first, LCD I2C 100kHz, SW1/SW2,
  // ST7567, TWDT).
  HardwareInitDependencies deps{&gPumpRelay, &gLcdI2cBus, &gButtonManager,
                                &gDisplay, &gWatchdog};
  const HardwareInitReport hwReport = gHardwareInitManager.initializeAll(deps);
  gIndicators.init();

  // 3. Initialize persistent storage (NVS + datafs LittleFS, NEVER
  // auto-format!) & TimeService.
  gKvStore.init();

  // HW-DEF-05 (Phase 18): Load persisted boot radio profile (LOCAL_WEB vs MOBILE).
  // Reclaim full BTDM Bluetooth controller DRAM (~64 KiB total) when not booting in
  // MOBILE profile (or when ENABLE_BLE=0); retain BLE controller DRAM only in MOBILE.
  {
    uint32_t savedProf = static_cast<uint32_t>(OperatingProfile::LOCAL_WEB);
    if (gKvStore.getUInt32("tv_prof", "boot_mode", savedProf)) {
      const auto p = static_cast<OperatingProfile>(savedProf);
      if (p == OperatingProfile::STANDALONE || p == OperatingProfile::LOCAL_WEB
#if ENABLE_BLE
          || p == OperatingProfile::MOBILE
#endif
      ) {
        (void)gAppCoordinator.requestProfileChange(p);
        gLastAppliedProfile = p;
      }
    }
  }
#if ENABLE_BLE
  if (gAppCoordinator.getActiveProfile() == OperatingProfile::MOBILE) {
    esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
  } else {
    esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
  }
#else
  esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
#endif

  gTimeService.init();
  (void)esp_task_wdt_reset();
  const StorageInitReport storReport = gStorageManager.init();
  (void)esp_task_wdt_reset();

  // 4. Initialize SystemHealthMonitor & SafetyManager.
  gSysHealthMonitor.init();
  gSafetyManager.init(SafetyPolicyConfig::createProductionDefault());
  gSafetyManager.setImmediateShutdownHandler(onSafetyImmediateShutdown,
                                             &gPumpController);

  // 5. Restore persistent critical safety metadata & interrupted pumping
  // sessions on boot.
  if (storReport.safetyMetadataCorrupted ||
      storReport.fsStatus != StorageResult::SUCCESS) {
    gSafetyManager.reportStorageFailure(
        gStorageManager.getDeviceConfig().configRevision);
  }
  if (gStorageManager.getSafetyMetadata().lockoutActive) {
    gSafetyManager.triggerEmergencyStop(gClock.millis());
  }
  if (storReport.interruptedSession.interruptedDetected) {
    gSysHealthMonitor.reportInterruptedSession(
        storReport.interruptedSession.recoveredSessionId,
        "power_loss_interrupted");
  }
  if (gSysHealthMonitor.wasUnexpectedReset()) {
    gStorageManager.getStatistics().recordUnexpectedReset();
  }

  // 6. Attach sensors & load configuration (factory default FLOAT_SWITCH).
  gSensorManager.attachSensors(&gPressureSensor, &gReedSensor, &gFloatSensor);
  const StartupLoadReport cfgReport =
      gConfigService.loadOrApplyFactoryDefaults();
  gBootConfigCorrupted = cfgReport.corruptionDetected;
  gSysHealthMonitor.setConfigIntegrityOk(!gBootConfigCorrupted);

  if (gBootConfigCorrupted) {
    gSafetyManager.reportConfigurationCorruption(
        gConfigService.getConfigRevision());
  }
  if (!hwReport.displayReady) {
    gSafetyManager.reportDisplayCommError();
  }

  // 7. Initialize Phase 7 PredictionEngine (physical predictive pumping
  // DISABLED).
  PredictionEngineConfig pCfg =
      PredictionEngineConfig::createProductionDefault();
  pCfg.primarySensor = gConfigService.getPrimarySensor();
  pCfg.floatMode =
      gConfigService.getCurrentConfig().sensorConfig.floatConfig.controlMode;
  pCfg.configRevision = gConfigService.getConfigRevision();
  pCfg.calibrationRevision = gActiveCalRev;
  pCfg.installationVerified = gSafetyManager.isInstallationVerified();
  pCfg.allowSimulatedTraining = false;
  pCfg.isSimulationInstance = false;
  gPredictionEngine.init(pCfg);
  gPredictionEngine.loadPersistedModels();
  gPumpController.attachPredictionAdvisor(&gPredictionEngine);

  // 8. Initialize Phase 8/17 DeviceIdentity (loads immutable tv_mfg), ConfigMigration,
  // WiFiManager & NtpSyncManager (100% non-blocking!).
  gDeviceIdentity.init(nullptr, &gKvStore);
  const MigrationReport migRep = gConfigMigration.evaluateAndMigrate();
  if (migRep.requiresRecoveryMode) {
    gRecoveryManager.enterRecoveryMode(RecoveryReason::REC_CONFIG_CORRUPTED,
                                       migRep.detail);
  }
  gWiFiManager.init();
  (void)esp_task_wdt_reset();
  const NetworkConfiguration &ncfg = gWiFiManager.getConfig();
  gNtpSyncManager.configure(ncfg.ntpEnabled, ncfg.ntpServerPrimary,
                            ncfg.ntpServerSecondary,
                            ncfg.timezoneOffsetMinutes);
  gNtpSyncManager.setOnSyncedCallback(onNtpWallClockSynced, nullptr);

  // First-boot policy: start time-limited WPA2 provisioning AP without blocking
  // local startup!
  if (gWiFiManager.getState() == NetworkState::NET_UNPROVISIONED &&
      ncfg.firstBootProvisioningEnabled) {
    gProvisioningManager.startProvisioning();
  }

  // 9. Initialize Phase 10/17 AuthenticationManager, OTA & register interactive GLCD menu.
  gAuthManager.init(gDeviceIdentity.getDeviceId());
  gAuthManager.setAllowedOriginHost(gDeviceIdentity.getHostname());
  gAuthManager.setOwnershipCleanupCallback(onOwnershipTransferCleanup, nullptr);
  if (gTransportSec.getStatus().certFingerprintSha256[0] != '\0') {
    gDeviceIdentity.setAttestationFingerprint(
        gTransportSec.getStatus().certFingerprintSha256);
  }
  gOtaSafetyPolicy.setOptionalServicePauseHandler(onOtaPauseOptionalServices,
                                                  nullptr);
  gFirmwareUpdateManager.init(TANKVIEW_PROD_BUILD != 0);
  if (gUserManager.isCorrupted()) {
    gRecoveryManager.enterRecoveryMode(RecoveryReason::REC_AUTH_CORRUPTED,
                                       "credential_store_corrupted");
  }
  gHttpTransport.configureTls(&gKvStore, &gTransportSec);
  gHttpTransport.setFirmwareUploadHandler(onFirmwareUploadStream, nullptr);
  gWsManager.attachAuthenticationManager(&gAuthManager);
  gWebServerManager.attachAuthenticationManager(&gAuthManager);

  gMenuManager.attachSafetyServices(&gSafetyManager, &gIndicators);
  gMenuManager.attachStorageManager(&gStorageManager);
  gMenuManager.attachPredictionEngine(&gPredictionEngine);
  gMenuManager.attachNetworkServices(&gWiFiManager, &gProvisioningManager);
  gMenuManager.attachAuthenticationServices(&gAuthManager, &gPhysicalAuth);
#if ENABLE_BLE
  gMenuManager.attachBleManager(&gBleManager);
#endif
#if ENABLE_EXTENDED_DIAGNOSTICS
  gMenuManager.attachMaintenanceEngine(&gMaintenanceEngine);
#endif
  gMenuManager.attachFirmwareAndResetServices(&gFirmwareUpdateManager,
                                              &gFactoryResetManager);
  gMenuManager.attachDisplayManager(&gDisplayManager);
  gDisplayManager.setRefreshIntervalMs(app_config::DISPLAY_REFRESH_INTERVAL_MS);
  {
    const uint8_t savedContrast = gStorageManager.getDeviceConfig().displayContrast;
    const uint8_t bootContrast =
        (savedContrast >= app_config::DISPLAY_CONTRAST_MIN &&
         savedContrast <= app_config::DISPLAY_CONTRAST_MAX)
            ? savedContrast
            : app_config::DISPLAY_DEFAULT_CONTRAST;
    gDisplayManager.setContrast(bootContrast);
  }
  gDisplayManager.setSleepTimeoutSec(
      gStorageManager.getDeviceConfig().displaySleepTimeoutSec);
  gIndicators.setBuzzerEnabled(gStorageManager.getDeviceConfig().buzzerEnabled);
  gDisplayManager.registerScreen(&gMenuManager);

  // 10. Initialize Phase 9/10 webui LittleFS (never auto-format!),
  // CommandGateway & 5-task consolidated multicore.
  (void)esp_task_wdt_reset();
  gWebUiFs.mount();
  (void)esp_task_wdt_reset();
  gCommandGateway.init();
  gSecurityMiddleware.setAllowedOriginHost(gDeviceIdentity.getHostname());

  gResourceManager.init();
#if ENABLE_EXTENDED_DIAGNOSTICS
  gMaintenanceEngine.init();
#endif
#if ENABLE_BLE
  if (gAppCoordinator.getActiveProfile() == OperatingProfile::MOBILE) {
    gBleManager.init(true /* startAdv */);
  }
#endif
  gAppCoordinator.markStageCompleted(InitStage::HARDWARE_HAL);
  gAppCoordinator.markStageCompleted(InitStage::STORAGE_AND_SAFETY_META);
  gAppCoordinator.markStageCompleted(InitStage::SAFETY_AND_FAULT_MANAGER);
  gAppCoordinator.markStageCompleted(InitStage::SENSOR_MANAGER);
  gAppCoordinator.markStageCompleted(InitStage::PUMP_CONTROLLER);
  gAppCoordinator.markStageCompleted(InitStage::CRITICAL_CONTROL_READY);
  gAppCoordinator.markStageCompleted(InitStage::HISTORICAL_RECOVERY);
  gAppCoordinator.markStageCompleted(InitStage::PREDICTION_ENGINE);
  gAppCoordinator.markStageCompleted(InitStage::GLCD_AND_BUTTONS);
  gAppCoordinator.markStageCompleted(InitStage::RESOURCE_MONITORING);
  gAppCoordinator.markStageCompleted(InitStage::OPTIONAL_COMMUNICATION);
  gAppCoordinator.markStageCompleted(InitStage::READINESS_EVALUATED);

  // HW-DEF-04: Pre-warm ESP.getSketchSize() single-threaded before multicore tasks
  // start so concurrent Core 0 / Core 1 calls never collide in bootloader_mmap().
  (void)gSysHealthProvider.getSketchSizeBytes();

  const bool ipcOk = gInterCoreHub.init();
  TaskCallbacks tcb{controlSafetyTaskStep,
                    nullptr,  // Phase 18: Prediction consolidated into Core 0 StoragePredictionTask
                    storageTaskStep,
                    displayUiTaskStep,
                    nullptr,
                    networkTaskStep,
                    authWorkerTaskStep};
  const bool tasksOk = ipcOk && gTaskManager.startTasks(tcb);
  if (tasksOk) {
    // HW-DEF-01: ControlSafetyTask subscribes itself to the hardware TWDT on
    // Core 1; unsubscribe idle loopTask so TWDT supervises ControlSafetyTask.
    esp_task_wdt_delete(nullptr);
  }

  // Refresh ResourceManager AFTER all FreeRTOS tasks & optional comms are created
  // so the startup summary reports true post-boot internal heap (not pre-task heap).
  gResourceManager.tick(0UL, 0UL, true /* force */);

  // Evaluate initial readiness before printing the structured startup summary.
  {
    const SafetyTelemetrySnapshot initSf =
        gSafetyManager.getTelemetrySnapshot();
    ReadinessInputs initR{};
    initR.initComplete = true;
    initR.configCorrupted = gBootConfigCorrupted;
    initR.calibrationRequired =
        (gSensorManager.getActiveMeasurement().calibrationStatus ==
         CalibrationStatus::UNCALIBRATED);
    initR.safetyLockoutActive = initSf.lockoutActive;
    initR.safetyDegraded = (initSf.safetyState == SafetyState::DEGRADED ||
                            initSf.safetyState == SafetyState::RESTRICTED);
    initR.storageFaultActive = !gDataFs.isMounted();
    initR.criticalFailure = !tasksOk;
    initR.resourcePressure = gResourceManager.getPressureState();
    gAppCoordinator.evaluateReadiness(initR);
  }

  emitStartupDiagnostics(hwReport, tasksOk);
}

void loop() {
  if (gTaskManager.isMulticoreActive()) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    return;
  }

  gTaskManager.runSingleStep(TaskId::CONTROL_SAFETY);
  gTaskManager.runSingleStep(TaskId::STORAGE);
  gTaskManager.runSingleStep(TaskId::PREDICTION);
  gTaskManager.runSingleStep(TaskId::NETWORK);
  gTaskManager.runSingleStep(TaskId::AUTH_WORKER);
  gTaskManager.runSingleStep(TaskId::DISPLAY_UI);
  delay(25);
}
