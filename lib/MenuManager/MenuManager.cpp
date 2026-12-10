#include "MenuManager.h"

#include <stdio.h>
#include <string.h>

#include "AuthenticationManager.h"
#include "DisplayManager.h"
#include "DomesticFaultTranslator.h"
#include "feature_config.h"
#if ENABLE_BLE
#include "BleManager.h"
#endif
#include "FactoryResetManager.h"
#include "FirmwareUpdateManager.h"
#if ENABLE_EXTENDED_DIAGNOSTICS
#include "PredictiveMaintenanceEngine.h"
#endif
#include "app_config.h"
#include "version.h"

namespace tankview {
namespace ui {

namespace {
#if TANKVIEW_PROD_BUILD
// Phase 18.1 Section 8: Simplified 5-screen domestic GLCD navigation
const char* const kMainMenuItems[5] = {"Operation mode", "Pump control", "Settings",
                                       "Connectivity",   "Back to Home"};
const char* const kDomesticSettingsItems[6] = {"Water sensor", "Display", "Pump limits",
                                               "Firmware info", "Factory reset", "Back"};
const char* const kPumpControlItems[4] = {"Start pump", "Stop pump (SW)", "Reset protect", "Back"};
const char* const kOperatingModeItems[4] = {"Automatic", "Manual", "Off", "Back"};
const pump::PumpMode kOperatingModeValues[3] = {pump::PumpMode::AUTOMATIC, pump::PumpMode::MANUAL,
                                                pump::PumpMode::OFF};
#else
const char* const kMainMenuItems[8] = {"Pump control", "Operating mode", "Sensor settings",
                                       "Pump settings", "Safety & Diag", "Connectivity",
                                       "Security",      "Exit"};
const char* const kPumpControlItems[4] = {"Manual start", "Stop pump", "Reset fault", "Back"};
const char* const kOperatingModeItems[6] = {"OFF", "AUTOMATIC", "MANUAL", "PREDICTIVE", "SERVICE",
                                            "Back"};
#endif
const char* const kSecurityMenuItems[6] = {"Security status", "Auth setup",   "Pwd recovery",
                                           "Transfer owner",  "Revoke all",   "Back"};
const char* const kSecurityMenuWithOta[9] = {"Security status", "Auth setup",     "Pwd recovery",
                                             "Transfer owner",  "Revoke all",     "FW / OTA",
                                             "Auth OTA upd",    "Auth reset",     "Back"};
const char* const kConnectivityMenuItems[9] = {"Wi-Fi status",    "Direct AP info",
                                               "Toggle Direct AP", "Wi-Fi mode",
                                               "Start provision", "Reconnect",
                                               "Time sync",       "Reset network",
                                               "Back"};
const char* const kConnectivityMenuWithBle[10] = {"Wi-Fi status",    "Direct AP info",
                                                  "Toggle Direct AP", "Wi-Fi mode",
                                                  "Start provision", "Reconnect",
                                                  "Time sync",       "Reset network",
                                                  "Bluetooth",       "Back"};
const char* const kWifiModeItems[5] = {"Wi-Fi OFF", "Standalone AP", "Station (STA)", "AP + STA",
                                       "Back"};
const char* const kBluetoothMenuItems[7] = {"BLE status",  "Pair device", "Enable BLE",
                                            "Disable BLE", "Disconnect",  "Clear bonds", "Back"};
const char* const kSensorSettingsItems[6] = {"Primary sensor", "Secondary sensor", "Sensor status",
                                             "Float config", "Factory reset", "Back"};
const char* const kSensorSelectItems[4] = {"Float switch", "Reed switch", "Pressure sensor",
                                           "No sensor"};
const sensors::SensorType kSensorSelectTypes[4] = {sensors::SensorType::FLOAT_SWITCH,
                                                   sensors::SensorType::RESISTIVE_REED,
                                                   sensors::SensorType::PRESSURE_HX710,
                                                   sensors::SensorType::NONE};
const char* const kSafetyMenuItems[12] = {"Active faults", "Recent events", "Sensor health",
                                          "Pump safety",   "System health", "Ack / Mute",
                                          "Reset fault",   "Statistics",    "Storage diag",
                                          "Predictive AI", "Reset models",  "Back"};
const char* const kSafetyMenuWithMaint[13] = {"Active faults", "Recent events", "Sensor health",
                                              "Pump safety",   "System health", "Ack / Mute",
                                              "Reset fault",   "Statistics",    "Storage diag",
                                              "Predictive AI", "Reset models",  "Maintenance",
                                              "Back"};

const char* floatModeShortName(sensors::FloatControlMode m) {
    switch (m) {
        case sensors::FloatControlMode::CABLE_HYSTERESIS:
            return "Cable Hyst";
        case sensors::FloatControlMode::FIXED_HIGH_LEVEL:
            return "Fixed High";
        case sensors::FloatControlMode::FIXED_LOW_LEVEL:
            return "Fixed Low";
        case sensors::FloatControlMode::SUPPLEMENTARY:
        default:
            return "Supplem";
    }
}
}  // namespace

MenuManager::MenuManager(const sensors::SensorManager& sensorManager,
                         pump::PumpController& pumpController,
                         config::SensorConfigurationService& configService,
                         const hal::IClock& clock)
    : sensorManager_(sensorManager),
      pumpController_(pumpController),
      configService_(configService),
      clock_(clock),
      safetyManager_(nullptr),
      indicator_(nullptr),
      storageManager_(nullptr),
      predictionEngine_(nullptr),
      wifiManager_(nullptr),
      provisioningManager_(nullptr),
      authManager_(nullptr),
      physicalAuth_(nullptr),
      bleManager_(nullptr),
      maintenanceEngine_(nullptr),
      firmwareUpdate_(nullptr),
      factoryReset_(nullptr),
      displayManager_(nullptr),
      view_(MenuView::HOME),
      returnView_(MenuView::HOME),
      cursor_(0U),
      selectedFaultIndex_(0U),
      alertDismissedForInspect_(false),
      dirty_(true),
      wavePhase_(0U),
      lastAnimMs_(0U),
      nextCmdId_(100U),
      pendingAction_(PendingConfirmAction::NONE),
      pendingSensor_(sensors::SensorType::NONE),
      confirmChoiceYes_(false),
      confirmPrompt_("Confirm?"),
      bannerUntilMs_(0U) {
    statusBanner_[0] = '\0';
}

bool MenuManager::arePercentageThresholdsVisible() const {
    const sensors::SensorType primary = configService_.getPrimarySensor();
    if (primary == sensors::SensorType::RESISTIVE_REED ||
        primary == sensors::SensorType::PRESSURE_HX710) {
        return true;
    }
    return false;
}

bool MenuManager::isCriticalAlertTakingPriority() const {
    if (safetyManager_ == nullptr) {
        return false;
    }
    const safety::SafetyState st = safetyManager_->getSafetyState();
    return (st == safety::SafetyState::LOCKOUT || st == safety::SafetyState::SHUTDOWN_REQUIRED ||
            safetyManager_->getFaultManager().hasUnacknowledgedCriticalFault());
}

void MenuManager::setStatusBanner(const char* text, hal::TimeMs nowMs) {
    if (text == nullptr) {
        statusBanner_[0] = '\0';
        return;
    }
    strncpy(statusBanner_, text, sizeof(statusBanner_) - 1U);
    statusBanner_[sizeof(statusBanner_) - 1U] = '\0';
    bannerUntilMs_                            = nowMs + 3000UL;
    dirty_                                    = true;
}

void MenuManager::navigateTo(MenuView nextView) {
    view_   = nextView;
    cursor_ = 0U;
    dirty_  = true;
}

void MenuManager::openConfirmation(PendingConfirmAction action, MenuView returnView,
                                   const char* prompt, sensors::SensorType targetSensor) {
    pendingAction_    = action;
    returnView_       = returnView;
    pendingSensor_    = targetSensor;
    confirmPrompt_    = (prompt != nullptr) ? prompt : "Confirm?";
    confirmChoiceYes_ = false;  // Safe default highlight: Cancel
    view_             = MenuView::CONFIRMATION;
    dirty_            = true;
}

uint8_t MenuManager::currentMenuItemCount() const {
    switch (view_) {
        case MenuView::MAIN_MENU:
#if TANKVIEW_PROD_BUILD
            return 5U;
#else
            return 8U;
#endif
        case MenuView::CONNECTIVITY_MENU:
            return (bleManager_ != nullptr) ? 10U : 9U;
        case MenuView::CONNECTIVITY_MODE:
            return 5U;
        case MenuView::BLUETOOTH_MENU:
            return 7U;
        case MenuView::SECURITY_MENU:
            return (firmwareUpdate_ != nullptr) ? 9U : 6U;
        case MenuView::PUMP_CONTROL:
            return 4U;
        case MenuView::OPERATING_MODE:
#if TANKVIEW_PROD_BUILD
            return 4U;
#else
            return 6U;
#endif
        case MenuView::SENSOR_SETTINGS:
            return 6U;
        case MenuView::DISPLAY_SETTINGS:
            return 4U;
        case MenuView::PRIMARY_SENSOR_SELECT:
        case MenuView::SECONDARY_SENSOR_SELECT:
            return 4U;
        case MenuView::PUMP_SETTINGS:
            return arePercentageThresholdsVisible() ? 5U : 3U;
        case MenuView::FLOAT_CONFIG:
            return 3U;
        case MenuView::SAFETY_MENU:
            return (maintenanceEngine_ != nullptr) ? 13U : 12U;
        case MenuView::ACTIVE_FAULTS: {
            if (safetyManager_ == nullptr) {
                return 1U;
            }
            const size_t n = safetyManager_->getFaultManager().getActiveCount();
            return (n == 0U) ? 1U : static_cast<uint8_t>(n > 16U ? 16U : n);
        }
        case MenuView::RECENT_EVENTS: {
            if (safetyManager_ == nullptr) {
                return 1U;
            }
            const size_t n = safetyManager_->getFaultManager().getEventLog().count();
            return (n == 0U) ? 1U : static_cast<uint8_t>(n > 16U ? 16U : n);
        }
        default:
            return 1U;
    }
}

void MenuManager::executeConfirmedAction() {
    const hal::TimeMs nowMs = clock_.millis();
    switch (pendingAction_) {
        case PendingConfirmAction::SET_PRIMARY_SENSOR: {
            const config::ConfigServiceResult res = configService_.setPrimarySensor(pendingSensor_);
            setStatusBanner(res == config::ConfigServiceResult::OK ? "Primary saved"
                                                                   : "Sensor cfg err",
                            nowMs);
            navigateTo(MenuView::SENSOR_SETTINGS);
            break;
        }
        case PendingConfirmAction::SET_SECONDARY_SENSOR: {
            const config::ConfigServiceResult res =
                configService_.setSecondarySensor(pendingSensor_);
            setStatusBanner(res == config::ConfigServiceResult::OK ? "Secondary saved"
                                                                   : "Dup/Inv sensor",
                            nowMs);
            navigateTo(MenuView::SENSOR_SETTINGS);
            break;
        }
        case PendingConfirmAction::MANUAL_PUMP_START: {
            const uint32_t dur = pumpController_.getConfig().maxManualRuntimeSec;
            const pump::PumpCommand cmd = pump::PumpCommand::makeStart(
                nextCmdId_++, pump::PumpCommandSource::PHYSICAL_BUTTON, nowMs, dur, true,
                "glcd_manual_start");
            const pump::PumpCommandResult res = pumpController_.submitCommand(cmd);
            setStatusBanner(res.code == pump::PumpCommandResultCode::ACCEPTED ? "Pump started"
                                                                              : res.detail,
                            nowMs);
            navigateTo(MenuView::PUMP_STATUS);
            break;
        }
        case PendingConfirmAction::FACTORY_RESET: {
            if (factoryReset_ != nullptr) {
                const storage::FactoryResetResult fr = factoryReset_->executeReset(
                    storage::FactoryResetScope::RESET_FULL_FACTORY, nullptr, true, 0UL, "glcd");
                setStatusBanner(fr.ok ? (fr.safetyLockoutPreserved ? "Reset (lock kept)"
                                                                   : "Factory reset OK")
                                      : "Reset denied",
                                nowMs);
            } else {
                const config::ConfigServiceResult res = configService_.factoryReset();
                setStatusBanner(res == config::ConfigServiceResult::OK ? "Defaults set"
                                                                       : "Reset err",
                                nowMs);
            }
            navigateTo(MenuView::HOME);
            break;
        }
        case PendingConfirmAction::CYCLE_FLOAT_MODE: {
            sensors::FloatSwitchConfig fcfg =
                configService_.getCurrentConfig().sensorConfig.floatConfig;
            const uint8_t nextMode = (static_cast<uint8_t>(fcfg.controlMode) + 1U) % 4U;
            fcfg.controlMode       = static_cast<sensors::FloatControlMode>(nextMode);
            configService_.updateFloatConfig(fcfg);
            setStatusBanner(floatModeShortName(fcfg.controlMode), nowMs);
            navigateTo(MenuView::FLOAT_CONFIG);
            break;
        }
        case PendingConfirmAction::REQUEST_FAULT_RESET: {
            const pump::PumpCommand cmd = pump::PumpCommand::makeResetFault(
                nextCmdId_++, pump::PumpCommandSource::PHYSICAL_BUTTON, nowMs, true);
            const pump::PumpCommandResult res = pumpController_.submitCommand(cmd);
            bool safetyCleared = true;
            if (safetyManager_ != nullptr && safetyManager_->isLockoutActive()) {
                safetyCleared = safetyManager_->requestFaultReset(true);
            }
            if (res.code == pump::PumpCommandResultCode::ACCEPTED && safetyCleared) {
                alertDismissedForInspect_ = false;
                setStatusBanner("Faults reset", nowMs);
            } else {
                setStatusBanner("Reset denied", nowMs);
            }
            navigateTo(returnView_);
            break;
        }
        case PendingConfirmAction::RESET_LEARNED_MODELS: {
            if (predictionEngine_ != nullptr) {
                predictionEngine_->resetLearnedModels(
                    prediction::ModelInvalidationReason::MANUAL_RESET);
                setStatusBanner("Models reset", nowMs);
            } else {
                setStatusBanner("Pred unavail", nowMs);
            }
            navigateTo(returnView_);
            break;
        }
        case PendingConfirmAction::RESET_NETWORK_CONFIG: {
            if (provisioningManager_ != nullptr && provisioningManager_->isActive()) {
                provisioningManager_->stopProvisioning(false);
            }
            if (wifiManager_ != nullptr) {
                wifiManager_->resetNetworkConfiguration();
                setStatusBanner("Network reset", nowMs);
            } else {
                setStatusBanner("WiFi unavail", nowMs);
            }
            navigateTo(returnView_);
            break;
        }
        case PendingConfirmAction::REVOKE_ALL_SESSIONS: {
            if (authManager_ != nullptr) {
                (void)authManager_->revokeAllSessions(0UL, "glcd");
                setStatusBanner("Sessions revoked", nowMs);
            } else {
                setStatusBanner("Auth unavail", nowMs);
            }
            navigateTo(returnView_);
            break;
        }
        case PendingConfirmAction::CLEAR_BLE_BONDS: {
#if ENABLE_BLE
            if (bleManager_ != nullptr) {
                bleManager_->clearAllTrustedDevices(true);
                setStatusBanner("BLE bonds cleared", nowMs);
            } else
#endif
            {
                setStatusBanner("BLE unavail", nowMs);
            }
            navigateTo(returnView_);
            break;
        }
        case PendingConfirmAction::NONE:
        default:
            navigateTo(returnView_);
            break;
    }
    pendingAction_ = PendingConfirmAction::NONE;
}

void MenuManager::handleMenuSelect() {
    const hal::TimeMs nowMs = clock_.millis();
    switch (view_) {
        case MenuView::MAIN_MENU:
#if TANKVIEW_PROD_BUILD
            if (cursor_ == 0U) {
                navigateTo(MenuView::OPERATING_MODE);
            } else if (cursor_ == 1U) {
                navigateTo(MenuView::PUMP_CONTROL);
            } else if (cursor_ == 2U) {
                navigateTo(MenuView::SENSOR_SETTINGS);
            } else if (cursor_ == 3U) {
                navigateTo(MenuView::CONNECTIVITY_MENU);
            } else {
                navigateTo(MenuView::HOME);
            }
#else
            if (cursor_ == 0U) {
                navigateTo(MenuView::PUMP_CONTROL);
            } else if (cursor_ == 1U) {
                navigateTo(MenuView::OPERATING_MODE);
            } else if (cursor_ == 2U) {
                navigateTo(MenuView::SENSOR_SETTINGS);
            } else if (cursor_ == 3U) {
                navigateTo(MenuView::PUMP_SETTINGS);
            } else if (cursor_ == 4U) {
                navigateTo(safetyManager_ != nullptr ? MenuView::SAFETY_MENU
                                                     : MenuView::DIAGNOSTICS);
            } else if (cursor_ == 5U) {
                navigateTo(MenuView::CONNECTIVITY_MENU);
            } else if (cursor_ == 6U) {
                navigateTo(MenuView::SECURITY_MENU);
            } else {
                navigateTo(MenuView::HOME);
            }
#endif
            break;

        case MenuView::SECURITY_MENU:
            if (cursor_ == 0U) {
                navigateTo(MenuView::SECURITY_STATUS);
            } else if (cursor_ == 1U || cursor_ == 2U || cursor_ == 3U) {
                auth::PhysicalAuthorizationService* pa =
                    (physicalAuth_ != nullptr)
                        ? physicalAuth_
                        : (authManager_ != nullptr ? &authManager_->getPhysicalAuth() : nullptr);
                if (pa != nullptr) {
                    const auth::PhysicalAuthOperation op =
                        (cursor_ == 1U)
                            ? auth::PhysicalAuthOperation::PHYS_OP_INITIAL_ADMIN_SETUP
                            : ((cursor_ == 2U)
                                   ? ((authManager_ != nullptr &&
                                       authManager_->getUserManager().isCorrupted())
                                          ? auth::PhysicalAuthOperation::PHYS_OP_CORRUPTION_RECOVERY
                                          : auth::PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY)
                                   : auth::PhysicalAuthOperation::PHYS_OP_OWNERSHIP_TRANSFER);
                    pa->grantPhysicalAuthorization(op);
                    navigateTo(MenuView::PHYSICAL_AUTH_PROMPT);
                } else {
                    setStatusBanner("Auth unavail", nowMs);
                }
            } else if (cursor_ == 4U) {
                openConfirmation(PendingConfirmAction::REVOKE_ALL_SESSIONS,
                                 MenuView::SECURITY_MENU, "Revoke all sess?");
            } else if (firmwareUpdate_ != nullptr && cursor_ == 5U) {
                navigateTo(firmwareUpdate_->getRecoveryStatus().active ? MenuView::RECOVERY_MODE
                                                                       : MenuView::FIRMWARE_STATUS);
            } else if (firmwareUpdate_ != nullptr && (cursor_ == 6U || cursor_ == 7U)) {
                auth::PhysicalAuthorizationService* pa =
                    (physicalAuth_ != nullptr)
                        ? physicalAuth_
                        : (authManager_ != nullptr ? &authManager_->getPhysicalAuth() : nullptr);
                if (pa != nullptr) {
                    pa->grantPhysicalAuthorization(
                        cursor_ == 6U ? auth::PhysicalAuthOperation::PHYS_OP_FIRMWARE_UPDATE
                                      : auth::PhysicalAuthOperation::PHYS_OP_FACTORY_RESET);
                    navigateTo(MenuView::PHYSICAL_AUTH_PROMPT);
                } else {
                    setStatusBanner("Auth unavail", nowMs);
                }
            } else {
                navigateTo(MenuView::MAIN_MENU);
            }
            break;

        case MenuView::CONNECTIVITY_MENU:
            if (cursor_ == 0U) {
                navigateTo(MenuView::CONNECTIVITY_STATUS);
            } else if (cursor_ == 1U) {
                navigateTo(MenuView::DIRECT_AP_INFO);
            } else if (cursor_ == 2U) {
                if (wifiManager_ != nullptr) {
                    if (provisioningManager_ != nullptr && provisioningManager_->isActive()) {
                        provisioningManager_->stopProvisioning(false);
                    }
                    const bool ok = wifiManager_->toggleStandaloneAp();
                    const bool apNow =
                        (wifiManager_->getApState() == network::ApLinkState::AP_LOCAL_ACTIVE);
                    setStatusBanner(ok ? (apNow ? "Direct AP ON" : "Direct AP OFF") : "AP toggle err",
                                    nowMs);
                    if (ok && apNow) {
                        navigateTo(MenuView::DIRECT_AP_INFO);
                    }
                }
            } else if (cursor_ == 3U) {
                navigateTo(MenuView::CONNECTIVITY_MODE);
            } else if (cursor_ == 4U) {
                if (provisioningManager_ != nullptr) {
                    if (!provisioningManager_->isActive()) {
                        provisioningManager_->startProvisioning();
                    }
                    navigateTo(MenuView::PROVISIONING_ACTIVE);
                } else {
                    setStatusBanner("Prov unavail", nowMs);
                }
            } else if (cursor_ == 5U) {
                if (wifiManager_ != nullptr) {
                    network::NetworkCommand cmd{};
                    cmd.commandId   = nextCmdId_++;
                    cmd.type        = network::NetworkCommandType::RECONNECT_NETWORK;
                    cmd.source      = network::NetworkCommandSource::SRC_GLCD_BUTTON;
                    cmd.createdAtMs = nowMs;
                    cmd.authorized  = true;
                    const network::NetworkCommandResult r = wifiManager_->executeCommand(cmd);
                    setStatusBanner(r.detail, nowMs);
                }
            } else if (cursor_ == 6U) {
                navigateTo(MenuView::TIME_SYNC_STATUS);
            } else if (cursor_ == 7U) {
                openConfirmation(PendingConfirmAction::RESET_NETWORK_CONFIG,
                                 MenuView::CONNECTIVITY_MENU, "Reset Wi-Fi?");
            } else if (cursor_ == 8U && bleManager_ != nullptr) {
                navigateTo(MenuView::BLUETOOTH_MENU);
            } else {
                navigateTo(MenuView::MAIN_MENU);
            }
            break;

        case MenuView::CONNECTIVITY_MODE:
            if (cursor_ < 4U && wifiManager_ != nullptr) {
                if (provisioningManager_ != nullptr && provisioningManager_->isActive()) {
                    provisioningManager_->stopProvisioning(false);
                }
                static const network::WiFiOperatingMode kModeMap[4] = {
                    network::WiFiOperatingMode::WIFI_DISABLED,
                    network::WiFiOperatingMode::ACCESS_POINT,
                    network::WiFiOperatingMode::STATION,
                    network::WiFiOperatingMode::AP_STATION};
                network::NetworkCommand cmd{};
                cmd.commandId   = nextCmdId_++;
                cmd.type        = network::NetworkCommandType::SET_WIFI_MODE;
                cmd.source      = network::NetworkCommandSource::SRC_GLCD_BUTTON;
                cmd.createdAtMs = nowMs;
                cmd.authorized  = true;
                cmd.targetMode  = kModeMap[cursor_];
                const network::NetworkCommandResult r = wifiManager_->executeCommand(cmd);
                setStatusBanner(r.code == network::NetworkCommandResultCode::RES_ACCEPTED
                                    ? network::wifiModeToStr(kModeMap[cursor_])
                                    : r.detail,
                                nowMs);
                if (kModeMap[cursor_] == network::WiFiOperatingMode::ACCESS_POINT) {
                    navigateTo(MenuView::DIRECT_AP_INFO);
                } else {
                    navigateTo(MenuView::CONNECTIVITY_STATUS);
                }
            } else {
                navigateTo(MenuView::CONNECTIVITY_MENU);
            }
            break;

        case MenuView::BLUETOOTH_MENU:
#if ENABLE_BLE
            if (cursor_ == 0U) {
                navigateTo(MenuView::BLUETOOTH_STATUS);
            } else if (cursor_ == 1U) {
                if (bleManager_ != nullptr && bleManager_->openPhysicalPairingWindow()) {
                    navigateTo(MenuView::BLUETOOTH_PAIRING);
                } else {
                    setStatusBanner("BLE pair unavail", nowMs);
                }
            } else if (cursor_ == 2U) {
                if (bleManager_ != nullptr) {
                    bleManager_->setEnabled(true);
                    setStatusBanner("BLE enabled", nowMs);
                }
            } else if (cursor_ == 3U) {
                if (bleManager_ != nullptr) {
                    bleManager_->setEnabled(false);
                    setStatusBanner("BLE disabled", nowMs);
                }
            } else if (cursor_ == 4U) {
                if (bleManager_ != nullptr) {
                    bleManager_->disconnectActiveClient();
                    setStatusBanner("BLE disconn", nowMs);
                }
            } else if (cursor_ == 5U) {
                openConfirmation(PendingConfirmAction::CLEAR_BLE_BONDS, MenuView::BLUETOOTH_MENU,
                                 "Clear BLE bonds?");
            } else {
                navigateTo(MenuView::CONNECTIVITY_MENU);
            }
#else
            setStatusBanner("BLE disabled", nowMs);
            navigateTo(MenuView::CONNECTIVITY_MENU);
#endif
            break;

        case MenuView::PUMP_CONTROL:
            if (cursor_ == 0U) {
                openConfirmation(PendingConfirmAction::MANUAL_PUMP_START, MenuView::PUMP_CONTROL,
                                 "Start pump?");
            } else if (cursor_ == 1U) {
                const pump::PumpCommand cmd = pump::PumpCommand::makeStop(
                    nextCmdId_++, pump::PumpCommandSource::PHYSICAL_BUTTON, nowMs, "glcd_stop");
                pumpController_.submitCommand(cmd);
                setStatusBanner("Pump stopped", nowMs);
            } else if (cursor_ == 2U) {
                openConfirmation(PendingConfirmAction::REQUEST_FAULT_RESET, MenuView::PUMP_CONTROL,
                                 "Reset fault?");
            } else {
                navigateTo(MenuView::MAIN_MENU);
            }
            break;

        case MenuView::OPERATING_MODE: {
#if TANKVIEW_PROD_BUILD
            if (cursor_ >= 3U) {
                navigateTo(MenuView::MAIN_MENU);
                break;
            }
            const pump::PumpMode target = kOperatingModeValues[cursor_];
#else
            if (cursor_ >= 5U) {
                navigateTo(MenuView::MAIN_MENU);
                break;
            }
            const pump::PumpMode target = static_cast<pump::PumpMode>(cursor_);
#endif
            const pump::PumpCommand cmd = pump::PumpCommand::makeSetMode(
                nextCmdId_++, pump::PumpCommandSource::PHYSICAL_BUTTON, nowMs, target, true);
            const pump::PumpCommandResult res = pumpController_.submitCommand(cmd);
            if (res.code == pump::PumpCommandResultCode::ACCEPTED) {
                configService_.setOperatingModePreference(target);
                setStatusBanner(pump::pumpModeToStr(target), nowMs);
            } else {
                setStatusBanner(res.code == pump::PumpCommandResultCode::NOT_READY ? "NOT READY"
                                                                                   : res.detail,
                                nowMs);
            }
            break;
        }

        case MenuView::SENSOR_SETTINGS:
#if TANKVIEW_PROD_BUILD
            if (cursor_ == 0U) {
                navigateTo(MenuView::PRIMARY_SENSOR_SELECT);
            } else if (cursor_ == 1U) {
                navigateTo(MenuView::DISPLAY_SETTINGS);
            } else if (cursor_ == 2U) {
                navigateTo(MenuView::PUMP_SETTINGS);
            } else if (cursor_ == 3U) {
                navigateTo(MenuView::FIRMWARE_STATUS);
            } else if (cursor_ == 4U) {
                openConfirmation(PendingConfirmAction::FACTORY_RESET, MenuView::SENSOR_SETTINGS,
                                 "Factory reset?");
            } else {
                navigateTo(MenuView::MAIN_MENU);
            }
#else
            if (cursor_ == 0U) {
                navigateTo(MenuView::PRIMARY_SENSOR_SELECT);
            } else if (cursor_ == 1U) {
                navigateTo(MenuView::SECONDARY_SENSOR_SELECT);
            } else if (cursor_ == 2U) {
                navigateTo(MenuView::DIAGNOSTICS);
            } else if (cursor_ == 3U) {
                navigateTo(MenuView::FLOAT_CONFIG);
            } else if (cursor_ == 4U) {
                openConfirmation(PendingConfirmAction::FACTORY_RESET, MenuView::SENSOR_SETTINGS,
                                 "Factory reset?");
            } else {
                navigateTo(MenuView::MAIN_MENU);
            }
#endif
            break;

        case MenuView::DISPLAY_SETTINGS: {
            uint8_t contrast = displayManager_ != nullptr ? displayManager_->getContrast()
                                                          : app_config::DISPLAY_DEFAULT_CONTRAST;
            uint16_t timeout = displayManager_ != nullptr ? displayManager_->getSleepTimeoutSec()
                                                          : app_config::DISPLAY_DEFAULT_TIMEOUT_SEC;
            if (cursor_ == 0U) {
                contrast = (contrast + 5U > app_config::DISPLAY_CONTRAST_MAX)
                               ? app_config::DISPLAY_CONTRAST_MIN
                               : static_cast<uint8_t>(contrast + 5U);
            } else if (cursor_ == 1U) {
                if (timeout == 0U) {
                    timeout = 30U;
                } else if (timeout == 30U) {
                    timeout = 60U;
                } else if (timeout == 60U) {
                    timeout = 300U;
                } else {
                    timeout = 0U;
                }
            } else if (cursor_ == 2U) {
                contrast = app_config::DISPLAY_DEFAULT_CONTRAST;
            } else {
                navigateTo(MenuView::SENSOR_SETTINGS);
                break;
            }
            if (displayManager_ != nullptr) {
                (void)displayManager_->setContrast(contrast);
                displayManager_->setSleepTimeoutSec(timeout);
            }
            if (storageManager_ != nullptr) {
                storage::DeviceConfigurationRecord dc = storageManager_->getDeviceConfig();
                dc.displayContrast                    = contrast;
                dc.displaySleepTimeoutSec             = timeout;
                (void)storageManager_->saveDeviceConfig(dc);
            }
            setStatusBanner("Display saved", nowMs);
            dirty_ = true;
            break;
        }

        case MenuView::PRIMARY_SENSOR_SELECT:
            openConfirmation(PendingConfirmAction::SET_PRIMARY_SENSOR,
                             MenuView::PRIMARY_SENSOR_SELECT, "Set primary?",
                             kSensorSelectTypes[cursor_ % 4U]);
            break;

        case MenuView::SECONDARY_SENSOR_SELECT:
            openConfirmation(PendingConfirmAction::SET_SECONDARY_SENSOR,
                             MenuView::SECONDARY_SENSOR_SELECT, "Set secondary?",
                             kSensorSelectTypes[cursor_ % 4U]);
            break;

        case MenuView::FLOAT_CONFIG:
            if (cursor_ == 0U) {
                openConfirmation(PendingConfirmAction::CYCLE_FLOAT_MODE, MenuView::FLOAT_CONFIG,
                                 "Change float?");
            } else if (cursor_ == 1U) {
                sensors::FloatSwitchConfig fcfg =
                    configService_.getCurrentConfig().sensorConfig.floatConfig;
                fcfg.normallyOpen = !fcfg.normallyOpen;
                configService_.updateFloatConfig(fcfg);
                setStatusBanner(fcfg.normallyOpen ? "Float: NO" : "Float: NC", nowMs);
            } else {
                navigateTo(MenuView::SENSOR_SETTINGS);
            }
            break;

        case MenuView::PUMP_SETTINGS: {
            pump::PumpConfiguration pcfg = configService_.getCurrentConfig().pumpConfig;
            const bool showPct           = arePercentageThresholdsVisible();
            if (showPct && cursor_ == 0U) {
                pcfg.autoStartThresholdPct =
                    (pcfg.autoStartThresholdPct + 5.0f >= pcfg.autoStopThresholdPct)
                        ? 15.0f
                        : (pcfg.autoStartThresholdPct + 5.0f);
                configService_.updatePumpConfig(pcfg);
            } else if (showPct && cursor_ == 1U) {
                pcfg.autoStopThresholdPct =
                    (pcfg.autoStopThresholdPct + 5.0f > 95.0f)
                        ? (pcfg.autoStartThresholdPct + 10.0f)
                        : (pcfg.autoStopThresholdPct + 5.0f);
                configService_.updatePumpConfig(pcfg);
            } else if ((showPct && cursor_ == 2U) || (!showPct && cursor_ == 0U)) {
                pcfg.maxContinuousRuntimeSec =
                    (pcfg.maxContinuousRuntimeSec >= 3600UL) ? 600UL
                                                             : (pcfg.maxContinuousRuntimeSec + 300UL);
                configService_.updatePumpConfig(pcfg);
            } else if ((showPct && cursor_ == 3U) || (!showPct && cursor_ == 1U)) {
                pcfg.minRestartIntervalSec =
                    (pcfg.minRestartIntervalSec >= 300UL) ? 30UL
                                                          : (pcfg.minRestartIntervalSec + 30UL);
                configService_.updatePumpConfig(pcfg);
            } else {
                navigateTo(MenuView::MAIN_MENU);
            }
            dirty_ = true;
            break;
        }

        case MenuView::SAFETY_MENU:
            if (cursor_ == 0U) {
                navigateTo(MenuView::ACTIVE_FAULTS);
            } else if (cursor_ == 1U) {
                navigateTo(MenuView::RECENT_EVENTS);
            } else if (cursor_ == 2U) {
                navigateTo(MenuView::DIAGNOSTICS);
            } else if (cursor_ == 3U) {
                navigateTo(MenuView::PUMP_SAFETY);
            } else if (cursor_ == 4U) {
                navigateTo(MenuView::SYSTEM_HEALTH);
            } else if (cursor_ == 5U) {
                // Acknowledge active faults & mute audible buzzer (NEVER clears unsafe condition!)
                if (safetyManager_ != nullptr) {
                    safetyManager_->acknowledgeAllActiveFaults();
                }
                if (indicator_ != nullptr) {
                    const uint32_t muteSec =
                        (safetyManager_ != nullptr)
                            ? safetyManager_->getPolicy().defaultMuteDurationSec
                            : app_config::BUZZER_MUTE_DEFAULT_SEC;
                    indicator_->muteAudibleAlarm(muteSec * 1000UL);
                }
                setStatusBanner("Ack & Buzzer Muted", nowMs);
            } else if (cursor_ == 6U) {
                openConfirmation(PendingConfirmAction::REQUEST_FAULT_RESET, MenuView::SAFETY_MENU,
                                 "Reset faults?");
            } else if (cursor_ == 7U) {
                navigateTo(MenuView::STATISTICS);
            } else if (cursor_ == 8U) {
                navigateTo(MenuView::STORAGE_DIAGNOSTICS);
            } else if (cursor_ == 9U) {
                navigateTo(MenuView::PREDICTIVE_OVERVIEW);
            } else if (cursor_ == 10U) {
                openConfirmation(PendingConfirmAction::RESET_LEARNED_MODELS, MenuView::SAFETY_MENU,
                                 "Reset models?");
            } else if (cursor_ == 11U && maintenanceEngine_ != nullptr) {
                navigateTo(MenuView::MAINTENANCE_STATUS);
            } else {
                navigateTo(MenuView::MAIN_MENU);
            }
            break;

        case MenuView::ACTIVE_FAULTS:
            // Inspect fault detail WITHOUT clearing the fault!
            if (safetyManager_ != nullptr &&
                safetyManager_->getFaultManager().getActiveCount() > 0U) {
                selectedFaultIndex_ = cursor_;
                navigateTo(MenuView::FAULT_DETAIL);
            } else {
                navigateTo(MenuView::SAFETY_MENU);
            }
            break;

        case MenuView::FAULT_DETAIL: {
            // SW2 on detail acknowledges that fault (never clears active unsafe condition)
            if (safetyManager_ != nullptr) {
                const fault::FaultRecord* rec =
                    safetyManager_->getFaultManager().getActiveFault(selectedFaultIndex_);
                if (rec != nullptr) {
                    safetyManager_->acknowledgeFault(rec->faultId);
                    if (indicator_ != nullptr) {
                        indicator_->muteAudibleAlarm(
                            safetyManager_->getPolicy().defaultMuteDurationSec * 1000UL);
                    }
                    setStatusBanner("Fault acked", nowMs);
                }
            }
            dirty_ = true;
            break;
        }

        default:
            navigateTo(MenuView::HOME);
            break;
    }
}

display::DisplayNavAction MenuManager::onButtonEvent(const hal::ButtonEvent& event) {
    const hal::TimeMs nowMs = clock_.millis();

    // PRIORITY SOFTWARE STOP: SW1+SW2 chord from ANY screen stops pump immediately before menu nav.
    // Explicitly a software convenience stop (NOT an independent hardware E-stop).
    if (event.id == hal::ButtonId::CHORD_SW1_SW2 &&
        event.type == hal::ButtonEventType::CHORD_PRESS) {
        const pump::PumpCommand stopCmd = pump::PumpCommand::makeStop(
            nextCmdId_++, pump::PumpCommandSource::PHYSICAL_BUTTON, nowMs, "chord_priority_stop");
        pumpController_.submitCommand(stopCmd);
        setStatusBanner("SW STOP SENT", nowMs);
        if (view_ == MenuView::CONFIRMATION) {
            navigateTo(returnView_);
        }
        return display::DisplayNavAction::NONE;
    }

    // Confirmation screen mappings (safe default: Cancel)
    if (view_ == MenuView::CONFIRMATION) {
        if (event.id == hal::ButtonId::SW1 && event.type == hal::ButtonEventType::SHORT_CLICK) {
            confirmChoiceYes_ = !confirmChoiceYes_;
            dirty_            = true;
        } else if (event.id == hal::ButtonId::SW2 &&
                   event.type == hal::ButtonEventType::SHORT_CLICK) {
            if (confirmChoiceYes_) {
                executeConfirmedAction();
            } else {
                setStatusBanner("Cancelled", nowMs);
                navigateTo(returnView_);
            }
        } else if (event.id == hal::ButtonId::SW2 &&
                   event.type == hal::ButtonEventType::LONG_PRESS) {
            setStatusBanner("Cancelled", nowMs);
            navigateTo(returnView_);
        }
        return display::DisplayNavAction::NONE;
    }

    // Critical fault priority screen handling: allow inspecting or muting WITHOUT clearing fault!
    if (view_ == MenuView::CRITICAL_FAULT_ALERT) {
        if (event.id == hal::ButtonId::SW1 && event.type == hal::ButtonEventType::SHORT_CLICK) {
            alertDismissedForInspect_ = true;
            navigateTo(MenuView::ACTIVE_FAULTS);
        } else if (event.id == hal::ButtonId::SW1 &&
                   event.type == hal::ButtonEventType::LONG_PRESS) {
            alertDismissedForInspect_ = true;
            navigateTo(MenuView::SAFETY_MENU);
        } else if (event.id == hal::ButtonId::SW2 &&
                   event.type == hal::ButtonEventType::SHORT_CLICK) {
            if (safetyManager_ != nullptr) {
                safetyManager_->acknowledgeAllActiveFaults();
            }
            if (indicator_ != nullptr) {
                indicator_->muteAudibleAlarm(app_config::BUZZER_MUTE_DEFAULT_SEC * 1000UL);
            }
            setStatusBanner("Ack & Muted", nowMs);
        } else if (event.id == hal::ButtonId::SW2 &&
                   event.type == hal::ButtonEventType::LONG_PRESS) {
            alertDismissedForInspect_ = true;
            navigateTo(MenuView::SAFETY_MENU);
        }
        return display::DisplayNavAction::NONE;
    }

    // Monitoring / read-only diagnostic screens
    if (view_ == MenuView::HOME || view_ == MenuView::PUMP_STATUS ||
        view_ == MenuView::DIAGNOSTICS || view_ == MenuView::PUMP_SAFETY ||
        view_ == MenuView::SYSTEM_HEALTH || view_ == MenuView::STATISTICS ||
        view_ == MenuView::STORAGE_DIAGNOSTICS || view_ == MenuView::PREDICTIVE_OVERVIEW ||
        view_ == MenuView::PREDICTIVE_DETAILS || view_ == MenuView::CONNECTIVITY_STATUS ||
        view_ == MenuView::DIRECT_AP_INFO || view_ == MenuView::PROVISIONING_ACTIVE ||
        view_ == MenuView::TIME_SYNC_STATUS ||
        view_ == MenuView::SECURITY_STATUS || view_ == MenuView::PHYSICAL_AUTH_PROMPT ||
        view_ == MenuView::BLUETOOTH_STATUS || view_ == MenuView::BLUETOOTH_PAIRING ||
        view_ == MenuView::MAINTENANCE_STATUS || view_ == MenuView::FIRMWARE_STATUS ||
        view_ == MenuView::RECOVERY_MODE) {
        if (event.id == hal::ButtonId::SW1 && event.type == hal::ButtonEventType::SHORT_CLICK) {
#if TANKVIEW_PROD_BUILD
            if (view_ == MenuView::HOME) {
                navigateTo(MenuView::MAIN_MENU);
            } else if (view_ == MenuView::CONNECTIVITY_STATUS) {
                navigateTo(MenuView::DIRECT_AP_INFO);
            } else if (view_ == MenuView::DIRECT_AP_INFO) {
                if (wifiManager_ != nullptr) {
                    if (provisioningManager_ != nullptr && provisioningManager_->isActive()) {
                        provisioningManager_->stopProvisioning(false);
                    }
                    const bool ok = wifiManager_->toggleStandaloneAp();
                    const bool apNow =
                        (wifiManager_->getApState() == network::ApLinkState::AP_LOCAL_ACTIVE);
                    setStatusBanner(ok ? (apNow ? "Direct AP ON" : "Direct AP OFF") : "AP toggle err",
                                    event.timestampMs);
                    dirty_ = true;
                }
            } else {
                navigateTo(MenuView::HOME);
            }
#else
            if (view_ == MenuView::HOME) {
                navigateTo(MenuView::PUMP_STATUS);
            } else if (view_ == MenuView::PUMP_STATUS) {
                navigateTo(MenuView::DIAGNOSTICS);
            } else if (view_ == MenuView::DIAGNOSTICS && safetyManager_ != nullptr) {
                navigateTo(MenuView::PUMP_SAFETY);
            } else if (view_ == MenuView::PUMP_SAFETY) {
                navigateTo(MenuView::SYSTEM_HEALTH);
            } else if (view_ == MenuView::SYSTEM_HEALTH && storageManager_ != nullptr) {
                navigateTo(MenuView::STATISTICS);
            } else if (view_ == MenuView::STATISTICS) {
                navigateTo(MenuView::STORAGE_DIAGNOSTICS);
            } else if (view_ == MenuView::STORAGE_DIAGNOSTICS && predictionEngine_ != nullptr) {
                navigateTo(MenuView::PREDICTIVE_OVERVIEW);
            } else if (view_ == MenuView::PREDICTIVE_OVERVIEW) {
                navigateTo(MenuView::PREDICTIVE_DETAILS);
            } else if (view_ == MenuView::CONNECTIVITY_STATUS) {
                navigateTo(MenuView::DIRECT_AP_INFO);
            } else if (view_ == MenuView::DIRECT_AP_INFO) {
                if (wifiManager_ != nullptr) {
                    if (provisioningManager_ != nullptr && provisioningManager_->isActive()) {
                        provisioningManager_->stopProvisioning(false);
                    }
                    const bool ok = wifiManager_->toggleStandaloneAp();
                    const bool apNow =
                        (wifiManager_->getApState() == network::ApLinkState::AP_LOCAL_ACTIVE);
                    setStatusBanner(ok ? (apNow ? "Direct AP ON" : "Direct AP OFF") : "AP toggle err",
                                    event.timestampMs);
                    dirty_ = true;
                }
            } else {
                navigateTo(MenuView::HOME);
            }
#endif
        } else if (event.id == hal::ButtonId::SW1 &&
                   event.type == hal::ButtonEventType::LONG_PRESS) {
            navigateTo(MenuView::MAIN_MENU);
        } else if (event.id == hal::ButtonId::SW2 &&
                   event.type == hal::ButtonEventType::SHORT_CLICK) {
#if TANKVIEW_PROD_BUILD
            if (view_ == MenuView::HOME) {
                if (indicator_ != nullptr && indicator_->isBuzzerOn()) {
                    indicator_->muteAudibleAlarm(app_config::BUZZER_MUTE_DEFAULT_SEC * 1000UL);
                    setStatusBanner("Alarm muted", nowMs);
                } else if (pumpController_.getTelemetrySnapshot().commandedRelayOn) {
                    const pump::PumpCommand cmd = pump::PumpCommand::makeStop(
                        nextCmdId_++, pump::PumpCommandSource::PHYSICAL_BUTTON, nowMs,
                        "glcd_home_sw_stop");
                    pumpController_.submitCommand(cmd);
                    setStatusBanner("Pump stopped (SW)", nowMs);
                } else {
                    navigateTo(MenuView::PUMP_CONTROL);
                }
            } else {
                navigateTo(MenuView::HOME);
            }
#else
            if (view_ == MenuView::HOME) {
                navigateTo(MenuView::PUMP_STATUS);
            } else if (view_ == MenuView::PREDICTIVE_OVERVIEW) {
                navigateTo(MenuView::PREDICTIVE_DETAILS);
            } else {
                navigateTo(MenuView::HOME);
            }
#endif
        } else if (event.id == hal::ButtonId::SW2 &&
                   event.type == hal::ButtonEventType::LONG_PRESS) {
            if (view_ == MenuView::PUMP_SAFETY || view_ == MenuView::SYSTEM_HEALTH ||
                view_ == MenuView::STATISTICS || view_ == MenuView::STORAGE_DIAGNOSTICS ||
                view_ == MenuView::PREDICTIVE_OVERVIEW || view_ == MenuView::PREDICTIVE_DETAILS ||
                view_ == MenuView::MAINTENANCE_STATUS || view_ == MenuView::FIRMWARE_STATUS ||
        view_ == MenuView::RECOVERY_MODE) {
                navigateTo(MenuView::SAFETY_MENU);
            } else if (view_ == MenuView::CONNECTIVITY_STATUS ||
                       view_ == MenuView::DIRECT_AP_INFO ||
                       view_ == MenuView::PROVISIONING_ACTIVE ||
                       view_ == MenuView::TIME_SYNC_STATUS) {
                navigateTo(MenuView::CONNECTIVITY_MENU);
            } else if (view_ == MenuView::SECURITY_STATUS ||
                       view_ == MenuView::PHYSICAL_AUTH_PROMPT ||
                       view_ == MenuView::FIRMWARE_STATUS ||
                       view_ == MenuView::RECOVERY_MODE) {
                navigateTo(MenuView::SECURITY_MENU);
            } else if (view_ == MenuView::BLUETOOTH_STATUS ||
                       view_ == MenuView::BLUETOOTH_PAIRING) {
#if ENABLE_BLE
                if (view_ == MenuView::BLUETOOTH_PAIRING && bleManager_ != nullptr) {
                    bleManager_->closePhysicalPairingWindow();
                }
#endif
                navigateTo(MenuView::BLUETOOTH_MENU);
            } else {
                navigateTo(MenuView::HOME);
            }
        }
        return display::DisplayNavAction::NONE;
    }

    // Standard list & detail menu screens
    if (event.id == hal::ButtonId::SW1 && event.type == hal::ButtonEventType::SHORT_CLICK) {
        const uint8_t n = currentMenuItemCount();
        cursor_         = static_cast<uint8_t>((cursor_ + 1U) % n);
        dirty_          = true;
    } else if (event.id == hal::ButtonId::SW2 && event.type == hal::ButtonEventType::SHORT_CLICK) {
        handleMenuSelect();
    } else if (event.id == hal::ButtonId::SW2 && event.type == hal::ButtonEventType::LONG_PRESS) {
        if (view_ == MenuView::MAIN_MENU) {
            navigateTo(MenuView::HOME);
        } else if (view_ == MenuView::PRIMARY_SENSOR_SELECT ||
                   view_ == MenuView::SECONDARY_SENSOR_SELECT ||
                   view_ == MenuView::FLOAT_CONFIG || view_ == MenuView::DISPLAY_SETTINGS) {
            navigateTo(MenuView::SENSOR_SETTINGS);
        } else if (view_ == MenuView::FAULT_DETAIL) {
            navigateTo(MenuView::ACTIVE_FAULTS);
        } else if (view_ == MenuView::ACTIVE_FAULTS || view_ == MenuView::RECENT_EVENTS) {
            navigateTo(MenuView::SAFETY_MENU);
        } else if (view_ == MenuView::BLUETOOTH_MENU ||
                   view_ == MenuView::CONNECTIVITY_MODE) {
            navigateTo(MenuView::CONNECTIVITY_MENU);
        } else {
            navigateTo(MenuView::MAIN_MENU);
        }
    }

    return display::DisplayNavAction::NONE;
}

bool MenuManager::needsRedraw(hal::TimeMs nowMs) const {
    if (dirty_) {
        return true;
    }
    if (isCriticalAlertTakingPriority() && !alertDismissedForInspect_ &&
        (view_ == MenuView::HOME || view_ == MenuView::PUMP_STATUS ||
         view_ == MenuView::BLUETOOTH_MENU || view_ == MenuView::BLUETOOTH_STATUS ||
         view_ == MenuView::BLUETOOTH_PAIRING || view_ == MenuView::MAINTENANCE_STATUS ||
         view_ == MenuView::FIRMWARE_STATUS || view_ == MenuView::RECOVERY_MODE ||
         view_ == MenuView::PROVISIONING_ACTIVE || view_ == MenuView::SECURITY_STATUS ||
         view_ == MenuView::PHYSICAL_AUTH_PROMPT)) {
        return true;
    }
    if (view_ == MenuView::HOME || view_ == MenuView::PUMP_STATUS ||
        view_ == MenuView::DIAGNOSTICS || view_ == MenuView::CRITICAL_FAULT_ALERT ||
        view_ == MenuView::PUMP_SAFETY || view_ == MenuView::SYSTEM_HEALTH) {
        return (nowMs - lastAnimMs_) >= app_config::DEMO_WAVE_STEP_MS;
    }
    return false;
}

void MenuManager::renderHome(display::IGraphicalDisplay& display) {
    const pump::PumpTelemetrySnapshot t = pumpController_.getTelemetrySnapshot();
    const sensors::SensorMeasurement& m = sensorManager_.getActiveMeasurement();
    const sensors::FloatSwitchConfig& fcfg =
        configService_.getCurrentConfig().sensorConfig.floatConfig;

    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, FW_PRODUCT_NAME);
    display.setFont(display::DisplayFont::SMALL);
    if (wifiManager_ != nullptr) {
        const bool apOn  = (wifiManager_->getApState() != network::ApLinkState::AP_OFF);
        const bool staOn = (wifiManager_->getStaState() == network::StaLinkState::STA_CONNECTED);
        const char* netTag = (apOn && staOn) ? "AP+" : (apOn ? "AP" : (staOn ? "STA" : ""));
        if (netTag[0] != '\0') {
            display.drawText(58, 8, netTag);
        }
    }
    display.drawText(86, 8, pump::pumpModeToStr(t.operatingMode));
    display.drawLine(0, 11, 127, 11);

