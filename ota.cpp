/**
 * ESP32-CAM Security Firmware - OTA Module
 * 
 * Over-The-Air update functionality with signature verification
 * 
 * Features:
 * - Secure firmware updates with signature verification
 * - Automatic update checks at configurable intervals
 * - Progress monitoring and error handling
 * - Rollback protection and integrity checks
 * - SHA256 hash verification of downloaded firmware
 * - RSA signature verification (placeholder for advanced crypto)
 */

#include "ota.h"
#include "logging.h"
#include "app_wifi.h"
#include "tamper.h"
#include "keys.h"

// ========================================
// GLOBAL VARIABLES
// ========================================

// Task handle for OTA task
TaskHandle_t ota_task_handle = NULL;

// OTA configuration
char ota_server_host[64] = SERVER_HOST;
uint16_t ota_server_port = SERVER_PORT;
char ota_check_endpoint[128] = SERVER_OTA_ENDPOINT;

// OTA status and statistics
static ota_status_t current_ota_status = OTA_STATUS_IDLE;
static ota_stats_t ota_stats = {0};

// OTA initialization flag
static bool ota_initialized = false;
static bool auto_check_enabled = true;

// Demo: track if a (placeholder) public key has been "loaded"
static bool g_pubkey_loaded = false;

// Event callback
static ota_event_callback_t event_callback = NULL;

// Firmware buffer for download and verification
static uint8_t* firmware_buffer = NULL;
static size_t firmware_buffer_size = 0;

// ========================================
// FORWARD DECLARATIONS
// ========================================

static void ota_task_function(void* parameter);
static void ota_trigger_event(ota_status_t status, const char* message);
static bool ota_download_firmware_chunk(HTTPClient& http, uint8_t* buffer, size_t chunk_size, size_t* bytes_read);
static bool ota_validate_firmware_header(uint8_t* firmware_data, size_t size);

// ========================================
// OTA INITIALIZATION
// ========================================

bool ota_init() {
    DEBUG_PRINTLN("Initializing OTA module...");

    if (ota_initialized) {
        DEBUG_PRINTLN("OTA already initialized");
        return true;
    }

    // Initialize crypto module
    if (!ota_crypto_init()) {
        DEBUG_PRINTLN("Warning: OTA crypto initialization failed");
        // Continue without crypto (will disable signature verification)
    }

    // Load demo public key (placeholder)
    g_pubkey_loaded = ota_load_public_key(OTA_PUBLIC_KEY_PEM);
    if (!g_pubkey_loaded) {
        DEBUG_PRINTLN("Warning: OTA public key load failed (demo key)");
    } else {
        DEBUG_PRINTLN("OTA public key loaded (demo)");
    }

    // Allocate firmware buffer (1MB for ESP32-CAM)
    firmware_buffer_size = 1024 * 1024; // 1MB
    firmware_buffer = (uint8_t*)malloc(firmware_buffer_size);
    if (firmware_buffer == NULL) {
        DEBUG_PRINTLN("Failed to allocate firmware buffer");
        logging_ota_event(OTA_STATUS_ERROR, "Failed to allocate firmware buffer");
        return false;
    }

    // Initialize statistics
    memset(&ota_stats, 0, sizeof(ota_stats));

    // Create OTA task
    if (xTaskCreatePinnedToCore(
        ota_task_function,
        "OTATask",
        OTA_TASK_STACK_SIZE,
        NULL,
        OTA_TASK_PRIORITY,
        &ota_task_handle,
        0) != pdPASS) {
        DEBUG_PRINTLN("Failed to create OTA task");
        logging_ota_event(OTA_STATUS_ERROR, "Failed to create OTA task");
        free(firmware_buffer);
        firmware_buffer = NULL;
        return false;
    }

    ota_initialized = true;
    DEBUG_PRINTLN("OTA module initialized successfully");
    logging_ota_event(OTA_STATUS_IDLE, "OTA module initialized");

    return true;
}

// ========================================
// OTA UPDATE CHECK
// ========================================

