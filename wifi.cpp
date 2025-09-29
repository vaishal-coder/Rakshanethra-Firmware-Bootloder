/**
 * ESP32-CAM Security Firmware - WiFi Module
 * 
 * WiFi connectivity, telemetry transmission, and network communication
 * 
 * Features:
 * - WiFi connection management with reconnection logic
 * - Heartbeat transmission to server
 * - Telemetry data collection and transmission
 * - Tamper event reporting
 * - Frame hash transmission for security
 * - Access Point mode for configuration
 * - Network status monitoring
 */

#include "app_wifi.h"

// Optional secrets header for local credentials (not committed)
#if defined(__has_include)
#  if __has_include("secrets.h")
#    include "secrets.h"
#  endif
#endif
#include "logging.h"
#include "tamper.h"
#include "camera.h"

// ========================================
// GLOBAL VARIABLES
// ========================================

// Task handles
TaskHandle_t wifi_task_handle = NULL;
TaskHandle_t telemetry_task_handle = NULL;

// WiFi credentials via build flags, with fallbacks
#ifndef WIFI_SSID
#define WIFI_SSID "GUEST"
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif

char wifi_ssid[WIFI_SSID_MAX_LEN] = WIFI_SSID;
char wifi_password[WIFI_PASS_MAX_LEN] = WIFI_PASSWORD;

// WiFi status
static wifi_status_t current_wifi_status = WIFI_STATUS_DISCONNECTED;
static bool wifi_initialized = false;
static bool ap_mode_active = false;

// WiFi statistics
static wifi_stats_t wifi_stats = {0};

// HTTP client for API calls
HTTPClient http_client;

// Device information (external)
extern String device_id;

// ========================================
// FORWARD DECLARATIONS
// ========================================

static void wifi_task_function(void* parameter);
static void telemetry_task_function(void* parameter);
static bool wifi_attempt_connection();
static void wifi_handle_disconnection();

// ========================================
// WIFI INITIALIZATION
// ========================================

bool wifi_init() {
    DEBUG_PRINTLN("Initializing WiFi module...");

    if (wifi_initialized) {
        DEBUG_PRINTLN("WiFi already initialized");
        return true;
    }

    // Set WiFi mode to station
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.persistent(true);

    // Event API differs across core versions; we rely on periodic polling
    // in the task instead of registering event callbacks for portability.

    // Initialize statistics
    memset(&wifi_stats, 0, sizeof(wifi_stats));

    // Create WiFi management task
    if (xTaskCreatePinnedToCore(
        wifi_task_function,
        "WiFiTask",
        WIFI_TASK_STACK_SIZE,
        NULL,
        WIFI_TASK_PRIORITY,
        &wifi_task_handle,
        0) != pdPASS) {
        DEBUG_PRINTLN("Failed to create WiFi task");
        logging_wifi_event("TASK_FAILED", "Failed to create WiFi task");
        return false;
    }

    // Create telemetry task
    if (xTaskCreatePinnedToCore(
        telemetry_task_function,
        "TelemetryTask", 
        TELEMETRY_TASK_STACK_SIZE,
        NULL,
        TELEMETRY_TASK_PRIORITY,
        &telemetry_task_handle,
        0) != pdPASS) {
        DEBUG_PRINTLN("Failed to create telemetry task");
        logging_wifi_event("TELEMETRY_TASK_FAILED", "Failed to create telemetry task");
        // Continue without telemetry task
    }

    wifi_initialized = true;
    DEBUG_PRINTLN("WiFi module initialized successfully");
    logging_wifi_event("INITIALIZED", "WiFi module initialized");

    return true;
}

// ========================================
// WIFI CONNECTION
// ========================================

