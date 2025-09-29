#ifndef OTA_H
#define OTA_H

#include "config.h"
#include "Update.h"
#include "HTTPClient.h"
#include "mbedtls/sha256.h"

// ========================================
// OTA MODULE
// ========================================

/**
 * Over-The-Air update module with signature verification
 * Handles secure firmware updates from remote server
 */

// OTA update status enumeration
typedef enum {
    OTA_STATUS_IDLE = 0,
    OTA_STATUS_CHECKING,
    OTA_STATUS_DOWNLOADING,
    OTA_STATUS_VERIFYING,
    OTA_STATUS_UPDATING,
    OTA_STATUS_SUCCESS,
    OTA_STATUS_ERROR,
    OTA_STATUS_SIGNATURE_INVALID,
    OTA_STATUS_DOWNLOAD_FAILED,
    OTA_STATUS_FLASH_FAILED
} ota_status_t;

// OTA firmware information structure
typedef struct {
    char version[16];
    char download_url[256];
    uint32_t firmware_size;
    uint8_t signature[OTA_SIGNATURE_SIZE];
    char release_notes[512];
    uint32_t timestamp;
    bool force_update;
} ota_firmware_info_t;

// OTA statistics structure
typedef struct {
    uint32_t check_attempts;
    uint32_t successful_checks;
    uint32_t downloads_attempted;
    uint32_t downloads_completed;
    uint32_t updates_applied;
    uint32_t signature_failures;
    uint32_t last_check_time_ms;
    uint32_t last_update_time_ms;
} ota_stats_t;

// OTA progress callback function type
typedef void (*ota_progress_callback_t)(size_t current, size_t total);

// ========================================
// OTA FUNCTIONS
// ========================================

/**
 * Initialize OTA module
 * @return true if successful, false otherwise
 */
bool ota_init();

/**
 * Check for firmware updates
 * @return true if update available, false otherwise
 */
bool ota_check_for_update();

/**
 * Get latest firmware information from server
 * @param firmware_info Pointer to store firmware information
 * @return true if successful, false otherwise
 */
bool ota_get_firmware_info(ota_firmware_info_t* firmware_info);

/**
 * Download and apply firmware update
 * @param firmware_info Firmware information structure
 * @param progress_callback Optional progress callback function
 * @return true if successful, false otherwise
 */
bool ota_download_and_update(ota_firmware_info_t* firmware_info, ota_progress_callback_t progress_callback);

/**
 * Download firmware to buffer for verification
 * @param url Firmware download URL
 * @param buffer Output buffer (must be pre-allocated)
 * @param buffer_size Size of output buffer
 * @param actual_size Pointer to store actual downloaded size
 * @param progress_callback Optional progress callback function
 * @return true if successful, false otherwise
 */
bool ota_download_firmware(const char* url, uint8_t* buffer, size_t buffer_size, size_t* actual_size, ota_progress_callback_t progress_callback);

/**
 * Verify firmware signature
 * @param firmware_data Firmware binary data
 * @param firmware_size Size of firmware data
 * @param signature Expected signature
 * @param signature_size Size of signature
 * @return true if signature valid, false otherwise
 */
bool ota_verify_signature(uint8_t* firmware_data, size_t firmware_size, uint8_t* signature, size_t signature_size);

/**
 * Flash firmware to device
 * @param firmware_data Firmware binary data
 * @param firmware_size Size of firmware data
 * @return true if successful, false otherwise
 */
bool ota_flash_firmware(uint8_t* firmware_data, size_t firmware_size);

/**
 * Get current OTA status
 * @return Current OTA status
 */
ota_status_t ota_get_status();

/**
 * Get OTA statistics
 * @return OTA statistics structure
 */
ota_stats_t ota_get_stats();

/**
 * Reset OTA statistics
 */
void ota_reset_stats();

/**
 * Set OTA server configuration
 * @param server_host Server hostname or IP
 * @param server_port Server port
 * @param check_endpoint OTA check endpoint
 */
void ota_set_server_config(const char* server_host, uint16_t server_port, const char* check_endpoint);

/**
 * Enable/disable automatic OTA checks
 * @param enabled true to enable, false to disable
 */
void ota_set_auto_check(bool enabled);

/**
 * Force immediate OTA check
 * @return true if update available and initiated, false otherwise
 */
bool ota_force_check_and_update();

/**
 * Get current firmware version
 * @return Firmware version string
 */
const char* ota_get_current_version();

/**
 * Check if OTA update is in progress
 * @return true if update in progress, false otherwise
 */
bool ota_is_updating();

/**
 * Cancel ongoing OTA update
 * @return true if cancelled successfully, false otherwise
 */
bool ota_cancel_update();

/**
 * OTA task for FreeRTOS
 * @param parameter Task parameter (unused)
 */
void ota_task(void* parameter);

// ========================================
// SIGNATURE VERIFICATION FUNCTIONS
// ========================================

/**
 * Initialize crypto module for signature verification
 * @return true if successful, false otherwise
 */
bool ota_crypto_init();

/**
 * Calculate SHA256 hash of firmware
 * @param data Input data
 * @param data_size Size of input data
 * @param hash_output Output buffer for hash (32 bytes)
 * @return true if successful, false otherwise
 */
bool ota_calculate_sha256(uint8_t* data, size_t data_size, uint8_t* hash_output);

/**
 * Load public key for signature verification
 * @param public_key_pem Public key in PEM format
 * @return true if successful, false otherwise
 */
bool ota_load_public_key(const char* public_key_pem);

/**
 * Verify RSA signature (placeholder for advanced crypto)
 * @param hash SHA256 hash of firmware
 * @param signature RSA signature to verify
 * @param signature_size Size of signature
 * @return true if signature valid, false otherwise
 */
bool ota_verify_rsa_signature(uint8_t* hash, uint8_t* signature, size_t signature_size);

// ========================================
// OTA EVENT CALLBACKS
// ========================================

/**
 * OTA event callback function type
 * @param status Current OTA status
 * @param message Optional status message
 */
typedef void (*ota_event_callback_t)(ota_status_t status, const char* message);

/**
 * Register OTA event callback
 * @param callback Callback function pointer
 */
void ota_register_event_callback(ota_event_callback_t callback);

// ========================================
// OTA TASK HANDLE
// ========================================
extern TaskHandle_t ota_task_handle;

// ========================================
// OTA SERVER CONFIGURATION
// ========================================
extern char ota_server_host[64];
extern uint16_t ota_server_port;
extern char ota_check_endpoint[128];

#endif // OTA_H