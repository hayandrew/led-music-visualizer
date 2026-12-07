#include "led_manager.h"
#include "project_config.h"
#include "visualizers.h"
#include "settings_manager.h"
#include "drawing_manager.h"
#include "audio_processor.h"
#include <FastLED.h>
#include <WiFi.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

CRGB leds[NUM_LEDS];
static VisualizerMode currentMode = MODE_STARFIELD;
static bool autoCycleEnabled = false;
static bool drawingModeEnabled = false;
static bool animatedModeEnabled = false;
static bool clock24HourEnabled = false;
static char timezoneId[48] = "auto";
static char timezonePosix[64] = TIMEZONE_POSIX;
static bool modeFullColor[MODE_COUNT];
static uint8_t modeHue[MODE_COUNT];
static bool colorConfigInitialized = false;
static uint8_t logicalBrightness = 51; // 20% on UI slider -> 20/255 hardware brightness

static uint8_t scaleToHardwareBrightness(uint8_t logical) {
    return (uint8_t)(((uint16_t)logical * MAX_HARDWARE_BRIGHTNESS + 127) / 255);
}

static void ensureColorConfigInit() {
    if (!colorConfigInitialized) {
        for (int i = 0; i < MODE_COUNT; i++) {
            modeFullColor[i] = true;
            modeHue[i] = 160; // Default cool blue/cyan hue when single-hue mode is enabled
        }
        colorConfigInitialized = true;
    }
}

// Serpentine Index Mapping
uint16_t getLEDIndex(uint8_t x, uint8_t y) {
    if (x >= MATRIX_WIDTH || y >= MATRIX_HEIGHT) return 0;
    if (x % 2 == 0) {
        // Even columns (0, 2, 4...) run bottom-to-top
        return x * MATRIX_HEIGHT + y;
    } else {
        // Odd columns (1, 3, 5...) run top-to-bottom
        return x * MATRIX_HEIGHT + (MATRIX_HEIGHT - 1 - y);
    }
}