    char line[28];

    if (t.configuredPrimarySensor == sensors::SensorType::FLOAT_SWITCH) {
        display.drawRect(14, 15, 12, 3, false);
        display.drawRect(4, 17, 32, 44, false);
        display.setFont(display::DisplayFont::SMALL);
        display.drawText(7, 36, "FLT");
        if (!t.installationVerified) {
            display.drawText(7, 46, "UNV");
        } else if (m.measurementValid && m.thresholdReached.hasValue()) {
            display.drawText(7, 46, m.thresholdReached.value ? "HI" : "LO");
        } else {
            display.drawText(14, 46, "?");
        }
    } else if (m.measurementValid && m.waterLevelPct.hasValue()) {
        const uint8_t pct = static_cast<uint8_t>(
            m.waterLevelPct.value < 0.0f
                ? 0.0f
                : (m.waterLevelPct.value > 100.0f ? 100.0f : m.waterLevelPct.value + 0.5f));
        display.drawWaterLevelIndicator(4, 15, 34, 46, pct,
                                        m.source == sensors::MeasurementSource::SIMULATED,
                                        wavePhase_);
    } else {
        display.drawRect(14, 15, 12, 3, false);
        display.drawRect(4, 17, 32, 44, false);
        display.setFont(display::DisplayFont::LARGE);
        display.drawText(16, 45, "?");
    }

