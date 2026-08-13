#include "ble_manager.h"
#include <NimBLEDevice.h>
#include "project_config.h"
#include "led_manager.h"
#include "audio_processor.h"

// Define the payload structure matching the remote client
struct __attribute__((__packed__)) BLEControlPayload {
    uint8_t source;      // 0 = Sound, 1 = WiFi
    uint8_t mode;        // VisualizerMode
    uint8_t brightness;  // 0 - 255
    float gain;          // 0.1 - 5.0
    uint8_t autoCycle;   // 0 = Off, 1 = On
};

namespace BLEManager {
    static NimBLEServer* pServer = nullptr;
    static NimBLECharacteristic* pCharacteristic = nullptr;
    static bool deviceConnected = false;

    class ServerCallbacks : public NimBLEServerCallbacks {
        void onConnect(NimBLEServer* pServ) override {
            deviceConnected = true;
            Serial.println("[BLE Server] Remote client connected.");
        }
        void onDisconnect(NimBLEServer* pServ) override {
            deviceConnected = false;
            Serial.println("[BLE Server] Remote client disconnected. Re-advertising...");
            NimBLEDevice::getAdvertising()->start();
        }
    };

    class CharacteristicCallbacks : public NimBLECharacteristicCallbacks {
        void onWrite(NimBLECharacteristic* pChar) override {
            std::string value = pChar->getValue();
            if (value.length() == sizeof(BLEControlPayload)) {
                BLEControlPayload payload;
                memcpy(&payload, value.data(), sizeof(BLEControlPayload));

                Serial.printf("[BLE Server] Received write update - Source: %d, Mode: %d, Brightness: %d, Gain: %.2f, AutoCycle: %d\n",
                              payload.source, payload.mode, payload.brightness, payload.gain, payload.autoCycle);

                // Apply settings to local Wall Visualizer managers
                LEDManager::setSource((SourceMode)payload.source);
                LEDManager::setMode((VisualizerMode)payload.mode);
                LEDManager::setBrightness(payload.brightness);
                AudioProcessor::setGain(payload.gain);
                LEDManager::setAutoCycle(payload.autoCycle);

                // Echo / notify back to sync any other listening clients (or remote client acknowledgement)
                pChar->notify();
            } else {
                Serial.printf("[BLE Server] Received invalid payload size: %u (expected %u)\n",
                              (unsigned int)value.length(), (unsigned int)sizeof(BLEControlPayload));
            }
        }
    };

    void init() {
        Serial.println("[BLE Server] Initializing NimBLE Server...");

        NimBLEDevice::init(BLE_DEVICE_NAME);
        NimBLEDevice::setPower(ESP_PWR_LVL_P9); // High power setting for range

        pServer = NimBLEDevice::createServer();
        pServer->setCallbacks(new ServerCallbacks());

        NimBLEService* pService = pServer->createService(BLE_SERVICE_UUID);

        pCharacteristic = pService->createCharacteristic(
            BLE_CHARACTERISTIC_UUID,
            NIMBLE_PROPERTY::READ |
            NIMBLE_PROPERTY::WRITE |
            NIMBLE_PROPERTY::NOTIFY
        );

        pCharacteristic->setCallbacks(new CharacteristicCallbacks());

        // Set initial value to match current settings state
        BLEControlPayload initialPayload;
        initialPayload.source = (uint8_t)LEDManager::getSource();
        initialPayload.mode = (uint8_t)LEDManager::getActiveMode();
        initialPayload.brightness = LEDManager::getBrightness();
        initialPayload.gain = AudioProcessor::getGain();
        initialPayload.autoCycle = (uint8_t)LEDManager::getAutoCycle();

        pCharacteristic->setValue((uint8_t*)&initialPayload, sizeof(BLEControlPayload));

        pService->start();

        NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
        pAdvertising->addServiceUUID(BLE_SERVICE_UUID);
        pAdvertising->setScanResponse(true);
        pAdvertising->start();

        Serial.println("[BLE Server] NimBLE Server started and advertising.");
    }

    void pushStatusToRemote() {
        if (pCharacteristic == nullptr) return;

        BLEControlPayload payload;
        payload.source = (uint8_t)LEDManager::getSource();
        payload.mode = (uint8_t)LEDManager::getActiveMode();
        payload.brightness = LEDManager::getBrightness();
        payload.gain = AudioProcessor::getGain();
        payload.autoCycle = (uint8_t)LEDManager::getAutoCycle();

        pCharacteristic->setValue((uint8_t*)&payload, sizeof(BLEControlPayload));

        if (deviceConnected) {
            pCharacteristic->notify();
            Serial.println("[BLE Server] State notification sent to client.");
        }
    }
}
