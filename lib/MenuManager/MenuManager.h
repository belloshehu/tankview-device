#ifndef TANKVIEW_MENU_MANAGER_H
#define TANKVIEW_MENU_MANAGER_H

#include <stdint.h>

#include "ButtonManager.h"
#include "IDisplayScreen.h"
#include "IndicatorController.h"
#include "PredictionEngine.h"
#include "ProvisioningManager.h"
#include "PumpController.h"
#include "SafetyManager.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "StorageManager.h"
#include "WiFiManager.h"

namespace tankview {
namespace auth {
class AuthenticationManager;
class PhysicalAuthorizationService;
}
namespace ble {
class BleManager;
}
namespace maintenance {
class PredictiveMaintenanceEngine;
}
namespace ota {
class FirmwareUpdateManager;
}
namespace storage {
class FactoryResetManager;
}
namespace display {
class DisplayManager;
}
namespace ui {

enum class MenuView : uint8_t {
    HOME = 0,
    PUMP_STATUS,
    MAIN_MENU,
    PUMP_CONTROL,
    OPERATING_MODE,
    SENSOR_SETTINGS,
    PRIMARY_SENSOR_SELECT,
    SECONDARY_SENSOR_SELECT,
    FLOAT_CONFIG,
    PUMP_SETTINGS,
    DIAGNOSTICS,
    CONFIRMATION,
    // Phase 5 Safety & Fault Management views (Section 24)
    CRITICAL_FAULT_ALERT,
    SAFETY_MENU,
    ACTIVE_FAULTS,
    FAULT_DETAIL,
    RECENT_EVENTS,
    PUMP_SAFETY,
    SYSTEM_HEALTH,
    // Phase 6 Historical Statistics & Storage Diagnostics views (Section 29)
    STATISTICS,
    STORAGE_DIAGNOSTICS,
    // Phase 7 Predictive Intelligence views (Section 31)
    PREDICTIVE_OVERVIEW,
    PREDICTIVE_DETAILS,
    // Phase 8/18 Connectivity, Standalone Direct AP & Provisioning views
    CONNECTIVITY_MENU,
    CONNECTIVITY_STATUS,
    CONNECTIVITY_MODE,
    DIRECT_AP_INFO,
    PROVISIONING_ACTIVE,
    TIME_SYNC_STATUS,
    // Phase 10 Authentication, Physical Authorization & Security views (Section 35)
    SECURITY_MENU,
    SECURITY_STATUS,
    PHYSICAL_AUTH_PROMPT,
    // Phase 15 Bluetooth Low Energy views (Section 40)
    BLUETOOTH_MENU,
    BLUETOOTH_STATUS,
    BLUETOOTH_PAIRING,
    // Phase 16 Predictive Maintenance & Advanced Diagnostics view (Section 47)
    MAINTENANCE_STATUS,
    // Phase 17 Firmware Update & Restricted Recovery views (Section 33)
    FIRMWARE_STATUS,
    RECOVERY_MODE,
    // Phase 18.1 Domestic Display settings view (contrast & sleep timeout)
    DISPLAY_SETTINGS
};

enum class PendingConfirmAction : uint8_t {
    NONE = 0,
    SET_PRIMARY_SENSOR,
    SET_SECONDARY_SENSOR,
    MANUAL_PUMP_START,
    FACTORY_RESET,
    CYCLE_FLOAT_MODE,
    REQUEST_FAULT_RESET,
    RESET_LEARNED_MODELS,
    RESET_NETWORK_CONFIG,
    REVOKE_ALL_SESSIONS,
    CLEAR_BLE_BONDS
};

// Application-level ST7567 128x64 GLCD menu system & provisional SW1/SW2 button router.
// Decoupled from Board HAL ButtonManager; routes all pump/sensor/safety actions exclusively
// through PumpController, SensorConfigurationService, and SafetyManager.
class MenuManager : public display::IDisplayScreen {
public:
    MenuManager(const sensors::SensorManager& sensorManager,
                pump::PumpController& pumpController,
                config::SensorConfigurationService& configService,
                const hal::IClock& clock);

    void attachSafetyServices(safety::SafetyManager* safetyManager,
                              hal::IndicatorController* indicator = nullptr) {
        safetyManager_ = safetyManager;
        indicator_     = indicator;
        dirty_         = true;
    }

    void attachStorageManager(storage::StorageManager* storageManager) {
        storageManager_ = storageManager;
        dirty_          = true;
    }

    void attachPredictionEngine(prediction::PredictionEngine* predictionEngine) {
        predictionEngine_ = predictionEngine;
        dirty_            = true;
    }

    void attachNetworkServices(network::WiFiManager* wifiManager,
                               provisioning::ProvisioningManager* provisioningManager = nullptr) {
        wifiManager_         = wifiManager;
        provisioningManager_ = provisioningManager;
        dirty_               = true;
    }

    void attachAuthenticationServices(auth::AuthenticationManager* authManager,
                                      auth::PhysicalAuthorizationService* physicalAuth = nullptr) {
        authManager_  = authManager;
        physicalAuth_ = physicalAuth;
        dirty_        = true;
    }

    void attachBleManager(ble::BleManager* bleManager) {
        bleManager_ = bleManager;
        dirty_      = true;
    }

    void attachMaintenanceEngine(maintenance::PredictiveMaintenanceEngine* maintEngine) {
        maintenanceEngine_ = maintEngine;
        dirty_             = true;
    }

