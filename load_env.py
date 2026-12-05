import os
import socket
from os.path import exists, join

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