    display.setFont(display::DisplayFont::SMALL);
    snprintf(line, sizeof(line), "%s", sensors::sensorUserFriendlyName(t.configuredPrimarySensor));
    display.drawText(42, 21, line);

    if (t.configuredPrimarySensor == sensors::SensorType::FLOAT_SWITCH) {
        if (!t.installationVerified) {
            display.drawText(42, 31, "Sensor unverified");
        } else if (!m.measurementValid || !m.thresholdReached.hasValue()) {
            display.drawText(42, 31, "LVL: UNKNOWN");
        } else if (fcfg.controlMode == sensors::FloatControlMode::CABLE_HYSTERESIS) {
            const bool demand =
                fcfg.activeMeansFillDemand ? m.thresholdReached.value : !m.thresholdReached.value;
            display.drawText(42, 31, demand ? "Filling requested" : "Stop lvl reached");
        } else {
            display.drawText(42, 31,
                             m.thresholdReached.value ? "Above threshold" : "Below threshold");
        }
    } else if (m.measurementValid && m.waterLevelPct.hasValue()) {
        snprintf(line, sizeof(line), "LVL: %.1f%%", static_cast<double>(m.waterLevelPct.value));
        display.drawText(42, 31, line);
    } else if (m.health == sensors::SensorHealthState::CALIBRATION_REQUIRED) {
        display.drawText(42, 31, "CAL REQUIRED");
    } else if (predictionEngine_ != nullptr &&
               predictionEngine_->getTelemetry().estimatedLevelAvailable &&
               predictionEngine_->getTelemetry().levelSource ==
                   prediction::EstimationSource::ESTIMATED_WATER_BALANCE) {
        const prediction::PredictionTelemetrySnapshot& pt = predictionEngine_->getTelemetry();
        const float half = 0.5f * (pt.estimatedLevelUpperPct - pt.estimatedLevelLowerPct);
        snprintf(line, sizeof(line), "EST:%.0f%%+-%.0f", static_cast<double>(pt.estimatedLevelPct),
                 static_cast<double>(half));
        display.drawText(42, 31, line);
    } else {
        display.drawText(42, 31, "LVL: UNKNOWN");
    }

