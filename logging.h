#ifndef LOGGING_H
#define LOGGING_H

#include "config.h"
#include "FS.h"
#include "LittleFS.h"
#include "SD.h"

// ========================================
// LOGGING MODULE
// ========================================

/**
 * Logging module for boot events, tamper alerts, and OTA events
 * Supports both internal flash (LittleFS) and SD card storage
 */

// Log levels enumeration
typedef enum {
    LOG_LEVEL_NONE = 0,
    LOG_LEVEL_ERROR = 1,
    LOG_LEVEL_WARN = 2,
    LOG_LEVEL_INFO = 3,
    LOG_LEVEL_DEBUG = 4,
    LOG_LEVEL_VERBOSE = 5
} log_level_t;

// Log entry types
typedef enum {
    LOG_TYPE_BOOT = 0,
    LOG_TYPE_TAMPER,
    LOG_TYPE_OTA,
    LOG_TYPE_CAMERA,
    LOG_TYPE_WIFI,
    LOG_TYPE_SYSTEM,
    LOG_TYPE_ERROR,
    LOG_TYPE_SECURITY
} log_entry_type_t;

// Log entry structure
typedef struct {
    uint32_t timestamp;
    log_entry_type_t type;
    log_level_t level;
    char module[16];
    char message[256];
    uint32_t sequence_number;
} log_entry_t;

// Log statistics structure
typedef struct {
    uint32_t total_entries;
    uint32_t boot_events;
    uint32_t tamper_events;
    uint32_t ota_events;
    uint32_t error_events;
    uint32_t current_file_size;
    uint32_t total_files;
    uint32_t flash_writes;
    uint32_t sd_writes;
    bool flash_available;
    bool sd_available;
} log_stats_t;

// Log configuration structure
typedef struct {
    log_level_t level;
    bool enable_flash;
    bool enable_sd;
    bool enable_serial;
    uint32_t max_file_size;
    uint8_t max_files;
    bool auto_rotate;
    bool timestamp_enabled;
} log_config_t;

// ========================================
// LOGGING FUNCTIONS
// ========================================

/**
 * Initialize logging module
 * @return true if successful, false otherwise
 */
bool logging_init();

/**
 * Initialize logging with custom configuration
 * @param config Log configuration structure
 * @return true if successful, false otherwise
 */
bool logging_init_with_config(log_config_t* config);

/**
 * Deinitialize logging module
 */
void logging_deinit();

/**
 * Write log entry
 * @param type Log entry type
 * @param level Log level
 * @param module Module name
 * @param message Log message
 * @return true if successful, false otherwise
 */
bool logging_write(log_entry_type_t type, log_level_t level, const char* module, const char* message);

/**
 * Write formatted log entry
 * @param type Log entry type
 * @param level Log level
 * @param module Module name
 * @param format Printf-style format string
 * @param ... Format arguments
 * @return true if successful, false otherwise
 */
bool logging_printf(log_entry_type_t type, log_level_t level, const char* module, const char* format, ...);

/**
 * Log boot event
 * @param event Boot event description
 * @return true if successful, false otherwise
 */
bool logging_boot_event(const char* event);

/**
 * Log tamper event
 * @param tamper_type Type of tamper detected
 * @param description Event description
 * @return true if successful, false otherwise
 */
bool logging_tamper_event(uint8_t tamper_type, const char* description);

/**
 * Log OTA event
 * @param ota_status OTA operation status
 * @param description Event description
 * @return true if successful, false otherwise
 */
bool logging_ota_event(uint8_t ota_status, const char* description);

/**
 * Log camera event
 * @param event_type Camera event type
 * @param description Event description
 * @return true if successful, false otherwise
 */
bool logging_camera_event(const char* event_type, const char* description);

/**
 * Log WiFi event
 * @param event_type WiFi event type
 * @param description Event description
 * @return true if successful, false otherwise
 */
bool logging_wifi_event(const char* event_type, const char* description);

/**
 * Log system error
 * @param error_code Error code
 * @param description Error description
 * @return true if successful, false otherwise
 */
bool logging_system_error(uint32_t error_code, const char* description);

/**
 * Get log statistics
 * @return Log statistics structure
 */
log_stats_t logging_get_stats();

/**
 * Reset log statistics
 */
void logging_reset_stats();

/**
 * Set log level
 * @param level New log level
 */
void logging_set_level(log_level_t level);

/**
 * Get current log level
 * @return Current log level
 */
log_level_t logging_get_level();

