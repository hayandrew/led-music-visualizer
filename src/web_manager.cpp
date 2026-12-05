#include "web_manager.h"
#include "project_config.h"
#include "led_manager.h"
#include "audio_processor.h"
#include "drawing_manager.h"
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

namespace WebManager {

static bool systemOn = true;
static WebServer server(80);

static void sendChunked(int code, const char* contentType, const char* data, size_t totalLen) {
    server.setContentLength(totalLen);
    server.send(code, contentType, "");

    WiFiClient client = server.client();
    const size_t CHUNK_SIZE = 1360;
    size_t offset = 0;
    while (offset < totalLen && client.connected()) {
        size_t chunk = min(CHUNK_SIZE, totalLen - offset);
        size_t written = client.write((const uint8_t*)(data + offset), chunk);
        if (written == 0) {
            Serial.printf("[WebManager] Chunked send stalled at %u/%u bytes\n",
                          (unsigned)offset, (unsigned)totalLen);
            break;
        }
        offset += written;
        delay(1);
    }
}

static void appendHexBytes(String& out, const uint8_t* buf, size_t len) {
    static const char HEX_DIGITS[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        uint8_t b = buf[i];
        out += HEX_DIGITS[(b >> 4) & 0x0F];
        out += HEX_DIGITS[b & 0x0F];
    }
}

// Embedded Web UI HTML/CSS/JS Assets
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <meta name="color-scheme" content="dark">
    <title>Aurora | LED Control Center</title>
    <link href="https://fonts.googleapis.com/css2?family=Outfit:wght@300;400;500;600;700&display=swap" rel="stylesheet">
    <style>
        :root {
            --bg-color: #0b0f19;
            --bg-gradient: linear-gradient(135deg, #090d16 0%, #030712 100%);
            --accent-primary: #8b5cf6;
            --accent-primary-rgb: 139, 92, 246;
            --accent-secondary: #06b6d4;
            --accent-secondary-rgb: 6, 182, 212;
            --accent-pink: #ec4899;
            --accent-pink-rgb: 236, 72, 153;
            --card-bg: rgba(22, 28, 45, 0.45);
            --card-border: rgba(255, 255, 255, 0.06);
            --card-shadow: 0 12px 40px 0 rgba(0, 0, 0, 0.5);
            --text-main: #f8fafc;
            --text-muted: #64748b;
        }

        body {
            font-family: 'Outfit', sans-serif;
            background: var(--bg-gradient);
            color: var(--text-main);
            min-height: 100vh;
            margin: 0;
            padding: 20px;
            display: flex;
            justify-content: center;
            align-items: flex-start;
            overflow-x: hidden;
        }

        ::-webkit-scrollbar {
            width: 8px;
        }
        ::-webkit-scrollbar-track {
            background: rgba(0,0,0,0.1);
        }
        ::-webkit-scrollbar-thumb {
            background: rgba(255,255,255,0.1);
            border-radius: 4px;
        }
        ::-webkit-scrollbar-thumb:hover {
            background: rgba(255,255,255,0.2);
        }

        .container {
            width: 100%;
            max-width: 900px;
            display: flex;
            flex-direction: column;
            gap: 20px;
            margin-top: 110px;
            animation: fadeIn 0.8s ease-out;
        }

        @media (max-width: 768px) {
            .container {
                margin-top: 190px;
            }
        }

        @keyframes fadeIn {
            from { opacity: 0; transform: translateY(15px); }
            to { opacity: 1; transform: translateY(0); }
        }

        .card {
            background: var(--card-bg);
            backdrop-filter: blur(20px);
            -webkit-backdrop-filter: blur(20px);
            border: 1px solid var(--card-border);
            border-radius: 20px;
            box-shadow: var(--card-shadow);
            padding: 24px;
            transition: all 0.3s cubic-bezier(0.4, 0, 0.2, 1);
        }

        .card:hover {
            border-color: rgba(255, 255, 255, 0.12);
            box-shadow: 0 20px 50px 0 rgba(0, 0, 0, 0.6);
        }

        header {
            display: flex;
            justify-content: space-between;
            align-items: center;
            flex-wrap: wrap;
            gap: 15px;
            border-bottom: 1px solid rgba(255, 255, 255, 0.05);
            padding-bottom: 20px;
        }

        .brand h1 {
            font-size: 2.2rem;
            font-weight: 700;
            margin: 0;
            background: linear-gradient(135deg, #a78bfa 0%, #22d3ee 100%);
            -webkit-background-clip: text;
            -webkit-text-fill-color: transparent;
            letter-spacing: -0.5px;
            display: flex;
            align-items: center;
            gap: 10px;
        }

        .brand p {
            margin: 4px 0 0 0;
            font-size: 0.9rem;
            color: var(--text-muted);
            font-weight: 400;
        }

        .status-badge {
            display: flex;
            align-items: center;
            gap: 8px;
            background: rgba(255, 255, 255, 0.04);
            border: 1px solid rgba(255, 255, 255, 0.08);
            padding: 8px 14px;
            border-radius: 50px;
            font-size: 0.85rem;
            font-weight: 500;
        }

        .status-dot {
            width: 8px;
            height: 8px;
            border-radius: 50%;
            background: #10b981;
            box-shadow: 0 0 10px #10b981;
            animation: pulse 2s infinite;
        }

        .status-dot.disconnected {
            background: #ef4444;
            box-shadow: 0 0 10px #ef4444;
        }

        @keyframes pulse {
            0% { transform: scale(0.95); opacity: 0.5; }
            50% { transform: scale(1.1); opacity: 1; box-shadow: 0 0 14px currentColor; }
            100% { transform: scale(0.95); opacity: 0.5; }
        }

        .dashboard-grid {
            display: grid;
            grid-template-columns: 1.5fr 1fr;
            gap: 20px;
        }

        @media (max-width: 768px) {
            .dashboard-grid {
                grid-template-columns: 1fr;
            }
            body {
                padding: 10px;
            }
        }



        .controls-section {
            display: flex;
            flex-direction: column;
            gap: 20px;
        }

        .control-row {
            display: flex;
            flex-direction: column;
            gap: 8px;
        }

        .control-label {
            font-size: 0.9rem;
            font-weight: 600;
            color: var(--text-muted);
            text-transform: uppercase;
            letter-spacing: 0.5px;
            display: flex;
            justify-content: space-between;
        }

        .control-value {
            color: var(--text-main);
            font-weight: 600;
        }

        input[type="range"] {
            -webkit-appearance: none;
            width: 100%;
            height: 8px;
            border-radius: 50px;
            background: rgba(0, 0, 0, 0.3);
            outline: none;
            border: 1px solid rgba(255, 255, 255, 0.05);
            cursor: pointer;
        }

        input[type="range"]::-webkit-slider-thumb {
            -webkit-appearance: none;
            width: 20px;
            height: 20px;
            border-radius: 50%;
            background: #fff;
            box-shadow: 0 0 10px rgba(255, 255, 255, 0.5);
            transition: transform 0.1s ease, box-shadow 0.1s ease;
        }

        input[type="range"]::-webkit-slider-thumb:hover {
            transform: scale(1.15);
            box-shadow: 0 0 15px currentColor;
        }

        #brightness {
            --accent: var(--accent-secondary);
        }
        #brightness::-webkit-slider-thumb {
            background: var(--accent-secondary);
            box-shadow: 0 0 10px var(--accent-secondary);
        }

