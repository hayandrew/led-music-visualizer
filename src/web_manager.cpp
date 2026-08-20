#include "web_manager.h"
#include "project_config.h"
#include "led_manager.h"
#include "audio_processor.h"
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <FastLED.h>

namespace WebManager {

struct LightState {
    bool on = true;
    uint8_t bri = 255;
    float x = 0.458f;
    float y = 0.410f;
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
};

static LightState lightState;
static WebServer server(80);
static bool newCommandReceived = false;
static IPAddress diyHueBridgeIp;

// Color space conversion helper functions
static void convertXyToRgb(float x, float y, uint8_t bri, uint8_t& r_out, uint8_t& g_out, uint8_t& b_out) {
    if (bri < 5) bri = 5;
    
    // CIE xyY to XYZ
    float Y = (float)bri / 255.0f;
    float X = 0.0f;
    float Z = 0.0f;
    
    if (y > 0.0f) {
        X = (Y / y) * x;
        Z = (Y / y) * (1.0f - x - y);
    }
    
    // sRGB D65 conversion matrix
    float r = X * 3.2406f - Y * 1.5372f - Z * 0.4986f;
    float g = -X * 0.9689f + Y * 1.8758f + Z * 0.0415f;
    float b = X * 0.0557f - Y * 0.2040f + Z * 1.0570f;
    
    // Clip values to 0.0 - 1.0 range
    if (r < 0.0f) r = 0.0f; else if (r > 1.0f) r = 1.0f;
    if (g < 0.0f) g = 0.0f; else if (g > 1.0f) g = 1.0f;
    if (b < 0.0f) b = 0.0f; else if (b > 1.0f) b = 1.0f;
    
    // Gamma correction
    r = (r <= 0.0031308f) ? 12.92f * r : 1.055f * pow(r, 1.0f / 2.4f) - 0.055f;
    g = (g <= 0.0031308f) ? 12.92f * g : 1.055f * pow(g, 1.0f / 2.4f) - 0.055f;
    b = (b <= 0.0031308f) ? 12.92f * b : 1.055f * pow(b, 1.0f / 2.4f) - 0.055f;
    
    r_out = (uint8_t)(r * 255.0f);
    g_out = (uint8_t)(g * 255.0f);
    b_out = (uint8_t)(b * 255.0f);
}

static CRGB convertCtToRgb(uint16_t mireds) {
    float factor = (float)(mireds - 153) / (500 - 153);
    if (factor < 0.0f) factor = 0.0f;
    if (factor > 1.0f) factor = 1.0f;
    
    uint8_t r = 255;
    uint8_t g = 255 - (uint8_t)(factor * 75);
    uint8_t b = 255 - (uint8_t)(factor * 150);
    return CRGB(r, g, b);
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

        .segmented-control {
            display: flex;
            background: rgba(0, 0, 0, 0.25);
            border: 1px solid rgba(255, 255, 255, 0.05);
            border-radius: 12px;
            padding: 4px;
            width: 100%;
        }

        .segment-btn {
            flex: 1;
            background: none;
            border: none;
            color: var(--text-muted);
            padding: 12px;
            font-size: 0.95rem;
            font-weight: 600;
            border-radius: 8px;
            cursor: pointer;
            transition: all 0.2s ease;
        }

        .segment-btn:hover {
            color: var(--text-main);
        }

        .segment-btn.active {
            background: rgba(255, 255, 255, 0.06);
            color: var(--text-main);
            box-shadow: 0 4px 12px rgba(0, 0, 0, 0.15);
            border: 1px solid rgba(255, 255, 255, 0.05);
        }

        .segment-btn.active[data-source="Sound"] {
            border-color: rgba(var(--accent-secondary-rgb), 0.3);
            box-shadow: 0 0 15px rgba(var(--accent-secondary-rgb), 0.15);
            color: var(--accent-secondary);
        }

        .segment-btn.active[data-source="WiFi"] {
            border-color: rgba(var(--accent-primary-rgb), 0.3);
            box-shadow: 0 0 15px rgba(var(--accent-primary-rgb), 0.15);
            color: var(--accent-primary);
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

        .modes-grid {
            display: grid;
            grid-template-columns: repeat(auto-fill, minmax(180px, 1fr));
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
            gap: 10px;
            transition: all 0.2s cubic-bezier(0.4, 0, 0.2, 1);
            position: relative;
            overflow: hidden;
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
            grid-template-columns: 1.4fr 1fr;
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
                <span class="label">Source</span>
                <span id="info-source" class="val">Sound</span>
            </div>
            <div class="status-item">
                <span class="label">Brightness</span>
                <span id="info-brightness" class="val">8%</span>
            </div>
            <div class="status-item">
                <span class="label">Visualizer</span>
                <span id="info-mode" class="val">White Waveform</span>
            </div>
            <div class="status-item">
                <span class="label">Mic Gain</span>
                <span id="info-gain" class="val">0.7x</span>
            </div>
        </div>
    </header>

    <div class="container">

        <div class="card controls-section">
            <div class="control-row">
                <div class="control-label">Source</div>
                <div class="segmented-control">
                    <button class="segment-btn active" data-source="Sound" onclick="setSource('Sound')">Sound Reactive</button>
                    <button class="segment-btn" data-source="WiFi" onclick="setSource('WiFi')">Wi-Fi (diyHue)</button>
                </div>
            </div>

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
            <h2 class="modes-title">Visualizer</h2>
            <div class="modes-grid" id="modes-container">
                <!-- Modes dynamically injected -->
            </div>
        </div>

        <footer>
            AURORA LED Matrix Visualizer &copy; 2026. Wireless API Panel.
        </footer>
    </div>

    <script>
        const API_STATUS = '/api/status';
        const API_SETTINGS = '/api/settings';

        let modesList = [];
        let activeMode = 0;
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
            const src = data.source;
            
            if (requestTime > lastSourceInteraction) {
                document.querySelectorAll('.segment-btn').forEach(btn => {
                    btn.classList.toggle('active', btn.getAttribute('data-source') === src);
                });
            }

            const isSound = (src === 'Sound');
            document.getElementById('gain-container').style.opacity = isSound ? '1' : '0.4';
            document.getElementById('gain').disabled = !isSound;
            document.getElementById('autocycle-container').style.opacity = isSound ? '1' : '0.4';
            document.getElementById('auto-cycle').disabled = !isSound;
            document.getElementById('modes-panel').style.opacity = isSound ? '1' : '0.4';

            document.getElementById('info-source').innerText = src === 'Sound' ? 'Sound Reactive' : 'Wi-Fi (diyHue)';
            
            if (requestTime > lastModeInteraction) {
                activeMode = data.mode;
                document.getElementById('info-mode').innerText = data.modeName;
                document.querySelectorAll('.mode-card').forEach((card, idx) => {
                    card.classList.toggle('active', idx === activeMode);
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
                buildModeCards(data.modes);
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
            '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M13 10V3L4 14h7v7l9-11h-7z"/></svg>'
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
            'Classic 8-bit platformer character running along sound responsive terrain.'
        ];

        function buildModeCards(modes) {
            const container = document.getElementById('modes-container');
            container.innerHTML = '';
            
            modes.forEach((mode, idx) => {
                const card = document.createElement('div');
                card.className = `mode-card ${idx === activeMode ? 'active' : ''}`;
                card.onclick = () => setMode(idx);
                
                const icon = MODE_ICONS[idx] || MODE_ICONS[0];
                const desc = MODE_DESCS[idx] || 'Dynamic visual effects.';
                
                card.innerHTML = `
                    <div class="mode-icon">${icon}</div>
                    <div>
                        <div class="mode-name">${mode}</div>
                        <div class="mode-desc">${desc}</div>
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

        let lastSourceInteraction = 0;
        let lastPowerInteraction = 0;
        let isSystemOn = true;

        function setSource(source) {
            lastSourceInteraction = Date.now();
            
            document.querySelectorAll('.segment-btn').forEach(btn => {
                btn.classList.toggle('active', btn.getAttribute('data-source') === source);
            });
            
            postSettings({ source });
        }

        let lastModeInteraction = 0;
        function setMode(idx) {
            lastModeInteraction = Date.now();
            postSettings({ mode: idx });
        }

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

    // 1. Serve root page
    server.on("/", HTTP_GET, []() {
        server.send_P(200, "text/html", INDEX_HTML);
    });

    // 2. Serve status JSON API
    server.on("/api/status", HTTP_GET, []() {
        DynamicJsonDocument doc(1024);
        doc["source"] = (LEDManager::getSource() == SOURCE_SOUND) ? "Sound" : "WiFi";
        doc["mode"] = (int)LEDManager::getActiveMode();
        doc["modeName"] = LEDManager::getModeName(LEDManager::getActiveMode());
        doc["brightness"] = LEDManager::getBrightness();
        doc["gain"] = AudioProcessor::getGain();
        doc["autoCycle"] = LEDManager::getAutoCycle();
        doc["on"] = lightState.on;
        doc["volume"] = AudioProcessor::getVolumeEnvelope();
        
        JsonArray modes = doc.createNestedArray("modes");
        for (int i = 0; i < MODE_COUNT; i++) {
            modes.add(LEDManager::getModeName((VisualizerMode)i));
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
            if (onVal != lightState.on) {
                lightState.on = onVal;
                newCommandReceived = true;
            }
        }
        if (doc.containsKey("source")) {
            String srcStr = doc["source"];
            if (srcStr == "Sound") {
                LEDManager::setSource(SOURCE_SOUND);
            } else if (srcStr == "WiFi") {
                LEDManager::setSource(SOURCE_WIFI);
            }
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

        server.send(200, "application/json", "{\"status\":\"success\"}");
        pushStatusToRemote();
    });

    // -- diyHue Discovery Endpoint --
    server.on("/detect", HTTP_GET, []() {
        diyHueBridgeIp = server.client().remoteIP();
        Serial.printf("[WebManager] Captured diyHue bridge IP: %s\n", diyHueBridgeIp.toString().c_str());
        DynamicJsonDocument doc(512);
        doc["name"] = "ESP32-C3 LED Matrix";
        doc["protocol"] = "native_single";
        doc["modelid"] = "LST002";
        doc["type"] = "strip";
        doc["mac"] = WiFi.macAddress();
        doc["version"] = 1.0f;
        
        String response;
        serializeJson(doc, response);
        server.send(200, "application/json", response);
        Serial.println("[WebManager] diyHue discovery scan received.");
    });
    
    // -- diyHue State Query Endpoint --
    server.on("/state", HTTP_GET, []() {
        diyHueBridgeIp = server.client().remoteIP();
        DynamicJsonDocument doc(512);
        doc["on"] = lightState.on;
        doc["bri"] = lightState.bri;
        doc["colormode"] = "xy";
        JsonArray xy = doc.createNestedArray("xy");
        xy.add(lightState.x);
        xy.add(lightState.y);
        
        String response;
        serializeJson(doc, response);
        server.send(200, "application/json", response);
    });
    
    // -- diyHue State Control Handlers --
    auto handlePutState = []() {
        diyHueBridgeIp = server.client().remoteIP();
        String body = server.arg("plain");
        DynamicJsonDocument doc(1024);
        DeserializationError error = deserializeJson(doc, body);
        
        if (error) {
            server.send(400, "text/plain", "Invalid JSON body");
            Serial.printf("[WebManager] diyHue JSON parse error: %s\n", error.c_str());
            return;
        }
        
        Serial.printf("[WebManager] diyHue State update: %s\n", body.c_str());
        
        bool changed = false;
        
        if (doc.containsKey("on")) {
            bool val = doc["on"];
            if (val != lightState.on) {
                lightState.on = val;
                changed = true;
            }
        }
        if (doc.containsKey("bri")) {
            uint8_t val = doc["bri"];
            if (val != lightState.bri) {
                lightState.bri = val;
                changed = true;
            }
        }
        
        if (doc.containsKey("xy")) {
            float valX = doc["xy"][0];
            float valY = doc["xy"][1];
            if (valX != lightState.x || valY != lightState.y) {
                lightState.x = valX;
                lightState.y = valY;
                convertXyToRgb(lightState.x, lightState.y, lightState.bri, lightState.r, lightState.g, lightState.b);
                changed = true;
            }
        } else if (doc.containsKey("hue") && doc.containsKey("sat")) {
            uint16_t h = doc["hue"];
            uint8_t s = doc["sat"];
            uint8_t fastled_hue = (uint32_t)h * 255 / 65535;
            CHSV hsv(fastled_hue, s, lightState.bri);
            CRGB rgb;
            hsv2rgb_rainbow(hsv, rgb);
            if (rgb.r != lightState.r || rgb.g != lightState.g || rgb.b != lightState.b) {
                lightState.r = rgb.r;
                lightState.g = rgb.g;
                lightState.b = rgb.b;
                changed = true;
            }
        } else if (doc.containsKey("ct")) {
            uint16_t ct = doc["ct"];
            CRGB rgb = convertCtToRgb(ct);
            uint8_t r_target = (rgb.r * lightState.bri) / 255;
            uint8_t g_target = (rgb.g * lightState.bri) / 255;
            uint8_t b_target = (rgb.b * lightState.bri) / 255;
            if (r_target != lightState.r || g_target != lightState.g || b_target != lightState.b) {
                lightState.r = r_target;
                lightState.g = g_target;
                lightState.b = b_target;
                changed = true;
            }
        } else {
            uint8_t r_target, g_target, b_target;
            convertXyToRgb(lightState.x, lightState.y, lightState.bri, r_target, g_target, b_target);
            if (r_target != lightState.r || g_target != lightState.g || b_target != lightState.b) {
                lightState.r = r_target;
                lightState.g = g_target;
                lightState.b = b_target;
                changed = true;
            }
        }
        
        Serial.printf("[WebManager] diyHue Parsed RGB color: R=%d, G=%d, B=%d (changed: %d)\n", 
                      lightState.r, lightState.g, lightState.b, (int)changed);
        
        if (changed) {
            newCommandReceived = true;
        }
        server.send(200, "application/json", "{\"status\":\"success\"}");
        pushStatusToRemote();
    };
    
    server.on("/state", HTTP_PUT, handlePutState);
    server.on("/state", HTTP_POST, handlePutState);
    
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
    return lightState.on;
}

void setOn(bool on) {
    if (lightState.on != on) {
        lightState.on = on;
        newCommandReceived = true;
    }
}

void getRgbColor(uint8_t& r, uint8_t& g, uint8_t& b) {
    r = lightState.r;
    g = lightState.g;
    b = lightState.b;
}

uint8_t getBrightness() {
    return lightState.bri;
}

bool hasNewCommand() {
    return newCommandReceived;
}

void clearNewCommand() {
    newCommandReceived = false;
}

void pushStatusToRemote() {
    if (WiFi.status() != WL_CONNECTED || statusQueue == NULL) {
        return;
    }
    
    DynamicJsonDocument doc(512);
    doc["source"] = (LEDManager::getSource() == SOURCE_SOUND) ? "Sound" : "WiFi";
    doc["mode"] = (int)LEDManager::getActiveMode();
    doc["brightness"] = LEDManager::getBrightness();
    doc["gain"] = AudioProcessor::getGain();
    doc["autoCycle"] = LEDManager::getAutoCycle();
    doc["on"] = lightState.on;
    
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

void syncStateWithDiyHue() {
    if (diyHueBridgeIp == INADDR_NONE || diyHueBridgeIp == IPAddress(0, 0, 0, 0)) {
        Serial.println("[WebManager] diyHue bridge IP not known yet. Cannot pull state.");
        return;
    }
    
    Serial.printf("[WebManager] Requesting state from diyHue bridge: %s...\n", diyHueBridgeIp.toString().c_str());
    
    HTTPClient http;
    String url = "http://" + diyHueBridgeIp.toString() + "/api/diyhue/lights";
    http.setTimeout(1500); // 1.5s timeout
    http.begin(url);
    
    int httpCode = http.GET();
    if (httpCode == HTTP_CODE_OK) {
        String payload = http.getString();
        DynamicJsonDocument doc(8192); // Lights list can be large, allocate enough memory
        DeserializationError error = deserializeJson(doc, payload);
        if (!error) {
            JsonObject root = doc.as<JsonObject>();
            String myMac = WiFi.macAddress();
            myMac.replace(":", "");
            myMac.toLowerCase();
            
            bool found = false;
            for (JsonPair kv : root) {
                JsonObject light = kv.value().as<JsonObject>();
                if (light.containsKey("uniqueid")) {
                    String uid = light["uniqueid"].as<String>();
                    uid.replace(":", "");
                    uid.toLowerCase();
                    if (uid.indexOf(myMac) >= 0) {
                        // Found our light!
                        JsonObject state = light["state"].as<JsonObject>();
                        if (state.containsKey("on")) {
                            lightState.on = state["on"];
                        }
                        if (state.containsKey("bri")) {
                            lightState.bri = state["bri"];
                        }
                        if (state.containsKey("xy")) {
                            lightState.x = state["xy"][0];
                            lightState.y = state["xy"][1];
                            convertXyToRgb(lightState.x, lightState.y, lightState.bri, lightState.r, lightState.g, lightState.b);
                        }
                        Serial.printf("[WebManager] Synced state from diyHue: On=%d, Bri=%d, R=%d, G=%d, B=%d\n",
                                      lightState.on, lightState.bri, lightState.r, lightState.g, lightState.b);
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                Serial.println("[WebManager] My MAC not found in diyHue lights list.");
            }
        } else {
            Serial.printf("[WebManager] Failed to parse diyHue lights JSON: %s\n", error.c_str());
        }
    } else {
        Serial.printf("[WebManager] HTTP GET to diyHue failed, code: %d, error: %s\n", 
                      httpCode, http.errorToString(httpCode).c_str());
    }
    http.end();
}

} // namespace WebManager
