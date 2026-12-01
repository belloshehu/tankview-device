#include "IGraphicalDisplay.h"

namespace tankview {
namespace display {

void IGraphicalDisplay::drawProgressBar(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                        uint8_t percent) {
    if (w < 4U || h < 4U) {
        return;
    }
    const uint8_t clamped = (percent > 100U) ? 100U : percent;
    setDrawColor(DisplayColor::ON);
    drawRect(x, y, w, h, false);

    const uint16_t innerW = static_cast<uint16_t>(w - 2U);
    const uint16_t innerH = static_cast<uint16_t>(h - 2U);
    const uint16_t fillW  = static_cast<uint16_t>((static_cast<uint32_t>(innerW) * clamped) / 100U);
    if (fillW > 0U) {
        drawRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), fillW, innerH, true);
    }
}

void IGraphicalDisplay::drawWaterLevelIndicator(int16_t x, int16_t y, uint16_t w, uint16_t h,
                                                uint8_t levelPct, bool isSimulated,
                                                uint8_t wavePhase) {
    if (w < 12U || h < 14U) {
        return;
    }

    const uint8_t clamped = (levelPct > 100U) ? 100U : levelPct;

    // Tank neck/cap on top center
    const uint16_t capW = static_cast<uint16_t>(w / 3U);
    const int16_t  capX = static_cast<int16_t>(x + (w - capW) / 2U);
    setDrawColor(DisplayColor::ON);
    drawRect(capX, y, capW, 3U, false);

    // Tank main vessel body
    const int16_t  bodyY = static_cast<int16_t>(y + 2);
    const uint16_t bodyH = static_cast<uint16_t>(h - 2U);
    drawRect(x, bodyY, w, bodyH, false);

    // Side graduation ticks (25%, 50%, 75%)
    for (uint8_t q = 1U; q <= 3U; ++q) {
        const int16_t tickY =
            static_cast<int16_t>(bodyY + bodyH - 1U - ((static_cast<uint32_t>(bodyH - 2U) * q) / 4U));
        drawLine(static_cast<int16_t>(x + 1), tickY, static_cast<int16_t>(x + 3), tickY);
    }

    const uint16_t innerW = static_cast<uint16_t>(w - 4U);
    const uint16_t innerH = static_cast<uint16_t>(bodyH - 4U);
    const int16_t  innerX = static_cast<int16_t>(x + 2);
    const int16_t  bottomY = static_cast<int16_t>(bodyY + bodyH - 2U);

    const uint16_t fillH =
        static_cast<uint16_t>((static_cast<uint32_t>(innerH) * clamped) / 100U);

    if (fillH > 0U) {
        const int16_t surfaceY = static_cast<int16_t>(bottomY - fillH);

        if (isSimulated) {
            // Distinct hatched/striped fill pattern for simulated or estimated values
            // so users can visually distinguish them from solid measured fills.
            for (int16_t row = surfaceY + 2; row <= bottomY; row += 2) {
                drawLine(innerX, row, static_cast<int16_t>(innerX + innerW - 1), row);
            }
        } else {
            if (fillH > 2U) {
                drawRect(innerX, static_cast<int16_t>(surfaceY + 2), innerW,
                         static_cast<uint16_t>(fillH - 2U), true);
            }
        }

        // Simple animated wave crest along the water surface (2 px amplitude)
        static const int8_t kWaveLut[8] = {0, 1, 1, 0, -1, -1, 0, 1};
        for (uint16_t col = 0U; col < innerW; ++col) {
            const int8_t offset = kWaveLut[(col / 3U + wavePhase) & 0x07U];
            int16_t wy = static_cast<int16_t>(surfaceY + offset);
            if (wy < static_cast<int16_t>(bodyY + 2)) {
                wy = static_cast<int16_t>(bodyY + 2);
            }
            if (wy > bottomY) {
                wy = bottomY;
            }
            drawLine(static_cast<int16_t>(innerX + col), wy,
                     static_cast<int16_t>(innerX + col), wy);
        }
    }
}

}  // namespace display
}  // namespace tankview