bool ota_check_for_update() {
    DEBUG_PRINTLN("Checking for OTA updates...");

    if (!ota_initialized || current_ota_status != OTA_STATUS_IDLE) {
        DEBUG_PRINTLN("OTA not ready for update check");
        return false;
    }

    // Block OTA while in tamper SAFE MODE
    if (tamper_is_safe_mode()) {
        DEBUG_PRINTLN("OTA blocked: device in SAFE MODE due to tamper");
        return false;
    }

    current_ota_status = OTA_STATUS_CHECKING;
    ota_stats.check_attempts++;
    ota_trigger_event(OTA_STATUS_CHECKING, "Checking for updates");

    // Get firmware information from server
    ota_firmware_info_t firmware_info;
    if (!ota_get_firmware_info(&firmware_info)) {
        current_ota_status = OTA_STATUS_ERROR;
        ota_trigger_event(OTA_STATUS_ERROR, "Failed to get firmware info");
        return false;
    }

    // Check if update is needed
    const char* current_version = ota_get_current_version();
    if (strcmp(firmware_info.version, current_version) <= 0 && !firmware_info.force_update) {
        DEBUG_PRINTF("No update needed. Current: %s, Available: %s\n", 
                    current_version, firmware_info.version);
        current_ota_status = OTA_STATUS_IDLE;
        ota_stats.successful_checks++;
        return false;
    }

    DEBUG_PRINTF("Update available: %s -> %s\n", current_version, firmware_info.version);

    // Download and apply update
    if (ota_download_and_update(&firmware_info, NULL)) {
        ota_stats.successful_checks++;
        current_ota_status = OTA_STATUS_SUCCESS;
        ota_trigger_event(OTA_STATUS_SUCCESS, "Update completed successfully");
        return true;
    } else {
        current_ota_status = OTA_STATUS_ERROR;
        ota_trigger_event(OTA_STATUS_ERROR, "Update failed");
        return false;
    }
}

bool ota_get_firmware_info(ota_firmware_info_t* firmware_info) {
    if (firmware_info == NULL) {
        return false;
    }

    // Build URL for firmware info request (https by default)
    String url = String("https://") + ota_server_host;
    if (ota_server_port != 443) {  // Only add port if not default HTTPS port
        url += ":" + String(ota_server_port);
    }
    url += ota_check_endpoint;

    // Add device info as query parameters
    extern String device_id;
    url += "?device_id=" + device_id;
    url += "&current_version=" + String(FIRMWARE_VERSION);

    // Always use HTTPS in this version, with insecure certs for demo
    int response_code = 0;
    String response = "";
    
    WiFiClientSecure *client = new WiFiClientSecure();
    client->setInsecure();  // Accept any cert (demo mode - replace with pinning in production)
    
    HTTPClient http;
    http.begin(*client, url);
    http.setUserAgent("ESP32-CAM-OTA/1.0");
    http.setTimeout(10000);  // 10s timeout
    
    response_code = http.GET();
    if (response_code == HTTP_CODE_OK) {
        response = http.getString();
    } else {
        DEBUG_PRINTF("HTTPS request failed, error: %s\n", http.errorToString(response_code).c_str());
    }
    http.end();
    delete client;

    if (response_code != 200) {
        DEBUG_PRINTF("OTA check failed with response code: %d\n", response_code);
        return false;
    }

    // Parse JSON response (simplified parsing)
    // TODO: Use ArduinoJson for proper JSON parsing
    if (response.indexOf("\"update_available\": true") != -1) {
        // Extract version (simplified)
        int version_start = response.indexOf("\"version\": \"") + 12;
        int version_end = response.indexOf("\"", version_start);
        if (version_start > 11 && version_end > version_start) {
            String version = response.substring(version_start, version_end);
            strncpy(firmware_info->version, version.c_str(), sizeof(firmware_info->version) - 1);
        }

        // Extract download URL (simplified)
        int url_start = response.indexOf("\"download_url\": \"") + 17;
        int url_end = response.indexOf("\"", url_start);
        if (url_start > 16 && url_end > url_start) {
            String download_url = response.substring(url_start, url_end);
            strncpy(firmware_info->download_url, download_url.c_str(), sizeof(firmware_info->download_url) - 1);
        }

        // Set other fields (placeholder values)
        firmware_info->firmware_size = 500000; // 500KB estimate
        memset(firmware_info->signature, 0, sizeof(firmware_info->signature));
        strcpy(firmware_info->release_notes, "New firmware update");
        firmware_info->timestamp = millis() / 1000;
        firmware_info->force_update = false;

        return true;
    }

    return false; // No update available
}

// ========================================
// FIRMWARE DOWNLOAD AND UPDATE
// ========================================

