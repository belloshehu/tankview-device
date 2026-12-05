#ifdef ARDUINO

#include "St7567U8g2Display.h"

#include "app_config.h"

namespace tankview {
namespace display {

namespace {
const u8g2_cb_t* selectRotation() {
#if LCD_ROTATION_DEG == 180 || LCD_ROTATION_DEG == 2
    return U8G2_R2;
#else
    return U8G2_R0;
#endif
}
}  // namespace

St7567U8g2Display::St7567U8g2Display(hal::II2cBus& i2cBus, const hal::IClock& clock,
                                     uint8_t i2cAddress7Bit, uint8_t defaultContrast)
    : i2cBus_(i2cBus),
      clock_(clock),
      u8g2_(selectRotation(), U8X8_PIN_NONE,
            static_cast<uint8_t>(board_config::LCD_SCL_PIN),
            static_cast<uint8_t>(board_config::LCD_SDA_PIN)),
      i2cAddress7Bit_(i2cAddress7Bit),
      contrast_(defaultContrast),
      initialized_(false),
      available_(false),
      sleeping_(false),
      lastError_(DisplayError::NONE),
      consecutiveErrors_(0U),
      totalErrors_(0U),
      lastTransferUs_(0U) {}

DisplayError St7567U8g2Display::mapHalError(hal::HalStatus status) const {
    switch (status) {
        case hal::HalStatus::OK:
            return DisplayError::NONE;
        case hal::HalStatus::NACK:
            return DisplayError::I2C_NACK;
        case hal::HalStatus::TIMEOUT:
            return DisplayError::I2C_TIMEOUT;
        case hal::HalStatus::NOT_INITIALIZED:
            return DisplayError::NOT_INITIALIZED;
        default:
            return DisplayError::BUS_ERROR;
    }
}

void St7567U8g2Display::recordError(DisplayError err) {
    lastError_ = err;
    ++totalErrors_;
    ++consecutiveErrors_;
    if (consecutiveErrors_ >= app_config::DISPLAY_MAX_CONSECUTIVE_ERRORS) {
        available_ = false;
    }
}

bool St7567U8g2Display::init() {
    if (!i2cBus_.isInitialized()) {
        recordError(DisplayError::NOT_INITIALIZED);
        available_ = false;
        return false;
    }

    // Probe physical I2C presence with bounded timeout before running U8g2 init sequence.
    const hal::HalStatus probeStatus = i2cBus_.probe(i2cAddress7Bit_);
    if (probeStatus != hal::HalStatus::OK) {
        recordError(mapHalError(probeStatus));
        available_ = false;
        return false;
    }

    // U8g2 expects the 8-bit shifted I2C address and defaults ST7567 clock to 400 kHz;
    // override explicitly to match TankView's confirmed 100 kHz LCD I2C specification.
    u8g2_.setI2CAddress(static_cast<uint8_t>(i2cAddress7Bit_ << 1));
    u8g2_.setBusClock(i2cBus_.getFrequencyHz());

    if (!u8g2_.begin()) {
        recordError(DisplayError::BUS_ERROR);
        available_ = false;
        return false;
    }

    // u8g2_.setPowerSave(0U);
    // u8g2_.sendF("c", static_cast<uint8_t>(0x20U | (board_config::LCD_REG_RATIO_DEFAULT & 0x07U)));
    // u8g2_.setContrast(contrast_);
    u8g2_.setPowerSave(0U);

    // Retain the U8g2 default regulator ratio.
    contrast_ = 200U;
    u8g2_.setContrast(contrast_);
    u8g2_.setFontMode(1U);
    u8g2_.setDrawColor(1U);
    u8g2_.clearBuffer();

    initialized_       = true;
    available_         = true;
    sleeping_          = false;
    consecutiveErrors_ = 0U;
    lastError_         = DisplayError::NONE;
    return true;
}

void St7567U8g2Display::clear() {
    if (!initialized_) {
        return;
    }
    u8g2_.clearBuffer();
}

void St7567U8g2Display::setFont(DisplayFont font) {
    if (!initialized_) {
        return;
    }
    switch (font) {
        case DisplayFont::SMALL:
            u8g2_.setFont(u8g2_font_5x7_tf);
            break;
        case DisplayFont::MEDIUM:
            u8g2_.setFont(u8g2_font_6x10_tf);
            break;
        case DisplayFont::LARGE:
            u8g2_.setFont(u8g2_font_7x14B_tf);
            break;
        case DisplayFont::NUMERIC_LARGE:
            u8g2_.setFont(u8g2_font_logisoso16_tn);
            break;
        default:
            u8g2_.setFont(u8g2_font_6x10_tf);
            break;
    }
}

void St7567U8g2Display::setDrawColor(DisplayColor color) {
    if (!initialized_) {
        return;
    }
    u8g2_.setDrawColor(static_cast<uint8_t>(color));
}

void St7567U8g2Display::drawText(int16_t x, int16_t y, const char* text) {
    if (!initialized_ || text == nullptr) {
        return;
    }
    u8g2_.drawStr(x, y, text);
}

void St7567U8g2Display::drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
    if (!initialized_) {
        return;
    }
    u8g2_.drawLine(x0, y0, x1, y1);
}

void St7567U8g2Display::drawRect(int16_t x, int16_t y, uint16_t w, uint16_t h, bool filled) {
    if (!initialized_ || w == 0U || h == 0U) {
        return;
    }
    if (filled) {
        u8g2_.drawBox(x, y, w, h);
    } else {
        u8g2_.drawFrame(x, y, w, h);
    }
}

void St7567U8g2Display::drawCircle(int16_t x0, int16_t y0, uint16_t r, bool filled) {
    if (!initialized_) {
        return;
    }
    if (filled) {
        u8g2_.drawDisc(x0, y0, r, U8G2_DRAW_ALL);
    } else {
        u8g2_.drawCircle(x0, y0, r, U8G2_DRAW_ALL);
    }
}

void St7567U8g2Display::drawPolygon(const DisplayPoint* points, size_t count) {
    if (!initialized_ || points == nullptr || count < 2U) {
        return;
    }
    for (size_t i = 0U; i < count; ++i) {
        const DisplayPoint& a = points[i];
        const DisplayPoint& b = points[(i + 1U) % count];
        u8g2_.drawLine(a.x, a.y, b.x, b.y);
    }
}

void St7567U8g2Display::drawBitmapXbm(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                      const uint8_t* bitmap) {
    if (!initialized_ || bitmap == nullptr || w == 0U || h == 0U) {
        return;
    }
    u8g2_.drawXBM(x, y, w, h, bitmap);
}

bool St7567U8g2Display::update() {
    if (!initialized_) {
        recordError(DisplayError::NOT_INITIALIZED);
        return false;
    }
    if (!available_) {
        lastError_ = DisplayError::NOT_AVAILABLE;
        return false;
    }

    // Bounded presence check before pushing the 1,024-byte framebuffer over 100 kHz I2C.
    const hal::HalStatus probeStatus = i2cBus_.probe(i2cAddress7Bit_);
    if (probeStatus != hal::HalStatus::OK) {
        recordError(mapHalError(probeStatus));
        return false;
    }

    const hal::TimeUs startUs = clock_.micros();
    u8g2_.sendBuffer();
    lastTransferUs_ = clock_.micros() - startUs;

    // Verify controller remained responsive after transfer.
    const hal::HalStatus postProbe = i2cBus_.probe(i2cAddress7Bit_);
    if (postProbe != hal::HalStatus::OK) {
        recordError(mapHalError(postProbe));
        return false;
    }

    consecutiveErrors_ = 0U;
    lastError_         = DisplayError::NONE;
    return true;
}

bool St7567U8g2Display::setContrast(uint8_t contrast) {
    contrast_ = contrast;
    if (!initialized_ || !available_) {
        lastError_ = initialized_ ? DisplayError::NOT_AVAILABLE : DisplayError::NOT_INITIALIZED;
        return false;
    }
    const hal::HalStatus probeStatus = i2cBus_.probe(i2cAddress7Bit_);
    if (probeStatus != hal::HalStatus::OK) {
        recordError(mapHalError(probeStatus));
        return false;
    }
    u8g2_.setContrast(contrast_);
    lastError_ = DisplayError::NONE;
    return true;
}

bool St7567U8g2Display::setSleep(bool sleep) {
    if (!initialized_ || !available_) {
        lastError_ = initialized_ ? DisplayError::NOT_AVAILABLE : DisplayError::NOT_INITIALIZED;
        return false;
    }
    const hal::HalStatus probeStatus = i2cBus_.probe(i2cAddress7Bit_);
    if (probeStatus != hal::HalStatus::OK) {
        recordError(mapHalError(probeStatus));
        return false;
    }
    u8g2_.setPowerSave(sleep ? 1U : 0U);
    sleeping_  = sleep;
    lastError_ = DisplayError::NONE;
    return true;
}

void St7567U8g2Display::resetErrors() {
    consecutiveErrors_ = 0U;
    lastError_         = DisplayError::NONE;
}

DisplayInfo St7567U8g2Display::getInfo() const {
    return {board_config::LCD_WIDTH_PX,
            board_config::LCD_HEIGHT_PX,
            board_config::LCD_FRAMEBUFFER_SIZE,
            board_config::LCD_MANUFACTURER,
            board_config::LCD_CONTROLLER,
            board_config::LCD_INTERFACE,
            i2cAddress7Bit_,
            i2cBus_.getFrequencyHz()};
}

}  // namespace display
}  // namespace tankview

#endif  // ARDUINO
