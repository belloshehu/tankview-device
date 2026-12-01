#ifndef TANKVIEW_MOCK_GRAPHICAL_DISPLAY_H
#define TANKVIEW_MOCK_GRAPHICAL_DISPLAY_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "IGraphicalDisplay.h"
#include "app_config.h"
#include "board_config.h"

namespace tankview {
namespace display {

// Deterministic mock graphical display for host (native) and target Unity automated tests.
// Simulates a 128x64 (1,024-byte) monochrome framebuffer, tracks all drawing commands,
// captures rendered strings without dynamic memory allocation, and supports fault injection.
class MockGraphicalDisplay : public IGraphicalDisplay {
public:
    static constexpr size_t kMaxCapturedTexts = 16U;
    static constexpr size_t kMaxTextLen       = 32U;

    MockGraphicalDisplay()
        : initialized_(false),
          available_(false),
          sleeping_(false),
          connected_(true),
          failInit_(false),
          failNextUpdate_(false),
          injectedError_(DisplayError::I2C_NACK),
          contrast_(board_config::LCD_CONTRAST_DEFAULT),
          currentFont_(DisplayFont::MEDIUM),
          currentColor_(DisplayColor::ON),
          lastError_(DisplayError::NONE),
          consecutiveErrors_(0U),
          totalErrors_(0U),
          simulatedTransferUs_(12000U),
          initCalls_(0U),
          clearCalls_(0U),
          textCalls_(0U),
          lineCalls_(0U),
          rectCalls_(0U),
          circleCalls_(0U),
          polygonCalls_(0U),
          bitmapCalls_(0U),
          progressBarCalls_(0U),
          waterLevelCalls_(0U),
          updateCalls_(0U),
          successfulUpdates_(0U),
          capturedTextCount_(0U) {
        memset(frameBuffer_, 0, sizeof(frameBuffer_));
        memset(capturedTexts_, 0, sizeof(capturedTexts_));
    }

    bool init() override {
        ++initCalls_;
        if (failInit_ || !connected_) {
            initialized_ = false;
            available_   = false;
            recordError(injectedError_);
            return false;
        }
        initialized_       = true;
        available_         = true;
        sleeping_          = false;
        consecutiveErrors_ = 0U;
        lastError_         = DisplayError::NONE;
        memset(frameBuffer_, 0, sizeof(frameBuffer_));
        return true;
    }

    bool isAvailable() const override { return available_; }
    const char* getName() const override { return "Mock_ST7567_128x64"; }

    void clear() override {
        ++clearCalls_;
        memset(frameBuffer_, 0, sizeof(frameBuffer_));
        capturedTextCount_ = 0U;
    }

    void setFont(DisplayFont font) override { currentFont_ = font; }
    void setDrawColor(DisplayColor color) override { currentColor_ = color; }

    void drawText(int16_t x, int16_t y, const char* text) override {
        (void)x;
        (void)y;
        ++textCalls_;
        if (text == nullptr) {
            return;
        }
        if (capturedTextCount_ < kMaxCapturedTexts) {
            strncpy(capturedTexts_[capturedTextCount_], text, kMaxTextLen - 1U);
            capturedTexts_[capturedTextCount_][kMaxTextLen - 1U] = '\0';
            ++capturedTextCount_;
        }
        // Touch a representative framebuffer pixel so tests can verify buffer mutation.
        setPixel(x, y, currentColor_ != DisplayColor::OFF);
    }

    void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1) override {
        ++lineCalls_;
        setPixel(x0, y0, currentColor_ != DisplayColor::OFF);
        setPixel(x1, y1, currentColor_ != DisplayColor::OFF);
    }

    void drawRect(int16_t x, int16_t y, uint16_t w, uint16_t h, bool filled = false) override {
        (void)filled;
        ++rectCalls_;
        if (w == 0U || h == 0U) {
            return;
        }
        setPixel(x, y, currentColor_ != DisplayColor::OFF);
        setPixel(static_cast<int16_t>(x + w - 1U), static_cast<int16_t>(y + h - 1U),
                 currentColor_ != DisplayColor::OFF);
    }