    snprintf(line, sizeof(line), "PUMP:%s", pump::pumpStateToStr(t.pumpState));
    display.drawText(42, 42, line);

#if TANKVIEW_PROD_BUILD
    {
        const fault::FaultManager* fm =
            (safetyManager_ != nullptr) ? &safetyManager_->getFaultManager() : nullptr;
        const bool locked = (safetyManager_ != nullptr) && safetyManager_->isLockoutActive();
        const bool primaryOk = m.measurementValid && (m.health == sensors::SensorHealthState::HEALTHY);
        const fault::DomesticHealthSummary hSum = fault::DomesticFaultTranslator::summarize(
            fm, locked, locked, t.installationVerified, primaryOk);
        snprintf(line, sizeof(line), "%.14s", hSum.headline);
        display.drawText(42, 52, line);
    }
    if (statusBanner_[0] != '\0' && clock_.millis() < bannerUntilMs_) {
        display.drawText(42, 62, statusBanner_);
    } else {
        display.drawText(42, 62, t.commandedRelayOn ? "SW2:SW Stop" : "SW1:Menu");
    }
#else
    if (safetyManager_ != nullptr) {
        const safety::SafetyTelemetrySnapshot st = safetyManager_->getTelemetrySnapshot();
        snprintf(line, sizeof(line), "S:%s F:%u", safety::safetyStateToStr(st.safetyState),
                 static_cast<unsigned>(st.activeFaultCount));
        display.drawText(42, 52, line);
    } else {
        snprintf(line, sizeof(line), "HLTH:%s", sensors::sensorHealthToStr(t.sensorHealth));
        display.drawText(42, 52, line);
    }

