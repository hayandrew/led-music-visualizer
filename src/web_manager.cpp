#include "web_manager.h"
#include "project_config.h"
#include "led_manager.h"
#include "audio_processor.h"
#include "drawing_manager.h"
#include "web_ui_gz.h"
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <lwip/sockets.h>
#include <errno.h>

namespace WebManager {

static bool systemOn = true;
static WebServer server(80);
static QueueHandle_t statusQueue = NULL;
static const char UI_ETAG[] = "\"" __DATE__ " " __TIME__ "\"";

static void sendChunkedBytes(int code, const char* contentType, const uint8_t* data, size_t totalLen, bool gzipped = false) {
    WiFiClient client = server.client();
    client.setNoDelay(true);

    if (gzipped) {
        server.sendHeader("Content-Encoding", "gzip");
        server.sendHeader("Cache-Control", "no-cache");
        server.sendHeader("ETag", UI_ETAG);
    }
    server.setContentLength(totalLen);
    server.send(code, contentType, "");

    int fd = client.fd();
    if (fd < 0) return;

    const size_t CHUNK_SIZE = 512;
    size_t offset = 0;
    unsigned long lastProgressMs = millis();
    unsigned long lastLedMs = millis();

    while (offset < totalLen && client.connected()) {
        size_t chunk = min(CHUNK_SIZE, totalLen - offset);
        int sent = lwip_send(fd, data + offset, chunk, MSG_DONTWAIT);
        if (sent > 0) {
            offset += (size_t)sent;
            lastProgressMs = millis();
        } else if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOMEM)) {
            if (millis() - lastProgressMs > 8000) {
                Serial.printf("[WebManager] Non-blocking send timed out at %u/%u bytes\n",
                              (unsigned)offset, (unsigned)totalLen);
                break;
            }
            // Keep LED animations alive while waiting for Wi-Fi TCP ACKs
            if (systemOn && (millis() - lastLedMs >= 25)) {
                lastLedMs = millis();
                LEDManager::update();
            }
            delay(5);
        } else {
            Serial.printf("[WebManager] Send aborted at %u/%u bytes (errno=%d)\n",
                          (unsigned)offset, (unsigned)totalLen, errno);
            break;
        }
    }
}

// Sparse hex encoder: only non-black pixels as 8 hex chars each (idx + RRGGBB)
static void appendSparseHex(String& out, const uint8_t* buf) {
    static const char HEX_DIGITS[] = "0123456789abcdef";
    for (uint16_t p = 0; p < NUM_LEDS; p++) {
        size_t base = (size_t)p * 3;
        uint8_t r = buf[base];
        uint8_t g = buf[base + 1];
        uint8_t b = buf[base + 2];
        if (r == 0 && g == 0 && b == 0) continue;

        uint8_t quad[4] = { (uint8_t)p, r, g, b };
        for (int k = 0; k < 4; k++) {
            out += HEX_DIGITS[(quad[k] >> 4) & 0x0F];
            out += HEX_DIGITS[quad[k] & 0x0F];
        }
    }
}

static void pushStatusTask(void* parameter) {
    while (true) {
        char* payload = NULL;
        if (statusQueue != NULL && xQueueReceive(statusQueue, &payload, portMAX_DELAY) == pdPASS) {
            if (payload != NULL) {
                if (WiFi.status() == WL_CONNECTED) {
                    HTTPClient http;
                    http.begin("http://192.168.68.50/api/notification");
                    http.addHeader("Content-Type", "application/json");
                    http.setTimeout(1000);

                    int httpCode = http.POST(payload);
                    if (httpCode > 0) {
                        Serial.printf("[WebManager] Async status pushed to remote, HTTP code: %d\n", httpCode);
                    } else {
                        Serial.printf("[WebManager] Async push failed, error: %s\n", http.errorToString(httpCode).c_str());
                    }
                    http.end();
                }
                free(payload);
            }
        }
    }
}

