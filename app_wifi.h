#ifndef APP_WIFI_H
#define APP_WIFI_H

#include "config.h"
#include <WiFi.h>
#include <WiFiClient.h>
#include "HTTPClient.h"
#include "ArduinoJson.h"

// ========================================
// WIFI MODULE
// ========================================

/**
 * WiFi connection and telemetry module
 * Handles WiFi connectivity, heartbeat, and telemetry transmission
 */

// WiFi connection status enumeration
typedef enum {
    WIFI_STATUS_DISCONNECTED = 0,
    WIFI_STATUS_CONNECTING,
    WIFI_STATUS_CONNECTED,
    WIFI_STATUS_ERROR,
    WIFI_STATUS_AP_MODE
} wifi_status_t;

// Telemetry data structure
typedef struct {
    char device_id[32];
    char firmware_version[16];
    uint32_t uptime_ms;
    uint32_t free_heap;
    float temperature;
    int8_t wifi_rssi;
    uint8_t tamper_status;
    uint32_t frames_captured;
    uint32_t last_boot_time;
    char last_error[64];
} telemetry_data_t;

// Heartbeat data structure  
typedef struct {
    char device_id[32];
    uint32_t timestamp;
    uint8_t status;
    int8_t rssi;
    uint32_t uptime_ms;
} heartbeat_data_t;

// WiFi statistics structure
typedef struct {
    uint32_t connection_attempts;
    uint32_t successful_connections;
    uint32_t disconnections;
    uint32_t heartbeats_sent;
    uint32_t telemetry_sent;
    uint32_t http_errors;
    uint32_t last_connection_time_ms;
} wifi_stats_t;

// ========================================
// WIFI FUNCTIONS
// ========================================

bool wifi_init();
bool wifi_connect(const char* ssid, const char* password);
void wifi_disconnect();
wifi_status_t wifi_get_status();
int8_t wifi_get_rssi();
bool wifi_send_heartbeat();
bool wifi_send_telemetry(telemetry_data_t* data);
bool wifi_send_tamper_event(uint8_t tamper_type, uint32_t timestamp);
bool wifi_send_frame_hash(uint8_t* frame_hash, size_t frame_size, uint32_t timestamp);
wifi_stats_t wifi_get_stats();
void wifi_reset_stats();
void wifi_set_credentials(const char* ssid, const char* password);
bool wifi_start_ap_mode(const char* ap_ssid, const char* ap_password);
void wifi_stop_ap_mode();
void wifi_task(void* parameter);
void telemetry_task(void* parameter);

// ========================================
// HTTP HELPER FUNCTIONS
// ========================================
String wifi_http_post(const char* url, const char* payload, int* response_code);
String wifi_http_get(const char* url, int* response_code);
bool wifi_build_telemetry_json(telemetry_data_t* data, char* buffer, size_t buffer_size);
bool wifi_build_heartbeat_json(heartbeat_data_t* data, char* buffer, size_t buffer_size);

// ========================================
// WIFI TASK HANDLES
// ========================================
extern TaskHandle_t wifi_task_handle;
extern TaskHandle_t telemetry_task_handle;

// ========================================
// WIFI CREDENTIALS STORAGE
// ========================================
extern char wifi_ssid[WIFI_SSID_MAX_LEN];
extern char wifi_password[WIFI_PASS_MAX_LEN];

#endif // APP_WIFI_H