    if (t.faultLockoutActive || t.activeSensorFault != sensors::SensorFaultCode::NONE) {
        snprintf(line, sizeof(line), "FLT:%s", sensors::sensorFaultToStr(t.activeSensorFault));
        display.drawText(42, 62, line);
    } else if (statusBanner_[0] != '\0' && clock_.millis() < bannerUntilMs_) {
        display.drawText(42, 62, statusBanner_);
    } else {
        display.drawText(42, 62, t.commandedRelayOn ? "RLY:ON" : "RLY:OFF");
    }
#endif
}

void MenuManager::renderPumpStatus(display::IGraphicalDisplay& display) {
    const pump::PumpTelemetrySnapshot t = pumpController_.getTelemetrySnapshot();
    char line[28];

    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Pump Status");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    snprintf(line, sizeof(line), "Mode:%s State:%s", pump::pumpModeToStr(t.operatingMode),
             pump::pumpStateToStr(t.pumpState));
    display.drawText(2, 21, line);

    snprintf(line, sizeof(line), "Run:%lus Rem:%lus",
             static_cast<unsigned long>(t.currentRuntimeSec),
             static_cast<unsigned long>(t.remainingPermittedRuntimeSec));
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "Cool:%lus Rly:%s",
             static_cast<unsigned long>(t.cooldownRemainingSec),
             t.commandedRelayOn ? "ON" : "OFF");
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "Rej:%s", safety::safetyRejectionToStr(t.lastSafetyRejection));
    display.drawText(2, 51, line);

    display.drawText(2, 62, "SW1+2:STOP  SW2L:Home");
}

void MenuManager::renderListMenu(display::IGraphicalDisplay& display, const char* title,
                                 const char* const* items, uint8_t itemCount,
                                 int8_t activeItemIndex) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, title);
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    const uint8_t maxVisible = 4U;
    const uint8_t startIdx =
        (cursor_ >= maxVisible) ? static_cast<uint8_t>(cursor_ - maxVisible + 1U) : 0U;

    char line[28];
    for (uint8_t row = 0U; row < maxVisible && (startIdx + row) < itemCount; ++row) {
        const uint8_t idx = static_cast<uint8_t>(startIdx + row);
        const char sel    = (idx == cursor_) ? '>' : ' ';
        const char act    = (static_cast<int8_t>(idx) == activeItemIndex) ? '*' : ' ';
        snprintf(line, sizeof(line), "%c%c%s", sel, act, items[idx]);
        display.drawText(2, static_cast<int16_t>(22 + row * 10), line);
    }

    if (statusBanner_[0] != '\0' && clock_.millis() < bannerUntilMs_) {
        display.drawText(2, 63, statusBanner_);
    } else {
        display.drawText(2, 63, "SW1:Nxt SW2:Sel L:Bck");
    }
}

void MenuManager::renderDiagnostics(display::IGraphicalDisplay& display) {
    const pump::PumpTelemetrySnapshot t = pumpController_.getTelemetrySnapshot();
    char line[28];

    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Sensor Health");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    snprintf(line, sizeof(line), "Pri:%s", sensors::sensorTypeToStr(t.configuredPrimarySensor));
    display.drawText(2, 20, line);

    snprintf(line, sizeof(line), "H:%s Cal:%u", sensors::sensorHealthToStr(t.sensorHealth),
             static_cast<unsigned>(t.calibrationStatus));
    display.drawText(2, 30, line);

    snprintf(line, sizeof(line), "P:%s Rev:%lu", pump::pumpStateToStr(t.pumpState),
             static_cast<unsigned long>(t.configRevision));
    display.drawText(2, 40, line);

    snprintf(line, sizeof(line), "Stop:%s", pump::pumpStopReasonToStr(t.lastStopReason));
    display.drawText(2, 50, line);

    snprintf(line, sizeof(line), "Rej:%s", safety::safetyRejectionToStr(t.lastSafetyRejection));
    display.drawText(2, 61, line);
}

void MenuManager::renderConfirmation(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Confirm Action");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    display.drawText(2, 24, confirmPrompt_);
    if (pendingAction_ == PendingConfirmAction::SET_PRIMARY_SENSOR ||
        pendingAction_ == PendingConfirmAction::SET_SECONDARY_SENSOR) {
        display.drawText(2, 35, sensors::sensorUserFriendlyName(pendingSensor_));
    }

    display.drawText(8, 50, confirmChoiceYes_ ? "  Cancel   >Confirm" : ">Cancel    Confirm");
    display.drawText(2, 63, "SW1:Tog SW2:OK L:Can");
}

void MenuManager::renderCriticalFaultAlert(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.drawRect(0, 0, 128, 12, true);
    display.setDrawColor(display::DisplayColor::OFF);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(4, 10, "! SAFETY ALERT !");

    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::SMALL);
    if (safetyManager_ == nullptr) {
        display.drawText(2, 26, "LOCKOUT ACTIVE");
        return;
    }

    const safety::SafetyTelemetrySnapshot st = safetyManager_->getTelemetrySnapshot();
    const fault::FaultCodeMetadata& meta     = fault::getFaultMetadata(st.highestFaultCode);
    char line[28];

    snprintf(line, sizeof(line), "St:%s F:%u %s", safety::safetyStateToStr(st.safetyState),
             static_cast<unsigned>(st.activeFaultCount),
             fault::faultSeverityToStr(st.highestFaultSeverity));
    display.drawText(2, 22, line);

    snprintf(line, sizeof(line), "%s [%s]", meta.shortName,
             st.highestFaultAcknowledged ? "ACK" : "NEW");
    display.drawText(2, 32, line);

    snprintf(line, sizeof(line), "Rej:%s", safety::safetyRejectionToStr(st.rejectionReason));
    display.drawText(2, 42, line);

    snprintf(line, sizeof(line), "%.24s", st.highestFaultCorrectiveAction);
    display.drawText(2, 52, line);

    if (statusBanner_[0] != '\0' && clock_.millis() < bannerUntilMs_) {
        display.drawText(2, 63, statusBanner_);
    } else {
        display.drawText(2, 63, "SW1:Det SW2:Ack L:Mnu");
    }
}