void init() {
    Serial.println("[WebManager] Initializing WebServer on port 80...");

    // Create the background task and queue for push notifications
    statusQueue = xQueueCreate(5, sizeof(char*));
    if (statusQueue != NULL) {
        xTaskCreate(
            pushStatusTask,
            "pushStatusTask",
            4096,
            NULL,
            1,
            NULL
        );
    } else {
        Serial.println("[WebManager] Failed to create status queue!");
    }

    // Collect If-None-Match header for ETag caching of the gzipped Web UI
    const char* headerKeys[] = { "If-None-Match" };
    server.collectHeaders(headerKeys, 1);

    // 1. Serve gzipped Web UI in non-blocking chunks with ETag support
    server.on("/", HTTP_GET, []() {
        if (server.hasHeader("If-None-Match") && server.header("If-None-Match") == UI_ETAG) {
            server.sendHeader("ETag", UI_ETAG);
            server.sendHeader("Cache-Control", "no-cache");
            server.send(304, "text/html", "");
            return;
        }
        sendChunkedBytes(200, "text/html", INDEX_HTML_GZ, INDEX_HTML_GZ_LEN, true);
    });

    // 2. Serve status JSON API (zero-heap stack serialization to prevent fragmentation)
    server.on("/api/status", HTTP_GET, []() {
        WiFiClient client = server.client();
        client.setNoDelay(true);
        client.setTimeout(1);

        StaticJsonDocument<1536> doc;
        bool isDrawing = LEDManager::isDrawingMode();
        char drawName[16];
        if (isDrawing) {
            snprintf(drawName, sizeof(drawName), "Drawing %u", (unsigned)(DrawingManager::getActiveSlot() + 1));
        }

        doc["drawingMode"] = isDrawing;
        doc["animatedMode"] = LEDManager::isAnimatedMode();
        doc["activeSlot"] = DrawingManager::getActiveSlot();
        doc["mode"] = (int)LEDManager::getActiveMode();
        doc["modeName"] = isDrawing ? drawName : LEDManager::getModeName(LEDManager::getActiveMode());
        doc["brightness"] = LEDManager::getBrightness();
        doc["gain"] = AudioProcessor::getGain();
        doc["autoCycle"] = LEDManager::getAutoCycle();
        doc["clock24Hour"] = LEDManager::isClock24Hour();
        doc["tzId"] = LEDManager::getTimezoneId();
        doc["tzPosix"] = LEDManager::getTimezonePosix();
        doc["on"] = systemOn;
        doc["volume"] = AudioProcessor::getLiveVolumeEnvelope();

        JsonArray modes = doc.createNestedArray("modes");
        JsonArray modeFullColors = doc.createNestedArray("modeFullColors");
        JsonArray modeHues = doc.createNestedArray("modeHues");
        for (int i = 0; i < MODE_COUNT; i++) {
            VisualizerMode m = (VisualizerMode)i;
            modes.add(LEDManager::getModeName(m));
            modeFullColors.add(LEDManager::isModeFullColor(m));
            modeHues.add(LEDManager::getModeHue(m));
        }

        JsonArray drawingSlots = doc.createNestedArray("drawingSlots");
        for (uint8_t s = 0; s < NUM_DRAWING_SLOTS; s++) {
            if (DrawingManager::isSlotNonEmpty(s)) {
                drawingSlots.add(s);
            }
        }

        static char outBuf[1280];
        size_t len = serializeJson(doc, outBuf, sizeof(outBuf));
        server.send_P(200, "application/json", outBuf, len);
    });

    // 3. Handle settings updates API
    server.on("/api/settings", HTTP_POST, []() {
        WiFiClient client = server.client();
        client.setNoDelay(true);
        client.setTimeout(1);

        String body = server.arg("plain");
        DynamicJsonDocument doc(512);
        DeserializationError error = deserializeJson(doc, body);

        if (error) {
            server.send(400, "text/plain", "Invalid JSON");
            return;
        }

        if (doc.containsKey("on")) {
            bool onVal = doc["on"];
            setOn(onVal);
        }
        if (doc.containsKey("drawingMode")) {
            LEDManager::setDrawingMode((bool)doc["drawingMode"]);
        }
        if (doc.containsKey("animatedMode")) {
            LEDManager::setAnimatedMode((bool)doc["animatedMode"]);
        }
        if (doc.containsKey("mode")) {
            int m = doc["mode"];
            if (m >= 0 && m < MODE_COUNT) {
                LEDManager::setMode((VisualizerMode)m);
            }
        }
        if (doc.containsKey("brightness")) {
            int b = doc["brightness"];
            if (b >= 0 && b <= 255) {
                LEDManager::setBrightness(b);
            }
        }
        if (doc.containsKey("gain")) {
            float g = doc["gain"];
            if (g >= 0.2f && g <= 5.0f) {
                AudioProcessor::setGain(g);
            }
        }
        if (doc.containsKey("autoCycle")) {
            bool ac = doc["autoCycle"];
            LEDManager::setAutoCycle(ac);
        }
        if (doc.containsKey("clock24Hour")) {
            LEDManager::setClock24Hour((bool)doc["clock24Hour"]);
        }
        if (doc.containsKey("tzId") && doc.containsKey("tzPosix")) {
            const char* tzId = doc["tzId"] | "";
            const char* tzPosix = doc["tzPosix"] | "";
            if (tzId[0] != '\0' && tzPosix[0] != '\0') {
                LEDManager::setTimezone(tzId, tzPosix);
            }
        }
        if (doc.containsKey("fullColor") || doc.containsKey("hue")) {
            int targetMode = doc.containsKey("colorMode")
                                 ? (int)doc["colorMode"]
                                 : (int)LEDManager::getActiveMode();
            if (targetMode >= 0 && targetMode < MODE_COUNT) {
                VisualizerMode vm = (VisualizerMode)targetMode;
                if (doc.containsKey("fullColor")) {
                    LEDManager::setModeFullColor(vm, (bool)doc["fullColor"]);
                }
                if (doc.containsKey("hue")) {
                    int h = doc["hue"];
                    if (h >= 0 && h <= 255) {
                        LEDManager::setModeHue(vm, (uint8_t)h);
                    }
                }
            }
        }

        server.send(200, "application/json", "{\"status\":\"success\"}");
        pushStatusToRemote();
    });

    // 4. Drawing API Endpoints (compact sparse hex)
    server.on("/api/drawing", HTTP_GET, []() {
        String response;
        response.reserve(2048);
        response += "{\"activeSlot\":";
        response += String(DrawingManager::getActiveSlot());
        response += ",\"canvas\":\"";
        appendSparseHex(response, DrawingManager::getLiveCanvas());
        response += "\",\"slots\":[";
        for (uint8_t s = 0; s < NUM_DRAWING_SLOTS; s++) {
            if (s > 0) response += ',';
            response += '"';
            appendSparseHex(response, DrawingManager::getSlotData(s));
            response += '"';
        }
        response += "]}";
        sendChunkedBytes(200, "application/json", (const uint8_t*)response.c_str(), response.length(), false);
    });

    server.on("/api/drawing/pixels", HTTP_POST, []() {
        String body = server.arg("plain");
        DynamicJsonDocument doc(4096);
        DeserializationError error = deserializeJson(doc, body);
        if (error) {
            server.send(400, "text/plain", "Invalid JSON");
            return;
        }
        if (!LEDManager::isDrawingMode()) {
            LEDManager::setDrawingMode(true);
        }
        JsonArray arr = doc["p"].as<JsonArray>();
        for (JsonVariant item : arr) {
            JsonArray px = item.as<JsonArray>();
            if (px.size() >= 4) {
                int idx = px[0];
                int r = px[1];
                int g = px[2];
                int b = px[3];
                if (idx >= 0 && idx < NUM_LEDS) {
                    DrawingManager::setPixel((uint16_t)idx,
                                             (uint8_t)constrain(r, 0, 255),
                                             (uint8_t)constrain(g, 0, 255),
                                             (uint8_t)constrain(b, 0, 255));
                }
            }
        }
        server.send(200, "application/json", "{\"status\":\"success\"}");
    });

    server.on("/api/drawing/clear", HTTP_POST, []() {
        DrawingManager::clearCanvas();
        server.send(200, "application/json", "{\"status\":\"success\"}");
    });

    server.on("/api/drawing/save", HTTP_POST, []() {
        String body = server.arg("plain");
        DynamicJsonDocument doc(256);
        DeserializationError error = deserializeJson(doc, body);
        if (error || !doc.containsKey("slot")) {
            server.send(400, "text/plain", "Invalid JSON");
            return;
        }
        int slot = doc["slot"];
        if (slot < 0 || slot >= NUM_DRAWING_SLOTS) {
            server.send(400, "text/plain", "Invalid slot");
            return;
        }
        bool ok = DrawingManager::saveToSlot((uint8_t)slot);
        server.send(ok ? 200 : 500, "application/json", ok ? "{\"status\":\"success\"}" : "{\"status\":\"error\"}");
    });

    server.on("/api/drawing/load", HTTP_POST, []() {
        String body = server.arg("plain");
        DynamicJsonDocument doc(256);
        DeserializationError error = deserializeJson(doc, body);
        if (error || !doc.containsKey("slot")) {
            server.send(400, "text/plain", "Invalid JSON");
            return;
        }
        int slot = doc["slot"];
        if (slot < 0 || slot >= NUM_DRAWING_SLOTS) {
            server.send(400, "text/plain", "Invalid slot");
            return;
        }
        DrawingManager::loadSlot((uint8_t)slot);
        LEDManager::setDrawingMode(true);

        String response;
        response.reserve(1024);
        response += "{\"status\":\"success\",\"slot\":";
        response += String(slot);
        response += ",\"canvas\":\"";
        appendSparseHex(response, DrawingManager::getLiveCanvas());
        response += "\"}";
        sendChunkedBytes(200, "application/json", (const uint8_t*)response.c_str(), response.length(), false);
    });

    server.onNotFound([]() {
        server.send(404, "text/plain", "Not Found");
    });

    server.begin();
    Serial.println("[WebManager] Server started successfully.");
}

void update() {
    server.handleClient();
}

bool isOn() {
    return systemOn;
}

void setOn(bool on) {
    systemOn = on;
}

void pushStatusToRemote() {
    if (WiFi.status() != WL_CONNECTED || statusQueue == NULL) {
        return;
    }

    DynamicJsonDocument doc(512);
    doc["mode"] = (int)LEDManager::getActiveMode();
    doc["animatedMode"] = LEDManager::isAnimatedMode();
    doc["brightness"] = LEDManager::getBrightness();
    doc["gain"] = AudioProcessor::getGain();
    doc["autoCycle"] = LEDManager::getAutoCycle();
    doc["on"] = systemOn;

    String payload;
    serializeJson(doc, payload);

    char* queueMsg = strdup(payload.c_str());
    if (queueMsg != NULL) {
        if (xQueueSend(statusQueue, &queueMsg, 0) != pdPASS) {
            Serial.println("[WebManager] Status push queue full, dropping notification");
            free(queueMsg);
        }
    }
}

} // namespace WebManager