        #gain {
            --accent: var(--accent-pink);
        }
        #gain::-webkit-slider-thumb {
            background: var(--accent-pink);
            box-shadow: 0 0 10px var(--accent-pink);
        }

        .switch-container {
            display: flex;
            justify-content: space-between;
            align-items: center;
            background: rgba(0, 0, 0, 0.15);
            padding: 14px 18px;
            border-radius: 12px;
            border: 1px solid rgba(255, 255, 255, 0.03);
        }

        .switch-title {
            font-size: 0.95rem;
            font-weight: 500;
            color: var(--text-main);
        }

        .switch {
            position: relative;
            display: inline-block;
            width: 48px;
            height: 28px;
        }

        .switch input {
            opacity: 0;
            width: 0;
            height: 0;
        }

        .slider {
            position: absolute;
            cursor: pointer;
            top: 0;
            left: 0;
            right: 0;
            bottom: 0;
            background-color: rgba(255, 255, 255, 0.1);
            transition: .3s cubic-bezier(0.4, 0, 0.2, 1);
            border-radius: 34px;
            border: 1px solid rgba(255, 255, 255, 0.05);
        }

        .slider:before {
            position: absolute;
            content: "";
            height: 20px;
            width: 20px;
            left: 3px;
            bottom: 3px;
            background-color: white;
            transition: .3s cubic-bezier(0.4, 0, 0.2, 1);
            border-radius: 50%;
            box-shadow: 0 2px 6px rgba(0,0,0,0.3);
        }

        input:checked + .slider {
            background-color: var(--accent-primary);
            box-shadow: 0 0 15px rgba(139, 92, 246, 0.35);
        }

        input:checked + .slider:before {
            transform: translateX(20px);
        }

        .modes-title {
            font-size: 1.1rem;
            font-weight: 600;
            margin: 0 0 15px 0;
            color: var(--text-muted);
            text-transform: uppercase;
            letter-spacing: 0.5px;
        }

        .panel-tabs {
            display: flex;
            gap: 6px;
            border-bottom: 1px solid rgba(255, 255, 255, 0.08);
            margin-bottom: 18px;
        }

        .panel-tab {
            position: relative;
            display: inline-flex;
            align-items: center;
            gap: 8px;
            background: none;
            border: none;
            color: var(--text-muted);
            font-family: inherit;
            font-size: 0.98rem;
            font-weight: 600;
            padding: 10px 16px 13px;
            cursor: pointer;
            transition: color 0.2s ease;
        }

        .panel-tab:hover {
            color: var(--text-main);
        }

        .panel-tab:focus-visible {
            outline: 2px solid var(--accent-secondary);
            outline-offset: 2px;
            border-radius: 6px;
        }

        .panel-tab[aria-selected="true"] {
            color: var(--text-main);
        }

        .panel-tab[aria-selected="true"]::after {
            content: "";
            position: absolute;
            inset: auto 0 -1px 0;
            border-block-end: 3px solid var(--accent-secondary);
        }

        .drawing-workspace {
            display: grid;
            grid-template-columns: minmax(260px, 390px) minmax(240px, 1fr);
            gap: 22px;
            align-items: start;
        }

        @media (max-width: 768px) {
            .drawing-workspace {
                grid-template-columns: 1fr;
            }
        }

        .litebrite-frame {
            background: #060911;
            border: 1px solid rgba(255, 255, 255, 0.09);
            border-radius: 16px;
            padding: 14px;
            box-shadow: inset 0 4px 24px rgba(0, 0, 0, 0.85), 0 8px 24px rgba(0, 0, 0, 0.35);
        }

        .litebrite-grid {
            display: grid;
            grid-template-columns: repeat(15, 1fr);
            gap: 5px;
            aspect-ratio: 15 / 17;
            touch-action: none;
            user-select: none;
            -webkit-user-select: none;
        }

        .led-peg {
            border-radius: 50%;
            aspect-ratio: 1;
            background: radial-gradient(circle at 35% 35%, #1b2436 0%, #0b101b 100%);
            border: 1px solid rgba(255, 255, 255, 0.06);
            cursor: crosshair;
            transition: transform 0.08s ease;
        }

        .led-peg:hover {
            transform: scale(1.12);
            border-color: rgba(255, 255, 255, 0.25);
        }

        .led-peg.lit {
            background: radial-gradient(circle at 32% 30%, #ffffff 0%, var(--peg-color) 42%, var(--peg-color) 100%);
            border-color: rgba(255, 255, 255, 0.45);
            box-shadow: 0 0 7px var(--peg-color), 0 0 13px var(--peg-color);
        }

        .drawing-sidebar {
            display: flex;
            flex-direction: column;
            gap: 16px;
        }

        .draw-section {
            background: rgba(0, 0, 0, 0.22);
            border: 1px solid rgba(255, 255, 255, 0.05);
            border-radius: 14px;
            padding: 14px 16px;
            display: flex;
            flex-direction: column;
            gap: 12px;
        }

        .draw-section-header {
            display: flex;
            justify-content: space-between;
            align-items: center;
            font-size: 0.78rem;
            font-weight: 600;
            color: var(--text-muted);
            text-transform: uppercase;
            letter-spacing: 0.5px;
        }

        .active-color-preview {
            display: flex;
            align-items: center;
            gap: 12px;
        }

        .active-peg-dot {
            width: 34px;
            height: 34px;
            border-radius: 50%;
            flex-shrink: 0;
            background: radial-gradient(circle at 32% 30%, #ffffff 0%, var(--draw-color, #00ffff) 45%, var(--draw-color, #00ffff) 100%);
            border: 2px solid rgba(255, 255, 255, 0.4);
            box-shadow: 0 0 14px var(--draw-color, #00ffff);
        }

        .peg-presets {
            display: flex;
            flex-wrap: wrap;
            gap: 8px;
        }

        .peg-preset {
            width: 26px;
            height: 26px;
            border-radius: 50%;
            border: 2px solid rgba(255, 255, 255, 0.2);
            cursor: pointer;
            padding: 0;
            transition: transform 0.12s ease, border-color 0.12s ease;
        }

        .peg-preset:hover {
            transform: scale(1.15);
            border-color: #fff;
        }

        .peg-preset.active {
            border-color: #fff;
            transform: scale(1.15);
            box-shadow: 0 0 10px currentColor;
        }

        .draw-tools-row {
            display: flex;
            gap: 8px;
        }

        .draw-btn {
            flex: 1;
            display: inline-flex;
            align-items: center;
            justify-content: center;
            gap: 6px;
            background: rgba(255, 255, 255, 0.05);
            border: 1px solid rgba(255, 255, 255, 0.08);
            color: var(--text-main);
            font-family: inherit;
            font-size: 0.85rem;
            font-weight: 600;
            padding: 9px 12px;
            border-radius: 10px;
            cursor: pointer;
            transition: all 0.18s ease;
        }

        .draw-btn:hover {
            background: rgba(255, 255, 255, 0.1);
            border-color: rgba(255, 255, 255, 0.16);
        }

        .draw-btn.active {
            background: rgba(139, 92, 246, 0.22);
            border-color: var(--accent-primary);
            box-shadow: 0 0 14px rgba(139, 92, 246, 0.25);
        }

        .draw-btn.danger:hover {
            background: rgba(239, 68, 68, 0.18);
            border-color: rgba(239, 68, 68, 0.45);
            color: #fca5a5;
        }

        .draw-btn.primary {
            background: linear-gradient(135deg, var(--accent-secondary), var(--accent-primary));
            border-color: transparent;
            color: #fff;
            box-shadow: 0 4px 16px rgba(139, 92, 246, 0.3);
        }

        .draw-btn.primary:hover {
            filter: brightness(1.08);
        }

        .slots-grid {
            display: grid;
            grid-template-columns: repeat(5, 1fr);
            gap: 8px;
        }

        .slot-card {
            background: rgba(0, 0, 0, 0.3);
            border: 1px solid rgba(255, 255, 255, 0.06);
            border-radius: 10px;
            padding: 6px;
            cursor: pointer;
            display: flex;
            flex-direction: column;
            align-items: center;
            gap: 5px;
            color: var(--text-muted);
            font-family: inherit;
            transition: all 0.18s ease;
        }

        .slot-card:hover {
            border-color: rgba(255, 255, 255, 0.2);
            color: var(--text-main);
        }

        .slot-card.active {
            border-color: var(--accent-secondary);
            background: rgba(6, 182, 212, 0.1);
            color: var(--text-main);
            box-shadow: 0 0 12px rgba(6, 182, 212, 0.2);
        }

        .slot-thumb {
            width: 100%;
            aspect-ratio: 15 / 17;
            background: #060911;
            border-radius: 5px;
            image-rendering: pixelated;
            border: 1px solid rgba(255, 255, 255, 0.06);
        }

        .slot-label {
            font-size: 0.72rem;
            font-weight: 600;
        }

        .save-feedback {
            font-size: 0.78rem;
            color: #10b981;
            min-height: 1em;
            text-align: center;
            font-weight: 500;
        }

        .modes-grid {
            display: grid;
            grid-template-columns: repeat(auto-fill, minmax(210px, 1fr));
            gap: 14px;
        }

        .mode-card {
            background: rgba(0, 0, 0, 0.2);
            border: 1px solid rgba(255, 255, 255, 0.04);
            border-radius: 14px;
            padding: 18px;
            cursor: pointer;
            display: flex;
            flex-direction: column;
            justify-content: space-between;
            gap: 12px;
            transition: all 0.2s cubic-bezier(0.4, 0, 0.2, 1);
            position: relative;
            overflow: hidden;
        }

        .mode-header {
            display: flex;
            flex-direction: column;
            gap: 10px;
        }

        .mode-card:hover {
            background: rgba(255, 255, 255, 0.02);
            border-color: rgba(255, 255, 255, 0.08);
            transform: translateY(-2px);
        }

        .mode-card.active {
            background: rgba(139, 92, 246, 0.08);
            border-color: var(--accent-primary);
            box-shadow: 0 0 20px rgba(139, 92, 246, 0.2);
        }

        .mode-card.active::before {
            content: '';
            position: absolute;
            top: 0;
            left: 0;
            width: 100%;
            height: 3px;
            background: linear-gradient(90deg, var(--accent-secondary), var(--accent-primary));
        }

        .mode-icon {
            width: 32px;
            height: 32px;
            display: flex;
            align-items: center;
            justify-content: center;
            border-radius: 8px;
            background: rgba(255, 255, 255, 0.03);
            color: var(--text-muted);
            font-size: 1.25rem;
            transition: all 0.2s ease;
        }

        .mode-card.active .mode-icon {
            background: var(--accent-primary);
            color: #fff;
            box-shadow: 0 0 10px rgba(139, 92, 246, 0.4);
        }

        .mode-name {
            font-weight: 600;
            font-size: 0.95rem;
            color: var(--text-main);
        }

        .mode-desc {
            font-size: 0.8rem;
            color: var(--text-muted);
            line-height: 1.2;
        }

        .mode-color-controls {
            display: flex;
            flex-direction: column;
            gap: 8px;
            padding-top: 10px;
            border-top: 1px solid rgba(255, 255, 255, 0.06);
            cursor: default;
        }

        .color-toggle-row {
            display: flex;
            justify-content: space-between;
            align-items: center;
            gap: 8px;
        }

        .color-toggle-label {
            font-size: 0.78rem;
            font-weight: 500;
            color: var(--text-muted);
            user-select: none;
        }

        .switch.switch-sm {
            width: 38px;
            height: 22px;
            flex-shrink: 0;
        }

        .switch.switch-sm .slider:before {
            height: 16px;
            width: 16px;
            left: 2px;
            bottom: 2px;
        }

        .switch.switch-sm input:checked + .slider:before {
            transform: translateX(16px);
        }

        .switch input:focus-visible + .slider {
            outline: 2px solid var(--accent-secondary);
            outline-offset: 2px;
        }

        .hue-slider-row {
            display: flex;
            align-items: center;
            gap: 8px;
            transition: opacity 0.2s ease;
        }

        .hue-slider-row.disabled {
            opacity: 0.32;
        }

        .hue-swatch {
            width: 14px;
            height: 14px;
            border-radius: 50%;
            flex-shrink: 0;
            border: 1px solid rgba(255, 255, 255, 0.25);
            box-shadow: 0 0 8px var(--hue-color, #22d3ee);
            background: var(--hue-color, #22d3ee);
            transition: background 0.15s ease, box-shadow 0.15s ease;
        }

        .hue-slider-row.disabled .hue-swatch {
            background: conic-gradient(#ff0000, #ff7f00, #ffff00, #00ff00, #00ffff, #0000ff, #8000ff, #ff00aa, #ff0000);
            box-shadow: none;
        }

        input[type="range"].hue-slider {
            -webkit-appearance: none;
            appearance: none;
            height: 8px;
            border-radius: 50px;
            background: linear-gradient(90deg, #ff0000 0%, #ff7f00 12.5%, #ffff00 25%, #00ff00 37.5%, #00ffff 50%, #0000ff 62.5%, #8000ff 75%, #ff00aa 87.5%, #ff0000 100%);
            border: 1px solid rgba(255, 255, 255, 0.12);
            cursor: pointer;
            flex: 1;
        }

        input[type="range"].hue-slider:disabled {
            cursor: not-allowed;
        }

        input[type="range"].hue-slider:focus-visible {
            outline: 2px solid var(--accent-secondary);
            outline-offset: 3px;
        }

        input[type="range"].hue-slider::-webkit-slider-thumb {
            -webkit-appearance: none;
            appearance: none;
            width: 16px;
            height: 16px;
            border-radius: 50%;
            background: var(--hue-color, #fff);
            border: 2px solid #fff;
            box-shadow: 0 0 8px var(--hue-color, rgba(255, 255, 255, 0.6));
        }

        input[type="range"].hue-slider::-moz-range-track {
            height: 8px;
            border-radius: 50px;
            background: transparent;
        }

        input[type="range"].hue-slider::-moz-range-thumb {
            width: 16px;
            height: 16px;
            border-radius: 50%;
            background: var(--hue-color, #fff);
            border: 2px solid #fff;
            box-shadow: 0 0 8px var(--hue-color, rgba(255, 255, 255, 0.6));
            cursor: pointer;
        }

        footer {
            text-align: center;
            padding: 10px 0;
            font-size: 0.8rem;
            color: var(--text-muted);
        }

        .sticky-header {
            position: fixed;
            top: 20px;
            left: 50%;
            transform: translateX(-50%);
            width: calc(100% - 40px);
            max-width: 900px;
            z-index: 1000;
            display: flex;
            justify-content: space-between;
            align-items: center;
            background: rgba(11, 15, 25, 0.8);
            backdrop-filter: blur(20px);
            -webkit-backdrop-filter: blur(20px);
            border: 1px solid var(--card-border);
            border-radius: 20px;
            padding: 14px 24px;
            box-shadow: var(--card-shadow);
            gap: 20px;
        }

        .header-left {
            display: flex;
            flex-direction: column;
            gap: 4px;
            min-width: 140px;
        }

        .header-left .brand {
            display: flex;
            align-items: center;
            gap: 6px;
        }

        .header-left .brand svg {
            color: var(--accent-primary);
        }

        .header-left .brand .title {
            font-size: 1.35rem;
            font-weight: 700;
            letter-spacing: -0.5px;
            background: linear-gradient(135deg, #a78bfa 0%, #22d3ee 100%);
            -webkit-background-clip: text;
            -webkit-text-fill-color: transparent;
        }

        .header-left .status-badge {
            background: none;
            border: none;
            padding: 0;
            font-size: 0.75rem;
            color: var(--text-muted);
            font-weight: 500;
            display: flex;
            align-items: center;
            gap: 6px;
        }

        .header-middle {
            flex: 1.2;
            display: flex;
            flex-direction: column;
            gap: 4px;
            min-width: 180px;
        }

        .header-label {
            font-size: 0.75rem;
            font-weight: 600;
            color: var(--text-muted);
            text-transform: uppercase;
            letter-spacing: 0.5px;
        }

        .level-wrapper {
            display: flex;
            align-items: center;
            gap: 12px;
        }

        .header-middle .visualizer-container {
            flex: 1;
            height: 10px;
            background: rgba(0, 0, 0, 0.2);
            border-radius: 50px;
            overflow: hidden;
            border: 1px solid rgba(255, 255, 255, 0.05);
            position: relative;
        }

        .header-middle .visualizer-bar {
            height: 100%;
            width: 0%;
            background: linear-gradient(90deg, var(--accent-secondary) 0%, var(--accent-primary) 50%, var(--accent-pink) 100%);
            border-radius: 50px;
            box-shadow: 0 0 10px rgba(139, 92, 246, 0.5);
            transition: width 0.1s cubic-bezier(0.1, 0.8, 0.2, 1);
        }

        .header-middle .volume-value {
            font-size: 1.3rem;
            font-weight: 700;
            color: var(--text-main);
            min-width: 36px;
            text-align: right;
            line-height: 1;
        }

        .header-right {
            flex: 1.5;
            display: grid;
            grid-template-columns: 1.5fr 1fr 1fr;
            gap: 8px 16px;
            background: rgba(0, 0, 0, 0.15);
            padding: 10px 16px;
            border-radius: 12px;
            border: 1px solid rgba(255, 255, 255, 0.03);
            min-width: 260px;
        }

        .status-item {
            display: flex;
            flex-direction: column;
            gap: 2px;
        }

        .status-item .label {
            font-size: 0.7rem;
            font-weight: 600;
            color: var(--text-muted);
            text-transform: uppercase;
            letter-spacing: 0.5px;
        }

        .status-item .val {
            font-size: 0.85rem;
            font-weight: 600;
            color: var(--text-main);
            white-space: nowrap;
            overflow: hidden;
            text-overflow: ellipsis;
            max-width: 110px;
        }

        .power-btn {
            background: rgba(239, 68, 68, 0.15);
            border: 1px solid rgba(239, 68, 68, 0.3);
            color: #ef4444;
            width: 32px;
            height: 32px;
            border-radius: 50%;
            display: flex;
            align-items: center;
            justify-content: center;
            cursor: pointer;
            transition: all 0.3s cubic-bezier(0.4, 0, 0.2, 1);
            box-shadow: 0 0 10px rgba(239, 68, 68, 0.2);
            padding: 0;
            outline: none;
        }
        
        .power-btn:hover {
            transform: scale(1.1);
            background: rgba(239, 68, 68, 0.25);
            box-shadow: 0 0 15px rgba(239, 68, 68, 0.4);
        }
        
        .power-btn.on {
            background: rgba(16, 185, 129, 0.15);
            border: 1px solid rgba(16, 185, 129, 0.3);
            color: #10b981;
            box-shadow: 0 0 10px rgba(16, 185, 129, 0.2);
        }

        .power-btn.on:hover {
            background: rgba(16, 185, 129, 0.25);
            box-shadow: 0 0 15px rgba(16, 185, 129, 0.4);
        }

        body.system-off .container {
            opacity: 0.25;
            pointer-events: none;
            filter: grayscale(0.5) blur(3px);
            transition: all 0.5s cubic-bezier(0.4, 0, 0.2, 1);
        }
        
        body.system-off .header-middle,
        body.system-off .header-right {
            opacity: 0.3;
            pointer-events: none;
            transition: all 0.5s cubic-bezier(0.4, 0, 0.2, 1);
        }

        @media (max-width: 768px) {
            .sticky-header {
                flex-direction: column;
                align-items: stretch;
                top: 10px;
                width: calc(100% - 20px);
                padding: 12px 16px;
                gap: 10px;
                border-radius: 16px;
            }

            .header-left {
                flex-direction: row;
                justify-content: space-between;
                align-items: center;
                min-width: unset;
            }

            .header-middle {
                min-width: unset;
            }

            .header-right {
                padding: 6px 12px;
            }
        }
    </style>
</head>
<body>
    <header class="sticky-header">
        <div class="header-left">
            <div style="display: flex; align-items: center; gap: 12px;">
                <div class="brand">
                    <svg style="width:24px;height:24px" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5"><path d="M12 2v20M17 5v14M22 8v8M7 8v8M2 10v4"/></svg>
                    <span class="title">AURORA</span>
                </div>
                <button id="power-button" class="power-btn" onclick="togglePowerState()" title="Toggle Power">
                    <svg style="width:16px;height:16px" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5">
                        <path d="M18.36 6.64a9 9 0 1 1-12.73 0M12 2v10"/>
                    </svg>
                </button>
            </div>
            <div class="status-badge">
                <span class="status-dot" id="status-dot"></span>
                <span id="status-text">Connected</span>
            </div>
        </div>

        <div class="header-middle">
            <span class="header-label">Input Level</span>
            <div class="level-wrapper">
                <div class="visualizer-container">
                    <div class="visualizer-bar" id="volume-bar"></div>
                </div>
                <span id="db-label" class="volume-value">0</span>
            </div>
        </div>

        <div class="header-right">
            <div class="status-item">
                <span class="label">Visualizer</span>
                <span id="info-mode" class="val">White Waveform</span>
            </div>
            <div class="status-item">
                <span class="label">Brightness</span>
                <span id="info-brightness" class="val">8%</span>
            </div>
            <div class="status-item">
                <span class="label">Mic Gain</span>
                <span id="info-gain" class="val">0.7x</span>
            </div>
        </div>
    </header>

    <div class="container">

        <div class="card controls-section">
            <div style="display:flex; flex-direction:column; gap: 20px;">
                <div class="control-row">
                    <div class="control-label">Brightness</div>
                    <div style="display: flex; align-items: center; gap: 15px;">
                        <input type="range" id="brightness" min="0" max="255" value="20" oninput="onBrightnessInput(this.value)" onchange="onBrightnessChange(this.value)" style="flex: 1;">
                        <span id="brightness-val" class="control-value" style="min-width: 48px; text-align: right;">8%</span>
                    </div>
                </div>

                <div class="control-row" id="gain-container">
                    <div class="control-label">Mic Gain</div>
                    <div style="display: flex; align-items: center; gap: 15px;">
                        <input type="range" id="gain" min="0.2" max="2.0" step="0.1" value="0.7" oninput="onGainInput(this.value)" onchange="onGainChange(this.value)" style="flex: 1;">
                        <span id="gain-val" class="control-value" style="min-width: 48px; text-align: right;">0.7x</span>
                    </div>
                </div>
            </div>

            <div class="switch-container" id="autocycle-container">
                <div>
                    <span class="switch-title">Auto-Cycle Modes</span>
                    <span class="switch-subtitle" style="display: block; font-size: 0.8rem; color: var(--text-muted); margin-top: 2px;">(5s interval)</span>
                </div>
                <label class="switch">
                    <input type="checkbox" id="auto-cycle" onchange="toggleAutoCycle(this.checked)">
                    <span class="slider"></span>
                </label>
            </div>
        </div>

        <div class="card" id="modes-panel">
            <div class="panel-tabs" role="tablist" focusgroup="tablist nomemory" aria-label="Display mode" onkeydown="onTablistKeydown(event)">
                <button type="button" role="tab" id="tab-visualizer" class="panel-tab" aria-selected="true" tabindex="0" focusgroupstart onclick="selectMainTab('visualizer')">
                    <svg style="width:18px;height:18px" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 2v20M17 5v14M22 8v8M7 8v8M2 10v4"/></svg>
                    <span>Visualizer</span>
                </button>
                <button type="button" role="tab" id="tab-drawing" class="panel-tab" aria-selected="false" tabindex="-1" onclick="selectMainTab('drawing')">
                    <svg style="width:18px;height:18px" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="7" cy="7" r="2"/><circle cx="17" cy="7" r="2"/><circle cx="12" cy="12" r="2"/><circle cx="7" cy="17" r="2"/><circle cx="17" cy="17" r="2"/></svg>
                    <span>Drawing</span>
                </button>
            </div>

            <div role="tabpanel" id="panel-visualizer" aria-labelledby="tab-visualizer">
                <div class="modes-grid" id="modes-container">
                    <!-- Modes dynamically injected -->
                </div>
            </div>

            <div role="tabpanel" id="panel-drawing" aria-labelledby="tab-drawing" hidden>
                <div class="drawing-workspace">
                    <div class="litebrite-frame">
                        <div class="litebrite-grid" id="litebrite-grid" aria-label="15 by 17 Lite-Brite LED canvas"></div>
                    </div>

                    <div class="drawing-sidebar">
                        <div class="draw-section">
                            <div class="draw-section-header">
                                <span>Peg Color</span>
                                <span id="draw-color-label" style="color: var(--text-main);">Cyan</span>
                            </div>
                            <div class="active-color-preview" id="draw-hue-wrapper" style="--draw-color: rgb(0, 255, 255); --hue-color: rgb(0, 255, 255);">
                                <span class="active-peg-dot" id="active-peg-dot" aria-hidden="true"></span>
                                <input type="range" class="hue-slider" id="draw-hue-slider" min="0" max="255" value="128" aria-label="Drawing color hue" oninput="onDrawHueInput(this.value)">
                            </div>
                            <div class="peg-presets" id="peg-presets">
                                <button type="button" class="peg-preset" title="Red" style="background:#ff0000;color:#ff0000" onclick="selectDrawHue(0)"></button>
                                <button type="button" class="peg-preset" title="Orange" style="background:#ff7f00;color:#ff7f00" onclick="selectDrawHue(32)"></button>
                                <button type="button" class="peg-preset" title="Yellow" style="background:#ffff00;color:#ffff00" onclick="selectDrawHue(64)"></button>
                                <button type="button" class="peg-preset" title="Green" style="background:#00ff00;color:#00ff00" onclick="selectDrawHue(96)"></button>
                                <button type="button" class="peg-preset active" title="Cyan" style="background:#00ffff;color:#00ffff" onclick="selectDrawHue(128)"></button>
                                <button type="button" class="peg-preset" title="Blue" style="background:#0044ff;color:#0044ff" onclick="selectDrawHue(160)"></button>
                                <button type="button" class="peg-preset" title="Purple" style="background:#8000ff;color:#8000ff" onclick="selectDrawHue(192)"></button>
                                <button type="button" class="peg-preset" title="Pink" style="background:#ff00aa;color:#ff00aa" onclick="selectDrawHue(224)"></button>
                                <button type="button" class="peg-preset" title="White" style="background:#ffffff;color:#ffffff" onclick="selectDrawWhite()"></button>
                            </div>
                            <div class="draw-tools-row">
                                <button type="button" id="tool-draw" class="draw-btn active" onclick="setDrawTool('draw')">Draw</button>
                                <button type="button" id="tool-erase" class="draw-btn" onclick="setDrawTool('erase')">Eraser</button>
                                <button type="button" class="draw-btn danger" onclick="clearDrawingCanvas()">Clear</button>
                            </div>
                        </div>

                        <div class="draw-section">
                            <div class="draw-section-header">
                                <span>Saved Drawings</span>
                                <span id="active-slot-label" style="color: var(--accent-secondary);">Slot 1</span>
                            </div>
                            <div class="slots-grid" id="slots-grid">
                                <!-- 5 saved drawing slots injected -->
                            </div>
                            <button type="button" class="draw-btn primary" id="save-slot-btn" onclick="saveCurrentDrawing()">Save to Slot 1</button>
                            <div class="save-feedback" id="save-feedback" aria-live="polite"></div>
                        </div>
                    </div>
                </div>
            </div>
        </div>

        <footer>
            AURORA LED Matrix Visualizer &copy; 2026. Wireless API Panel.
        </footer>
    </div>

    <script>
        const API_STATUS = '/api/status';
        const API_SETTINGS = '/api/settings';
        const MATRIX_W = 15;
        const MATRIX_H = 17;
        const NUM_SLOTS = 5;

        let modesList = [];
        let activeMode = 0;
        let currentTab = 'visualizer';
        let lastTabInteraction = 0;
        let drawingInitialized = false;
        let maxObservedVolume = 100;
        let volumeDecayRate = 0.995;

        function scaleVolume(raw) {
            if (raw > maxObservedVolume) {
                maxObservedVolume = raw;
            } else {
                maxObservedVolume = Math.max(100, maxObservedVolume * volumeDecayRate);
            }
            let percent = (raw / maxObservedVolume) * 100;
            return Math.min(100, Math.max(0, percent));
        }

        async function fetchStatus() {
            if (isPainting) return;
            const requestTime = Date.now();
            try {
                const res = await fetch(API_STATUS);
                if (!res.ok) throw new Error('API Error');
                const data = await res.json();
                
                document.getElementById('status-dot').className = 'status-dot';
                document.getElementById('status-text').innerText = 'Connected';
                
                updateUI(data, requestTime);
            } catch (err) {
                document.getElementById('status-dot').className = 'status-dot disconnected';
                document.getElementById('status-text').innerText = 'Reconnecting...';
            }
        }

        function updateUI(data, requestTime) {
            if (requestTime > lastTabInteraction && data.drawingMode !== undefined) {
                const desiredTab = data.drawingMode ? 'drawing' : 'visualizer';
                if (desiredTab !== currentTab) {
                    applyTabVisuals(desiredTab);
                    if (desiredTab === 'drawing' && !drawingInitialized) {
                        loadDrawingState();
                    }
                }
            }

            if (requestTime > lastModeInteraction) {
                activeMode = data.mode;
                document.getElementById('info-mode').innerText = data.modeName;
                document.querySelectorAll('.mode-card').forEach((card, idx) => {
                    card.classList.toggle('active', !data.drawingMode && idx === activeMode);
                });
            }
            
            if (!isDraggingBrightness && (requestTime > lastBrightnessInteraction)) {
                const bPct = Math.round((data.brightness * 100) / 255);
                document.getElementById('info-brightness').innerText = `${bPct}%`;
                document.getElementById('brightness-val').innerText = `${bPct}%`;
                document.getElementById('brightness').value = data.brightness;
            }

            if (!isDraggingGain && (requestTime > lastGainInteraction)) {
                document.getElementById('info-gain').innerText = `${data.gain.toFixed(1)}x`;
                document.getElementById('gain-val').innerText = `${data.gain.toFixed(1)}x`;
                document.getElementById('gain').value = data.gain;
            }

            if (requestTime > lastAutoCycleInteraction) {
                document.getElementById('auto-cycle').checked = data.autoCycle;
            }

            if (requestTime > lastPowerInteraction) {
                updatePowerUI(data.on);
            }

            const scaledVol = scaleVolume(data.volume);
            document.getElementById('volume-bar').style.width = `${scaledVol}%`;
            document.getElementById('db-label').innerText = Math.round(data.volume);

            if (modesList.length === 0 && data.modes) {
                modesList = data.modes;
                buildModeCards(data.modes, data.modeFullColors, data.modeHues);
            } else if (data.modeFullColors && data.modeHues) {
                syncModeColorControls(data.modeFullColors, data.modeHues, requestTime);
            }
        }

        const MODE_ICONS = [
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M3 12h3l3-9 4 18 3-13 3 4h5"/></svg>',
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="3"/><path d="M12 2v2m0 16v2M2 12h2m16 0h2m-3.2-6.8l-1.4 1.4M6.6 17.4l-1.4 1.4m13.6 0l-1.4-1.4M6.6 6.6L5.2 8"/></svg>',
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M4 12a8 8 0 0 1 16 0m-14 0a6 6 0 0 1 12 0m-10 0a4 4 0 0 1 8 0m-6 0a2 2 0 0 1 4 0"/></svg>',
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="10"/><circle cx="12" cy="12" r="6"/><circle cx="12" cy="12" r="2"/></svg>',
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 2c-4 4-6 6.5-6 10a6 6 0 0 0 12 0c0-3.5-2-6-6-10z"/></svg>',
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M8 3v10m8-10v6M12 3v14m-8-6v4m16-4v2"/></svg>',
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M3 18h18M3 14h18M3 10h18M3 6h18"/></svg>',
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="10"/><path d="M12 2a15.3 15.3 0 0 1 4 10 15.3 15.3 0 0 1-4 10 15.3 15.3 0 0 1-4-10 15.3 15.3 0 0 1 4-10z"/></svg>',
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M13 10V3L4 14h7v7l9-11h-7z"/></svg>',
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="10"/><path d="M12 6v6l4 2"/></svg>'
        ];

        const MODE_DESCS = [
            'White oscilloscope-style audio waveform with peak amplitude centered.',
            'Random, physics-simulated particle explosion triggered by sound peaks.',
            'Flowing rainbow color wave traveling across the matrix.',
            'Expanding concentric circular rings reacting to audio peak amplitude.',
            'Slow moving, organic heat bubbles drifting upwards.',
            'Matrix-inspired vertical code rain with audio-modulated speeds.',
            '7-band vertical equalizer reacting to real-time frequency spectrum.',
            'Pulsing concentric tunnels reacting to bass frequency ranges.',
            'Classic 8-bit platformer character running along sound responsive terrain.',
            'Minimalist stacked square digital clock with hours on top and minutes below.'
        ];

        const FASTLED_STOPS = [
            [255, 0, 0],
            [255, 127, 0],
            [255, 255, 0],
            [0, 255, 0],
            [0, 255, 255],
            [0, 0, 255],
            [128, 0, 255],
            [255, 0, 170],
            [255, 0, 0]
        ];

        function fastledHueToRgb(hue) {
            const h = Math.max(0, Math.min(255, Number(hue) || 0));
            const scaled = (h / 256) * 8;
            const i = Math.floor(scaled);
            const t = scaled - i;
            const c0 = FASTLED_STOPS[i];
            const c1 = FASTLED_STOPS[i + 1];
            return [
                Math.round(c0[0] + (c1[0] - c0[0]) * t),
                Math.round(c0[1] + (c1[1] - c0[1]) * t),
                Math.round(c0[2] + (c1[2] - c0[2]) * t)
            ];
        }

        function fastledHueToCss(hue) {
            const [r, g, b] = fastledHueToRgb(hue);
            return `rgb(${r}, ${g}, ${b})`;
        }

        let draggingHueMode = -1;
        const lastColorInteraction = {};

        function updateCardColorVisuals(idx, fullColor, hue) {
            const toggle = document.getElementById(`mode-fc-${idx}`);
            const row = document.getElementById(`mode-hue-row-${idx}`);
            const slider = document.getElementById(`mode-hue-${idx}`);
            if (!toggle || !row || !slider) return;

            toggle.checked = fullColor;
            slider.value = hue;
            slider.disabled = fullColor;
            row.classList.toggle('disabled', fullColor);
            row.style.setProperty('--hue-color', fastledHueToCss(hue));
        }

        function syncModeColorControls(fullColors, hues, requestTime) {
            for (let i = 0; i < modesList.length; i++) {
                if (draggingHueMode === i) continue;
                if (requestTime <= (lastColorInteraction[i] || 0)) continue;
                const fc = (fullColors[i] !== undefined) ? fullColors[i] : true;
                const hue = (hues[i] !== undefined) ? hues[i] : 160;
                updateCardColorVisuals(i, fc, hue);
            }
        }

        function onModeFullColorChange(idx, fullColor) {
            lastColorInteraction[idx] = Date.now();
            const slider = document.getElementById(`mode-hue-${idx}`);
            const hue = slider ? parseInt(slider.value) : 160;
            updateCardColorVisuals(idx, fullColor, hue);
            postSettings({ colorMode: idx, fullColor });
        }

        function onModeHueInput(idx, value) {
            draggingHueMode = idx;
            const row = document.getElementById(`mode-hue-row-${idx}`);
            if (row) {
                row.style.setProperty('--hue-color', fastledHueToCss(value));
            }
        }

        function onModeHueChange(idx, value) {
            draggingHueMode = -1;
            lastColorInteraction[idx] = Date.now();
            const hue = parseInt(value);
            const row = document.getElementById(`mode-hue-row-${idx}`);
            if (row) {
                row.style.setProperty('--hue-color', fastledHueToCss(hue));
            }
            postSettings({ colorMode: idx, hue });
        }

        function buildModeCards(modes, fullColors = [], hues = []) {
            const container = document.getElementById('modes-container');
            container.innerHTML = '';
            
            modes.forEach((mode, idx) => {
                const card = document.createElement('div');
                card.className = `mode-card ${idx === activeMode ? 'active' : ''}`;
                card.onclick = () => setMode(idx);
                
                const icon = MODE_ICONS[idx] || MODE_ICONS[0];
                const desc = MODE_DESCS[idx] || 'Dynamic visual effects.';
                const isFullColor = (fullColors[idx] !== undefined) ? fullColors[idx] : true;
                const hue = (hues[idx] !== undefined) ? hues[idx] : 160;
                const cssColor = fastledHueToCss(hue);
                
                card.innerHTML = `
                    <div class="mode-header">
                        <div class="mode-icon">${icon}</div>
                        <div>
                            <div class="mode-name">${mode}</div>
                            <div class="mode-desc">${desc}</div>
                        </div>
                    </div>
                    <div class="mode-color-controls" onclick="event.stopPropagation()" onpointerdown="event.stopPropagation()">
                        <div class="color-toggle-row">
                            <label class="color-toggle-label" for="mode-fc-${idx}">Full Color</label>
                            <label class="switch switch-sm">
                                <input type="checkbox" role="switch" id="mode-fc-${idx}" ${isFullColor ? 'checked' : ''} aria-label="Full color for ${mode}" onchange="onModeFullColorChange(${idx}, this.checked)">
                                <span class="slider"></span>
                            </label>
                        </div>
                        <div class="hue-slider-row ${isFullColor ? 'disabled' : ''}" id="mode-hue-row-${idx}" style="--hue-color: ${cssColor}">
                            <span class="hue-swatch" aria-hidden="true"></span>
                            <input type="range" class="hue-slider" id="mode-hue-${idx}" min="0" max="255" value="${hue}" ${isFullColor ? 'disabled' : ''} aria-label="Hue for ${mode}" oninput="onModeHueInput(${idx}, this.value)" onchange="onModeHueChange(${idx}, this.value)">
                        </div>
                    </div>
                `;
                container.appendChild(card);
            });
        }

        async function postSettings(settings) {
            try {
                await fetch(API_SETTINGS, {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify(settings)
                });
                fetchStatus();
            } catch (err) {
                console.error('Failed to post settings:', err);
            }
        }

        let lastPowerInteraction = 0;
        let isSystemOn = true;

        let lastModeInteraction = 0;
        function setMode(idx) {
            lastModeInteraction = Date.now();
            lastTabInteraction = Date.now();
            applyTabVisuals('visualizer');
            postSettings({ mode: idx });
        }

        // --- Tabs & Lite-Brite Drawing Interface ---
        function applyTabVisuals(tabName) {
            currentTab = tabName;
            const isDrawing = (tabName === 'drawing');
            const tabViz = document.getElementById('tab-visualizer');
            const tabDraw = document.getElementById('tab-drawing');
            const panelViz = document.getElementById('panel-visualizer');
            const panelDraw = document.getElementById('panel-drawing');

            tabViz.setAttribute('aria-selected', String(!isDrawing));
            tabViz.tabIndex = isDrawing ? -1 : 0;
            tabViz.toggleAttribute('focusgroupstart', !isDrawing);

            tabDraw.setAttribute('aria-selected', String(isDrawing));
            tabDraw.tabIndex = isDrawing ? 0 : -1;
            tabDraw.toggleAttribute('focusgroupstart', isDrawing);

            panelViz.hidden = isDrawing;
            panelDraw.hidden = !isDrawing;
        }

        function onTablistKeydown(e) {
            if (e.key === 'ArrowRight' || e.key === 'ArrowLeft') {
                e.preventDefault();
                const next = document.activeElement.id === 'tab-visualizer'
                    ? document.getElementById('tab-drawing')
                    : document.getElementById('tab-visualizer');
                next.focus();
            }
        }

        function selectMainTab(tabName) {
            lastTabInteraction = Date.now();
            applyTabVisuals(tabName);
            const isDrawing = (tabName === 'drawing');
            postSettings({ drawingMode: isDrawing });
            if (isDrawing) {
                loadDrawingState();
            }
        }

        const livePixels = new Uint8Array(MATRIX_W * MATRIX_H * 3);
        let drawTool = 'draw';
        let drawColorRgb = fastledHueToRgb(128);
        let drawActiveSlot = 0;
        let isPainting = false;
        let strokeErasing = false;
        const pendingPixels = new Map();
        let pixelFlushTimer = null;

        function buildLiteBriteUI() {
            const grid = document.getElementById('litebrite-grid');
            if (!grid || grid.children.length > 0) return;

            for (let p = 0; p < MATRIX_W * MATRIX_H; p++) {
                const peg = document.createElement('div');
                peg.className = 'led-peg';
                peg.dataset.idx = String(p);
                grid.appendChild(peg);
            }

            grid.addEventListener('pointerdown', (e) => {
                const peg = e.target.closest('.led-peg');
                if (!peg) return;
                e.preventDefault();
                grid.setPointerCapture(e.pointerId);
                isPainting = true;
                const idx = parseInt(peg.dataset.idx, 10);
                if (drawTool === 'erase') {
                    strokeErasing = true;
                } else {
                    const base = idx * 3;
                    const sameColor = (
                        livePixels[base] === drawColorRgb[0] &&
                        livePixels[base + 1] === drawColorRgb[1] &&
                        livePixels[base + 2] === drawColorRgb[2]
                    );
                    strokeErasing = sameColor;
                }
                applyStrokeToPixel(idx);
            });

            grid.addEventListener('pointermove', (e) => {
                if (!isPainting) return;
                const el = document.elementFromPoint(e.clientX, e.clientY);
                const peg = el ? el.closest('.led-peg') : null;
                if (!peg) return;
                applyStrokeToPixel(parseInt(peg.dataset.idx, 10));
            });

            const finishStroke = () => {
                if (!isPainting) return;
                isPainting = false;
                flushPendingPixels();
            };
            grid.addEventListener('pointerup', finishStroke);
            grid.addEventListener('pointercancel', finishStroke);

            const slotsGrid = document.getElementById('slots-grid');
            slotsGrid.innerHTML = '';
            for (let s = 0; s < NUM_SLOTS; s++) {
                const btn = document.createElement('button');
                btn.type = 'button';
                btn.className = `slot-card ${s === drawActiveSlot ? 'active' : ''}`;
                btn.id = `slot-card-${s}`;
                btn.onclick = () => loadDrawingSlot(s);
                btn.innerHTML = `
                    <canvas class="slot-thumb" id="slot-thumb-${s}" width="${MATRIX_W}" height="${MATRIX_H}"></canvas>
                    <span class="slot-label">Slot ${s + 1}</span>
                `;
                slotsGrid.appendChild(btn);
            }
        }

        function updatePegVisual(idx) {
            const grid = document.getElementById('litebrite-grid');
            if (!grid || !grid.children[idx]) return;
            const peg = grid.children[idx];
            const r = livePixels[idx * 3];
            const g = livePixels[idx * 3 + 1];
            const b = livePixels[idx * 3 + 2];
            if (r === 0 && g === 0 && b === 0) {
                peg.classList.remove('lit');
                peg.style.removeProperty('--peg-color');
            } else {
                peg.style.setProperty('--peg-color', `rgb(${r}, ${g}, ${b})`);
                peg.classList.add('lit');
            }
        }

        function applyStrokeToPixel(idx) {
            const r = strokeErasing ? 0 : drawColorRgb[0];
            const g = strokeErasing ? 0 : drawColorRgb[1];
            const b = strokeErasing ? 0 : drawColorRgb[2];
            const base = idx * 3;
            if (livePixels[base] === r && livePixels[base + 1] === g && livePixels[base + 2] === b) {
                return;
            }
            livePixels[base] = r;
            livePixels[base + 1] = g;
            livePixels[base + 2] = b;
            updatePegVisual(idx);
            pendingPixels.set(idx, [idx, r, g, b]);
            if (!pixelFlushTimer) {
                pixelFlushTimer = setTimeout(flushPendingPixels, 55);
            }
        }

        async function flushPendingPixels() {
            if (pixelFlushTimer) {
                clearTimeout(pixelFlushTimer);
                pixelFlushTimer = null;
            }
            if (pendingPixels.size === 0) return;
            const batch = Array.from(pendingPixels.values());
            pendingPixels.clear();
            try {
                await fetch('/api/drawing/pixels', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify({ p: batch })
                });
            } catch (err) {
                console.error('Failed to send drawing pixels:', err);
            }
        }

        function updateDrawColorUI(rgb, label) {
            drawColorRgb = rgb;
            const css = `rgb(${rgb[0]}, ${rgb[1]}, ${rgb[2]})`;
            const wrapper = document.getElementById('draw-hue-wrapper');
            if (wrapper) {
                wrapper.style.setProperty('--draw-color', css);
                wrapper.style.setProperty('--hue-color', css);
            }
            const lbl = document.getElementById('draw-color-label');
            if (lbl) lbl.innerText = label;
            setDrawTool('draw');
        }

        function hueName(h) {
            if (h < 18 || h >= 242) return 'Red';
            if (h < 48) return 'Orange';
            if (h < 80) return 'Yellow';
            if (h < 114) return 'Green';
            if (h < 145) return 'Cyan';
            if (h < 178) return 'Blue';
            if (h < 210) return 'Purple';
            return 'Pink';
        }

        function clearPresetHighlights() {
            document.querySelectorAll('.peg-preset').forEach(b => b.classList.remove('active'));
        }

        function onDrawHueInput(val) {
            const h = parseInt(val, 10);
            clearPresetHighlights();
            updateDrawColorUI(fastledHueToRgb(h), `${hueName(h)} (${h})`);
        }

        function selectDrawHue(h) {
            const slider = document.getElementById('draw-hue-slider');
            if (slider) slider.value = h;
            clearPresetHighlights();
            const presets = document.querySelectorAll('.peg-preset');
            const presetIdx = Math.round(h / 32);
            if (presets[presetIdx]) presets[presetIdx].classList.add('active');
            updateDrawColorUI(fastledHueToRgb(h), hueName(h));
        }

        function selectDrawWhite() {
            clearPresetHighlights();
            const presets = document.querySelectorAll('.peg-preset');
            if (presets[8]) presets[8].classList.add('active');
            updateDrawColorUI([255, 255, 255], 'White');
        }

        function setDrawTool(tool) {
            drawTool = tool;
            const btnDraw = document.getElementById('tool-draw');
            const btnErase = document.getElementById('tool-erase');
            if (btnDraw) btnDraw.classList.toggle('active', tool === 'draw');
            if (btnErase) btnErase.classList.toggle('active', tool === 'erase');
        }

        function applyHexToLiveCanvas(hex) {
            if (!hex || hex.length < MATRIX_W * MATRIX_H * 6) return;
            for (let p = 0; p < MATRIX_W * MATRIX_H; p++) {
                const off = p * 6;
                livePixels[p * 3]     = parseInt(hex.slice(off, off + 2), 16);
                livePixels[p * 3 + 1] = parseInt(hex.slice(off + 2, off + 4), 16);
                livePixels[p * 3 + 2] = parseInt(hex.slice(off + 4, off + 6), 16);
                updatePegVisual(p);
            }
        }

        function renderThumbFromHex(slot, hex) {
            const canvas = document.getElementById(`slot-thumb-${slot}`);
            if (!canvas) return;
            const ctx = canvas.getContext('2d');
            ctx.fillStyle = '#060911';
            ctx.fillRect(0, 0, MATRIX_W, MATRIX_H);
            if (!hex || hex.length < MATRIX_W * MATRIX_H * 6) return;
            for (let row = 0; row < MATRIX_H; row++) {
                for (let col = 0; col < MATRIX_W; col++) {
                    const p = row * MATRIX_W + col;
                    const off = p * 6;
                    const r = parseInt(hex.slice(off, off + 2), 16);
                    const g = parseInt(hex.slice(off + 2, off + 4), 16);
                    const b = parseInt(hex.slice(off + 4, off + 6), 16);
                    if (r || g || b) {
                        ctx.fillStyle = `rgb(${r},${g},${b})`;
                        ctx.fillRect(col, row, 1, 1);
                    }
                }
            }
        }

        function renderThumbFromLive(slot) {
            const canvas = document.getElementById(`slot-thumb-${slot}`);
            if (!canvas) return;
            const ctx = canvas.getContext('2d');
            ctx.fillStyle = '#060911';
            ctx.fillRect(0, 0, MATRIX_W, MATRIX_H);
            for (let row = 0; row < MATRIX_H; row++) {
                for (let col = 0; col < MATRIX_W; col++) {
                    const base = (row * MATRIX_W + col) * 3;
                    const r = livePixels[base], g = livePixels[base + 1], b = livePixels[base + 2];
                    if (r || g || b) {
                        ctx.fillStyle = `rgb(${r},${g},${b})`;
                        ctx.fillRect(col, row, 1, 1);
                    }
                }
            }
        }

        function setActiveSlotUI(slot) {
            drawActiveSlot = slot;
            for (let s = 0; s < NUM_SLOTS; s++) {
                const card = document.getElementById(`slot-card-${s}`);
                if (card) card.classList.toggle('active', s === slot);
            }
            const lbl = document.getElementById('active-slot-label');
            if (lbl) lbl.innerText = `Slot ${slot + 1}`;
            const btn = document.getElementById('save-slot-btn');
            if (btn) btn.innerText = `Save to Slot ${slot + 1}`;
        }

        async function loadDrawingState() {
            buildLiteBriteUI();
            try {
                const res = await fetch('/api/drawing');
                if (!res.ok) return;
                const data = await res.json();
                drawingInitialized = true;
                setActiveSlotUI(data.activeSlot || 0);
                if (data.canvas) applyHexToLiveCanvas(data.canvas);
                if (data.slots) {
                    data.slots.forEach((hex, s) => renderThumbFromHex(s, hex));
                }
            } catch (err) {
                console.error('Failed to load drawing state:', err);
            }
        }

        async function clearDrawingCanvas() {
            pendingPixels.clear();
            livePixels.fill(0);
            for (let p = 0; p < MATRIX_W * MATRIX_H; p++) updatePegVisual(p);
            try {
                await fetch('/api/drawing/clear', { method: 'POST' });
            } catch (err) {
                console.error('Failed to clear canvas:', err);
            }
        }

        async function saveCurrentDrawing() {
            await flushPendingPixels();
            const feedback = document.getElementById('save-feedback');
            try {
                const res = await fetch('/api/drawing/save', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify({ slot: drawActiveSlot })
                });
                if (res.ok) {
                    renderThumbFromLive(drawActiveSlot);
                    if (feedback) {
                        feedback.innerText = `Saved to Slot ${drawActiveSlot + 1}!`;
                        setTimeout(() => { feedback.innerText = ''; }, 2000);
                    }
                }
            } catch (err) {
                console.error('Failed to save drawing:', err);
            }
        }

        async function loadDrawingSlot(slot) {
            await flushPendingPixels();
            setActiveSlotUI(slot);
            try {
                const res = await fetch('/api/drawing/load', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify({ slot })
                });
                if (!res.ok) return;
                const data = await res.json();
                if (data.canvas) applyHexToLiveCanvas(data.canvas);
                fetchStatus();
            } catch (err) {
                console.error('Failed to load slot:', err);
            }
        }

        buildLiteBriteUI();

        let isDraggingBrightness = false;
        let lastBrightnessInteraction = 0;
        
        function onBrightnessInput(value) {
            isDraggingBrightness = true;
            const pct = Math.round((value * 100) / 255);
            document.getElementById('brightness-val').innerText = `${pct}%`;
            document.getElementById('info-brightness').innerText = `${pct}%`;
        }
        
        function onBrightnessChange(value) {
            isDraggingBrightness = false;
            lastBrightnessInteraction = Date.now();
            postSettings({ brightness: parseInt(value) });
        }

        let isDraggingGain = false;
        let lastGainInteraction = 0;
        
        function onGainInput(value) {
            isDraggingGain = true;
            const valNum = parseFloat(value).toFixed(1);
            document.getElementById('gain-val').innerText = `${valNum}x`;
            document.getElementById('info-gain').innerText = `${valNum}x`;
        }
        
        function onGainChange(value) {
            isDraggingGain = false;
            lastGainInteraction = Date.now();
            postSettings({ gain: parseFloat(value) });
        }

        let lastAutoCycleInteraction = 0;

        function toggleAutoCycle(enabled) {
            lastAutoCycleInteraction = Date.now();
            postSettings({ autoCycle: enabled });
        }

        function updatePowerUI(on) {
            isSystemOn = on;
            const btn = document.getElementById('power-button');
            if (on) {
                btn.classList.add('on');
                document.body.classList.remove('system-off');
            } else {
                btn.classList.remove('on');
                document.body.classList.add('system-off');
            }
        }
        
        function togglePowerState() {
            const newState = !isSystemOn;
            updatePowerUI(newState);
            lastPowerInteraction = Date.now();
            postSettings({ on: newState });
        }

        fetchStatus();
        setInterval(fetchStatus, 250);
    </script>
</body>
</html>
)rawliteral";

static QueueHandle_t statusQueue = NULL;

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

    // 1. Serve root page in TCP-friendly chunks (prevents LwIP single-write stalls on large HTML)
    server.on("/", HTTP_GET, []() {
        sendChunked(200, "text/html", INDEX_HTML, strlen_P(INDEX_HTML));
    });

    // 2. Serve status JSON API
    server.on("/api/status", HTTP_GET, []() {
        DynamicJsonDocument doc(2048);
        bool isDrawing = LEDManager::isDrawingMode();
        doc["drawingMode"] = isDrawing;
        doc["activeSlot"] = DrawingManager::getActiveSlot();
        doc["mode"] = (int)LEDManager::getActiveMode();
        doc["modeName"] = isDrawing
                              ? (String("Drawing ") + String(DrawingManager::getActiveSlot() + 1))
                              : String(LEDManager::getModeName(LEDManager::getActiveMode()));
        doc["brightness"] = LEDManager::getBrightness();
        doc["gain"] = AudioProcessor::getGain();
        doc["autoCycle"] = LEDManager::getAutoCycle();
        doc["on"] = systemOn;
        doc["volume"] = AudioProcessor::getVolumeEnvelope();
        
        JsonArray modes = doc.createNestedArray("modes");
        JsonArray modeFullColors = doc.createNestedArray("modeFullColors");
        JsonArray modeHues = doc.createNestedArray("modeHues");
        for (int i = 0; i < MODE_COUNT; i++) {
            VisualizerMode m = (VisualizerMode)i;
            modes.add(LEDManager::getModeName(m));
            modeFullColors.add(LEDManager::isModeFullColor(m));
            modeHues.add(LEDManager::getModeHue(m));
        }
        
        String response;
        serializeJson(doc, response);
        server.send(200, "application/json", response);
    });

    // 3. Handle status updates API
    server.on("/api/settings", HTTP_POST, []() {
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

    // 4. Lite-Brite Drawing API Endpoints
    server.on("/api/drawing", HTTP_GET, []() {
        String response;
        response.reserve(10000);
        response += "{\"activeSlot\":";
        response += String(DrawingManager::getActiveSlot());
        response += ",\"canvas\":\"";
        appendHexBytes(response, DrawingManager::getLiveCanvas(), DRAWING_BYTES);
        response += "\",\"slots\":[";
        for (uint8_t s = 0; s < NUM_DRAWING_SLOTS; s++) {
            if (s > 0) response += ',';
            response += '"';
            appendHexBytes(response, DrawingManager::getSlotData(s), DRAWING_BYTES);
            response += '"';
        }
        response += "]}";
        sendChunked(200, "application/json", response.c_str(), response.length());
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
        response.reserve(1600);
        response += "{\"status\":\"success\",\"slot\":";
        response += String(slot);
        response += ",\"canvas\":\"";
        appendHexBytes(response, DrawingManager::getLiveCanvas(), DRAWING_BYTES);
        response += "\"}";
        sendChunked(200, "application/json", response.c_str(), response.length());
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
