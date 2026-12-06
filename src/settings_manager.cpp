#include "settings_manager.h"
#include "audio_processor.h"
#include "drawing_manager.h"
#include <Preferences.h>

namespace SettingsManager {
    static Preferences preferences;

    void init() {
        Serial.println("[Settings] Loading persisted settings from NVS...");
        preferences.begin("led-viz", false); // read/write mode

        uint8_t mode = preferences.getUChar("mode", (uint8_t)MODE_WHITE_WAVEFORM);
        uint8_t brightness = preferences.getUChar("brightness", 51);
        bool autoCycle = preferences.getBool("autocycle", false);
        float gain = preferences.getFloat("gain", 0.7f);
        bool drawingMode = preferences.getBool("draw_mode", false);
        bool animatedMode = preferences.getBool("anim_mode", false);
        bool clock24Hour = preferences.getBool("clock_24h", false);
        String tzId = preferences.getString("tz_id", "auto");
        String tzPosix = preferences.getString("tz_posix", TIMEZONE_POSIX);

        uint8_t savedFullColor[MODE_COUNT];
        uint8_t savedHue[MODE_COUNT];
        for (int i = 0; i < MODE_COUNT; i++) {
            savedFullColor[i] = 1;
            savedHue[i] = 160;
        }
        size_t fcLen = preferences.getBytesLength("mode_fc");
        if (fcLen > 0) {
            preferences.getBytes("mode_fc", savedFullColor, min(fcLen, (size_t)MODE_COUNT));
        }
        size_t hueLen = preferences.getBytesLength("mode_hue");
        if (hueLen > 0) {
            preferences.getBytes("mode_hue", savedHue, min(hueLen, (size_t)MODE_COUNT));
        }

        preferences.end();

        Serial.printf("[Settings] Loaded settings: Mode=%d, Brightness=%d, AutoCycle=%d, Gain=%.2f, Animated=%d, Drawing=%d\n",
                      mode, brightness, autoCycle, gain, animatedMode, drawingMode);

        // Apply loaded values but do NOT save them back to flash during loading
        LEDManager::setMode((VisualizerMode)mode, false);
        LEDManager::setBrightness(brightness, false);
        LEDManager::setAutoCycle(autoCycle, false);
        LEDManager::setClock24Hour(clock24Hour, false);
        LEDManager::setTimezone(tzId.c_str(), tzPosix.c_str(), false);
        AudioProcessor::setGain(gain, false);
        for (int i = 0; i < MODE_COUNT; i++) {
            LEDManager::setModeFullColor((VisualizerMode)i, savedFullColor[i] != 0, false);
            LEDManager::setModeHue((VisualizerMode)i, savedHue[i], false);
        }

        // Load saved Lite-Brite drawings and apply animated/drawing mode if active
        DrawingManager::init();
        LEDManager::setAnimatedMode(animatedMode, false);
        LEDManager::setDrawingMode(drawingMode, false);
    }

    void saveBrightness(uint8_t brightness) {
        preferences.begin("led-viz", false);
        preferences.putUChar("brightness", brightness);
        preferences.end();
        Serial.printf("[Settings] Brightness saved: %d\n", brightness);
    }

    void saveMode(VisualizerMode mode) {
        preferences.begin("led-viz", false);
        preferences.putUChar("mode", (uint8_t)mode);
        preferences.end();
        Serial.printf("[Settings] Mode saved: %d\n", (int)mode);
    }

    void saveAutoCycle(bool enabled) {
        preferences.begin("led-viz", false);
        preferences.putBool("autocycle", enabled);
        preferences.end();
        Serial.printf("[Settings] AutoCycle saved: %s\n", enabled ? "ON" : "OFF");
    }

    void saveGain(float gain) {
        preferences.begin("led-viz", false);
        preferences.putFloat("gain", gain);
        preferences.end();
        Serial.printf("[Settings] Gain saved: %.2f\n", gain);
    }

    void saveModeColorConfig(const bool* fullColor, const uint8_t* hue, uint8_t count) {
        if (count == 0 || count > MODE_COUNT) return;
        uint8_t fcBytes[MODE_COUNT];
        for (uint8_t i = 0; i < count; i++) {
            fcBytes[i] = fullColor[i] ? 1 : 0;
        }
        preferences.begin("led-viz", false);
        preferences.putBytes("mode_fc", fcBytes, count);
        preferences.putBytes("mode_hue", hue, count);
        preferences.end();
        Serial.println("[Settings] Per-mode color config saved.");
    }

    void saveDrawingMode(bool enabled) {
        preferences.begin("led-viz", false);
        preferences.putBool("draw_mode", enabled);
        preferences.end();
        Serial.printf("[Settings] Drawing mode saved: %s\n", enabled ? "ON" : "OFF");
    }

    void saveAnimatedMode(bool enabled) {
        preferences.begin("led-viz", false);
        preferences.putBool("anim_mode", enabled);
        preferences.end();
        Serial.printf("[Settings] Animated mode saved: %s\n", enabled ? "ON" : "OFF");
    }

    void saveClock24Hour(bool enabled) {
        preferences.begin("led-viz", false);
        preferences.putBool("clock_24h", enabled);
        preferences.end();
        Serial.printf("[Settings] Clock format saved: %s\n", enabled ? "24H" : "12H");
    }

    void saveTimezone(const char* tzId, const char* tzPosix) {
        preferences.begin("led-viz", false);
        preferences.putString("tz_id", tzId);
        preferences.putString("tz_posix", tzPosix);
        preferences.end();
        Serial.printf("[Settings] Timezone saved: %s (%s)\n", tzId, tzPosix);
    }
}