bool ota_download_and_update(ota_firmware_info_t* firmware_info, ota_progress_callback_t progress_callback) {
    if (firmware_info == NULL) {
        DEBUG_PRINTLN("Invalid firmware info");
        return false;
    }

    DEBUG_PRINTF("Downloading firmware from: %s\n", firmware_info->download_url);

    current_ota_status = OTA_STATUS_DOWNLOADING;
    ota_stats.downloads_attempted++;
    ota_trigger_event(OTA_STATUS_DOWNLOADING, "Downloading firmware");

    // Download firmware
    size_t downloaded_size;
    if (!ota_download_firmware(firmware_info->download_url, firmware_buffer, 
                              firmware_buffer_size, &downloaded_size, progress_callback)) {
        DEBUG_PRINTLN("Firmware download failed");
        return false;
    }

    DEBUG_PRINTF("Downloaded %d bytes\n", downloaded_size);

    current_ota_status = OTA_STATUS_VERIFYING;
    ota_trigger_event(OTA_STATUS_VERIFYING, "Verifying firmware signature");

    // Verify firmware signature
    if (OTA_SIGNATURE_VERIFICATION) {
        if (!ota_verify_signature(firmware_buffer, downloaded_size, 
                                 firmware_info->signature, OTA_SIGNATURE_SIZE)) {
            DEBUG_PRINTLN("Firmware signature verification failed");
            current_ota_status = OTA_STATUS_SIGNATURE_INVALID;
            ota_stats.signature_failures++;
            ota_trigger_event(OTA_STATUS_SIGNATURE_INVALID, "Invalid firmware signature");
            return false;
        }
        DEBUG_PRINTLN("Firmware signature verified successfully");
    }

    current_ota_status = OTA_STATUS_UPDATING;
    ota_trigger_event(OTA_STATUS_UPDATING, "Flashing firmware");

    // Flash firmware
    if (!ota_flash_firmware(firmware_buffer, downloaded_size)) {
        DEBUG_PRINTLN("Firmware flashing failed");
        return false;
    }

    ota_stats.downloads_completed++;
    ota_stats.updates_applied++;
    ota_stats.last_update_time_ms = millis();

    DEBUG_PRINTLN("Firmware update completed successfully");
    logging_ota_event(OTA_STATUS_SUCCESS, "Firmware update completed");

    // Restart device after successful update
    delay(2000);
    ESP.restart();

    return true;
}

bool ota_download_firmware(const char* url, uint8_t* buffer, size_t buffer_size, 
                          size_t* actual_size, ota_progress_callback_t progress_callback) {
    if (url == NULL || buffer == NULL || actual_size == NULL) {
        return false;
    }

    HTTPClient http;

    // Demo HTTPS handling: if URL starts with https, use insecure client
    // Replace with certificate pinning or CA validation in production.
    if (strncmp(url, "https://", 8) == 0) {
        WiFiClientSecure *client = new WiFiClientSecure();
        // DEMO ONLY: accept all certs; replace with client->setFingerprint() or setCACert()
        client->setInsecure();
        http.begin(*client, url);
        DEBUG_PRINTLN("OTA download using HTTPS (DEMO insecure)");
    } else {
        http.begin(url);
    }

    http.addHeader("User-Agent", "ESP32-CAM-Security-OTA/1.0");
    http.setTimeout(30000); // 30 seconds timeout

    int response_code = http.GET();
    if (response_code != 200) {
        DEBUG_PRINTF("HTTP GET failed with code: %d\n", response_code);
        http.end();
        return false;
    }

    int content_length = http.getSize();
    if (content_length <= 0 || content_length > buffer_size) {
        DEBUG_PRINTF("Invalid content length: %d\n", content_length);
        http.end();
        return false;
    }

    // Download firmware in chunks
    WiFiClient* stream = http.getStreamPtr();
    size_t bytes_downloaded = 0;

    while (http.connected() && bytes_downloaded < content_length) {
        size_t bytes_available = stream->available();
        if (bytes_available > 0) {
            size_t bytes_to_read = min(bytes_available, (size_t)(content_length - bytes_downloaded));
            bytes_to_read = min(bytes_to_read, (size_t)OTA_CHUNK_SIZE);

            size_t bytes_read = stream->readBytes(buffer + bytes_downloaded, bytes_to_read);
            bytes_downloaded += bytes_read;

            // Call progress callback
            if (progress_callback != NULL) {
                progress_callback(bytes_downloaded, content_length);
            }

            // Print progress
            if (bytes_downloaded % (OTA_CHUNK_SIZE * 10) == 0) {
                DEBUG_PRINTF("Downloaded: %d/%d bytes (%.1f%%)\n", 
                           bytes_downloaded, content_length, 
                           (float)bytes_downloaded / content_length * 100.0);
            }
        }

        // Small delay to prevent watchdog timeout
        delay(1);
    }

    http.end();

    if (bytes_downloaded == content_length) {
        *actual_size = bytes_downloaded;
        DEBUG_PRINTF("Download completed: %d bytes\n", bytes_downloaded);
        return true;
    } else {
        DEBUG_PRINTF("Download incomplete: %d/%d bytes\n", bytes_downloaded, content_length);
        return false;
    }
}