void MenuManager::renderActiveFaults(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Active Faults");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (safetyManager_ == nullptr || safetyManager_->getFaultManager().getActiveCount() == 0U) {
        display.drawText(2, 30, "No active faults");
        display.drawText(2, 63, "SW2L:Back");
        return;
    }

    const fault::FaultManager& fm = safetyManager_->getFaultManager();
    const uint8_t total           = static_cast<uint8_t>(fm.getActiveCount());
    const uint8_t maxVis          = 4U;
    const uint8_t startIdx        = (cursor_ >= maxVis) ? static_cast<uint8_t>(cursor_ - maxVis + 1U) : 0U;

    char line[28];
    for (uint8_t row = 0U; row < maxVis && (startIdx + row) < total; ++row) {
        const uint8_t idx           = static_cast<uint8_t>(startIdx + row);
        const fault::FaultRecord* r = fm.getActiveFault(idx);
        if (r == nullptr) {
            continue;
        }
        const fault::FaultCodeMetadata& meta = fault::getFaultMetadata(r->code);
        snprintf(line, sizeof(line), "%c%s %s%c", (idx == cursor_) ? '>' : ' ', meta.shortName,
                 fault::faultSeverityToStr(r->severity), r->acknowledged ? 'A' : '!');
        display.drawText(2, static_cast<int16_t>(22 + row * 10), line);
    }
    display.drawText(2, 63, "SW1:Nxt SW2:Det L:Bck");
}

void MenuManager::renderFaultDetail(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Fault Detail");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (safetyManager_ == nullptr) {
        display.drawText(2, 28, "Unavailable");
        return;
    }
    const fault::FaultRecord* r =
        safetyManager_->getFaultManager().getActiveFault(selectedFaultIndex_);
    if (r == nullptr) {
        display.drawText(2, 28, "Fault cleared");
        display.drawText(2, 63, "SW2L:Back");
        return;
    }
    const fault::FaultCodeMetadata& meta = fault::getFaultMetadata(r->code);
    char line[28];

    snprintf(line, sizeof(line), "#%lu %s", static_cast<unsigned long>(r->faultId), meta.shortName);
    display.drawText(2, 21, line);

    snprintf(line, sizeof(line), "%s/%s Cnt:%lu", fault::faultSeverityToStr(r->severity),
             fault::faultConfidenceToStr(r->confidence), static_cast<unsigned long>(r->occurrenceCount));
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "Ack:%s Rec:%s", r->acknowledged ? "Y" : "N",
             r->recoveryEligible ? "RDY" : "ACT");
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "%.24s", r->recommendedAction);
    display.drawText(2, 51, line);

    display.drawText(2, 63, "SW2:Ack  SW2L:Back");
}

void MenuManager::renderRecentEvents(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Safety Events");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (safetyManager_ == nullptr || safetyManager_->getFaultManager().getEventLog().count() == 0U) {
        display.drawText(2, 30, "No events logged");
        display.drawText(2, 63, "SW2L:Back");
        return;
    }

    const fault::SafetyEventLog& log = safetyManager_->getFaultManager().getEventLog();
    const uint8_t total              = static_cast<uint8_t>(log.count());
    const uint8_t maxVis             = 4U;
    const uint8_t startIdx           = (cursor_ >= maxVis) ? static_cast<uint8_t>(cursor_ - maxVis + 1U) : 0U;

    char line[28];
    for (uint8_t row = 0U; row < maxVis && (startIdx + row) < total; ++row) {
        const uint8_t idx                 = static_cast<uint8_t>(startIdx + row);
        const fault::SafetyEventRecord* e = log.latest(idx);
        if (e == nullptr) {
            continue;
        }
        snprintf(line, sizeof(line), "%c%s %.12s", (idx == cursor_) ? '>' : ' ',
                 fault::safetyEventTypeToStr(e->type), e->detail != nullptr ? e->detail : "");
        display.drawText(2, static_cast<int16_t>(22 + row * 10), line);
    }
    display.drawText(2, 63, "SW1:Scroll SW2L:Back");
}

void MenuManager::renderPumpSafety(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Pump Safety");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (safetyManager_ == nullptr) {
        display.drawText(2, 28, "No SafetyManager");
        return;
    }
    const safety::SafetyTelemetrySnapshot st = safetyManager_->getTelemetrySnapshot();
    char line[28];

    snprintf(line, sizeof(line), "St:%s Lock:%s", safety::safetyStateToStr(st.safetyState),
             st.lockoutActive ? "YES" : "NO");
    display.drawText(2, 21, line);

    snprintf(line, sizeof(line), "Start:%s Max:%lus", st.startAuthorized ? "OK" : "NO",
             static_cast<unsigned long>(st.maxPermittedRuntimeSec));
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "Rej:%s", safety::safetyRejectionToStr(st.rejectionReason));
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "Dry:%s FB:%s",
             diagnostics::dryRunStatusToStr(st.dryRunStatus),
             diagnostics::pumpFeedbackStateToStr(st.pumpFeedbackState));
    display.drawText(2, 51, line);

    display.drawText(2, 63, "PhysRly:PROHIBITED");
}

void MenuManager::renderSystemHealth(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "System Health");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (safetyManager_ == nullptr) {
        display.drawText(2, 28, "Unavailable");
        return;
    }
    const safety::SafetyTelemetrySnapshot st = safetyManager_->getTelemetrySnapshot();
    char line[28];

    snprintf(line, sizeof(line), "Rst:%s WDT:%s", syshealth::resetReasonToStr(st.lastResetReason),
             st.watchdogEnabled ? "ON" : "OFF");
    display.drawText(2, 21, line);

    snprintf(line, sizeof(line), "Heap:%luK Min:%luK",
             static_cast<unsigned long>(st.freeHeapBytes / 1024UL),
             static_cast<unsigned long>(st.minFreeHeapBytes / 1024UL));
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "Loop:%luus Miss:%lu",
             static_cast<unsigned long>(st.lastLoopDurationUs),
             static_cast<unsigned long>(st.missedLoopDeadlines));
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "StopLat:%luus",
             static_cast<unsigned long>(st.lastShutdownLatencyUs));
    display.drawText(2, 51, line);

    display.drawText(2, 63, "SW1:Nxt SW2L:Back");
}

void MenuManager::renderStatistics(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Statistics");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (storageManager_ == nullptr) {
        display.drawText(2, 28, "Storage unavailable");
        display.drawText(2, 63, "SW2L:Back");
        return;
    }
    const storage::StorageTelemetrySnapshot st = storageManager_->getTelemetrySnapshot();
    const stats::OperationalStatsSnapshot op =
        storageManager_->getStatistics().getSnapshot(clock_.millis(), st.totalHistoricalRecords);
    char line[28];

    snprintf(line, sizeof(line), "Sess:%lu Int:%lu",
             static_cast<unsigned long>(op.totalCompletedSessions),
             static_cast<unsigned long>(op.totalInterruptedSessions));
    display.drawText(2, 21, line);

    snprintf(line, sizeof(line), "CmdRun:%lus",
             static_cast<unsigned long>(op.totalCommandedPumpRuntimeSec));
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "Last:%lus Avg:%lus",
             static_cast<unsigned long>(op.lastCompletedSessionSec),
             static_cast<unsigned long>(op.averageCompletedSessionSec));
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "Flt:%lu FS:%u%% R:%lu",
             static_cast<unsigned long>(st.faultRecordCount),
             static_cast<unsigned>(st.usedCapacityPct),
             static_cast<unsigned long>(st.totalHistoricalRecords));
    display.drawText(2, 51, line);

    display.drawText(2, 63,
                     st.timeValidity == timesvc::TimeValidity::VALID_SYNCED
                         ? "Time:SYNCED  SW2L:Bck"
                         : "Time:MONO    SW2L:Bck");
}

void MenuManager::renderStorageDiagnostics(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Storage Diag");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (storageManager_ == nullptr) {
        display.drawText(2, 28, "Unavailable");
        display.drawText(2, 63, "SW2L:Back");
        return;
    }
    const storage::StorageTelemetrySnapshot st = storageManager_->getTelemetrySnapshot();
    char line[28];

    snprintf(line, sizeof(line), "FS:%s Rec:%s", st.fsMounted ? "MOUNT" : "FAIL",
             st.recoveryRequired ? "REQ" : "OK");
    display.drawText(2, 21, line);

    snprintf(line, sizeof(line), "Use:%luK Free:%luK",
             static_cast<unsigned long>(st.usedCapacityBytes / 1024UL),
             static_cast<unsigned long>(st.availableCapacityBytes / 1024UL));
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "Q:%u Drop:%lu", static_cast<unsigned>(st.pendingWriteCount),
             static_cast<unsigned long>(st.droppedNonCriticalCount));
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "Err:%s W:%lus", storage::storageResultToStr(st.lastError),
             static_cast<unsigned long>(st.lastSuccessfulWriteMs / 1000UL));
    display.drawText(2, 51, line);

    display.drawText(2, 63, "SW1:Nxt SW2L:Back");
}

