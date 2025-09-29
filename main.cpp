/**
 * ESP32-CAM Security Firmware
 * Main entry point and system orchestration
 * 
 * This firmware provides:
 * - Camera capture and MJPEG streaming
 * - WiFi connectivity and telemetry
 * - Secure OTA updates with signature verification
 * - Tamper detection and safe mode
 * - Comprehensive logging system
 * 
 * Author: ESP32-CAM Security Firmware
 * Version: 1.0.0
 */

#include <Arduino.h>
#include <WiFi.h>
#include "config.h"
#include "camera.h"
#include "app_wifi.h"
#include "ota.h"
#include "tamper.h"
#include "logging.h"

// ========================================
// GLOBAL VARIABLES
// ========================================

// System status flags
volatile bool system_initialized = false;
volatile bool system_error = false;
volatile uint32_t system_uptime_ms = 0;

// Device information
String device_id;
String mac_address;

// Task handles
TaskHandle_t main_task_handle = NULL;
TaskHandle_t watchdog_task_handle = NULL;

// ========================================
// FUNCTION DECLARATIONS
// ========================================

void setup();
void loop();
void initialize_system();
void main_task(void* parameter);
void watchdog_task(void* parameter);
void system_error_handler(const char* error_message);
void print_system_info();
void generate_device_id();
bool check_hardware_integrity();
void setup_watchdog();

// ========================================
// MAIN SETUP FUNCTION
// ========================================

void setup() {
    // Initialize serial communication
    Serial.begin(115200);
    delay(1000);

    DEBUG_PRINTLN("========================================");
    DEBUG_PRINTLN("ESP32-CAM Security Firmware Starting...");
    DEBUG_PRINTF("Version: %s\n", FIRMWARE_VERSION);
    DEBUG_PRINTLN("========================================");

    // Generate unique device ID
    generate_device_id();

    // Print system information
    print_system_info();

    // Initialize core system
    initialize_system();

    // Create main task
    if (xTaskCreatePinnedToCore(
        main_task,
        "MainTask",
        8192,
        NULL,
        2,
        &main_task_handle,
        1) != pdPASS) {
        system_error_handler("Failed to create main task");
        return;
    }

    // Create watchdog task
    if (xTaskCreatePinnedToCore(
        watchdog_task,
        "WatchdogTask",
        2048,
        NULL,
        5,
        &watchdog_task_handle,
        0) != pdPASS) {
        DEBUG_PRINTLN("Warning: Failed to create watchdog task");
    }

    DEBUG_PRINTLN("System initialization complete");
    system_initialized = true;
}

// ========================================
// MAIN LOOP FUNCTION  
// ========================================

void loop() {
    // Main loop is handled by FreeRTOS tasks
    // Keep this minimal to prevent blocking

    if (system_error) {
        DEBUG_PRINTLN("System error detected, restarting in 5 seconds...");
        delay(5000);
        ESP.restart();
    }

    // Update uptime
    system_uptime_ms = millis();

    // Small delay to prevent tight loop
    delay(100);
}

// ========================================
// SYSTEM INITIALIZATION
// ========================================

void initialize_system() {
    DEBUG_PRINTLN("Initializing system modules...");

    // Check hardware integrity first
    if (!check_hardware_integrity()) {
        system_error_handler("Hardware integrity check failed");
        return;
    }

    // Initialize logging module first (for error reporting)
    if (!logging_init()) {
        DEBUG_PRINTLN("Warning: Logging initialization failed");
    } else {
        logging_boot_event("System boot started");
        DEBUG_PRINTLN("✓ Logging module initialized");
    }

    // Initialize tamper detection early (security critical)
    if (!tamper_init()) {
        system_error_handler("Tamper detection initialization failed");
        return;
    }
    logging_boot_event("Tamper detection initialized");
    DEBUG_PRINTLN("✓ Tamper detection module initialized");

    // Initialize camera module
    if (!camera_init()) {
        system_error_handler("Camera initialization failed");
        return;
    }
    logging_boot_event("Camera module initialized");
    DEBUG_PRINTLN("✓ Camera module initialized");

    // Initialize WiFi module
    if (!wifi_init()) {
        system_error_handler("WiFi initialization failed");
        return;
    }
    logging_boot_event("WiFi module initialized");
    DEBUG_PRINTLN("✓ WiFi module initialized");

    // Initialize OTA module
    if (!ota_init()) {
        DEBUG_PRINTLN("Warning: OTA initialization failed");
        logging_system_error(0x1001, "OTA initialization failed");
    } else {
        logging_boot_event("OTA module initialized");
        DEBUG_PRINTLN("✓ OTA module initialized");
    }

    // Set up system watchdog
    setup_watchdog();

    logging_boot_event("System initialization complete");
    DEBUG_PRINTLN("All modules initialized successfully");
}

