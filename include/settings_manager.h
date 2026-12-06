#ifndef SETTINGS_MANAGER_H
#define SETTINGS_MANAGER_H

#include <Arduino.h>
#include "led_manager.h"

namespace SettingsManager {
    // Initialize preferences, load settings, and apply them
    void init();

    // Individual savers
    void saveBrightness(uint8_t brightness);
    void saveMode(VisualizerMode mode);
    void saveAutoCycle(bool enabled);
    void saveGain(float gain);
    void saveModeColorConfig(const bool* fullColor, const uint8_t* hue, uint8_t count);
    void saveDrawingMode(bool enabled);
    void saveAnimatedMode(bool enabled);
    void saveClock24Hour(bool enabled);
    void saveTimezone(const char* tzId, const char* tzPosix);
}

#endif // SETTINGS_MANAGER_H
