#ifndef TANKVIEW_DISPLAY_TYPES_H
#define TANKVIEW_DISPLAY_TYPES_H

#include <stddef.h>
#include <stdint.h>

namespace tankview {
namespace display {

enum class DisplayFont : uint8_t {
    SMALL = 0,       // ~5x7 compact labels
    MEDIUM,          // ~6x10 body text
    LARGE,           // ~7x14 bold titles
    NUMERIC_LARGE    // Large numeric telemetry readouts
};

enum class DisplayColor : uint8_t {
    OFF = 0,
    ON  = 1,
    XOR = 2
};

enum class DisplayError : uint8_t {
    NONE = 0,
    NOT_INITIALIZED,
    NOT_AVAILABLE,
    I2C_NACK,
    I2C_TIMEOUT,
    BUS_ERROR,
    INVALID_ARG
};

struct DisplayPoint {
    int16_t x;
    int16_t y;
};

struct DisplayInfo {
    uint16_t    widthPx;
    uint16_t    heightPx;
    uint16_t    frameBufferBytes;
    const char* manufacturer;
    const char* controller;
    const char* interfaceName;
    uint8_t     i2cAddress7Bit;
    uint32_t    i2cFrequencyHz;
};

// Prepared screen identifiers for Phase 2 demo + future application phases (Section 6).
enum class ScreenId : uint8_t {
    DEMO_PHASE2 = 0,
    HOME,
    PUMP_STATUS,
    SENSOR_DIAGNOSTICS,
    PREDICTIVE_MODE,
    CONNECTIVITY,
    SETTINGS,
    FAULT
};

// Structured navigation intents decoupled from physical button assignments.
enum class DisplayNavAction : uint8_t {
    NONE = 0,
    NEXT_SCREEN,
    PREV_SCREEN,
    SELECT,
    CONFIRM,
    CANCEL
};

struct DisplayStats {
    uint32_t framesRendered;
    uint32_t framesSkipped;
    uint32_t failedUpdates;
    uint32_t recoveryAttempts;
    uint32_t lastTransferDurationUs;
};

}  // namespace display
}  // namespace tankview

#endif  // TANKVIEW_DISPLAY_TYPES_H
