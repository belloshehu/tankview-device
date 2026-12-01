#ifndef TANKVIEW_ST7567_U8G2_DISPLAY_H
#define TANKVIEW_ST7567_U8G2_DISPLAY_H

#ifdef ARDUINO

#include <U8g2lib.h>

#include "HalInterfaces.h"
#include "IGraphicalDisplay.h"
#include "board_config.h"

namespace tankview {
namespace display {

// Surenoo 128x64 ST7567 I2C graphical display driver backed by U8g2 full framebuffer (1,024 B).
// Uses selectable ST7567 initialization profile and configurable 7-bit I2C address.
class St7567U8g2Display : public IGraphicalDisplay {
public:
    St7567U8g2Display(hal::II2cBus& i2cBus, const hal::IClock& clock,
                      uint8_t i2cAddress7Bit = board_config::LCD_I2C_ADDR_7BIT,
                      uint8_t defaultContrast = board_config::LCD_CONTRAST_DEFAULT);

    bool init() override;
    bool isAvailable() const override { return available_; }
    const char* getName() const override { return "Surenoo_ST7567_128x64"; }

    void clear() override;
    void setFont(DisplayFont font) override;
    void setDrawColor(DisplayColor color) override;
    void drawText(int16_t x, int16_t y, const char* text) override;
    void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1) override;
    void drawRect(int16_t x, int16_t y, uint16_t w, uint16_t h, bool filled = false) override;
    void drawCircle(int16_t x0, int16_t y0, uint16_t r, bool filled = false) override;
    void drawPolygon(const DisplayPoint* points, size_t count) override;
    void drawBitmapXbm(int16_t x, int16_t y, uint16_t w, uint16_t h,
                       const uint8_t* bitmap) override;

    bool update() override;
    bool setContrast(uint8_t contrast) override;
    bool setSleep(bool sleep) override;
    bool isSleeping() const override { return sleeping_; }

    DisplayError getLastError() const override { return lastError_; }
    uint32_t getConsecutiveErrorCount() const override { return consecutiveErrors_; }
    uint32_t getTotalErrorCount() const override { return totalErrors_; }
    uint32_t getLastTransferDurationUs() const override { return lastTransferUs_; }
    void resetErrors() override;
    DisplayInfo getInfo() const override;

    uint8_t getI2cAddress7Bit() const { return i2cAddress7Bit_; }
    void setI2cAddress7Bit(uint8_t address7Bit) { i2cAddress7Bit_ = address7Bit; }

private:
#if LCD_ST7567_PROFILE == 1
    using U8g2DriverType = U8G2_ST7567_ENH_DG128064_F_HW_I2C;
#elif LCD_ST7567_PROFILE == 2
    using U8g2DriverType = U8G2_ST7567_JLX12864_F_HW_I2C;
#elif LCD_ST7567_PROFILE == 3
    using U8g2DriverType = U8G2_ST7567_OS12864_F_HW_I2C;
#else
    using U8g2DriverType = U8G2_ST7567_ENH_DG128064I_F_HW_I2C;
#endif

    DisplayError mapHalError(hal::HalStatus status) const;
    void recordError(DisplayError err);

    hal::II2cBus&      i2cBus_;
    const hal::IClock& clock_;
    U8g2DriverType     u8g2_;
    uint8_t            i2cAddress7Bit_;
    uint8_t            contrast_;
    bool               initialized_;
    bool               available_;
    bool               sleeping_;
    DisplayError       lastError_;
    uint32_t           consecutiveErrors_;
    uint32_t           totalErrors_;
    uint32_t           lastTransferUs_;
};

}  // namespace display
}  // namespace tankview

#endif  // ARDUINO
#endif  // TANKVIEW_ST7567_U8G2_DISPLAY_H