namespace LEDManager {

void init() {
    ensureColorConfigInit();
    // Initialize FastLED with GRB color order on LED_PIN
    FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
    
    // Set a safe startup brightness (logical 51/255 -> 20/255 hardware, capped at 40% max)
    FastLED.setBrightness(scaleToHardwareBrightness(logicalBrightness));
    FastLED.clear();
    FastLED.show();
    
    Serial.println("[LED] LED Manager Initialized. FastLED Ready.");
}

void update() {
    if (drawingModeEnabled) {
        DrawingManager::draw();
    } else {
        if (animatedModeEnabled) {
            AudioProcessor::updateAnimated();
        }
        // Choose rendering function based on active mode
        switch (currentMode) {
            case MODE_WHITE_WAVEFORM:
                drawWhiteWaveform();
                break;
            case MODE_AUDIO_PARTICLES:
                drawAudioParticles();
                break;
            case MODE_RAINBOW_WAVE:
                drawRainbowWave();
                break;
            case MODE_SOUND_RIPPLES:
                drawSoundRipples();
                break;
            case MODE_LAVA_LAMP:
                drawLavaLamp();
                break;
            case MODE_DIGITAL_RAIN:
                drawDigitalRain();
                break;
            case MODE_SPECTRUM_LINEAR:
                drawSpectrumLinear();
                break;
            case MODE_PULSING_TUNNEL:
                drawPulsingTunnel();
                break;
            case MODE_MARIO_RUN:
                drawMarioRun();
                break;
            case MODE_CLOCK:
                drawClock();
                break;
            case MODE_FIREPLACE:
                drawFireplace();
                break;
            case MODE_EYES:
                drawEyes();
                break;
            case MODE_STARFIELD:
                drawStarfield();
                break;
            case MODE_ANALOG_CLOCK:
                drawAnalogClock();
                break;
            default:
                FastLED.clear();
                break;
        }
    }
    
    // Add a dim red status indicator dot in the bottom-right corner when disconnected from Wi-Fi
    if (WiFi.status() != WL_CONNECTED) {
        uint16_t dotIdx = getLEDIndex(MATRIX_WIDTH - 1, 0);
        leds[dotIdx] = CRGB(32, 0, 0);
    }
    
    FastLED.show();
}

void setMode(VisualizerMode mode, bool saveToPrefs) {
    if (mode < MODE_COUNT) {
        bool wasDrawing = drawingModeEnabled;
        drawingModeEnabled = false;
        currentMode = mode;
        FastLED.clear();
        Serial.printf("[LED] Mode changed to: %s\n", getModeName(currentMode));
        if (saveToPrefs) {
            SettingsManager::saveMode(currentMode);
            if (wasDrawing) {
                SettingsManager::saveDrawingMode(false);
            }
        }
    }
}

void nextMode(bool saveToPrefs) {
    uint8_t next = (uint8_t)currentMode;
    for (uint8_t tries = 0; tries < MODE_COUNT; tries++) {
        next = (next + 1) % MODE_COUNT;
        if (!isClockMode((VisualizerMode)next)) {
            break;
        }
    }
    setMode((VisualizerMode)next, saveToPrefs);
}

const char* getModeName(VisualizerMode mode) {
    switch (mode) {
        case MODE_WHITE_WAVEFORM:     return "White Waveform";
        case MODE_AUDIO_PARTICLES:    return "Particle";
        case MODE_RAINBOW_WAVE:       return "Rainbow Wave";
        case MODE_SOUND_RIPPLES:      return "Sound Ripples";
        case MODE_LAVA_LAMP:          return "Lava Lamp";
        case MODE_DIGITAL_RAIN:       return "Digital Rain";
        case MODE_SPECTRUM_LINEAR:    return "Linear Spectrum";
        case MODE_PULSING_TUNNEL:     return "Pulsing Tunnel";
        case MODE_MARIO_RUN:          return "Plumber";
        case MODE_CLOCK:              return "Digital Clock";
        case MODE_FIREPLACE:          return "Fireplace";
        case MODE_EYES:               return "Eyes";
        case MODE_STARFIELD:          return "Starfield";
        case MODE_ANALOG_CLOCK:       return "Analog Clock";
        // case MODE_DIAGNOSTIC_HEART:   return "Diagnostic Heart";
        // case MODE_NOISE:              return "Ambient Noise";
        // case MODE_FIRE_PORTAL:        return "Fire Portal";
        // case MODE_SUBSCRIBE:          return "Subscribe";
        default:                      return "Unknown";
    }
}

VisualizerMode getActiveMode() {
    return currentMode;
}

void setBrightness(uint8_t brightness, bool saveToPrefs) {
    logicalBrightness = brightness;
    FastLED.setBrightness(scaleToHardwareBrightness(logicalBrightness));
    if (saveToPrefs) {
        SettingsManager::saveBrightness(logicalBrightness);
    }
}

uint8_t getBrightness() {
    return logicalBrightness;
}

void setAutoCycle(bool enabled, bool saveToPrefs) {
    autoCycleEnabled = enabled;
    if (saveToPrefs) {
        SettingsManager::saveAutoCycle(autoCycleEnabled);
    }
}

bool getAutoCycle() {
    return autoCycleEnabled;
}

bool isModeFullColor(VisualizerMode mode) {
    ensureColorConfigInit();
    if (mode < MODE_COUNT) {
        return modeFullColor[mode];
    }
    return true;
}

void setModeFullColor(VisualizerMode mode, bool fullColor, bool saveToPrefs) {
    ensureColorConfigInit();
    if (mode < MODE_COUNT) {
        modeFullColor[mode] = fullColor;
        Serial.printf("[LED] Mode %s FullColor=%s\n", getModeName(mode), fullColor ? "ON" : "OFF");
        if (saveToPrefs) {
            SettingsManager::saveModeColorConfig(modeFullColor, modeHue, MODE_COUNT);
        }
    }
}

uint8_t getModeHue(VisualizerMode mode) {
    ensureColorConfigInit();
    if (mode < MODE_COUNT) {
        return modeHue[mode];
    }
    return 160;
}

void setModeHue(VisualizerMode mode, uint8_t hue, bool saveToPrefs) {
    ensureColorConfigInit();
    if (mode < MODE_COUNT) {
        modeHue[mode] = hue;
        Serial.printf("[LED] Mode %s Hue=%u\n", getModeName(mode), hue);
        if (saveToPrefs) {
            SettingsManager::saveModeColorConfig(modeFullColor, modeHue, MODE_COUNT);
        }
    }
}

bool isActiveFullColor() {
    return isModeFullColor(currentMode);
}

uint8_t getActiveHue() {
    return getModeHue(currentMode);
}

bool isDrawingMode() {
    return drawingModeEnabled;
}

void setDrawingMode(bool enabled, bool saveToPrefs) {
    if (enabled && animatedModeEnabled) {
        animatedModeEnabled = false;
        AudioProcessor::setAnimatedMode(false);
        if (saveToPrefs) {
            SettingsManager::saveAnimatedMode(false);
        }
    }
    if (drawingModeEnabled != enabled) {
        drawingModeEnabled = enabled;
        FastLED.clear();
        Serial.printf("[LED] Drawing mode: %s\n", enabled ? "ON" : "OFF");
        if (saveToPrefs) {
            SettingsManager::saveDrawingMode(enabled);
        }
    }
}

bool isAnimatedMode() {
    return animatedModeEnabled;
}

void setAnimatedMode(bool enabled, bool saveToPrefs) {
    if (enabled && drawingModeEnabled) {
        drawingModeEnabled = false;
        FastLED.clear();
        Serial.println("[LED] Drawing mode: OFF");
        if (saveToPrefs) {
            SettingsManager::saveDrawingMode(false);
        }
    }
    if (animatedModeEnabled != enabled) {
        animatedModeEnabled = enabled;
        AudioProcessor::setAnimatedMode(enabled);
        Serial.printf("[LED] Animated mode: %s\n", enabled ? "ON" : "OFF");
        if (saveToPrefs) {
            SettingsManager::saveAnimatedMode(enabled);
        }
    }
}

bool isClockMode(VisualizerMode mode) {
    return mode == MODE_CLOCK || mode == MODE_ANALOG_CLOCK;
}

bool isClock24Hour() {
    return clock24HourEnabled;
}

void setClock24Hour(bool enabled, bool saveToPrefs) {
    if (clock24HourEnabled != enabled) {
        clock24HourEnabled = enabled;
        Serial.printf("[LED] Clock format: %s\n", enabled ? "24H" : "12H");
        if (saveToPrefs) {
            SettingsManager::saveClock24Hour(enabled);
        }
    }
}

const char* getTimezoneId() {
    return timezoneId;
}

const char* getTimezonePosix() {
    return timezonePosix;
}

void setTimezone(const char* tzId, const char* tzPosix, bool saveToPrefs) {
    if (tzId == nullptr || tzId[0] == '\0' || tzPosix == nullptr || tzPosix[0] == '\0') {
        return;
    }

    bool changed = (strncmp(timezoneId, tzId, sizeof(timezoneId)) != 0) ||
                   (strncmp(timezonePosix, tzPosix, sizeof(timezonePosix)) != 0);

    strlcpy(timezoneId, tzId, sizeof(timezoneId));
    strlcpy(timezonePosix, tzPosix, sizeof(timezonePosix));

    setenv("TZ", timezonePosix, 1);
    tzset();

    Serial.printf("[Time] Timezone applied: %s (%s)\n", timezoneId, timezonePosix);
    if (saveToPrefs && changed) {
        SettingsManager::saveTimezone(timezoneId, timezonePosix);
    }
}

} // namespace LEDManager
