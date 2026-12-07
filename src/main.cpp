#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <esp_wifi.h>
#include <esp_sleep.h>
#include <time.h>
#include "project_config.h"
#include "led_manager.h"
#include "audio_processor.h"
#include "web_manager.h"
#include "visualizers.h"
#include "settings_manager.h"

static bool ntpInitialized = false;
static bool mdnsInitialized = false;

void initTimeSync() {
  if (!ntpInitialized) {
    const char* tz = LEDManager::getTimezonePosix();
    configTzTime(tz, NTP_SERVER_1, NTP_SERVER_2, NTP_SERVER_3);
    ntpInitialized = true;
    Serial.printf("[Time] NTP sync started (TZ: %s)\n", tz);
  }
}

void initMdns() {
  if (!mdnsInitialized && WiFi.status() == WL_CONNECTED) {
    if (MDNS.begin(MDNS_HOSTNAME)) {
      MDNS.addService("http", "tcp", 80);
      mdnsInitialized = true;
      Serial.printf("[mDNS] Responder started: http://%s.local\n", MDNS_HOSTNAME);
    } else {
      Serial.println("[mDNS] Failed to start responder!");
    }
  }
}

void drawCenteredThreeDots(unsigned long ms) {
  FastLED.clear();
  int y = 8;
  int x_coords[3] = {5, 7, 9};
  for (int i = 0; i < 3; i++) {
    int x = x_coords[i];
    float phase = ms / 150.0f - i * 1.5f;
    float pulse = (sin(phase) + 1.0f) / 2.0f;
    uint8_t brightness = 50 + 205 * pulse;
    uint16_t idx = getLEDIndex(x, y);
    leds[idx] = CRGB(0, brightness, brightness);
  }
  FastLED.show();
}

void drawProhibitionSign() {
  float cx = (MATRIX_WIDTH - 1) / 2.0f;
  float cy = (MATRIX_HEIGHT - 1) / 2.0f;
  float R_outer = 6.5f;
  float R_inner = 4.5f;
  float slash_thickness = 1.0f;

  FastLED.clear();
  for (uint8_t x = 0; x < MATRIX_WIDTH; x++) {
    for (uint8_t y = 0; y < MATRIX_HEIGHT; y++) {
      float dx = x - cx;
      float dy = y - cy;
      float d = sqrt(dx * dx + dy * dy);
      
      bool isRing = (d >= R_inner && d <= R_outer);
      bool isSlash = (d < R_inner && (abs(dx - dy) / 1.4142f <= slash_thickness));
      
      if (isRing || isSlash) {
        uint16_t idx = getLEDIndex(x, y);
        leds[idx] = CRGB(255, 0, 0);
      }
    }
  }
  FastLED.show();
}