void MenuManager::render(display::IGraphicalDisplay& display, hal::TimeMs nowMs) {
    if ((nowMs - lastAnimMs_) >= app_config::DEMO_WAVE_STEP_MS) {
        wavePhase_  = static_cast<uint8_t>((wavePhase_ + 1U) & 0x07U);
        lastAnimMs_ = nowMs;
    }

    // Critical fault alert preempts ordinary monitoring, update & security screens (Sec 24 & 33).
    if (isCriticalAlertTakingPriority() && !alertDismissedForInspect_ &&
        (view_ == MenuView::HOME || view_ == MenuView::PUMP_STATUS ||
         view_ == MenuView::BLUETOOTH_MENU || view_ == MenuView::BLUETOOTH_STATUS ||
         view_ == MenuView::BLUETOOTH_PAIRING || view_ == MenuView::MAINTENANCE_STATUS ||
         view_ == MenuView::FIRMWARE_STATUS || view_ == MenuView::RECOVERY_MODE ||
         view_ == MenuView::PROVISIONING_ACTIVE || view_ == MenuView::SECURITY_STATUS ||
         view_ == MenuView::PHYSICAL_AUTH_PROMPT)) {
        view_ = MenuView::CRITICAL_FAULT_ALERT;
    } else if (!isCriticalAlertTakingPriority() && view_ == MenuView::CRITICAL_FAULT_ALERT) {
        alertDismissedForInspect_ = false;
        view_                     = MenuView::HOME;
    }

    switch (view_) {
        case MenuView::HOME:
            renderHome(display);
            break;
        case MenuView::PUMP_STATUS:
            renderPumpStatus(display);
            break;
        case MenuView::MAIN_MENU:
#if TANKVIEW_PROD_BUILD
            renderListMenu(display, "TankView Menu", kMainMenuItems, 5U);
#else
            renderListMenu(display, "Main Menu", kMainMenuItems, 8U);
#endif
            break;
        case MenuView::CONNECTIVITY_MENU:
            if (bleManager_ != nullptr) {
                renderListMenu(display, "Connectivity", kConnectivityMenuWithBle, 10U);
            } else {
                renderListMenu(display, "Connectivity", kConnectivityMenuItems, 9U);
            }
            break;
        case MenuView::CONNECTIVITY_MODE: {
            int8_t activeIdx = -1;
            if (wifiManager_ != nullptr) {
                switch (wifiManager_->getConfig().operatingMode) {
                    case network::WiFiOperatingMode::WIFI_DISABLED:
                        activeIdx = 0;
                        break;
                    case network::WiFiOperatingMode::ACCESS_POINT:
                        activeIdx = 1;
                        break;
                    case network::WiFiOperatingMode::STATION:
                        activeIdx = 2;
                        break;
                    case network::WiFiOperatingMode::AP_STATION:
                        activeIdx = 3;
                        break;
                    default:
                        break;
                }
            }
            renderListMenu(display, "Wi-Fi Mode", kWifiModeItems, 5U, activeIdx);
            break;
        }
        case MenuView::BLUETOOTH_MENU:
            renderListMenu(display, "Bluetooth", kBluetoothMenuItems, 7U);
            break;
        case MenuView::BLUETOOTH_STATUS:
            renderBluetoothStatus(display);
            break;
        case MenuView::BLUETOOTH_PAIRING:
            renderBluetoothPairing(display);
            break;
        case MenuView::SECURITY_MENU:
            if (firmwareUpdate_ != nullptr) {
                renderListMenu(display, "Security", kSecurityMenuWithOta, 9U);
            } else {
                renderListMenu(display, "Security", kSecurityMenuItems, 6U);
            }
            break;
        case MenuView::SECURITY_STATUS:
            renderSecurityStatus(display);
            break;
        case MenuView::PHYSICAL_AUTH_PROMPT:
            renderPhysicalAuthPrompt(display);
            break;
        case MenuView::PUMP_CONTROL:
            renderListMenu(display, "Pump Control", kPumpControlItems, 4U);
            break;
        case MenuView::OPERATING_MODE:
#if TANKVIEW_PROD_BUILD
        {
            int8_t activeModeIdx = 2;
            if (pumpController_.getMode() == pump::PumpMode::AUTOMATIC) {
                activeModeIdx = 0;
            } else if (pumpController_.getMode() == pump::PumpMode::MANUAL) {
                activeModeIdx = 1;
            }
            renderListMenu(display, "Operation Mode", kOperatingModeItems, 4U, activeModeIdx);
            break;
        }
#else
            renderListMenu(display, "Operating Mode", kOperatingModeItems, 6U,
                           static_cast<int8_t>(pumpController_.getMode()));
            break;
#endif
        case MenuView::SENSOR_SETTINGS:
#if TANKVIEW_PROD_BUILD
            renderListMenu(display, "Settings", kDomesticSettingsItems, 6U);
#else
            renderListMenu(display, "Sensor Settings", kSensorSettingsItems, 6U);
#endif
            break;
        case MenuView::DISPLAY_SETTINGS: {
            const uint8_t c = displayManager_ != nullptr ? displayManager_->getContrast()
                                                         : app_config::DISPLAY_DEFAULT_CONTRAST;
            const uint16_t ts = displayManager_ != nullptr ? displayManager_->getSleepTimeoutSec()
                                                           : app_config::DISPLAY_DEFAULT_TIMEOUT_SEC;
            char d0[24], d1[24];
            snprintf(d0, sizeof(d0), "Contrast:%u", static_cast<unsigned>(c));
            if (ts == 0U) {
                snprintf(d1, sizeof(d1), "Timeout:Always On");
            } else if (ts >= 60U) {
                snprintf(d1, sizeof(d1), "Timeout:%um", static_cast<unsigned>(ts / 60U));
            } else {
                snprintf(d1, sizeof(d1), "Timeout:%us", static_cast<unsigned>(ts));
            }
            const char* items[4] = {d0, d1, "Default contrast", "Back"};
            renderListMenu(display, "Display", items, 4U);
            break;
        }
        case MenuView::PRIMARY_SENSOR_SELECT: {
            int8_t active = -1;
            for (int8_t i = 0; i < 4; ++i) {
                if (kSensorSelectTypes[i] == configService_.getPrimarySensor()) {
                    active = i;
                }
            }
            renderListMenu(display, "Primary Sensor", kSensorSelectItems, 4U, active);
            break;
        }
        case MenuView::SECONDARY_SENSOR_SELECT: {
            int8_t active = -1;
            for (int8_t i = 0; i < 4; ++i) {
                if (kSensorSelectTypes[i] == configService_.getSecondarySensor()) {
                    active = i;
                }
            }
            renderListMenu(display, "Secondary Sensor", kSensorSelectItems, 4U, active);
            break;
        }
        case MenuView::FLOAT_CONFIG: {
            const sensors::FloatSwitchConfig& fcfg =
                configService_.getCurrentConfig().sensorConfig.floatConfig;
            char item0[24];
            char item1[24];
            snprintf(item0, sizeof(item0), "Mode:%s", floatModeShortName(fcfg.controlMode));
            snprintf(item1, sizeof(item1), "Type:%s", fcfg.normallyOpen ? "NO" : "NC");
            const char* items[3] = {item0, item1, "Back"};
            renderListMenu(display, "Float Config", items, 3U);
            break;
        }
        case MenuView::PUMP_SETTINGS: {
            const pump::PumpConfiguration& pcfg = configService_.getCurrentConfig().pumpConfig;
            char b0[24], b1[24], b2[24], b3[24];
            if (arePercentageThresholdsVisible()) {
                snprintf(b0, sizeof(b0), "Start:%.0f%%",
                         static_cast<double>(pcfg.autoStartThresholdPct));
                snprintf(b1, sizeof(b1), "Stop:%.0f%%",
                         static_cast<double>(pcfg.autoStopThresholdPct));
                snprintf(b2, sizeof(b2), "MaxRun:%lus",
                         static_cast<unsigned long>(pcfg.maxContinuousRuntimeSec));
                snprintf(b3, sizeof(b3), "Cool:%lus",
                         static_cast<unsigned long>(pcfg.minRestartIntervalSec));
                const char* items[5] = {b0, b1, b2, b3, "Back"};
                renderListMenu(display, "Pump Settings", items, 5U);
            } else {
                snprintf(b0, sizeof(b0), "MaxRun:%lus",
                         static_cast<unsigned long>(pcfg.maxContinuousRuntimeSec));
                snprintf(b1, sizeof(b1), "Cool:%lus",
                         static_cast<unsigned long>(pcfg.minRestartIntervalSec));
                const char* items[3] = {b0, b1, "Back"};
                renderListMenu(display, "Pump Settings", items, 3U);
            }
            break;
        }
        case MenuView::DIAGNOSTICS:
            renderDiagnostics(display);
            break;
        case MenuView::CONFIRMATION:
            renderConfirmation(display);
            break;
        case MenuView::CRITICAL_FAULT_ALERT:
            renderCriticalFaultAlert(display);
            break;
        case MenuView::SAFETY_MENU:
            if (maintenanceEngine_ != nullptr) {
                renderListMenu(display, "Safety & Diag", kSafetyMenuWithMaint, 13U);
            } else {
                renderListMenu(display, "Safety & Diag", kSafetyMenuItems, 12U);
            }
            break;
        case MenuView::MAINTENANCE_STATUS:
            renderMaintenanceStatus(display);
            break;
        case MenuView::FIRMWARE_STATUS:
            renderFirmwareStatus(display);
            break;
        case MenuView::RECOVERY_MODE:
            renderRecoveryMode(display);
            break;
        case MenuView::ACTIVE_FAULTS:
            renderActiveFaults(display);
            break;
        case MenuView::FAULT_DETAIL:
            renderFaultDetail(display);
            break;
        case MenuView::RECENT_EVENTS:
            renderRecentEvents(display);
            break;
        case MenuView::PUMP_SAFETY:
            renderPumpSafety(display);
            break;
        case MenuView::SYSTEM_HEALTH:
            renderSystemHealth(display);
            break;
        case MenuView::STATISTICS:
            renderStatistics(display);
            break;
        case MenuView::STORAGE_DIAGNOSTICS:
            renderStorageDiagnostics(display);
            break;
        case MenuView::PREDICTIVE_OVERVIEW:
            renderPredictiveOverview(display);
            break;
        case MenuView::PREDICTIVE_DETAILS:
            renderPredictiveDetails(display);
            break;
        case MenuView::CONNECTIVITY_STATUS:
            renderConnectivityStatus(display);
            break;
        case MenuView::DIRECT_AP_INFO:
            renderDirectApInfo(display);
            break;
        case MenuView::PROVISIONING_ACTIVE:
            renderProvisioningActive(display);
            break;
        case MenuView::TIME_SYNC_STATUS:
            renderTimeSyncStatus(display);
            break;
    }

    dirty_ = false;
}

void MenuManager::renderConnectivityStatus(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Wi-Fi Status");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (wifiManager_ == nullptr) {
        display.drawText(2, 26, "Wi-Fi unattached");
        return;
    }

    const network::NetworkTelemetrySnapshot t = wifiManager_->getTelemetrySnapshot();
    char line[28];

    snprintf(line, sizeof(line), "%s (%s)", network::networkStateToStr(t.networkState),
             network::wifiModeToStr(t.configuredMode));
    display.drawText(2, 21, line);

    if (t.networkState == network::NetworkState::NET_DISABLED) {
        display.drawText(2, 31, "Radio: OFF (Offline)");
        display.drawText(2, 41, "Core1 Safety: ACTIVE");
        display.drawText(2, 51, "Web/mDNS: STOPPED");
        display.drawText(2, 62, "SW1:APInfo SW2L:Back");
        return;
    }

    if (t.apState == network::ApLinkState::AP_LOCAL_ACTIVE &&
        t.staState != network::StaLinkState::STA_CONNECTED) {
        snprintf(line, sizeof(line), "AP:%s", t.apSsid);
        display.drawText(2, 31, line);
        snprintf(line, sizeof(line), "IP:%s HTTPS", t.apIp);
        display.drawText(2, 41, line);
        snprintf(line, sizeof(line), "Cli:%u/%u %s", static_cast<unsigned>(t.apClientCount),
                 static_cast<unsigned>(app_config::WIFI_AP_MAX_CLIENTS),
                 t.mdnsActive ? "mDNS" : "AP");
        display.drawText(2, 51, line);
    } else if (t.apState == network::ApLinkState::AP_LOCAL_ACTIVE &&
               t.staState == network::StaLinkState::STA_CONNECTED) {
        snprintf(line, sizeof(line), "STA:%s", t.connectedSsid);
        display.drawText(2, 31, line);
        snprintf(line, sizeof(line), "IP:%s", t.localIp);
        display.drawText(2, 41, line);
        snprintf(line, sizeof(line), "AP:%s C:%u", t.apIp, static_cast<unsigned>(t.apClientCount));
        display.drawText(2, 51, line);
    } else {
        snprintf(line, sizeof(line), "Net:%s",
                 t.connectedSsid[0] != '\0' ? t.connectedSsid : "No network");
        display.drawText(2, 31, line);

        snprintf(line, sizeof(line), "IP:%s", t.localIp);
        display.drawText(2, 41, line);

        snprintf(line, sizeof(line), "RSSI:%ddBm %s", static_cast<int>(t.rssiDbm),
                 t.mdnsActive ? "mDNS" : "NoMDNS");
        display.drawText(2, 51, line);
    }

    snprintf(line, sizeof(line), "%s.local", t.hostname);
    display.drawText(2, 62, line);
}

void MenuManager::renderDirectApInfo(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Direct Wi-Fi AP");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (wifiManager_ == nullptr) {
        display.drawText(2, 26, "Wi-Fi unattached");
        display.drawText(2, 62, "SW2L:Back");
        return;
    }

    const network::NetworkTelemetrySnapshot t = wifiManager_->getTelemetrySnapshot();
    const bool apOn = (t.apState == network::ApLinkState::AP_LOCAL_ACTIVE);
    char line[28];

    snprintf(line, sizeof(line), "SSID:%s", t.apSsid);
    display.drawText(2, 21, line);

    char pass[16] = {0};
    if (wifiManager_->getDeviceApPasswordForGlcd(pass, sizeof(pass))) {
        snprintf(line, sizeof(line), "Key:%s", pass);
        volatile char* p = pass;
        for (size_t i = 0U; i < sizeof(pass); ++i) {
            p[i] = 0;
        }
    } else {
        snprintf(line, sizeof(line), "Key:Unavailable");
    }
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "IP:%s (HTTPS)", t.apIp);
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "St:%s Cli:%u/%u", apOn ? "ON" : "OFF",
             static_cast<unsigned>(t.apClientCount),
             static_cast<unsigned>(app_config::WIFI_AP_MAX_CLIENTS));
    display.drawText(2, 51, line);

    display.drawText(2, 62, "SW1:Toggle SW2L:Back");
}

void MenuManager::renderProvisioningActive(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Provisioning");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (wifiManager_ == nullptr || provisioningManager_ == nullptr ||
        !provisioningManager_->isActive()) {
        display.drawText(2, 26, "Provisioning inactive");
        display.drawText(2, 62, "SW2L:Back");
        return;
    }

    const network::NetworkTelemetrySnapshot t = wifiManager_->getTelemetrySnapshot();
    char pass[16]                             = {0};
    char line[28];

    snprintf(line, sizeof(line), "AP:%s", t.apSsid);
    display.drawText(2, 21, line);

    // ONLY screen allowed to show the per-device WPA2 provisioning key while active!
    if (provisioningManager_->getActiveApPasswordForGlcd(pass, sizeof(pass))) {
        snprintf(line, sizeof(line), "Key:%s", pass);
        display.drawText(2, 31, line);
    }

    snprintf(line, sizeof(line), "Open:http://%s", t.apIp);
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "St:%s %lus",
             provisioning::provisioningStageToStr(provisioningManager_->getStage()),
             static_cast<unsigned long>(provisioningManager_->getRemainingSec()));
    display.drawText(2, 51, line);

    display.drawText(2, 62, "SW2L:Back (WPA2 Only)");
}

void MenuManager::renderTimeSyncStatus(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Time Sync");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (wifiManager_ == nullptr) {
        display.drawText(2, 26, "Time unavailable");
        return;
    }

    const network::NetworkTelemetrySnapshot t = wifiManager_->getTelemetrySnapshot();
    char line[28];

    display.drawText(2, 21,
                     t.timeValidity == timesvc::TimeValidity::VALID_SYNCED ? "Time synchronized"
                                                                           : "Time unavailable");
    snprintf(line, sizeof(line), "TZ:UTC%+dmin", static_cast<int>(t.timezoneOffsetMinutes));
    display.drawText(2, 32, line);

    snprintf(line, sizeof(line), "SyncAge:%lus", static_cast<unsigned long>(t.timeSyncAgeSec));
    display.drawText(2, 43, line);

    snprintf(line, sizeof(line), "Net:%s", network::availabilityToStr(t.availability));
    display.drawText(2, 53, line);

    display.drawText(2, 63, "SW1:Home  SW2L:Back");
}