    void attachFirmwareAndResetServices(ota::FirmwareUpdateManager* fwUpdate,
                                        storage::FactoryResetManager* factoryReset = nullptr) {
        firmwareUpdate_ = fwUpdate;
        factoryReset_   = factoryReset;
        dirty_          = true;
    }

    void attachDisplayManager(display::DisplayManager* displayManager) {
        displayManager_ = displayManager;
        dirty_          = true;
    }

    display::ScreenId getId() const override { return display::ScreenId::HOME; }
    const char* getTitle() const override { return "TankView UI"; }

    void onEnter() override { dirty_ = true; }
    bool needsRedraw(hal::TimeMs nowMs) const override;
    void render(display::IGraphicalDisplay& display, hal::TimeMs nowMs) override;
    display::DisplayNavAction onButtonEvent(const hal::ButtonEvent& event) override;

    MenuView getCurrentView() const { return view_; }
    uint8_t getCursorIndex() const { return cursor_; }
    bool isConfirmOptionHighlighted() const { return confirmChoiceYes_; }
    PendingConfirmAction getPendingConfirmAction() const { return pendingAction_; }
    const char* getStatusBanner() const { return statusBanner_; }

    // Helpers for verifying context-sensitive pump settings visibility in tests
    bool arePercentageThresholdsVisible() const;
    bool isCriticalAlertTakingPriority() const;

private:
    void navigateTo(MenuView nextView);
    void openConfirmation(PendingConfirmAction action, MenuView returnView,
                          const char* prompt,
                          sensors::SensorType targetSensor = sensors::SensorType::NONE);
    void executeConfirmedAction();
    void handleMenuSelect();
    void setStatusBanner(const char* text, hal::TimeMs nowMs);

    void renderHome(display::IGraphicalDisplay& display);
    void renderPumpStatus(display::IGraphicalDisplay& display);
    void renderListMenu(display::IGraphicalDisplay& display, const char* title,
                        const char* const* items, uint8_t itemCount, int8_t activeItemIndex = -1);
    void renderDiagnostics(display::IGraphicalDisplay& display);
    void renderConfirmation(display::IGraphicalDisplay& display);
    void renderCriticalFaultAlert(display::IGraphicalDisplay& display);
    void renderActiveFaults(display::IGraphicalDisplay& display);
    void renderFaultDetail(display::IGraphicalDisplay& display);
    void renderRecentEvents(display::IGraphicalDisplay& display);
    void renderPumpSafety(display::IGraphicalDisplay& display);
    void renderSystemHealth(display::IGraphicalDisplay& display);
    void renderStatistics(display::IGraphicalDisplay& display);
    void renderStorageDiagnostics(display::IGraphicalDisplay& display);
    void renderPredictiveOverview(display::IGraphicalDisplay& display);
    void renderPredictiveDetails(display::IGraphicalDisplay& display);
    void renderConnectivityStatus(display::IGraphicalDisplay& display);
    void renderDirectApInfo(display::IGraphicalDisplay& display);
    void renderProvisioningActive(display::IGraphicalDisplay& display);
    void renderTimeSyncStatus(display::IGraphicalDisplay& display);
    void renderSecurityStatus(display::IGraphicalDisplay& display);
    void renderPhysicalAuthPrompt(display::IGraphicalDisplay& display);
    void renderBluetoothStatus(display::IGraphicalDisplay& display);
    void renderBluetoothPairing(display::IGraphicalDisplay& display);
    void renderMaintenanceStatus(display::IGraphicalDisplay& display);
    void renderFirmwareStatus(display::IGraphicalDisplay& display);
    void renderRecoveryMode(display::IGraphicalDisplay& display);
    uint8_t currentMenuItemCount() const;

    const sensors::SensorManager&       sensorManager_;
    pump::PumpController&               pumpController_;
    config::SensorConfigurationService& configService_;
    const hal::IClock&                  clock_;
    safety::SafetyManager*              safetyManager_;
    hal::IndicatorController*           indicator_;
    storage::StorageManager*            storageManager_;
    prediction::PredictionEngine*       predictionEngine_;
    network::WiFiManager*               wifiManager_;
    provisioning::ProvisioningManager*  provisioningManager_;
    auth::AuthenticationManager*        authManager_;
    auth::PhysicalAuthorizationService* physicalAuth_;
    ble::BleManager*                    bleManager_;
    maintenance::PredictiveMaintenanceEngine* maintenanceEngine_;
    ota::FirmwareUpdateManager*         firmwareUpdate_;
    storage::FactoryResetManager*       factoryReset_;
    display::DisplayManager*            displayManager_;

    MenuView             view_;
    MenuView             returnView_;
    uint8_t              cursor_;
    uint8_t              selectedFaultIndex_;
    bool                 alertDismissedForInspect_;
    bool                 dirty_;
    uint8_t              wavePhase_;
    hal::TimeMs          lastAnimMs_;
    uint32_t             nextCmdId_;

    PendingConfirmAction pendingAction_;
    sensors::SensorType  pendingSensor_;
    bool                 confirmChoiceYes_;
    const char*          confirmPrompt_;

    char                 statusBanner_[28];
    hal::TimeMs          bannerUntilMs_;
};

}  // namespace ui
}  // namespace tankview

#endif  // TANKVIEW_MENU_MANAGER_H
