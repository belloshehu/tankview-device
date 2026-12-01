#ifndef TANKVIEW_IGRAPHICAL_DISPLAY_H
#define TANKVIEW_IGRAPHICAL_DISPLAY_H

#include <stddef.h>
#include <stdint.h>

#include "DisplayTypes.h"
#include "HalInterfaces.h"

namespace tankview {
namespace display {

// Hardware-agnostic monochrome graphical display interface (128x64 full-framebuffer ready).
// Strictly decoupled from pump control and sensor management.
class IGraphicalDisplay : public hal::IOptionalPeripheral {
public:
    ~IGraphicalDisplay() override = default;

    // Lifecycle & availability (IOptionalPeripheral)
    bool init() override = 0;
    bool isAvailable() const override = 0;
    const char* getName() const override = 0;

    // Frame buffer & drawing primitives
    virtual void clear() = 0;
    virtual void setFont(DisplayFont font) = 0;
    virtual void setDrawColor(DisplayColor color) = 0;
    virtual void drawText(int16_t x, int16_t y, const char* text) = 0;
    virtual void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1) = 0;
    virtual void drawRect(int16_t x, int16_t y, uint16_t w, uint16_t h, bool filled = false) = 0;
    virtual void drawCircle(int16_t x0, int16_t y0, uint16_t r, bool filled = false) = 0;
    virtual void drawPolygon(const DisplayPoint* points, size_t count) = 0;
    virtual void drawBitmapXbm(int16_t x, int16_t y, uint16_t w, uint16_t h,
                               const uint8_t* bitmap) = 0;

    // Higher-level reusable graphical widgets built on primitives (overridable for inspection)
    virtual void drawProgressBar(int16_t x, int16_t y, uint16_t w, uint16_t h, uint8_t percent);
    virtual void drawWaterLevelIndicator(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                         uint8_t levelPct, bool isSimulated,
                                         uint8_t wavePhase = 0U);

    // Hardware buffer transfer & controller features
    virtual bool update() = 0;
    virtual bool setContrast(uint8_t contrast) = 0;
    virtual bool setSleep(bool sleep) = 0;
    virtual bool isSleeping() const = 0;

    // Diagnostics & communication error handling
    virtual DisplayError getLastError() const = 0;
    virtual uint32_t getConsecutiveErrorCount() const = 0;
    virtual uint32_t getTotalErrorCount() const = 0;
    virtual uint32_t getLastTransferDurationUs() const = 0;
    virtual void resetErrors() = 0;
    virtual DisplayInfo getInfo() const = 0;
};

}  // namespace display
}  // namespace tankview

#endif  // TANKVIEW_IGRAPHICAL_DISPLAY_H
