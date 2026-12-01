#include "HardwareInitManager.h"

#include "app_config.h"
#include "board_config.h"

namespace tankview {
namespace hal {

HardwareInitManager::HardwareInitManager(HardwareCapabilityRegistry& registry)
    : registry_(registry),
      lastReport_{false, false, false, false, false, false, 0U, 0U} {}

HardwareInitReport HardwareInitManager::initializeAll(const HardwareInitDependencies& deps) {
    HardwareInitReport report{false, false, false, false, false, false, 0U, 0U};

    registry_.registerDefaults();

    // STEP 1 (HIGHEST PRIORITY SAFETY INVARIANT): Force pump relay OFF first.
    if (deps.pumpRelay != nullptr) {
        const HalStatus relayStatus = deps.pumpRelay->initSafeOff();
        deps.pumpRelay->forceOff();
        const bool verifiedOff = !deps.pumpRelay->isEnergized();

        if (!verifiedOff) {
            registry_.recordFailure(CapabilityId::PUMP_RELAY, HalStatus::BUS_ERROR);
            report.pumpSafeOffVerified = false;
        } else if (relayStatus == HalStatus::NOT_CONFIGURED) {
            registry_.setStatus(CapabilityId::PUMP_RELAY, CapabilityStatus::NOT_CONFIGURED,
                                HalStatus::NOT_CONFIGURED);
            report.pumpSafeOffVerified = true;
        } else if (relayStatus == HalStatus::OK) {
            registry_.setStatus(CapabilityId::PUMP_RELAY, CapabilityStatus::AVAILABLE, HalStatus::OK);
            report.pumpSafeOffVerified = true;
        } else {
            registry_.recordFailure(CapabilityId::PUMP_RELAY, relayStatus);
            report.pumpSafeOffVerified = false;
        }
    } else {
        registry_.recordFailure(CapabilityId::PUMP_RELAY, HalStatus::INVALID_ARG);
        report.pumpSafeOffVerified = false;
    }

    // STEP 2: Initialize dedicated LCD I2C bus (GPIO21 SDA, GPIO22 SCL, 100 kHz, bounded timeout).
    if (deps.lcdI2cBus != nullptr) {
        const HalStatus i2cStatus =
            deps.lcdI2cBus->init(board_config::LCD_SDA_PIN, board_config::LCD_SCL_PIN,
                                 board_config::I2C_FREQUENCY, board_config::I2C_TIMEOUT_MS);
        if (i2cStatus == HalStatus::OK) {
            registry_.setStatus(CapabilityId::I2C_LCD_BUS, CapabilityStatus::AVAILABLE,
                                HalStatus::OK);
            report.i2cReady = true;
        } else {
            registry_.recordFailure(CapabilityId::I2C_LCD_BUS, i2cStatus);
            report.i2cReady = false;
        }
    } else {
        registry_.setStatus(CapabilityId::I2C_LCD_BUS, CapabilityStatus::CAP_DISABLED,
                            HalStatus::NOT_CONFIGURED);
    }

    // STEP 3: Initialize physical general-purpose buttons SW1 (GPIO26) and SW2 (GPIO27).
    if (deps.buttonManager != nullptr) {
        const ButtonConfig btnCfg{board_config::SW1_PIN,
                                  board_config::SW2_PIN,
                                  board_config::BUTTON_ACTIVE_LOW,
                                  app_config::BUTTON_DEBOUNCE_MS,
                                  app_config::BUTTON_LONG_PRESS_MS,
                                  app_config::BUTTON_REPEAT_MS};
        const HalStatus btnStatus = deps.buttonManager->init(btnCfg);
        if (btnStatus == HalStatus::OK) {
            registry_.setStatus(CapabilityId::BUTTON_SW1, CapabilityStatus::AVAILABLE,
                                HalStatus::OK);
            registry_.setStatus(CapabilityId::BUTTON_SW2, CapabilityStatus::AVAILABLE,
                                HalStatus::OK);
            report.buttonsReady = true;
        } else {
            registry_.recordFailure(CapabilityId::BUTTON_SW1, btnStatus);
            registry_.recordFailure(CapabilityId::BUTTON_SW2, btnStatus);
            report.buttonsReady = false;
        }
    } else {
        registry_.setStatus(CapabilityId::BUTTON_SW1, CapabilityStatus::CAP_DISABLED,
                            HalStatus::NOT_CONFIGURED);
        registry_.setStatus(CapabilityId::BUTTON_SW2, CapabilityStatus::CAP_DISABLED,
                            HalStatus::NOT_CONFIGURED);
    }

    // STEP 4: Initialize optional Surenoo ST7567 128x64 I2C graphical LCD.
    // Failure MUST be handled gracefully and NEVER block core water management readiness.
    if (deps.display != nullptr) {
        if (report.i2cReady && deps.display->init() && deps.display->isAvailable()) {
            registry_.setStatus(CapabilityId::GRAPHICAL_LCD_ST7567, CapabilityStatus::AVAILABLE,
                                HalStatus::OK);
            report.displayReady = true;
        } else {
            const HalStatus err = report.i2cReady ? HalStatus::UNAVAILABLE : HalStatus::BUS_ERROR;
            registry_.recordFailure(CapabilityId::GRAPHICAL_LCD_ST7567, err);
            report.displayReady = false;
        }
    } else {
        registry_.setStatus(CapabilityId::GRAPHICAL_LCD_ST7567, CapabilityStatus::CAP_DISABLED,
                            HalStatus::NOT_CONFIGURED);
    }

    // STEP 5: Optional watchdog initialization (if provided by caller).
    if (deps.watchdog != nullptr) {
        const HalStatus wdtStatus = deps.watchdog->init(app_config::WATCHDOG_TIMEOUT_SEC);
        report.watchdogReady      = (wdtStatus == HalStatus::OK);
    }

    report.criticalFailureCount = registry_.countCriticalFailures();
    report.optionalFailureCount = registry_.countOptionalFailures();
    report.coreReady            = report.pumpSafeOffVerified && (report.criticalFailureCount == 0U);

    lastReport_ = report;
    return report;
}

}  // namespace hal
}  // namespace tankview