    void drawCircle(int16_t x0, int16_t y0, uint16_t r, bool filled = false) override {
        (void)r;
        (void)filled;
        ++circleCalls_;
        setPixel(x0, y0, currentColor_ != DisplayColor::OFF);
    }

    void drawPolygon(const DisplayPoint* points, size_t count) override {
        ++polygonCalls_;
        if (points == nullptr || count < 2U) {
            return;
        }
        for (size_t i = 0U; i < count; ++i) {
            setPixel(points[i].x, points[i].y, currentColor_ != DisplayColor::OFF);
        }
    }

    void drawBitmapXbm(int16_t x, int16_t y, uint16_t w, uint16_t h,
                       const uint8_t* bitmap) override {
        ++bitmapCalls_;
        if (bitmap == nullptr || w == 0U || h == 0U) {
            return;
        }
        setPixel(x, y, (bitmap[0] & 0x01U) != 0U);
    }

    void drawProgressBar(int16_t x, int16_t y, uint16_t w, uint16_t h, uint8_t percent) override {
        ++progressBarCalls_;
        IGraphicalDisplay::drawProgressBar(x, y, w, h, percent);
    }

    void drawWaterLevelIndicator(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                 uint8_t levelPct, bool isSimulated,
                                 uint8_t wavePhase = 0U) override {
        ++waterLevelCalls_;
        lastWaterLevelPct_       = levelPct;
        lastWaterLevelSimulated_ = isSimulated;
        IGraphicalDisplay::drawWaterLevelIndicator(x, y, w, h, levelPct, isSimulated, wavePhase);
    }

    bool update() override {
        ++updateCalls_;
        if (!initialized_) {
            recordError(DisplayError::NOT_INITIALIZED);
            return false;
        }
        if (!available_) {
            lastError_ = DisplayError::NOT_AVAILABLE;
            return false;
        }
        if (!connected_ || failNextUpdate_) {
            failNextUpdate_ = false;
            recordError(injectedError_);
            return false;
        }
        consecutiveErrors_ = 0U;
        lastError_         = DisplayError::NONE;
        ++successfulUpdates_;
        return true;
    }

    bool setContrast(uint8_t contrast) override {
        contrast_ = contrast;
        if (!initialized_ || !available_ || !connected_) {
            recordError(!connected_ ? injectedError_ : DisplayError::NOT_AVAILABLE);
            return false;
        }
        lastError_ = DisplayError::NONE;
        return true;
    }

    bool setSleep(bool sleep) override {
        if (!initialized_ || !available_ || !connected_) {
            recordError(!connected_ ? injectedError_ : DisplayError::NOT_AVAILABLE);
            return false;
        }
        sleeping_  = sleep;
        lastError_ = DisplayError::NONE;
        return true;
    }

    bool isSleeping() const override { return sleeping_; }
    DisplayError getLastError() const override { return lastError_; }
    uint32_t getConsecutiveErrorCount() const override { return consecutiveErrors_; }
    uint32_t getTotalErrorCount() const override { return totalErrors_; }
    uint32_t getLastTransferDurationUs() const override { return simulatedTransferUs_; }

    void resetErrors() override {
        consecutiveErrors_ = 0U;
        lastError_         = DisplayError::NONE;
    }

    DisplayInfo getInfo() const override {
        return {board_config::LCD_WIDTH_PX,
                board_config::LCD_HEIGHT_PX,
                board_config::LCD_FRAMEBUFFER_SIZE,
                board_config::LCD_MANUFACTURER,
                board_config::LCD_CONTROLLER,
                board_config::LCD_INTERFACE,
                board_config::LCD_I2C_ADDR_7BIT,
                board_config::I2C_FREQUENCY};
    }

    // Test fault-injection helpers
    void setConnected(bool connected) { connected_ = connected; }
    void setFailInit(bool fail) { failInit_ = fail; }
    void setFailNextUpdate(bool fail, DisplayError err = DisplayError::I2C_NACK) {
        failNextUpdate_ = fail;
        injectedError_  = err;
    }
    void setInjectedError(DisplayError err) { injectedError_ = err; }
    void setSimulatedTransferDurationUs(uint32_t us) { simulatedTransferUs_ = us; }