bool wifi_connect(const char* ssid, const char* password) {
    DEBUG_PRINTF("Connecting to WiFi network: %s\n", ssid);

    if (!wifi_initialized) {
        DEBUG_PRINTLN("WiFi not initialized");
        return false;
    }

    // Store credentials
    strncpy(wifi_ssid, ssid, WIFI_SSID_MAX_LEN - 1);
    strncpy(wifi_password, password, WIFI_PASS_MAX_LEN - 1);
    wifi_ssid[WIFI_SSID_MAX_LEN - 1] = '\0';
    wifi_password[WIFI_PASS_MAX_LEN - 1] = '\0';

    // Update statistics
    wifi_stats.connection_attempts++;

    // Set status to connecting
    current_wifi_status = WIFI_STATUS_CONNECTING;

    // Begin connection
    WiFi.begin(ssid, password);

    // Wait for connection with timeout
    uint32_t start_time = millis();
    while (WiFi.status() != WL_CONNECTED && 
           (millis() - start_time) < WIFI_TIMEOUT_MS) {
        delay(500);
        DEBUG_PRINT(".");
    }
    DEBUG_PRINTLN();

    if (WiFi.status() == WL_CONNECTED) {
        current_wifi_status = WIFI_STATUS_CONNECTED;
        wifi_stats.successful_connections++;
        wifi_stats.last_connection_time_ms = millis();

        DEBUG_PRINTLN("WiFi connected successfully");
        DEBUG_PRINTF("IP Address: %s\n", WiFi.localIP().toString().c_str());
        DEBUG_PRINTF("Signal Strength: %d dBm\n", WiFi.RSSI());

        logging_wifi_event("CONNECTED", "WiFi connection established");

        return true;
    } else {
        current_wifi_status = WIFI_STATUS_ERROR;
        DEBUG_PRINTLN("WiFi connection failed");
        logging_wifi_event("CONNECTION_FAILED", "WiFi connection failed");
        return false;
    }
}

void wifi_disconnect() {
    DEBUG_PRINTLN("Disconnecting from WiFi...");

    if (WiFi.status() == WL_CONNECTED) {
        WiFi.disconnect(true);
    }

    current_wifi_status = WIFI_STATUS_DISCONNECTED;
    DEBUG_PRINTLN("WiFi disconnected");
    logging_wifi_event("DISCONNECTED", "WiFi disconnected");
}

// ========================================
// WIFI STATUS AND MONITORING
// ========================================

wifi_status_t wifi_get_status() {
    return current_wifi_status;
}

int8_t wifi_get_rssi() {
    if (current_wifi_status == WIFI_STATUS_CONNECTED) {
        return WiFi.RSSI();
    }
    return -127; // Invalid RSSI
}

// ========================================
// HEARTBEAT TRANSMISSION
// ========================================

bool wifi_send_heartbeat() {
    if (current_wifi_status != WIFI_STATUS_CONNECTED) {
        DEBUG_PRINTLN("WiFi not connected, cannot send heartbeat");
        return false;
    }

    // Prepare heartbeat data
    heartbeat_data_t heartbeat;
    strncpy(heartbeat.device_id, device_id.c_str(), sizeof(heartbeat.device_id) - 1);
    heartbeat.device_id[sizeof(heartbeat.device_id) - 1] = '\0';
    heartbeat.timestamp = millis() / 1000; // Convert to seconds
    heartbeat.status = 1; // Active status
    heartbeat.rssi = wifi_get_rssi();
    heartbeat.uptime_ms = millis();

    // Build JSON payload
    char json_payload[512];
    if (!wifi_build_heartbeat_json(&heartbeat, json_payload, sizeof(json_payload))) {
        DEBUG_PRINTLN("Failed to build heartbeat JSON");
        return false;
    }

    // Send HTTP POST request
    String url = String("http://") + SERVER_HOST + ":" + SERVER_PORT + SERVER_HEARTBEAT_ENDPOINT;
    int response_code;
    String response = wifi_http_post(url.c_str(), json_payload, &response_code);

    if (response_code == 200) {
        wifi_stats.heartbeats_sent++;
        DEBUG_PRINTLN("Heartbeat sent successfully");
        return true;
    } else {
        wifi_stats.http_errors++;
        DEBUG_PRINTF("Heartbeat failed with response code: %d\n", response_code);
        logging_wifi_event("HEARTBEAT_FAILED", "Heartbeat transmission failed");
        return false;
    }
}

// ========================================
// TELEMETRY TRANSMISSION
// ========================================

bool wifi_send_telemetry(telemetry_data_t* data) {
    if (current_wifi_status != WIFI_STATUS_CONNECTED || data == NULL) {
        DEBUG_PRINTLN("WiFi not connected or invalid data, cannot send telemetry");
        return false;
    }

    // Build JSON payload
    char json_payload[1024];
    if (!wifi_build_telemetry_json(data, json_payload, sizeof(json_payload))) {
        DEBUG_PRINTLN("Failed to build telemetry JSON");
        return false;
    }

    // Send HTTP POST request
    String url = String("http://") + SERVER_HOST + ":" + SERVER_PORT + SERVER_TELEMETRY_ENDPOINT;
    int response_code;
    String response = wifi_http_post(url.c_str(), json_payload, &response_code);

    if (response_code == 200) {
        wifi_stats.telemetry_sent++;
        DEBUG_PRINTLN("Telemetry sent successfully");
        return true;
    } else {
        wifi_stats.http_errors++;
        DEBUG_PRINTF("Telemetry failed with response code: %d\n", response_code);
        logging_wifi_event("TELEMETRY_FAILED", "Telemetry transmission failed");
        return false;
    }
}