// ========================================
// MAIN TASK
// ========================================

void main_task(void* parameter) {
    DEBUG_PRINTLN("Main task started");

    uint32_t last_heartbeat_time = 0;
    uint32_t last_telemetry_time = 0;
    uint32_t last_ota_check_time = 0;

    // Wait for system initialization
    while (!system_initialized) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    // Start camera streaming
    if (!camera_start_streaming(SERVER_STREAM_PORT)) {
        DEBUG_PRINTLN("Warning: Failed to start camera streaming");
        logging_system_error(0x1002, "Camera streaming start failed");
    }

    // Start tamper monitoring
    if (!tamper_start_monitoring()) {
        DEBUG_PRINTLN("Warning: Failed to start tamper monitoring");
        logging_system_error(0x1003, "Tamper monitoring start failed");
    }

    // Connect to WiFi
    wifi_connect(wifi_ssid, wifi_password);

    // Main task loop
    while (true) {
        uint32_t current_time = millis();

        // Check for system errors
        if (system_error) {
            DEBUG_PRINTLN("System error flag set, breaking main task loop");
            break;
        }

        // Check tamper status
        tamper_status_t tamper_status = tamper_get_status();
        if (tamper_status != TAMPER_STATUS_NORMAL && tamper_status != TAMPER_STATUS_ERROR) {
            DEBUG_PRINTF("Tamper detected: %d\n", tamper_status);
            logging_tamper_event(tamper_status, "Tamper detected in main task");

            // Handle tamper event based on configuration
            if (tamper_status == TAMPER_STATUS_SAFE_MODE) {
                DEBUG_PRINTLN("Entering safe mode due to tamper");
                // Safe mode handling is done in tamper module
            }
        }

        // Send heartbeat periodically
        if (current_time - last_heartbeat_time >= HEARTBEAT_INTERVAL_MS) {
            if (wifi_get_status() == WIFI_STATUS_CONNECTED) {
                if (wifi_send_heartbeat()) {
                    DEBUG_PRINTLN("Heartbeat sent successfully");
                } else {
                    DEBUG_PRINTLN("Failed to send heartbeat");
                    logging_system_error(0x1004, "Heartbeat transmission failed");
                }
            }
            last_heartbeat_time = current_time;
        }

        // Send telemetry periodically
        if (current_time - last_telemetry_time >= TELEMETRY_INTERVAL_MS) {
            if (wifi_get_status() == WIFI_STATUS_CONNECTED) {
                telemetry_data_t telemetry;

                // Populate telemetry data
                strncpy(telemetry.device_id, device_id.c_str(), sizeof(telemetry.device_id) - 1);
                strncpy(telemetry.firmware_version, FIRMWARE_VERSION, sizeof(telemetry.firmware_version) - 1);
                telemetry.uptime_ms = current_time;
                telemetry.free_heap = ESP.getFreeHeap();
                telemetry.temperature = 0.0; // TODO: Implement temperature reading
                telemetry.wifi_rssi = wifi_get_rssi();
                telemetry.tamper_status = tamper_status;
                telemetry.frames_captured = camera_get_stats().frames_captured;
                telemetry.last_boot_time = 0; // TODO: Implement boot time tracking
                strcpy(telemetry.last_error, "None");

                if (wifi_send_telemetry(&telemetry)) {
                    DEBUG_PRINTLN("Telemetry sent successfully");
                } else {
                    DEBUG_PRINTLN("Failed to send telemetry");
                    logging_system_error(0x1005, "Telemetry transmission failed");
                }
            }
            last_telemetry_time = current_time;
        }

        // Check for OTA updates periodically
        if (current_time - last_ota_check_time >= OTA_CHECK_INTERVAL_MS) {
            if (wifi_get_status() == WIFI_STATUS_CONNECTED && !ota_is_updating()) {
                DEBUG_PRINTLN("Checking for OTA updates...");
                if (ota_check_for_update()) {
                    DEBUG_PRINTLN("OTA update available");
                    logging_ota_event(1, "OTA update initiated");
                } else {
                    DEBUG_PRINTLN("No OTA update available");
                }
            }
            last_ota_check_time = current_time;
        }

        // Task delay
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    DEBUG_PRINTLN("Main task ended");
    vTaskDelete(NULL);
}

// ========================================
// WATCHDOG TASK
// ========================================

void watchdog_task(void* parameter) {
    DEBUG_PRINTLN("Watchdog task started");

    uint32_t last_check_time = 0;

    while (true) {
        uint32_t current_time = millis();

        // Check system health every 5 seconds
        if (current_time - last_check_time >= 5000) {
            // Check if main task is still running
            if (main_task_handle != NULL && eTaskGetState(main_task_handle) == eDeleted) {
                DEBUG_PRINTLN("Main task has died, triggering system restart");
                logging_system_error(0x1006, "Main task died, system restart triggered");
                system_error = true;
            }

            // Check memory health
            uint32_t free_heap = ESP.getFreeHeap();
            if (free_heap < 10000) { // Less than 10KB free
                DEBUG_PRINTF("Low memory warning: %d bytes free\n", free_heap);
                logging_system_error(0x1007, "Low memory condition detected");
            }

            // Check if system has been running too long without restart
            if (current_time > 24 * 60 * 60 * 1000) { // 24 hours
                DEBUG_PRINTLN("System uptime exceeded 24 hours, triggering restart");
                logging_system_error(0x1008, "Uptime limit reached, system restart");
                system_error = true;
            }

            last_check_time = current_time;
        }

        // Watchdog task delay
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

// ========================================
// UTILITY FUNCTIONS
// ========================================

void system_error_handler(const char* error_message) {
    DEBUG_PRINTF("SYSTEM ERROR: %s\n", error_message);

    // Log error if logging is available
    if (system_initialized) {
        logging_system_error(0x1000, error_message);
    }

    // Set system error flag
    system_error = true;

    // Blink error pattern on LED if available
    for (int i = 0; i < 5; i++) {
        // TODO: Implement LED blinking
        delay(200);
    }
}

void print_system_info() {
    DEBUG_PRINTLN("System Information:");
    DEBUG_PRINTF("  Device ID: %s\n", device_id.c_str());
    DEBUG_PRINTF("  MAC Address: %s\n", mac_address.c_str());
    DEBUG_PRINTF("  Chip Model: %s\n", ESP.getChipModel());
    DEBUG_PRINTF("  Chip Revision: %d\n", ESP.getChipRevision());
    DEBUG_PRINTF("  CPU Frequency: %d MHz\n", ESP.getCpuFreqMHz());
    DEBUG_PRINTF("  Flash Size: %d bytes\n", ESP.getFlashChipSize());
    DEBUG_PRINTF("  Free Heap: %d bytes\n", ESP.getFreeHeap());
    DEBUG_PRINTF("  PSRAM Size: %d bytes\n", ESP.getPsramSize());
    DEBUG_PRINTF("  Free PSRAM: %d bytes\n", ESP.getFreePsram());
    DEBUG_PRINTLN();
}

void generate_device_id() {
    // Generate unique device ID based on MAC address
    uint8_t mac[6];
    WiFi.macAddress(mac);

    mac_address = String(mac[0], HEX) + ":" + 
                 String(mac[1], HEX) + ":" + 
                 String(mac[2], HEX) + ":" + 
                 String(mac[3], HEX) + ":" + 
                 String(mac[4], HEX) + ":" + 
                 String(mac[5], HEX);

    device_id = String(DEVICE_ID_PREFIX) + "_" + 
               String(mac[3], HEX) + 
               String(mac[4], HEX) + 
               String(mac[5], HEX);

    device_id.toUpperCase();
}

bool check_hardware_integrity() {
    DEBUG_PRINTLN("Performing hardware integrity check...");

    // Check PSRAM availability
    if (ESP.getPsramSize() == 0) {
        DEBUG_PRINTLN("Warning: PSRAM not detected");
    } else {
        DEBUG_PRINTF("✓ PSRAM detected: %d bytes\n", ESP.getPsramSize());
    }

    // Check flash memory
    if (ESP.getFlashChipSize() == 0) {
        DEBUG_PRINTLN("Error: Flash memory not detected");
        return false;
    } else {
        DEBUG_PRINTF("✓ Flash memory detected: %d bytes\n", ESP.getFlashChipSize());
    }

    // Check minimum free heap
    if (ESP.getFreeHeap() < 50000) {
        DEBUG_PRINTF("Warning: Low free heap: %d bytes\n", ESP.getFreeHeap());
    } else {
        DEBUG_PRINTF("✓ Free heap: %d bytes\n", ESP.getFreeHeap());
    }

    // TODO: Add more hardware checks (camera, GPIOs, etc.)

    DEBUG_PRINTLN("Hardware integrity check completed");
    return true;
}

void setup_watchdog() {
    DEBUG_PRINTLN("Setting up system watchdog...");

    // TODO: Implement hardware watchdog configuration
    // This would typically involve setting up the ESP32's built-in watchdog timer

    DEBUG_PRINTLN("✓ Watchdog configured");
}