    // Test inspection helpers
    uint8_t getContrast() const { return contrast_; }
    DisplayFont getCurrentFont() const { return currentFont_; }
    uint32_t getInitCalls() const { return initCalls_; }
    uint32_t getClearCalls() const { return clearCalls_; }
    uint32_t getTextCalls() const { return textCalls_; }
    uint32_t getLineCalls() const { return lineCalls_; }
    uint32_t getRectCalls() const { return rectCalls_; }
    uint32_t getCircleCalls() const { return circleCalls_; }
    uint32_t getPolygonCalls() const { return polygonCalls_; }
    uint32_t getBitmapCalls() const { return bitmapCalls_; }
    uint32_t getProgressBarCalls() const { return progressBarCalls_; }
    uint32_t getWaterLevelCalls() const { return waterLevelCalls_; }
    uint32_t getUpdateCalls() const { return updateCalls_; }
    uint32_t getSuccessfulUpdates() const { return successfulUpdates_; }
    uint8_t getLastWaterLevelPct() const { return lastWaterLevelPct_; }
    bool getLastWaterLevelSimulated() const { return lastWaterLevelSimulated_; }
    size_t getFrameBufferSize() const { return sizeof(frameBuffer_); }

    bool hasRenderedTextContaining(const char* needle) const {
        if (needle == nullptr) {
            return false;
        }
        for (size_t i = 0U; i < capturedTextCount_; ++i) {
            if (strstr(capturedTexts_[i], needle) != nullptr) {
                return true;
            }
        }
        return false;
    }

    bool hasAnyPixelSet() const {
        for (size_t i = 0U; i < sizeof(frameBuffer_); ++i) {
            if (frameBuffer_[i] != 0U) {
                return true;
            }
        }
        return false;
    }

private:
    void setPixel(int16_t x, int16_t y, bool on) {
        if (x < 0 || y < 0 || x >= static_cast<int16_t>(board_config::LCD_WIDTH_PX) ||
            y >= static_cast<int16_t>(board_config::LCD_HEIGHT_PX)) {
            return;
        }
        const size_t byteIndex = static_cast<size_t>((y / 8) * board_config::LCD_WIDTH_PX + x);
        const uint8_t mask     = static_cast<uint8_t>(1U << (y & 7));
        if (on) {
            frameBuffer_[byteIndex] |= mask;
        } else {
            frameBuffer_[byteIndex] &= static_cast<uint8_t>(~mask);
        }
    }

    void recordError(DisplayError err) {
        lastError_ = err;
        ++totalErrors_;
        ++consecutiveErrors_;
        if (consecutiveErrors_ >= app_config::DISPLAY_MAX_CONSECUTIVE_ERRORS) {
            available_ = false;
        }
    }

    uint8_t      frameBuffer_[board_config::LCD_FRAMEBUFFER_SIZE];
    bool         initialized_;
    bool         available_;
    bool         sleeping_;
    bool         connected_;
    bool         failInit_;
    bool         failNextUpdate_;
    DisplayError injectedError_;
    uint8_t      contrast_;
    DisplayFont  currentFont_;
    DisplayColor currentColor_;
    DisplayError lastError_;
    uint32_t     consecutiveErrors_;
    uint32_t     totalErrors_;
    uint32_t     simulatedTransferUs_;

    uint32_t     initCalls_;
    uint32_t     clearCalls_;
    uint32_t     textCalls_;
    uint32_t     lineCalls_;
    uint32_t     rectCalls_;
    uint32_t     circleCalls_;
    uint32_t     polygonCalls_;
    uint32_t     bitmapCalls_;
    uint32_t     progressBarCalls_;
    uint32_t     waterLevelCalls_;
    uint32_t     updateCalls_;
    uint32_t     successfulUpdates_;

    uint8_t      lastWaterLevelPct_       = 0U;
    bool         lastWaterLevelSimulated_ = false;

    char         capturedTexts_[kMaxCapturedTexts][kMaxTextLen];
    size_t       capturedTextCount_;
};

}  // namespace display
}  // namespace tankview

#endif  // TANKVIEW_MOCK_GRAPHICAL_DISPLAY_H
