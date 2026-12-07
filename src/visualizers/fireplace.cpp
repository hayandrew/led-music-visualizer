#include "visualizers.h"
#include "led_manager.h"
#include "audio_processor.h"
#include "project_config.h"
#include <FastLED.h>
#include <math.h>

// Fireplace: Cozy hearth with glowing ember bed, sculpted rising flames, and drifting sparks
namespace {

struct EmberSpark {
    float x;
    float y;
    float vy;
    float phase;
    float life; // 1.0 down to 0.0
    bool active;
};

static uint8_t heat[MATRIX_WIDTH][MATRIX_HEIGHT] = {{0}};
static EmberSpark sparks[8] = {};

static CRGB fireplaceColorFromHeat(uint8_t temp, bool fullColor, uint8_t customHue) {
    if (temp == 0) return CRGB::Black;

    if (!fullColor) {
        // Custom single-hue magical flame: deep saturated tips -> vivid mid -> white-hot core
        uint8_t val = qadd8(scale8(temp, 235), temp > 12 ? 20 : 0);
        uint8_t sat = (temp > 195) ? (uint8_t)(255 - ((temp - 195) * 3)) : 255;
        return CHSV(customHue, sat, val);
    }

    // Warm wood-fire palette tuned for WS2812B LEDs:
    //   0..75:   black -> deep ember crimson
    //  76..165:  crimson -> rich fireplace orange
    // 166..225:  orange -> warm golden yellow
    // 226..255:  golden yellow -> soft incandescent white-yellow core
    if (temp < 76) {
        uint8_t r = (uint8_t)((uint16_t)temp * 190 / 75);
        uint8_t g = (uint8_t)((uint16_t)temp * 14 / 75);
        return CRGB(r, g, 0);
    } else if (temp < 166) {
        uint8_t t = temp - 76; // 0..89
        uint8_t r = (uint8_t)(190 + (uint16_t)t * 65 / 89);
        uint8_t g = (uint8_t)(14 + (uint16_t)t * 96 / 89);
        return CRGB(r, g, 0);
    } else if (temp < 226) {
        uint8_t t = temp - 166; // 0..59
        uint8_t g = (uint8_t)(110 + (uint16_t)t * 115 / 59);
        uint8_t b = (uint8_t)((uint16_t)t * 28 / 59);
        return CRGB(255, g, b);
    } else {
        uint8_t t = temp - 226; // 0..29
        uint8_t g = (uint8_t)(225 + (uint16_t)t * 30 / 29);
        uint8_t b = (uint8_t)(28 + (uint16_t)t * 130 / 29);
        return CRGB(255, g, b);
    }
}

} // namespace

