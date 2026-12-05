import gzip
import os
import socket
from os.path import exists, getmtime, join

# SCons variables dynamically injected at runtime by PlatformIO
Import = globals().get("Import")
env = globals().get("env")

Import("env")

def get_local_ip(target_ip):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect((target_ip, 1))
        ip = s.getsockname()[0]
    except Exception:
        ip = '0.0.0.0'
    finally:
        s.close()
    return ip

# Locate .env file in the project directory
env_file = join(env.get("PROJECT_DIR"), ".env")

if exists(env_file):
    print(f"--- load_env.py: Loading environment variables from {env_file} ---")
    with open(env_file) as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#") and "=" in line:
                key, val = line.split("=", 1)
                key = key.strip()
                val = val.strip().strip('"').strip("'")
                # Add to os.environ so PlatformIO and child processes can see it
                if key not in os.environ:
                    os.environ[key] = val

# Inject env variables as C++ Preprocessor Macros
for key in ["WIFI_SSID", "WIFI_PASS", "DEVICE_IP", "TIMEZONE_POSIX"]:
    if key in os.environ:
        env.Append(CPPDEFINES=[(key, env.StringifyMacro(os.environ[key]))])
    else:
        if key not in ("DEVICE_IP", "TIMEZONE_POSIX"):
            print(f"--- load_env.py WARNING: {key} not found in environment or .env file ---")

# Auto-generate gzipped Web UI header from web_ui/index.html
web_ui_src = join(env.get("PROJECT_DIR"), "web_ui", "index.html")
web_ui_hdr = join(env.get("PROJECT_DIR"), "include", "web_ui_gz.h")
if exists(web_ui_src):
    if not exists(web_ui_hdr) or getmtime(web_ui_src) > getmtime(web_ui_hdr):
        raw_html = open(web_ui_src, "rb").read()
        gz_bytes = gzip.compress(raw_html, compresslevel=9)
        hex_lines = []
        for i in range(0, len(gz_bytes), 16):
            chunk = gz_bytes[i:i + 16]
            hex_lines.append("    " + ", ".join(f"0x{b:02x}" for b in chunk))
        header_content = (
            "#ifndef WEB_UI_GZ_H\n"
            "#define WEB_UI_GZ_H\n\n"
            "#include <Arduino.h>\n\n"
            f"static const size_t INDEX_HTML_GZ_LEN = {len(gz_bytes)};\n"
            "static const uint8_t INDEX_HTML_GZ[] PROGMEM = {\n"
            + ",\n".join(hex_lines)
            + "\n};\n\n"
            "#endif // WEB_UI_GZ_H\n"
        )
        with open(web_ui_hdr, "w") as out_f:
            out_f.write(header_content)
        print(f"--- load_env.py: Gzipped web_ui/index.html ({len(raw_html)} -> {len(gz_bytes)} bytes) ---")

# Handle OTA specific environment updates
if env.get("UPLOAD_PROTOCOL") == "espota":
    device_ip = os.environ.get("DEVICE_IP")
    if device_ip:
        print(f"--- load_env.py: Overriding UPLOAD_PORT with DEVICE_IP={device_ip} ---")
        env.Replace(UPLOAD_PORT=device_ip)

    target_ip = env.get("UPLOAD_PORT")
    if target_ip and not target_ip.startswith("/") and not target_ip.startswith("COM"):
        local_ip = get_local_ip(target_ip)
        if local_ip != '0.0.0.0':
            print(f"--- load_env.py: Auto-detected host IP for OTA: {local_ip} ---")
            env.Append(UPLOAD_FLAGS=["--host_ip", local_ip, "--timeout", "30"])
        else:
            env.Append(UPLOAD_FLAGS=["--timeout", "30"])