void setup() {
  // Initialize Serial logging
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== ESP32-C3 LED Visualizer Starting ===");

  // Initialize LEDs via Manager early so we can draw status on connection failure/boot
  LEDManager::init();

  // Configure static IP and hostname to speed up connection and enable aurora.local
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(MDNS_HOSTNAME);
  WiFi.setAutoReconnect(true);
  IPAddress local_IP(192, 168, 68, 50);
  #if defined(DEVICE_IP)
    if (!local_IP.fromString(DEVICE_IP)) {
      Serial.println("[WiFi] Failed to parse DEVICE_IP from macro! Using default 192.168.68.50");
      local_IP = IPAddress(192, 168, 68, 50);
    }
  #endif

  // Derive gateway address from the device IP (setting last octet to 1)
  IPAddress gateway(local_IP[0], local_IP[1], local_IP[2], 1);
  IPAddress subnet(255, 255, 255, 0);
  IPAddress primaryDNS(8, 8, 8, 8);
  IPAddress secondaryDNS(8, 8, 4, 4);

  if (!WiFi.config(local_IP, gateway, subnet, primaryDNS, secondaryDNS)) {
    Serial.println("[WiFi] Static IP configuration failed!");
  }

  // Connect to home Wi-Fi using preprocessor macros injected by load_env.py
  #if defined(WIFI_SSID) && defined(WIFI_PASS)
    Serial.printf("[WiFi] Connecting to SSID: %s...\n", WIFI_SSID);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    WiFi.setTxPower(WIFI_POWER_8_5dBm); // Prevents ESP32-C3 antenna reflection / TX packet loss
  #else
    #error "WIFI_SSID and WIFI_PASS must be defined in .env!"
  #endif

  // Wait for connection with a timeout of 10 seconds, retrying every 2 seconds, while showing the boot animation
  int retries = 0;
  unsigned long startWait = millis();
  unsigned long lastRetry = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - startWait < 10000)) {
    // Center-aligned 3 dot animation
    drawCenteredThreeDots(millis());
    delay(50); // ~20 FPS

    if (millis() - lastRetry >= 2000) {
      if (WiFi.status() != WL_CONNECTED) {
        Serial.printf("\n[WiFi] Connection attempt %d failed. Retrying...\n", retries + 1);
        WiFi.begin(WIFI_SSID, WIFI_PASS);
        retries++;
      }
      lastRetry = millis();
    }
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n[WiFi] Connected successfully!");
    Serial.print("[WiFi] IP Address: ");
    Serial.println(WiFi.localIP());
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    esp_wifi_set_ps(WIFI_PS_NONE); // Low-latency Wi-Fi for responsive Web UI and reliable OTA while awake
    initTimeSync();
    FastLED.clear();
    FastLED.show();
  } else {
    Serial.println("\n[WiFi] Connection failed after 10 seconds! Operating offline.");
    // Show a large red prohibition sign symbol on the panel for 10 seconds.
    drawProhibitionSign();
    delay(10000);
    FastLED.clear();
    FastLED.show();
    // Then autocycle the visualizations every 10 seconds.
    LEDManager::setAutoCycle(true, false);
  }

  // Set up OTA port (default is 3232, but standard is fine)
  ArduinoOTA.setPort(3232);
  ArduinoOTA.setHostname(MDNS_HOSTNAME);

  // Configure ArduinoOTA event callbacks
  ArduinoOTA.onStart([]() {
    esp_wifi_set_ps(WIFI_PS_NONE);
    AudioProcessor::pause();
    String type;
    if (ArduinoOTA.getCommand() == U_FLASH) {
      type = "sketch";
    } else { // U_SPIFFS
      type = "filesystem";
    }
    Serial.println("[OTA] Start updating " + type);
    FastLED.clear();
    FastLED.show();
  });

  ArduinoOTA.onEnd([]() {
    Serial.println("\n[OTA] End of update. Rebooting...");
    FastLED.clear();
    FastLED.show();
  });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    static unsigned long lastOtaDraw = 0;
    unsigned long now = millis();
    if (now - lastOtaDraw >= 100) {
      lastOtaDraw = now;
      Serial.printf("[OTA] Progress: %u%%\r", (progress / (total / 100)));
      drawCenteredThreeDots(now);
    }
  });

  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("[OTA] Error[%u]: ", error);
    if (error == OTA_AUTH_ERROR) { Serial.println("Auth Failed"); }
    else if (error == OTA_BEGIN_ERROR) { Serial.println("Begin Failed"); }
    else if (error == OTA_CONNECT_ERROR) { Serial.println("Connect Failed"); }
    else if (error == OTA_RECEIVE_ERROR) { Serial.println("Receive Failed"); }
    else if (error == OTA_END_ERROR) { Serial.println("End Failed"); }
    if (WebManager::isOn()) {
      AudioProcessor::resume();
    }
    FastLED.clear();
    FastLED.show();
  });

  ArduinoOTA.begin();
  Serial.println("[OTA] OTA Services Ready.");
  initMdns();

  // Initialize I2S Audio Processor
  AudioProcessor::init();

  // Initialize Settings Manager to load and apply NVS settings
  SettingsManager::init();

  // Initialize Web Manager (Web UI & REST API)
  WebManager::init();

  // Initialize physical button (GPIO 9, BOOT button) with pullup
  pinMode(9, INPUT_PULLUP);
  // Configure GPIO 9 as a wakeup source from Light Sleep
  gpio_wakeup_enable(GPIO_NUM_9, GPIO_INTR_LOW_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  Serial.println("[System] GPIO Wakeup Configured on Pin 9 (BOOT button).");

  Serial.println("=== Setup Complete. Entering loop ===\n");
}

