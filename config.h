#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// ========================================
// GENERAL CONFIGURATION
// ========================================
#define FIRMWARE_VERSION "1.0.0"
#define DEVICE_ID_PREFIX "ESP32CAM"

// Debug configuration
#define DEBUG_ENABLED 1
#if DEBUG_ENABLED
    #define DEBUG_PRINT(x) Serial.print(x)
    #define DEBUG_PRINTLN(x) Serial.println(x)
    #define DEBUG_PRINTF(format, ...) Serial.printf(format, ##__VA_ARGS__)
#else
    #define DEBUG_PRINT(x)
    #define DEBUG_PRINTLN(x)
    #define DEBUG_PRINTF(format, ...)
#endif

// ========================================
// TIMING CONFIGURATION
// ========================================
#define HEARTBEAT_INTERVAL_MS       30000    // 30 seconds
#define OTA_CHECK_INTERVAL_MS       300000   // 5 minutes
#define TELEMETRY_INTERVAL_MS       60000    // 1 minute
#define TAMPER_CHECK_INTERVAL_MS    1000     // 1 second
#define WATCHDOG_TIMEOUT_MS         30000    // 30 seconds

// ========================================
// CAMERA CONFIGURATION
// ========================================
#define CAMERA_FRAME_SIZE           FRAMESIZE_VGA  // 640x480
#define CAMERA_JPEG_QUALITY         12             // 0-63, lower means higher quality
#define CAMERA_FRAME_BUFFER_COUNT   2
#define CAMERA_GRAB_MODE           CAMERA_GRAB_WHEN_EMPTY

// ========================================
// WIFI CONFIGURATION
// ========================================
#define WIFI_SSID_MAX_LEN          32
#define WIFI_PASS_MAX_LEN          64
#define WIFI_TIMEOUT_MS            20000     // 20 seconds connection timeout
#define WIFI_RETRY_ATTEMPTS        3
#define WIFI_RETRY_DELAY_MS        5000     // 5 seconds between retries

// ========================================
// SERVER CONFIGURATION  
// ========================================
#define SERVER_HOST               "10.202.69.62"  // Replace with your server
#define SERVER_PORT               8080
#define SERVER_HEARTBEAT_ENDPOINT "/api/heartbeat"
#define SERVER_TELEMETRY_ENDPOINT "/api/telemetry"
#define SERVER_OTA_ENDPOINT       "/api/ota/check"
#define SERVER_STREAM_PORT        81

// ========================================
// OTA CONFIGURATION
// ========================================
#define OTA_MAX_RETRIES           3
#define OTA_SIGNATURE_SIZE        32        // SHA256 signature size
#define OTA_CHUNK_SIZE            1024      // Download chunk size

// ========================================  
// TAMPER DETECTION CONFIGURATION
// ========================================
#define TAMPER_PIN_1              GPIO_NUM_13  // First tamper detection pin
#define TAMPER_PIN_2              GPIO_NUM_14  // Second tamper detection pin  
#define TAMPER_PULLUP_ENABLED     true
#define TAMPER_DEBOUNCE_MS        100

// ========================================
// LOGGING CONFIGURATION
// ========================================
#define LOG_BUFFER_SIZE           1024
#define LOG_MAX_FILE_SIZE         50000     // 50KB max log file
#define LOG_MAX_FILES             5         // Keep 5 log files
#define LOG_FILENAME_PREFIX       "/log_"

// ========================================
// SECURITY CONFIGURATION
// ========================================
#define CRYPTO_ENABLED            true
#define FRAME_HASHING_ENABLED     true
#define OTA_SIGNATURE_VERIFICATION true

// ========================================
// TASK PRIORITIES AND STACK SIZES
// ========================================
#define CAMERA_TASK_PRIORITY      5
#define CAMERA_TASK_STACK_SIZE    8192

#define WIFI_TASK_PRIORITY        3
#define WIFI_TASK_STACK_SIZE      4096

#define OTA_TASK_PRIORITY         2  
#define OTA_TASK_STACK_SIZE       8192

#define TAMPER_TASK_PRIORITY      6
#define TAMPER_TASK_STACK_SIZE    2048

#define TELEMETRY_TASK_PRIORITY   1
#define TELEMETRY_TASK_STACK_SIZE 4096

// ========================================
// GPIO PIN DEFINITIONS
// ========================================
#define CAMERA_LED_PIN            GPIO_NUM_4   // Flash LED pin
#define STATUS_LED_PIN            GPIO_NUM_33  // Status LED (if available)

#endif // CONFIG_H