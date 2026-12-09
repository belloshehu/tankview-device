#include "DisplayManager.h"

namespace tankview {
namespace display {

DisplayManager::DisplayManager(IGraphicalDisplay& display, const hal::IClock& clock,
                               hal::HardwareCapabilityRegistry* registry)
    : display_(display),
      clock_(clock),
      registry_(registry),
      screenCount_(0U),
      activeIndex_(-1),
      refreshIntervalMs_(app_config::DISPLAY_REFRESH_INTERVAL_MS),
      recoveryIntervalMs_(app_config::DISPLAY_RECOVERY_INTERVAL_MS),
      lastRenderMs_(0U),
      lastRecoveryAttemptMs_(0U),
      lastActivityMs_(0U),
      contrast_(app_config::DISPLAY_DEFAULT_CONTRAST),
      sleepTimeoutSec_(app_config::DISPLAY_DEFAULT_TIMEOUT_SEC),
      hasRenderedOnce_(false),
      forceRefresh_(true),
      stats_{0U, 0U, 0U, 0U, 0U} {
    for (size_t i = 0U; i < app_config::DISPLAY_MAX_SCREENS; ++i) {
        screens_[i] = nullptr;
    }
}

void DisplayManager::setRefreshIntervalMs(hal::TimeMs intervalMs) {
    // Enforce non-zero bounded refresh interval (provisional floor >= 100 ms / <= 10 FPS,
    // default 200 ms / 5 FPS).
    refreshIntervalMs_ = (intervalMs < 50U) ? 50U : intervalMs;
}

void DisplayManager::setRecoveryIntervalMs(hal::TimeMs intervalMs) {
    recoveryIntervalMs_ = (intervalMs < 500U) ? 500U : intervalMs;
}

int DisplayManager::findScreenIndex(ScreenId id) const {
    for (size_t i = 0U; i < screenCount_; ++i) {
        if (screens_[i] != nullptr && screens_[i]->getId() == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool DisplayManager::registerScreen(IDisplayScreen* screen) {
    if (screen == nullptr) {
        return false;
    }
    const int existing = findScreenIndex(screen->getId());
    if (existing >= 0) {
        screens_[existing] = screen;
        if (activeIndex_ == existing) {
            forceRefresh_ = true;
        }
        return true;
    }
    if (screenCount_ >= app_config::DISPLAY_MAX_SCREENS) {
        return false;
    }
    screens_[screenCount_] = screen;
    if (activeIndex_ < 0) {
        activeIndex_ = static_cast<int>(screenCount_);
        screen->onEnter();
        forceRefresh_ = true;
    }
    ++screenCount_;
    return true;
}

bool DisplayManager::setActiveScreen(ScreenId id) {
    const int idx = findScreenIndex(id);
    if (idx < 0) {
        return false;
    }
    if (activeIndex_ != idx) {
        if (activeIndex_ >= 0 && screens_[activeIndex_] != nullptr) {
            screens_[activeIndex_]->onExit();
        }
        activeIndex_ = idx;
        screens_[activeIndex_]->onEnter();
        forceRefresh_ = true;
    }
    return true;
}

bool DisplayManager::nextScreen() {
    if (screenCount_ <= 1U || activeIndex_ < 0) {
        return false;
    }
    const size_t nextIdx = (static_cast<size_t>(activeIndex_) + 1U) % screenCount_;
    return setActiveScreen(screens_[nextIdx]->getId());
}

bool DisplayManager::prevScreen() {
    if (screenCount_ <= 1U || activeIndex_ < 0) {
        return false;
    }
    const size_t prevIdx =
        (static_cast<size_t>(activeIndex_) + screenCount_ - 1U) % screenCount_;
    return setActiveScreen(screens_[prevIdx]->getId());
}

ScreenId DisplayManager::getActiveScreenId() const {
    if (activeIndex_ >= 0 && screens_[activeIndex_] != nullptr) {
        return screens_[activeIndex_]->getId();
    }
    return ScreenId::DEMO_PHASE2;
}

size_t DisplayManager::processButtonEvents(hal::ButtonManager& buttonManager) {
    size_t processed = 0U;
    hal::ButtonEvent evt{};
    while (buttonManager.popEvent(evt)) {
        handleButtonEvent(evt);
        ++processed;
    }
    return processed;
}

bool DisplayManager::setContrast(uint8_t contrast) {
    if (contrast < app_config::DISPLAY_CONTRAST_MIN) {
        contrast = app_config::DISPLAY_CONTRAST_MIN;
    } else if (contrast > app_config::DISPLAY_CONTRAST_MAX) {
        contrast = app_config::DISPLAY_CONTRAST_MAX;
    }
    contrast_ = contrast;
    forceRefresh_ = true;
    return display_.isAvailable() ? display_.setContrast(contrast_) : true;
}

void DisplayManager::setSleepTimeoutSec(uint16_t timeoutSec) {
    sleepTimeoutSec_ = timeoutSec;
    lastActivityMs_  = clock_.millis();
    if (timeoutSec == 0U && display_.isSleeping()) {
        wakeDisplay();
    }
}

void DisplayManager::wakeDisplay() {
    lastActivityMs_ = clock_.millis();
    if (display_.isSleeping()) {
        (void)display_.setSleep(false);
        forceRefresh_ = true;
    }
}

DisplayNavAction DisplayManager::handleButtonEvent(const hal::ButtonEvent& event) {
    lastActivityMs_ = clock_.millis();
    if (display_.isSleeping()) {
        // First button press wakes the display without firing a blind action
        (void)display_.setSleep(false);
        forceRefresh_ = true;
        return DisplayNavAction::NONE;
    }
    if (activeIndex_ < 0 || screens_[activeIndex_] == nullptr) {
        return DisplayNavAction::NONE;
    }
    const DisplayNavAction action = screens_[activeIndex_]->onButtonEvent(event);
    applyNavAction(action);
    return action;
}

void DisplayManager::applyNavAction(DisplayNavAction action) {
    switch (action) {
        case DisplayNavAction::NEXT_SCREEN:
            nextScreen();
            break;
        case DisplayNavAction::PREV_SCREEN:
            prevScreen();
            break;
        case DisplayNavAction::SELECT:
        case DisplayNavAction::CONFIRM:
        case DisplayNavAction::CANCEL:
            forceRefresh_ = true;
            break;
        case DisplayNavAction::NONE:
        default:
            break;
    }
}

void DisplayManager::syncRegistryStatus(bool available) {
    if (registry_ == nullptr) {
        return;
    }
    if (available) {
        registry_->setStatus(hal::CapabilityId::GRAPHICAL_LCD_ST7567,
                             hal::CapabilityStatus::AVAILABLE, hal::HalStatus::OK);
    } else {
        registry_->recordFailure(hal::CapabilityId::GRAPHICAL_LCD_ST7567,
                                 hal::HalStatus::UNAVAILABLE);
    }
}

bool DisplayManager::tick() {
    const hal::TimeMs nowMs = clock_.millis();

    if (!display_.isAvailable()) {
        // Non-blocking periodic recovery probe when display was disconnected or failed.
        if ((nowMs - lastRecoveryAttemptMs_) >= recoveryIntervalMs_) {
            lastRecoveryAttemptMs_ = nowMs;
            ++stats_.recoveryAttempts;
            if (display_.init() && display_.isAvailable()) {
                (void)display_.setContrast(contrast_);
                syncRegistryStatus(true);
                forceRefresh_ = true;
            }
        }
        return false;
    }

    if (activeIndex_ < 0 || screens_[activeIndex_] == nullptr) {
        return false;
    }

    if (display_.isSleeping()) {
        return false;
    }

    if (sleepTimeoutSec_ > 0U) {
        const hal::TimeMs timeoutMs = static_cast<hal::TimeMs>(sleepTimeoutSec_) * 1000UL;
        if ((nowMs - lastActivityMs_) >= timeoutMs) {
            (void)display_.setSleep(true);
            return false;
        }
    }

    // Enforce configured refresh interval (provisional <= 5 FPS -> 200 ms minimum spacing).
    if (hasRenderedOnce_ && (nowMs - lastRenderMs_) < refreshIntervalMs_) {
        return false;
    }

    IDisplayScreen* active = screens_[activeIndex_];
    if (!forceRefresh_ && !active->needsRedraw(nowMs)) {
        ++stats_.framesSkipped;
        lastRenderMs_ = nowMs;
        return false;
    }

    display_.clear();
    active->render(display_, nowMs);

    const bool ok = display_.update();
    lastRenderMs_    = nowMs;
    hasRenderedOnce_ = true;
    stats_.lastTransferDurationUs = display_.getLastTransferDurationUs();

    if (ok) {
        ++stats_.framesRendered;
        forceRefresh_ = false;
        return true;
    }

    ++stats_.failedUpdates;
    if (!display_.isAvailable()) {
        lastRecoveryAttemptMs_ = nowMs;
        syncRegistryStatus(false);
    }
    return false;
}

}  // namespace display
}  // namespace tankview