void loop() {
  // Handle OTA update check
  ArduinoOTA.handle();

  // Update Web Manager client requests
  WebManager::update();

  // 0. Check physical boot button (GPIO 9) to toggle power state
  static unsigned long lastButtonPress = 0;
  if (digitalRead(9) == LOW) {
      if (millis() - lastButtonPress > 400) { // debounce
          lastButtonPress = millis();
          Serial.println("[System] Physical button pressed. Toggling power state...");
          WebManager::setOn(!WebManager::isOn());
      }
  }

  // Handle system power state transitions
  static bool lastSystemState = true;
  bool isSystemOn = WebManager::isOn();
  if (isSystemOn != lastSystemState) {
      lastSystemState = isSystemOn;
      if (isSystemOn) {
          Serial.println("[System] Waking up...");
          esp_wifi_set_ps(WIFI_PS_NONE);
          AudioProcessor::resume();
          FastLED.clear();
          FastLED.show();
      } else {
          Serial.println("[System] Entering low power sleep mode...");
          FastLED.clear();
          FastLED.show();
          AudioProcessor::pause();
          esp_wifi_set_ps(WIFI_PS_MAX_MODEM);
      }
      WebManager::pushStatusToRemote();
  }

  // If system is OFF, bypass visualizer and FFT logic
  if (!isSystemOn) {
      delay(50); // Yield CPU to allow automatic Light Sleep
      return;
  }

  // 1. Run FFT calculation if background I2S buffer is filled (only in Sound Reactive mode)
  if (!LEDManager::isAnimatedMode() && !LEDManager::isDrawingMode() && AudioProcessor::isNewBufferReady()) {
    AudioProcessor::runFFT();
    AudioProcessor::clearNewBufferFlag();
  }

  // 2. Auto-cycle visualizer modes every 10 seconds (if enabled)
  static unsigned long lastModeSwitch = millis();
  static VisualizerMode lastActiveMode = LEDManager::getActiveMode();
  VisualizerMode currentMode = LEDManager::getActiveMode();

  if (currentMode != lastActiveMode) {
    lastActiveMode = currentMode;
    lastModeSwitch = millis();
    WebManager::pushStatusToRemote();
  }

  if (!LEDManager::isDrawingMode() && !LEDManager::isClockMode(LEDManager::getActiveMode()) &&
      LEDManager::getAutoCycle() && (millis() - lastModeSwitch >= 10000)) {
    lastModeSwitch = millis();
    LEDManager::nextMode(false);
  }

  // 3. Handle Serial commands to switch modes manually
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'n' || c == ' ') {
      LEDManager::nextMode();
      lastModeSwitch = millis();
    } else if (c >= '0' && c <= '9') {
      LEDManager::setMode((VisualizerMode)(c - '0'));
      lastModeSwitch = millis();
    }
  }

  // 4. Update the visualizer animation frame
  LEDManager::update();

  // Print volume statistics to Serial Monitor every 500ms
  static unsigned long lastPrint = 0;
  if (millis() - lastPrint >= 500) {
    lastPrint = millis();
    Serial.printf("[Audio] Peak: %.2f | Env: %.2f | Active Mode: %s%s\n", 
                  AudioProcessor::getPeakAmplitude(), 
                  AudioProcessor::getVolumeEnvelope(),
                  LEDManager::getModeName(LEDManager::getActiveMode()),
                  LEDManager::isAnimatedMode() ? " (Animated)" : "");
  }

  // Yield to keep the Wi-Fi/IP stack healthy
  delay(10);

  // 5. Monitor Wi-Fi connection and reconnect non-blockingly if lost
  static bool wasConnected = (WiFi.status() == WL_CONNECTED);
  static unsigned long lastWiFiCheck = 0;
  const unsigned long wifiCheckInterval = 30000; // Check every 30 seconds

  bool isConnected = (WiFi.status() == WL_CONNECTED);
  
  // Log state transitions
  if (isConnected && !wasConnected) {
    Serial.println("\n[WiFi] Reconnected successfully!");
    Serial.print("[WiFi] IP Address: ");
    Serial.println(WiFi.localIP());
    initTimeSync();
    initMdns();
    wasConnected = true;
  } else if (!isConnected && wasConnected) {
    Serial.println("\n[WiFi] Connection lost!");
    wasConnected = false;
  }

  // If disconnected, trigger a non-blocking begin() attempt periodically
  if (!isConnected && (millis() - lastWiFiCheck >= wifiCheckInterval)) {
    lastWiFiCheck = millis();
    Serial.println("[WiFi] Connection lost or not established. Attempting to reconnect...");
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }
}
