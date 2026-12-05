#include "visualizers.h"
#include "led_manager.h"
#include "audio_processor.h"
#include "project_config.h"
#include <FastLED.h>

void drawWhiteWaveform() {
    // Clear the matrix
    FastLED.clear();

    float* audioBuffer = AudioProcessor::getAudioBuffer();
    float peak = AudioProcessor::getPeakAmplitude();

    // Dynamically scale based on peak amplitude (auto-gain) with a baseline offset to reduce low-volume sensitivity
    float targetScale = 6.0f / (peak + 150.0f);
    static float smoothScale = 0.02f;
    smoothScale = smoothScale * 0.9f + targetScale * 0.1f;
    if (smoothScale > 0.08f) smoothScale = 0.08f;

    // Phase offset for scrolling the waveform
    static uint16_t phase = 0;
    phase++;

    for (uint8_t col = 0; col < MATRIX_WIDTH; col++) {
        // Sample index with scrolling offset
        int sampleIdx = (col * 8 + (phase / 2)) % I2S_BUFFER_SIZE;
        float sample = audioBuffer[sampleIdx];

        // Gaussian window centering peak at column 7
        float dist = abs(col - 7.0f);
        float w = exp(-sq(dist) / 16.0f);

        // Center row is 8.0
        float float_y = 8.0f + (sample * smoothScale * w);

        // Clamp float_y to valid grid rows
        if (float_y < 0.0f) float_y = 0.0f;
        if (float_y > (float)(MATRIX_HEIGHT - 1)) float_y = (float)(MATRIX_HEIGHT - 1);

        int y1 = (int)floor(float_y);
        int y2 = y1 + 1;
        float frac = float_y - (float)y1;

        // Anti-aliased levels (white in Full Color mode, custom hue otherwise)
        uint8_t b1 = (uint8_t)((1.0f - frac) * 255.0f);
        uint8_t b2 = (uint8_t)(frac * 255.0f);
        bool fullColor = LEDManager::isActiveFullColor();
        uint8_t customHue = LEDManager::getActiveHue();

        if (y1 >= 0 && y1 < MATRIX_HEIGHT) {
            uint16_t idx = getLEDIndex(col, y1);
            leds[idx] = fullColor ? CRGB(b1, b1, b1) : CRGB(CHSV(customHue, 255, b1));
        }
        if (y2 >= 0 && y2 < MATRIX_HEIGHT && y2 != y1) {
            uint16_t idx = getLEDIndex(col, y2);
            leds[idx] = fullColor ? CRGB(b2, b2, b2) : CRGB(CHSV(customHue, 255, b2));
        }
    }
}
