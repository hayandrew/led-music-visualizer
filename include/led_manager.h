#ifndef LED_MANAGER_H
#define LED_MANAGER_H

#include <Arduino.h>

enum VisualizerMode {
    MODE_WHITE_WAVEFORM = 0,
    MODE_AUDIO_PARTICLES,
    MODE_RAINBOW_WAVE,
    MODE_SOUND_RIPPLES,
    MODE_LAVA_LAMP,
    MODE_DIGITAL_RAIN,
    MODE_SPECTRUM_LINEAR,
    MODE_PULSING_TUNNEL,
    MODE_MARIO_RUN,
    MODE_CLOCK,
    MODE_FIREPLACE,
    MODE_EYES,
    MODE_STARFIELD,
    MODE_ANALOG_CLOCK,
    // MODE_DIAGNOSTIC_HEART,
    // MODE_NOISE,
    // MODE_FIRE_PORTAL,
    // MODE_SUBSCRIBE,
    MODE_COUNT // Keeps track of total modes
};

namespace LEDManager {
    // Initialize the FastLED setup, grid dimensions, and safe brightness level
    void init();

    // Calculate and draw the active animation frame on the LED matrix
    void update();

    // Set a specific animation mode
    void setMode(VisualizerMode mode, bool saveToPrefs = true);

    // Switch to the next available animation mode
    void nextMode(bool saveToPrefs = true);

    // Get the name of the active mode for debug logging and OLED display
    const char* getModeName(VisualizerMode mode);

    // Get the currently active mode
    VisualizerMode getActiveMode();

    // Set global brightness (0-255)
    void setBrightness(uint8_t brightness, bool saveToPrefs = true);

    // Get current global brightness
    uint8_t getBrightness();

    // Set auto-cycle enabled/disabled
    void setAutoCycle(bool enabled, bool saveToPrefs = true);

    // Get auto-cycle status
    bool getAutoCycle();

    // Per-visualizer color mode (full color vs custom hue 0-255)
    bool isModeFullColor(VisualizerMode mode);
    void setModeFullColor(VisualizerMode mode, bool fullColor, bool saveToPrefs = true);
    uint8_t getModeHue(VisualizerMode mode);
    void setModeHue(VisualizerMode mode, uint8_t hue, bool saveToPrefs = true);

    // Convenience helpers for the currently active visualizer
    bool isActiveFullColor();
    uint8_t getActiveHue();

    // Drawing mode toggle
    bool isDrawingMode();
    void setDrawingMode(bool enabled, bool saveToPrefs = true);

    // Animated (sound-ignoring) mode toggle
    bool isAnimatedMode();
    void setAnimatedMode(bool enabled, bool saveToPrefs = true);

    // Clock time format (false = 12H, true = 24H)
    bool isClockMode(VisualizerMode mode);
    bool isClock24Hour();
    void setClock24Hour(bool enabled, bool saveToPrefs = true);

    // Timezone configuration (tzId = "auto" or IANA zone ID, tzPosix = POSIX TZ string)
    const char* getTimezoneId();
    const char* getTimezonePosix();
    void setTimezone(const char* tzId, const char* tzPosix, bool saveToPrefs = true);
}

#endif // LED_MANAGER_H
