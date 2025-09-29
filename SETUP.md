# ESP32-CAM Security Firmware - Quick Setup Guide

## 🚀 Quick Start (5 Minutes)

### Step 1: Hardware Setup
1. Connect ESP32-CAM to USB-TTL adapter:
   - VCC → 5V
   - GND → GND  
   - U0R → TX (USB-TTL)
   - U0T → RX (USB-TTL)
   - IO0 → GND (for programming mode)

2. Connect tamper detection wires to GPIO 13 and GPIO 14

### Step 2: Software Setup
1. Install [PlatformIO](https://platformio.org/) in VS Code
2. Open the project folder in VS Code/Windsurf
3. PlatformIO will auto-install dependencies

### Step 3: Configuration
1. Edit `src/wifi.cpp` lines 28-29:
   ```cpp
   char wifi_ssid[WIFI_SSID_MAX_LEN] = "YOUR_NETWORK_NAME";
   char wifi_password[WIFI_PASS_MAX_LEN] = "YOUR_WIFI_PASSWORD";
   ```

2. Edit `include/config.h` line 41:
   ```cpp
   #define SERVER_HOST "192.168.1.100"  // Your server IP
   ```

### Step 4: Build & Flash
1. Connect ESP32-CAM with IO0 → GND
2. In VS Code/Windsurf terminal:
   ```bash
   pio run --target upload
   ```
3. Remove IO0 → GND connection and reset

### Step 5: Test
1. Open serial monitor: `pio device monitor`
2. Device should connect to WiFi and show IP
3. Access camera stream: `http://DEVICE_IP:81/stream`
4. Test tamper detection by disconnecting GPIO 13 or 14

## 🔧 Default Configuration

### Network Endpoints
- **Stream**: `http://DEVICE_IP:81/stream` (MJPEG video)
- **Capture**: `http://DEVICE_IP:81/capture` (single frame)  
- **Status**: `http://DEVICE_IP:81/status` (JSON status)

### GPIO Assignments
- **Camera Flash**: GPIO 4
- **Tamper Pin 1**: GPIO 13
- **Tamper Pin 2**: GPIO 14
- **Status LED**: GPIO 33 (if available)

### Default Timings
- **Heartbeat**: Every 30 seconds
- **Telemetry**: Every 60 seconds
- **OTA Check**: Every 5 minutes
- **Tamper Check**: Every 1 second

## 🛡️ Security Setup

### 1. Tamper Detection
Connect wires from GPIO 13 and 14 to your enclosure:
- **Normal State**: HIGH (3.3V) with internal pullup
- **Tamper State**: LOW (0V) when wire cut/shorted
- **Safe Mode**: Automatic camera shutdown on tamper

### 2. Server Integration
Set up a simple HTTP server to receive telemetry:
```python
# Simple Python server example
from http.server import HTTPServer, BaseHTTPRequestHandler
import json

class TelemetryHandler(BaseHTTPRequestHandler):
    def do_POST(self):
        content_length = int(self.headers['Content-Length'])
        post_data = self.rfile.read(content_length)
        data = json.loads(post_data)
        print(f"Device {data['device_id']}: {data}")
        self.send_response(200)
        self.end_headers()

HTTPServer(('0.0.0.0', 8080), TelemetryHandler).serve_forever()
```

### 3. OTA Updates
The firmware checks for updates at `/api/ota/check`. Server should return:
```json
{
  "update_available": true,
  "version": "1.1.0", 
  "download_url": "http://server:8080/firmware/esp32cam-v1.1.0.bin"
}
```

## 🎥 Camera Configuration

### Resolution Options
Change in `include/config.h`:
```cpp
#define CAMERA_FRAME_SIZE FRAMESIZE_VGA     // 640x480
// Alternatives: FRAMESIZE_QVGA, FRAMESIZE_SVGA, FRAMESIZE_HD
```

### Quality Settings
```cpp
#define CAMERA_JPEG_QUALITY 12  // 0-63, lower = higher quality
```

### Frame Rate Optimization
- **Higher Quality**: Increase `CAMERA_JPEG_QUALITY` → Lower FPS
- **Higher FPS**: Decrease `CAMERA_FRAME_SIZE` → Smoother stream
- **Memory**: Enable PSRAM for better buffering

## 🌐 Network Configuration

### Static IP (Optional)
Add to `wifi_connect()` in `wifi.cpp`:
```cpp
WiFi.config(IPAddress(192,168,1,100), 
           IPAddress(192,168,1,1), 
           IPAddress(255,255,255,0));
```

### Access Point Mode
For field configuration without WiFi:
```cpp
wifi_start_ap_mode("ESP32CAM-Config", "setup123");
// Access via http://192.168.4.1
```

## 📝 Logging

### View Logs
```bash
# Real-time serial logs
pio device monitor

# Flash logs (via web interface - TODO)
# SD card logs (if enabled)
```

### Log Levels
Change in `logging.cpp`:
```cpp
log_config.level = LOG_LEVEL_DEBUG;  // More verbose
log_config.level = LOG_LEVEL_ERROR;  // Less verbose
```

## ⚡ Performance Tuning

### Memory Optimization
```cpp
// Reduce frame buffers for lower memory usage
#define CAMERA_FRAME_BUFFER_COUNT 1

// Disable features if not needed
#define CRYPTO_ENABLED false
#define FRAME_HASHING_ENABLED false
```

### Power Management
```cpp
// Reduce WiFi power for battery operation
WiFi.setSleep(true);
WiFi.setTxPower(WIFI_POWER_11dBm);  // Lower power
```

### CPU Optimization
```cpp
// Adjust task priorities in config.h
#define CAMERA_TASK_PRIORITY 5     // Highest priority
#define TAMPER_TASK_PRIORITY 6     // Critical security
#define WIFI_TASK_PRIORITY 3       // Medium priority
```

## 🚨 Troubleshooting

### Camera Won't Initialize
1. Check power supply (5V, 2A minimum)
2. Verify camera ribbon cable connection
3. Try different frame size settings
4. Check for PSRAM detection in serial output

### WiFi Connection Issues
1. Ensure 2.4GHz network (ESP32 doesn't support 5GHz)
2. Check signal strength and range
3. Verify credentials are correct
4. Try connecting to phone hotspot first

### Streaming Problems
1. Check available memory in serial output
2. Reduce frame size or quality
3. Verify network bandwidth
4. Test with single client first

### Tamper Detection Issues
1. Verify GPIO connections (13, 14)
2. Check pullup resistor configuration
3. Test with multimeter (should read 3.3V normally)
4. Adjust debounce settings if needed

### OTA Update Failures
1. Verify server endpoint is accessible
2. Check firmware size (must fit in flash)
3. Ensure stable power during update
4. Monitor serial output for error details

## 🎯 Production Deployment

### Security Hardening
1. Change default WiFi credentials
2. Use HTTPS for all server communication
3. Implement proper authentication tokens
4. Regular firmware updates
5. Physical tamper protection

### Monitoring Setup
1. Centralized logging server
2. Device health dashboards  
3. Alert systems for tamper events
4. Automated firmware update deployment
5. Network monitoring and intrusion detection

### Maintenance Schedule
- **Daily**: Check device connectivity and health
- **Weekly**: Review tamper events and logs
- **Monthly**: Update firmware and configurations
- **Quarterly**: Physical inspection and cleaning

---

🎉 **Your ESP32-CAM Security System is ready!**

For advanced configuration and customization, refer to the full README.md and inline code documentation.