// ========================================
// TAMPER EVENT TRANSMISSION
// ========================================

bool wifi_send_tamper_event(uint8_t tamper_type, uint32_t timestamp) {
    if (current_wifi_status != WIFI_STATUS_CONNECTED) {
        DEBUG_PRINTLN("WiFi not connected, cannot send tamper event");
        return false;
    }

    // Build JSON payload for tamper event
    char json_payload[256];
    snprintf(json_payload, sizeof(json_payload),
        "{"
        "\"device_id\": \"%s\","
        "\"event_type\": \"tamper\","
        "\"tamper_type\": %d,"
        "\"timestamp\": %u,"
        "\"severity\": \"high\""
        "}",
        device_id.c_str(),
        tamper_type,
        timestamp
    );

    // Send HTTP POST request
    String url = String("http://") + SERVER_HOST + ":" + SERVER_PORT + "/api/events";
    int response_code;
    String response = wifi_http_post(url.c_str(), json_payload, &response_code);

    if (response_code == 200) {
        DEBUG_PRINTLN("Tamper event sent successfully");
        return true;
    } else {
        wifi_stats.http_errors++;
        DEBUG_PRINTF("Tamper event failed with response code: %d\n", response_code);
        logging_wifi_event("TAMPER_EVENT_FAILED", "Tamper event transmission failed");
        return false;
    }
}

// ========================================
// FRAME HASH TRANSMISSION
// ========================================

bool wifi_send_frame_hash(uint8_t* frame_hash, size_t frame_size, uint32_t timestamp) {
    if (current_wifi_status != WIFI_STATUS_CONNECTED || frame_hash == NULL) {
        DEBUG_PRINTLN("WiFi not connected or invalid hash, cannot send frame hash");
        return false;
    }

    // Convert hash to hex string
    char hash_hex[65]; // 32 bytes * 2 + 1 for null terminator
    for (int i = 0; i < 32; i++) {
        sprintf(&hash_hex[i * 2], "%02x", frame_hash[i]);
    }
    hash_hex[64] = '\0';

    // Build JSON payload
    char json_payload[512];
    snprintf(json_payload, sizeof(json_payload),
        "{"
        "\"device_id\": \"%s\","
        "\"event_type\": \"frame_hash\","
        "\"frame_hash\": \"%s\","
        "\"frame_size\": %zu,"
        "\"timestamp\": %u"
        "}",
        device_id.c_str(),
        hash_hex,
        frame_size,
        timestamp
    );

    // Send HTTP POST request
    String url = String("http://") + SERVER_HOST + ":" + SERVER_PORT + "/api/frames";
    int response_code;
    String response = wifi_http_post(url.c_str(), json_payload, &response_code);

    if (response_code == 200) {
        DEBUG_PRINTLN("Frame hash sent successfully");
        return true;
    } else {
        wifi_stats.http_errors++;
        DEBUG_PRINTF("Frame hash failed with response code: %d\n", response_code);
        return false;
    }
}

// ========================================
// WIFI STATISTICS
// ========================================

wifi_stats_t wifi_get_stats() {
    return wifi_stats;
}

void wifi_reset_stats() {
    memset(&wifi_stats, 0, sizeof(wifi_stats));
    DEBUG_PRINTLN("WiFi statistics reset");
}

// ========================================
// CREDENTIALS MANAGEMENT
// ========================================

void wifi_set_credentials(const char* ssid, const char* password) {
    if (ssid != NULL && password != NULL) {
        strncpy(wifi_ssid, ssid, WIFI_SSID_MAX_LEN - 1);
        strncpy(wifi_password, password, WIFI_PASS_MAX_LEN - 1);
        wifi_ssid[WIFI_SSID_MAX_LEN - 1] = '\0';
        wifi_password[WIFI_PASS_MAX_LEN - 1] = '\0';

        DEBUG_PRINTLN("WiFi credentials updated");
        logging_wifi_event("CREDENTIALS_UPDATED", "WiFi credentials updated");
    }
}

// ========================================
// ACCESS POINT MODE
// ========================================