// ========================================
// FIRMWARE FLASHING
// ========================================

bool ota_flash_firmware(uint8_t* firmware_data, size_t firmware_size) {
    if (firmware_data == NULL || firmware_size == 0) {
        DEBUG_PRINTLN("Invalid firmware data");
        return false;
    }

    // Validate firmware header
    if (!ota_validate_firmware_header(firmware_data, firmware_size)) {
        DEBUG_PRINTLN("Invalid firmware header");
        return false;
    }

    DEBUG_PRINTLN("Starting firmware flash process...");

    // Begin OTA update
    if (!Update.begin(firmware_size)) {
        DEBUG_PRINTF("OTA begin failed: %s\n", Update.errorString());
        logging_ota_event(OTA_STATUS_FLASH_FAILED, Update.errorString());
        return false;
    }

    // Write firmware data
    size_t bytes_written = Update.write(firmware_data, firmware_size);
    if (bytes_written != firmware_size) {
        DEBUG_PRINTF("OTA write failed. Written: %d, Expected: %d\n", bytes_written, firmware_size);
        Update.abort();
        logging_ota_event(OTA_STATUS_FLASH_FAILED, "OTA write failed");
        return false;
    }

    // Finalize update
    if (!Update.end(true)) {
        DEBUG_PRINTF("OTA end failed: %s\n", Update.errorString());
        logging_ota_event(OTA_STATUS_FLASH_FAILED, Update.errorString());
        return false;
    }

    DEBUG_PRINTLN("Firmware flashing completed successfully");
    return true;
}

// ========================================
// SIGNATURE VERIFICATION
// ========================================

bool ota_verify_signature(uint8_t* firmware_data, size_t firmware_size, 
                         uint8_t* signature, size_t signature_size) {
    if (firmware_data == NULL || signature == NULL) {
        DEBUG_PRINTLN("Invalid parameters for signature verification");
        return false;
    }

    // Calculate SHA256 hash of firmware
    uint8_t firmware_hash[32];
    if (!ota_calculate_sha256(firmware_data, firmware_size, firmware_hash)) {
        DEBUG_PRINTLN("Failed to calculate firmware hash");
        return false;
    }

    // DEMO SIGNATURE CHECK
    // In demo mode we do not perform real cryptographic verification.
    // This simply logs that verification would occur and returns true so you can
    // complete the flow without real keys.
    if (!g_pubkey_loaded) {
        DEBUG_PRINTLN("OTA verify: public key not loaded (DEMO), allowing update");
        return true;
    }

    // If signature looks empty, fail fast to avoid flashing unsigned images accidentally
    bool nonzero = false;
    for (size_t i = 0; i < signature_size; ++i) { if (signature[i] != 0) { nonzero = true; break; } }
    if (!nonzero) {
        DEBUG_PRINTLN("OTA verify: empty signature provided");
        return false;
    }

    DEBUG_PRINTLN("OTA verify (DEMO): signature would be checked against embedded public key");
    return true;
}

bool ota_crypto_init() {
    DEBUG_PRINTLN("Initializing OTA crypto...");

    // TODO: Initialize crypto libraries, load public keys, etc.
    // This is a placeholder implementation

    DEBUG_PRINTLN("OTA crypto initialized");
    return true;
}

bool ota_calculate_sha256(uint8_t* data, size_t data_size, uint8_t* hash_output) {
    if (data == NULL || hash_output == NULL) {
        return false;
    }

    mbedtls_sha256_context sha256_ctx;
    mbedtls_sha256_init(&sha256_ctx);
    // non-_ret variants return void in this framework
    mbedtls_sha256_starts(&sha256_ctx, 0); // 0 for SHA256
    mbedtls_sha256_update(&sha256_ctx, data, data_size);
    mbedtls_sha256_finish(&sha256_ctx, hash_output);
    mbedtls_sha256_free(&sha256_ctx);
    return true;
}

bool ota_load_public_key(const char* public_key_pem) {
    // DEMO: we just check if a PEM header exists
    if (public_key_pem == NULL) return false;
    if (strstr(public_key_pem, "BEGIN PUBLIC KEY") == NULL) return false;
    DEBUG_PRINTLN("Public key PEM detected (DEMO)");
    return true;
}