void MenuManager::renderPredictiveOverview(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Predictive AI");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (predictionEngine_ == nullptr) {
        display.drawText(2, 26, "Engine unattached");
        return;
    }

    const prediction::PredictionTelemetrySnapshot& t = predictionEngine_->getTelemetry();
    char line[28];

    snprintf(line, sizeof(line), "St:%s Smp:%lu/%lu", prediction::modelStateToStr(t.overallState),
             static_cast<unsigned long>(t.completedLearningSamples),
             static_cast<unsigned long>(t.minRequiredSamples));
    display.drawText(2, 21, line);

    snprintf(line, sizeof(line), "Cnf:%s (%.0f)",
             prediction::confidenceLevelToStr(t.confidenceLevel),
             static_cast<double>(t.confidenceScorePct));
    display.drawText(2, 31, line);

    if (t.timeToFullAvailable) {
        snprintf(line, sizeof(line), "Fill:%.0fs [%.0f-%.0f]",
                 static_cast<double>(t.timeToFullSec), static_cast<double>(t.timeToFullLowerSec),
                 static_cast<double>(t.timeToFullUpperSec));
    } else if (t.expectedFillDurationAvailable) {
        snprintf(line, sizeof(line), "ExpFill:%.0fs",
                 static_cast<double>(t.expectedFillDurationSec));
    } else {
        snprintf(line, sizeof(line), "Fill:N/A (%s)",
                 prediction::unavailableReasonToStr(t.unavailableReason));
    }
    display.drawText(2, 41, line);

    if (t.timeToRefillAvailable) {
        snprintf(line, sizeof(line), "Refill:%.0fm",
                 static_cast<double>(t.timeToRefillSec / 60.0f));
    } else {
        snprintf(line, sizeof(line), "Refill:N/A");
    }
    display.drawText(2, 51, line);

    display.drawText(2, 62, "SW2:Details SW2L:Back");
}

void MenuManager::renderPredictiveDetails(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Pred Details");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (predictionEngine_ == nullptr) {
        display.drawText(2, 26, "Engine unattached");
        return;
    }

    const prediction::PredictionTelemetrySnapshot& t = predictionEngine_->getTelemetry();
    char line[28];

    // Explicitly distinguish MEASURED / ESTIMATED / SIMULATED / UNKNOWN (never invent % for float!)
    if (t.activeSensorType == sensors::SensorType::FLOAT_SWITCH) {
        snprintf(line, sizeof(line), "Src:%s (Timing)",
                 prediction::estimationSourceToStr(t.levelSource));
    } else if (t.estimatedLevelAvailable) {
        const float half = 0.5f * (t.estimatedLevelUpperPct - t.estimatedLevelLowerPct);
        snprintf(line, sizeof(line), "%s:%.0f%% +-%.0f%%",
                 prediction::estimationSourceToStr(t.levelSource),
                 static_cast<double>(t.estimatedLevelPct), static_cast<double>(half));
    } else {
        snprintf(line, sizeof(line), "Lvl:%s",
                 prediction::estimationSourceToStr(t.levelSource));
    }
    display.drawText(2, 21, line);

    snprintf(line, sizeof(line), "MAE:%.0fs Age:%lus",
             static_cast<double>(t.errorSummary.durationMaeSec),
             static_cast<unsigned long>(t.modelAgeSec));
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "Rev:%lu PhysPred:OFF",
             static_cast<unsigned long>(t.modelRevision));
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "Rej:%s",
             safety::predictiveRejectionToStr(t.predictiveRejectionReason));
    display.drawText(2, 51, line);

    display.drawText(2, 62, "SW1:Home  SW2L:Back");
}

void MenuManager::renderSecurityStatus(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Security Status");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    if (authManager_ == nullptr) {
        display.drawText(2, 26, "Auth unattached");
        display.drawText(2, 62, "SW2L:Back");
        return;
    }

    const auth::SecurityTelemetrySnapshot st = authManager_->getTelemetrySnapshot();
    char line[28];

    snprintf(line, sizeof(line), "Setup:%s Usr:%u",
             st.credentialStoreCorrupted ? "CORR!"
                                         : (st.initialSetupCompleted ? "DONE" : "PEND"),
             static_cast<unsigned>(st.totalUsers));
    display.drawText(2, 21, line);

    snprintf(line, sizeof(line), "Sess:%u Fail:%lu", static_cast<unsigned>(st.activeSessions),
             static_cast<unsigned long>(st.failedLoginCount));
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "TLS:%s",
             st.authenticatedEndpointsPermitted ? "ACTIVE" : "REQD");
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "Aud:%lu Svc:%u %s", static_cast<unsigned long>(st.auditEventCount),
             static_cast<unsigned>(st.activeServiceGrants),
             st.loginThrottleActive ? "RL!" : "OK");
    display.drawText(2, 51, line);

    display.drawText(2, 62, "SW1:Home  SW2L:Back");
}

void MenuManager::renderPhysicalAuthPrompt(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Physical Auth");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    const auth::PhysicalAuthorizationService* pa =
        (physicalAuth_ != nullptr)
            ? physicalAuth_
            : (authManager_ != nullptr ? &authManager_->getPhysicalAuth() : nullptr);
    if (pa == nullptr || !pa->isActive()) {
        display.drawText(2, 28, "No active challenge");
        display.drawText(2, 62, "SW2L:Back");
        return;
    }

    char code[12] = {0};
    char line[28];
    snprintf(line, sizeof(line), "Op:%s", auth::physicalOpToStr(pa->getActiveOperation()));
    display.drawText(2, 21, line);

    // EXCLUSIVE GLCD display of the single-use 6-char CSPRNG physical authorization challenge!
    if (pa->getActiveChallengeForGlcd(code, sizeof(code))) {
        display.setFont(display::DisplayFont::MEDIUM);
        snprintf(line, sizeof(line), "CODE: %s", code);
        display.drawText(2, 36, line);
    }

    display.setFont(display::DisplayFont::SMALL);
    snprintf(line, sizeof(line), "Expires: %lus", static_cast<unsigned long>(pa->getRemainingSec()));
    display.drawText(2, 50, line);
    display.drawText(2, 62, "Single-use  SW2L:Back");
}

void MenuManager::renderBluetoothStatus(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Bluetooth Status");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
#if !ENABLE_BLE
    display.drawText(2, 26, "BLE disabled (WiFi)");
    display.drawText(2, 62, "SW2L:Back");
    return;
#else
    if (bleManager_ == nullptr) {
        display.drawText(2, 26, "BLE unattached");
        display.drawText(2, 62, "SW2L:Back");
        return;
    }

    const ble::BleDiagnosticsSnapshot bd = bleManager_->getDiagnostics();
    char line[28];
    snprintf(line, sizeof(line), "State:%s", ble::bleLifecycleStateToStr(bd.state));
    display.drawText(2, 21, line);

    snprintf(line, sizeof(line), "Name:%s", bd.advertisingName);
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "Conn:%u MTU:%u Bnd:%u", static_cast<unsigned>(bd.connectedCount),
             static_cast<unsigned>(bd.negotiatedMtu), static_cast<unsigned>(bd.bondCount));
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "Auth:%s %s", bd.sessionAuthenticated ? "YES" : "NO",
             bd.resourceRestricted ? "RSTR" : "OK");
    display.drawText(2, 51, line);
    display.drawText(2, 62, "SW1:Home  SW2L:Back");
#endif
}

void MenuManager::renderBluetoothPairing(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "BLE Pairing");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
#if !ENABLE_BLE
    display.drawText(2, 26, "BLE disabled (WiFi)");
    display.drawText(2, 62, "SW2L:Back");
    return;
#else
    if (bleManager_ == nullptr) {
        display.drawText(2, 26, "BLE unattached");
        display.drawText(2, 62, "SW2L:Back");
        return;
    }

    const ble::BleDiagnosticsSnapshot bd = bleManager_->getDiagnostics();
    if (!bd.pairingWindowOpen) {
        display.drawText(2, 28, "Pairing window closed");
        display.drawText(2, 62, "SW2L:Back");
        return;
    }

    char line[28];
    snprintf(line, sizeof(line), "Dev:%s", bd.advertisingName);
    display.drawText(2, 21, line);

    display.setFont(display::DisplayFont::MEDIUM);
    snprintf(line, sizeof(line), "PIN: %06lu",
             static_cast<unsigned long>(bleManager_->getActivePasskeyForGlcd()));
    display.drawText(2, 37, line);

    display.setFont(display::DisplayFont::SMALL);
    snprintf(line, sizeof(line), "Window: %lus", static_cast<unsigned long>(bd.pairingRemainingSec));
    display.drawText(2, 50, line);
    display.drawText(2, 62, "LESC MITM SW2L:Cancel");
#endif
}

void MenuManager::renderMaintenanceStatus(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Maintenance");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
#if !ENABLE_EXTENDED_DIAGNOSTICS
    display.drawText(2, 26, "Core alerts in Safety");
    display.drawText(2, 62, "SW2L:Back");
    return;
#else
    if (maintenanceEngine_ == nullptr) {
        display.drawText(2, 26, "Diag unattached");
        display.drawText(2, 62, "SW2L:Back");
        return;
    }

    const maintenance::DiagnosticStatusSnapshot s = maintenanceEngine_->getStatusSnapshot();
    char line[28];
    display.drawText(2, 21, s.glcdShortStatus);

    snprintf(line, sizeof(line), "Pmp:%s Sen:%s",
             s.pumpHealth == maintenance::HealthIndicator::HIND_HEALTHY ? "OK" : "CHK",
             s.sensorHealth == maintenance::HealthIndicator::HIND_HEALTHY ? "OK" : "CHK");
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "Fnd:%u Due:%u Conf:%s", static_cast<unsigned>(s.activeFindingCount),
             static_cast<unsigned>(s.dueScheduleCount),
             maintenance::diagConfidenceToStr(s.overallConfidence));
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "Base:%s Sess:%lu",
             maintenance::baselineReadinessToStr(s.pumpBaselineReadiness),
             static_cast<unsigned long>(s.eligibleSessionsCount));
    display.drawText(2, 51, line);
    display.drawText(2, 62, "SW1:Home  SW2L:Back");
#endif
}

void MenuManager::renderFirmwareStatus(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "Firmware / OTA");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    char line[28];
    snprintf(line, sizeof(line), "Ver:%s %s", FW_VERSION_STRING, FW_RELEASE_CHANNEL);
    display.drawText(2, 21, line);

    if (firmwareUpdate_ == nullptr) {
        display.drawText(2, 34, "OTA unattached");
        display.drawText(2, 62, "SW2L:Back");
        return;
    }
    const ota::FirmwareUpdateStatus st = firmwareUpdate_->getStatus();
    snprintf(line, sizeof(line), "St:%.14s %u%%", ota::otaStateToStr(st.state),
             static_cast<unsigned>(st.progressPercent));
    display.drawText(2, 31, line);

    snprintf(line, sizeof(line), "Slot:%s->%s %s", st.runningSlot, st.targetSlot,
             st.rollbackSupported ? "RB" : "NO");
    display.drawText(2, 41, line);

    snprintf(line, sizeof(line), "%.24s", st.lastResultMessage);
    display.drawText(2, 51, line);
    display.drawText(2, 62, "SW1:Home  SW2L:Back");
}

void MenuManager::renderRecoveryMode(display::IGraphicalDisplay& display) {
    display.setDrawColor(display::DisplayColor::ON);
    display.setFont(display::DisplayFont::MEDIUM);
    display.drawText(2, 9, "RECOVERY MODE");
    display.drawLine(0, 11, 127, 11);

    display.setFont(display::DisplayFont::SMALL);
    display.drawText(2, 21, "Pump LOCKED OFF");
    if (firmwareUpdate_ != nullptr) {
        const ota::RecoveryModeStatus r = firmwareUpdate_->getRecoveryStatus();
        char line[28];
        snprintf(line, sizeof(line), "Why:%.18s", ota::recoveryReasonToStr(r.reason));
        display.drawText(2, 32, line);
        snprintf(line, sizeof(line), "BootFails:%u",
                 static_cast<unsigned>(r.consecutiveBootFailures));
        display.drawText(2, 43, line);
    }
    display.drawText(2, 53, "Phys auth / USB recov");
    display.drawText(2, 63, "SW2L:Security Menu");
}

}  // namespace ui
}  // namespace tankview