bool wifi_start_ap_mode(const char* ap_ssid, const char* ap_password) {
    DEBUG_PRINTF("Starting Access Point mode: %s\n", ap_ssid);

    // Stop station mode
    WiFi.disconnect(true);

    // Configure Access Point
    WiFi.mode(WIFI_AP);

    bool result;
    if (ap_password != NULL && strlen(ap_password) > 0) {
        result = WiFi.softAP(ap_ssid, ap_password);
    } else {
        result = WiFi.softAP(ap_ssid);
    }

    if (result) {
        current_wifi_status = WIFI_STATUS_AP_MODE;
        ap_mode_active = true;

        DEBUG_PRINTLN("Access Point started successfully");
        DEBUG_PRINTF("AP IP Address: %s\n", WiFi.softAPIP().toString().c_str());

        logging_wifi_event("AP_STARTED", "Access Point mode started");
        return true;
    } else {
        DEBUG_PRINTLN("Failed to start Access Point");
        logging_wifi_event("AP_FAILED", "Failed to start Access Point");
        return false;
    }
}

void wifi_stop_ap_mode() {
    if (ap_mode_active) {
        DEBUG_PRINTLN("Stopping Access Point mode...");

        WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_STA);

        ap_mode_active = false;
        current_wifi_status = WIFI_STATUS_DISCONNECTED;

        DEBUG_PRINTLN("Access Point stopped");
        logging_wifi_event("AP_STOPPED", "Access Point mode stopped");
    }
}

// ========================================
// TASK FUNCTIONS
// ========================================

void wifi_task(void* parameter) {
    wifi_task_function(parameter);
}

void telemetry_task(void* parameter) {
    telemetry_task_function(parameter);
}