void drawFireplace() {
    unsigned long nowMs = millis();
    static unsigned long lastStepMs = 0;

    // Smooth audio energy (works in both Sound Reactive and Animated modes)
    float* bands = AudioProcessor::getFrequencyBands();
    float bass = max(bands[0], bands[1]);
    float envNorm = constrain(AudioProcessor::getVolumeEnvelope() / 3500.0f, 0.0f, 1.0f);
    float rawIntensity = constrain(bass * 0.65f + envNorm * 0.35f, 0.0f, 1.0f);

    static float smoothIntensity = 0.25f;
    if (rawIntensity > smoothIntensity) {
        smoothIntensity = smoothIntensity * 0.72f + rawIntensity * 0.28f;
    } else {
        smoothIntensity = smoothIntensity * 0.92f + rawIntensity * 0.08f;
    }

    // Pace the cellular flame simulation to ~32 FPS for natural organic licking motion
    bool stepSim = (nowMs - lastStepMs >= 30);
    if (stepSim) {
        lastStepMs = nowMs;

        static uint16_t noiseZ = 0;
        noiseZ += 18 + (uint16_t)(smoothIntensity * 14.0f);

        const float centerX = (MATRIX_WIDTH - 1) * 0.5f; // 7.0

        // 1. Cool down every cell (stronger cooling near left/right hearth walls for arched flame shape)
        uint8_t baseCool = (uint8_t)(14 - smoothIntensity * 6.0f); // 8..14
        for (int x = 0; x < MATRIX_WIDTH; x++) {
            float edgeDist = fabsf((float)x - centerX) / centerX; // 0.0 at center, 1.0 at edges
            uint8_t edgeExtraCool = (uint8_t)(edgeDist * edgeDist * 18.0f);

            for (int y = 0; y < MATRIX_HEIGHT; y++) {
                // Slightly gentler cooling near the hot hearth bed, stronger near chimney top
                uint8_t heightCool = (uint8_t)(y * 0.9f);
                uint8_t maxCool = baseCool + edgeExtraCool + heightCool;
                uint8_t cooldown = random8(maxCool / 2, maxCool + 4);
                heat[x][y] = qsub8(heat[x][y], cooldown);
            }
        }

        // 2. Convect heat upward with gentle horizontal diffusion & Simplex noise sway
        for (int y = MATRIX_HEIGHT - 1; y >= 2; y--) {
            for (int x = 0; x < MATRIX_WIDTH; x++) {
                // Noise-driven lateral flame sway (-1, 0, or +1 bias)
                uint8_t swayNoise = inoise8(x * 42, y * 36 - noiseZ);
                int xl = (x > 0) ? (x - 1) : x;
                int xr = (x < MATRIX_WIDTH - 1) ? (x + 1) : x;

                uint16_t sum;
                if (swayNoise < 95) {
                    // Slight lean right (pull more from left below)
                    sum = (uint16_t)heat[x][y - 1] * 3 + heat[xl][y - 1] * 2 + heat[x][y - 2] * 2 + heat[xr][y - 1];
                } else if (swayNoise > 160) {
                    // Slight lean left (pull more from right below)
                    sum = (uint16_t)heat[x][y - 1] * 3 + heat[xr][y - 1] * 2 + heat[x][y - 2] * 2 + heat[xl][y - 1];
                } else {
                    // Straight upward rise
                    sum = (uint16_t)heat[x][y - 1] * 4 + heat[x][y - 2] * 2 + heat[xl][y - 1] + heat[xr][y - 1];
                }
                heat[x][y] = (uint8_t)(sum / 8);
            }
        }
        // Row 1 blends directly from ember bed (row 0)
        for (int x = 0; x < MATRIX_WIDTH; x++) {
            int xl = (x > 0) ? (x - 1) : x;
            int xr = (x < MATRIX_WIDTH - 1) ? (x + 1) : x;
            heat[x][1] = (uint8_t)(((uint16_t)heat[x][0] * 4 + heat[xl][0] + heat[xr][0] + heat[x][1] * 2) / 8);
        }

        // 3. Feed the hearth bed (rows 0..1) — always warm and cozy, flares hotter on beats
        for (int x = 1; x < MATRIX_WIDTH - 1; x++) {
            float edgeDist = fabsf((float)x - centerX) / centerX;
            float arch = 1.0f - edgeDist * edgeDist * 0.58f; // hottest in the middle of the logs

            uint8_t flicker = inoise8(x * 55, noiseZ * 2);
            float baseTemp = (150.0f + smoothIntensity * 65.0f) * arch;
            int targetHeat = (int)(baseTemp + ((int)flicker - 128) * 0.45f);
            targetHeat = constrain(targetHeat, 55, 255);

            // Smoothly blend bottom row toward target hearth heat
            heat[x][0] = (uint8_t)(((uint16_t)heat[x][0] * 2 + (uint16_t)targetHeat * 3) / 5);

            // Occasional hot flame tongue bursts rising from the logs
            if (edgeDist < 0.72f && random8() < (uint8_t)(38 + smoothIntensity * 55.0f)) {
                uint8_t burst = random8(180, 255);
                heat[x][1] = qadd8(scale8(heat[x][1], 140), scale8(burst, 155));
            }
        }
        // Dim warm coal glow on extreme outer bricks (x = 0, x = 14)
        heat[0][0] = qadd8(scale8(heat[0][0], 180), random8(12, 32));
        heat[MATRIX_WIDTH - 1][0] = qadd8(scale8(heat[MATRIX_WIDTH - 1][0], 180), random8(12, 32));

        // 4. Spawn drifting embers/sparks from the hot core
        uint8_t sparkChance = (uint8_t)(12 + smoothIntensity * 34.0f);
        if (random8() < sparkChance) {
            for (int i = 0; i < 8; i++) {
                if (!sparks[i].active) {
                    sparks[i].active = true;
                    sparks[i].x = centerX + ((float)random(-40, 41) / 10.0f);
                    sparks[i].y = (float)random(2, 6);
                    sparks[i].vy = 0.22f + (float)random(0, 22) / 100.0f + smoothIntensity * 0.14f;
                    sparks[i].phase = (float)random(0, 628) / 100.0f;
                    sparks[i].life = 1.0f;
                    break;
                }
            }
        }

        // Update active sparks
        for (int i = 0; i < 8; i++) {
            if (!sparks[i].active) continue;
            sparks[i].y += sparks[i].vy;
            sparks[i].phase += 0.35f;
            sparks[i].x += sinf(sparks[i].phase) * 0.18f;
            sparks[i].life -= 0.045f;

            if (sparks[i].life <= 0.0f || sparks[i].y >= MATRIX_HEIGHT ||
                sparks[i].x < 0.0f || sparks[i].x >= MATRIX_WIDTH) {
                sparks[i].active = false;
            }
        }
    }

    // 5. Render flame field + glowing hearth embers + floating sparks
    bool fullColor = LEDManager::isActiveFullColor();
    uint8_t customHue = LEDManager::getActiveHue();

    for (uint8_t x = 0; x < MATRIX_WIDTH; x++) {
        for (uint8_t y = 0; y < MATRIX_HEIGHT; y++) {
            CRGB color = fireplaceColorFromHeat(heat[x][y], fullColor, customHue);

            // Subtle dark charred log silhouette at bottom corners (y = 0, x = 2..4 & 10..12)
            // with glowing coals peeking through the center (x = 5..9)
            if (y == 0 && ((x >= 2 && x <= 4) || (x >= 10 && x <= 12))) {
                color.nscale8(120);
            }

            leds[getLEDIndex(x, y)] = color;
        }
    }

    // Overlay floating incandescent sparks
    for (int i = 0; i < 8; i++) {
        if (!sparks[i].active) continue;
        int sx = (int)roundf(sparks[i].x);
        int sy = (int)roundf(sparks[i].y);
        if (sx >= 0 && sx < MATRIX_WIDTH && sy >= 0 && sy < MATRIX_HEIGHT) {
            uint8_t bri = (uint8_t)(sparks[i].life * 255.0f);
            CRGB sparkColor = fullColor
                                  ? CRGB(bri, scale8(bri, 165), scale8(bri, 45))
                                  : CRGB(CHSV(customHue, 110, bri));
            leds[getLEDIndex((uint8_t)sx, (uint8_t)sy)] += sparkColor;
        }
    }
}