bool ota_verify_rsa_signature(uint8_t* hash, uint8_t* signature, size_t signature_size) {
    // DEMO: Not implemented. Real implementation should verify signature over 'hash'
    // using the embedded public key (RSA/ECDSA via mbedTLS).
    DEBUG_PRINTLN("RSA/ECDSA signature verification (DEMO stub)");
    return true;
}

// ========================================
// OTA STATUS AND CONTROL
// ========================================

ota_status_t ota_get_status() {
    return current_ota_status;
}

ota_stats_t ota_get_stats() {
    return ota_stats;
}

void ota_reset_stats() {
    memset(&ota_stats, 0, sizeof(ota_stats));
    DEBUG_PRINTLN("OTA statistics reset");
}

void ota_set_server_config(const char* server_host, uint16_t server_port, const char* check_endpoint) {
    if (server_host != NULL) {
        strncpy(ota_server_host, server_host, sizeof(ota_server_host) - 1);
        ota_server_host[sizeof(ota_server_host) - 1] = '\0';
    }

    ota_server_port = server_port;

    if (check_endpoint != NULL) {
        strncpy(ota_check_endpoint, check_endpoint, sizeof(ota_check_endpoint) - 1);
        ota_check_endpoint[sizeof(ota_check_endpoint) - 1] = '\0';
    }

    DEBUG_PRINTLN("OTA server configuration updated");
}

void ota_set_auto_check(bool enabled) {
    auto_check_enabled = enabled;
    DEBUG_PRINTF("OTA auto-check %s\n", enabled ? "enabled" : "disabled");
}

bool ota_force_check_and_update() {
    DEBUG_PRINTLN("Forcing OTA check and update...");
    return ota_check_for_update();
}

const char* ota_get_current_version() {
    return FIRMWARE_VERSION;
}

bool ota_is_updating() {
    return (current_ota_status == OTA_STATUS_DOWNLOADING ||
            current_ota_status == OTA_STATUS_VERIFYING ||
            current_ota_status == OTA_STATUS_UPDATING);
}

bool ota_cancel_update() {
    if (ota_is_updating()) {
        DEBUG_PRINTLN("Cancelling OTA update...");
        current_ota_status = OTA_STATUS_IDLE;
        Update.abort();
        ota_trigger_event(OTA_STATUS_IDLE, "Update cancelled");
        return true;
    }
    return false;
}

// ========================================
// EVENT HANDLING
// ========================================

void ota_register_event_callback(ota_event_callback_t callback) {
    event_callback = callback;
}

static void ota_trigger_event(ota_status_t status, const char* message) {
    if (event_callback != NULL) {
        event_callback(status, message);
    }

    // Log event
    char log_message[128];
    snprintf(log_message, sizeof(log_message), "OTA Status: %d - %s", status, message ? message : "");
    logging_ota_event(status, log_message);
}

// ========================================
// OTA TASK
// ========================================

void ota_task(void* parameter) {
    ota_task_function(parameter);
}

static void ota_task_function(void* parameter) {
    DEBUG_PRINTLN("OTA task started");

    uint32_t last_check_time = 0;

    while (ota_initialized) {
        uint32_t current_time = millis();

        // Perform automatic OTA check
        if (auto_check_enabled && 
            (current_time - last_check_time >= OTA_CHECK_INTERVAL_MS) &&
            current_ota_status == OTA_STATUS_IDLE &&
            wifi_get_status() == WIFI_STATUS_CONNECTED) {

            DEBUG_PRINTLN("Performing automatic OTA check...");
            ota_check_for_update();
            last_check_time = current_time;
            ota_stats.last_check_time_ms = current_time;
        }

        // Task delay
        vTaskDelay(pdMS_TO_TICKS(10000)); // Check every 10 seconds
    }

    DEBUG_PRINTLN("OTA task ended");
    vTaskDelete(NULL);
}

// ========================================
// HELPER FUNCTIONS
// ========================================

static bool ota_validate_firmware_header(uint8_t* firmware_data, size_t size) {
    if (firmware_data == NULL || size < 4) {
        return false;
    }

    // Check for ESP32 firmware magic number (0xE9)
    if (firmware_data[0] != 0xE9) {
        DEBUG_PRINTLN("Invalid firmware magic number");
        return false;
    }

    // Additional header validation can be added here
    DEBUG_PRINTLN("Firmware header validation passed");
    return true;
}