static void wifi_task_function(void* parameter) {
    DEBUG_PRINTLN("WiFi task started");

    uint32_t reconnect_attempts = 0;
    uint32_t last_status_check = 0;

    while (wifi_initialized) {
        uint32_t current_time = millis();

        // Check WiFi status periodically
        if (current_time - last_status_check >= 5000) { // Every 5 seconds
            if (current_wifi_status == WIFI_STATUS_CONNECTED && WiFi.status() != WL_CONNECTED) {
                DEBUG_PRINTLN("WiFi connection lost, attempting reconnection...");
                wifi_handle_disconnection();
                reconnect_attempts++;
            }

            last_status_check = current_time;
        }

        // Attempt reconnection if disconnected
        if (current_wifi_status == WIFI_STATUS_ERROR && reconnect_attempts < WIFI_RETRY_ATTEMPTS) {
            DEBUG_PRINTF("Reconnection attempt %d/%d\n", reconnect_attempts + 1, WIFI_RETRY_ATTEMPTS);

            if (wifi_attempt_connection()) {
                reconnect_attempts = 0; // Reset counter on successful connection
            } else {
                reconnect_attempts++;
                vTaskDelay(pdMS_TO_TICKS(WIFI_RETRY_DELAY_MS));
            }
        }

        // Task delay
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    DEBUG_PRINTLN("WiFi task ended");
    vTaskDelete(NULL);
}

static void telemetry_task_function(void* parameter) {
    DEBUG_PRINTLN("Telemetry task started");

    uint32_t last_telemetry_time = 0;

    while (wifi_initialized) {
        uint32_t current_time = millis();

        // Send telemetry periodically
        if (current_time - last_telemetry_time >= TELEMETRY_INTERVAL_MS) {
            if (current_wifi_status == WIFI_STATUS_CONNECTED) {
                // Collect telemetry data
                telemetry_data_t telemetry;

                strncpy(telemetry.device_id, device_id.c_str(), sizeof(telemetry.device_id) - 1);
                telemetry.device_id[sizeof(telemetry.device_id) - 1] = '\0';
                strncpy(telemetry.firmware_version, FIRMWARE_VERSION, sizeof(telemetry.firmware_version) - 1);
                telemetry.firmware_version[sizeof(telemetry.firmware_version) - 1] = '\0';
                telemetry.uptime_ms = current_time;
                telemetry.free_heap = ESP.getFreeHeap();
                telemetry.temperature = 0.0; // TODO: Add temperature sensor reading
                telemetry.wifi_rssi = wifi_get_rssi();
                telemetry.tamper_status = tamper_get_status();
                telemetry.frames_captured = camera_get_stats().frames_captured;
                telemetry.last_boot_time = 0; // TODO: Add boot time tracking
                strcpy(telemetry.last_error, "None");

                // Send telemetry
                if (wifi_send_telemetry(&telemetry)) {
                    DEBUG_PRINTLN("Telemetry sent from task");
                }
            }

            last_telemetry_time = current_time;
        }

        // Task delay
        vTaskDelay(pdMS_TO_TICKS(10000)); // 10 second intervals
    }

    DEBUG_PRINTLN("Telemetry task ended");
    vTaskDelete(NULL);
}

// ========================================
// HELPER FUNCTIONS
// ========================================

static bool wifi_attempt_connection() {
    DEBUG_PRINTLN("Attempting WiFi connection...");

    wifi_stats.connection_attempts++;
    current_wifi_status = WIFI_STATUS_CONNECTING;

    WiFi.begin(wifi_ssid, wifi_password);

    // Wait for connection with timeout
    uint32_t start_time = millis();
    while (WiFi.status() != WL_CONNECTED && 
           (millis() - start_time) < WIFI_TIMEOUT_MS) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    if (WiFi.status() == WL_CONNECTED) {
        current_wifi_status = WIFI_STATUS_CONNECTED;
        wifi_stats.successful_connections++;
        wifi_stats.last_connection_time_ms = millis();

        DEBUG_PRINTLN("WiFi reconnection successful");
        logging_wifi_event("RECONNECTED", "WiFi reconnection successful");
        return true;
    } else {
        current_wifi_status = WIFI_STATUS_ERROR;
        DEBUG_PRINTLN("WiFi reconnection failed");
        return false;
    }
}

static void wifi_handle_disconnection() {
    current_wifi_status = WIFI_STATUS_ERROR;
    wifi_stats.disconnections++;

    DEBUG_PRINTLN("Handling WiFi disconnection");
    logging_wifi_event("DISCONNECTION_DETECTED", "WiFi disconnection detected");
}

// Removed explicit WiFi event handler to support Arduino-ESP32 v3 without
// introducing version-specific event types. Connection status is polled.

// ========================================
// HTTP HELPER FUNCTIONS
// ========================================

String wifi_http_post(const char* url, const char* payload, int* response_code) {
    if (current_wifi_status != WIFI_STATUS_CONNECTED) {
        *response_code = -1;
        return "";
    }

    http_client.begin(url);
    http_client.addHeader("Content-Type", "application/json");
    http_client.addHeader("User-Agent", "ESP32-CAM-Security/1.0");

    // Set timeout
    http_client.setTimeout(10000); // 10 seconds

    int http_response_code = http_client.POST(payload);
    *response_code = http_response_code;

    String response = "";
    if (http_response_code > 0) {
        response = http_client.getString();
    }

    http_client.end();

    if (http_response_code < 0) {
        DEBUG_PRINTF("HTTP POST failed with error: %d\n", http_response_code);
    }

    return response;
}

String wifi_http_get(const char* url, int* response_code) {
    if (current_wifi_status != WIFI_STATUS_CONNECTED) {
        *response_code = -1;
        return "";
    }

    http_client.begin(url);
    http_client.addHeader("User-Agent", "ESP32-CAM-Security/1.0");

    // Set timeout
    http_client.setTimeout(10000); // 10 seconds

    int http_response_code = http_client.GET();
    *response_code = http_response_code;

    String response = "";
    if (http_response_code > 0) {
        response = http_client.getString();
    }

    http_client.end();

    if (http_response_code < 0) {
        DEBUG_PRINTF("HTTP GET failed with error: %d\n", http_response_code);
    }

    return response;
}

bool wifi_build_telemetry_json(telemetry_data_t* data, char* buffer, size_t buffer_size) {
    if (data == NULL || buffer == NULL) {
        return false;
    }

    int result = snprintf(buffer, buffer_size,
        "{"
        "\"device_id\": \"%s\","
        "\"firmware_version\": \"%s\","
        "\"uptime_ms\": %u,"
        "\"free_heap\": %u,"
        "\"temperature\": %.2f,"
        "\"wifi_rssi\": %d,"
        "\"tamper_status\": %d,"
        "\"frames_captured\": %u,"
        "\"last_boot_time\": %u,"
        "\"last_error\": \"%s\","
        "\"timestamp\": %u"
        "}",
        data->device_id,
        data->firmware_version,
        data->uptime_ms,
        data->free_heap,
        data->temperature,
        data->wifi_rssi,
        data->tamper_status,
        data->frames_captured,
        data->last_boot_time,
        data->last_error,
        millis() / 1000 // Current timestamp in seconds
    );

    return (result > 0 && result < buffer_size);
}

bool wifi_build_heartbeat_json(heartbeat_data_t* data, char* buffer, size_t buffer_size) {
    if (data == NULL || buffer == NULL) {
        return false;
    }

    int result = snprintf(buffer, buffer_size,
        "{"
        "\"device_id\": \"%s\","
        "\"timestamp\": %u,"
        "\"status\": %d,"
        "\"rssi\": %d,"
        "\"uptime_ms\": %u"
        "}",
        data->device_id,
        data->timestamp,
        data->status,
        data->rssi,
        data->uptime_ms
    );

    return (result > 0 && result < buffer_size);
}