/**
 * Enable/disable log storage location
 * @param enable_flash Enable flash storage
 * @param enable_sd Enable SD card storage
 * @param enable_serial Enable serial output
 */
void logging_set_output_targets(bool enable_flash, bool enable_sd, bool enable_serial);

// ========================================
// LOG FILE MANAGEMENT
// ========================================

/**
 * Rotate log files
 * @return true if successful, false otherwise
 */
bool logging_rotate_files();

/**
 * Delete old log files
 * @param keep_count Number of files to keep
 * @return true if successful, false otherwise
 */
bool logging_cleanup_old_files(uint8_t keep_count);

/**
 * Get current log file size
 * @return File size in bytes
 */
uint32_t logging_get_current_file_size();

/**
 * Get log file list
 * @param file_list Array to store file names
 * @param max_files Maximum number of files to list
 * @return Number of files found
 */
uint8_t logging_get_file_list(char file_list[][64], uint8_t max_files);

/**
 * Read log entries from file
 * @param filename Log file name
 * @param entries Array to store log entries
 * @param max_entries Maximum number of entries to read
 * @return Number of entries read
 */
uint32_t logging_read_file(const char* filename, log_entry_t* entries, uint32_t max_entries);

/**
 * Export logs to JSON format
 * @param output_buffer Buffer to store JSON output
 * @param buffer_size Size of output buffer
 * @param max_entries Maximum number of entries to export
 * @return true if successful, false otherwise
 */
bool logging_export_json(char* output_buffer, size_t buffer_size, uint32_t max_entries);

// ========================================
// LOG MACROS FOR CONVENIENCE
// ========================================

#define LOG_ERROR(module, message) logging_write(LOG_TYPE_ERROR, LOG_LEVEL_ERROR, module, message)
#define LOG_WARN(module, message) logging_write(LOG_TYPE_SYSTEM, LOG_LEVEL_WARN, module, message)
#define LOG_INFO(module, message) logging_write(LOG_TYPE_SYSTEM, LOG_LEVEL_INFO, module, message)
#define LOG_DEBUG(module, message) logging_write(LOG_TYPE_SYSTEM, LOG_LEVEL_DEBUG, module, message)

#define LOG_ERRORF(module, format, ...) logging_printf(LOG_TYPE_ERROR, LOG_LEVEL_ERROR, module, format, ##__VA_ARGS__)
#define LOG_WARNF(module, format, ...) logging_printf(LOG_TYPE_SYSTEM, LOG_LEVEL_WARN, module, format, ##__VA_ARGS__)
#define LOG_INFOF(module, format, ...) logging_printf(LOG_TYPE_SYSTEM, LOG_LEVEL_INFO, module, format, ##__VA_ARGS__)
#define LOG_DEBUGF(module, format, ...) logging_printf(LOG_TYPE_SYSTEM, LOG_LEVEL_DEBUG, module, format, ##__VA_ARGS__)

// ========================================
// STORAGE FUNCTIONS
// ========================================

/**
 * Initialize flash storage (LittleFS)
 * @return true if successful, false otherwise
 */
bool logging_init_flash_storage();

/**
 * Initialize SD card storage
 * @return true if successful, false otherwise
 */
bool logging_init_sd_storage();

/**
 * Write entry to flash storage
 * @param entry Log entry to write
 * @return true if successful, false otherwise
 */
bool logging_write_to_flash(log_entry_t* entry);

/**
 * Write entry to SD card storage
 * @param entry Log entry to write
 * @return true if successful, false otherwise
 */
bool logging_write_to_sd(log_entry_t* entry);

/**
 * Check storage availability
 * @param flash_available Pointer to store flash availability
 * @param sd_available Pointer to store SD availability
 */
void logging_check_storage_availability(bool* flash_available, bool* sd_available);

// ========================================
// TIMESTAMP FUNCTIONS
// ========================================

/**
 * Get current timestamp
 * @return Current timestamp in milliseconds
 */
uint32_t logging_get_timestamp();

/**
 * Format timestamp to string
 * @param timestamp Timestamp to format
 * @param buffer Output buffer
 * @param buffer_size Size of output buffer
 * @return true if successful, false otherwise
 */
bool logging_format_timestamp(uint32_t timestamp, char* buffer, size_t buffer_size);

/**
 * Set system time for timestamping
 * @param timestamp Current time in seconds since epoch
 */
void logging_set_system_time(uint32_t timestamp);

// ========================================
// LOG GLOBALS
// ========================================
extern log_config_t log_config;
extern log_stats_t log_stats;
extern uint32_t log_sequence_number;

#endif // LOGGING_H