#include "settings_manager.h"
#include "audio_processor.h"
#include <Preferences.h>

namespace SettingsManager {
    static Preferences preferences;

    void init() {
        Serial.println("[Settings] Loading persisted settings from NVS...");
        preferences.begin("led-viz", false); // read/write mode

        uint8_t mode = preferences.getUChar("mode", (uint8_t)MODE_WHITE_WAVEFORM);
        uint8_t brightness = preferences.getUChar("brightness", 20);
        uint8_t source = preferences.getUChar("source", (uint8_t)SOURCE_SOUND);
        bool autoCycle = preferences.getBool("autocycle", false);
        float gain = preferences.getFloat("gain", 0.7f);

        preferences.end();

        Serial.printf("[Settings] Loaded settings: Mode=%d, Brightness=%d, Source=%d, AutoCycle=%d, Gain=%.2f\n",
                      mode, brightness, source, autoCycle, gain);

        // Apply loaded values but do NOT save them back to flash during loading
        LEDManager::setMode((VisualizerMode)mode, false);
        LEDManager::setBrightness(brightness, false);
        LEDManager::setSource((SourceMode)source, false);
        LEDManager::setAutoCycle(autoCycle, false);
        AudioProcessor::setGain(gain, false);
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

    void saveSource(SourceMode source) {
        preferences.begin("led-viz", false);
        preferences.putUChar("source", (uint8_t)source);
        preferences.end();
        Serial.printf("[Settings] Source saved: %d\n", (int)source);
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
}
