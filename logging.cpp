/**
 * ESP32-CAM Security Firmware - Logging Module
 * 
 * Comprehensive logging system for boot events, tamper alerts, and OTA events
 * 
 * Features:
 * - Multi-destination logging (Flash, SD card, Serial)
 * - Log level filtering and categorization
 * - Automatic log rotation and file management
 * - Timestamp support with configurable format
 * - JSON export capabilities
 * - Persistent storage across reboots
 * - Thread-safe operation with FreeRTOS
 */

#include "logging.h"

// ========================================
// GLOBAL VARIABLES
// ========================================

// Log configuration and statistics
log_config_t log_config = {
    .level = LOG_LEVEL_INFO,
    .enable_flash = true,
    .enable_sd = false,
    .enable_serial = true,
    .max_file_size = LOG_MAX_FILE_SIZE,
    .max_files = LOG_MAX_FILES,
    .auto_rotate = true,
    .timestamp_enabled = true
};

log_stats_t log_stats = {0};
uint32_t log_sequence_number = 1;

// File system handles
static bool flash_storage_available = false;
static bool sd_storage_available = false;

// Current log file
static File current_log_file;
static String current_log_filename;

// Log buffer for atomic writes
static char log_buffer[LOG_BUFFER_SIZE];
static SemaphoreHandle_t log_mutex = NULL;

// System start time for timestamping
static uint32_t system_start_time = 0;

// ========================================
// FORWARD DECLARATIONS
// ========================================

static bool logging_write_entry_to_storage(log_entry_t* entry);
static bool logging_write_to_serial(log_entry_t* entry);
static bool logging_format_entry(log_entry_t* entry, char* buffer, size_t buffer_size);
static String logging_get_log_level_string(log_level_t level);
static String logging_get_entry_type_string(log_entry_type_t type);
static bool logging_should_log(log_level_t level);
static String logging_generate_filename();

// ========================================
// LOGGING INITIALIZATION
// ========================================

bool logging_init() {
    DEBUG_PRINTLN("Initializing logging module...");

    // Create mutex for thread-safe logging
    log_mutex = xSemaphoreCreateMutex();
    if (log_mutex == NULL) {
        DEBUG_PRINTLN("Failed to create log mutex");
        return false;
    }

    // Initialize system start time
    system_start_time = millis();

    // Initialize storage systems
    flash_storage_available = logging_init_flash_storage();
    sd_storage_available = logging_init_sd_storage();

    if (!flash_storage_available && !sd_storage_available && !log_config.enable_serial) {
        DEBUG_PRINTLN("No logging destinations available");
        return false;
    }

    // Initialize statistics
    memset(&log_stats, 0, sizeof(log_stats));
    log_stats.flash_available = flash_storage_available;
    log_stats.sd_available = sd_storage_available;

    // Generate initial log filename
    current_log_filename = logging_generate_filename();

    DEBUG_PRINTF("Logging initialized. Flash: %s, SD: %s, Serial: %s\n",
                flash_storage_available ? "Yes" : "No",
                sd_storage_available ? "Yes" : "No",
                log_config.enable_serial ? "Yes" : "No");

    return true;
}

bool logging_init_with_config(log_config_t* config) {
    if (config != NULL) {
        memcpy(&log_config, config, sizeof(log_config_t));
    }
    return logging_init();
}

void logging_deinit() {
    DEBUG_PRINTLN("Deinitializing logging module...");

    // Close current log file
    if (current_log_file) {
        current_log_file.close();
    }

    // Delete mutex
    if (log_mutex != NULL) {
        vSemaphoreDelete(log_mutex);
        log_mutex = NULL;
    }

    DEBUG_PRINTLN("Logging module deinitialized");
}

// ========================================
// STORAGE INITIALIZATION
// ========================================

bool logging_init_flash_storage() {
    if (!log_config.enable_flash) {
        return false;
    }

    DEBUG_PRINTLN("Initializing flash storage (LittleFS)...");

    if (!LittleFS.begin(true)) {
        DEBUG_PRINTLN("Failed to initialize LittleFS");
        return false;
    }

    // Create logs directory
    if (!LittleFS.exists("/logs")) {
        if (!LittleFS.mkdir("/logs")) {
            DEBUG_PRINTLN("Failed to create logs directory");
            return false;
        }
    }

    DEBUG_PRINTLN("Flash storage initialized successfully");
    return true;
}

bool logging_init_sd_storage() {
    if (!log_config.enable_sd) {
        return false;
    }

    DEBUG_PRINTLN("Initializing SD card storage...");

    // TODO: Initialize SD card
    // This is a placeholder implementation

    DEBUG_PRINTLN("SD card not implemented yet");
    return false;
}

// ========================================
// LOG WRITING FUNCTIONS
// ========================================

bool logging_write(log_entry_type_t type, log_level_t level, const char* module, const char* message) {
    if (!logging_should_log(level) || message == NULL) {
        return false;
    }

    // Take mutex for thread safety
    if (log_mutex != NULL && xSemaphoreTake(log_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        return false;
    }

    // Create log entry
    log_entry_t entry;
    entry.timestamp = logging_get_timestamp();
    entry.type = type;
    entry.level = level;
    entry.sequence_number = log_sequence_number++;

    strncpy(entry.module, module ? module : "UNKNOWN", sizeof(entry.module) - 1);
    entry.module[sizeof(entry.module) - 1] = '\0';

    strncpy(entry.message, message, sizeof(entry.message) - 1);
    entry.message[sizeof(entry.message) - 1] = '\0';

    // Write to enabled destinations
    bool success = true;

    if (log_config.enable_serial) {
        if (!logging_write_to_serial(&entry)) {
            success = false;
        }
    }

    if ((flash_storage_available || sd_storage_available)) {
        if (!logging_write_entry_to_storage(&entry)) {
            success = false;
        }
    }

    if (success) {
        log_stats.total_entries++;

        // Update type-specific counters
        switch (type) {
            case LOG_TYPE_BOOT:
                log_stats.boot_events++;
                break;
            case LOG_TYPE_TAMPER:
                log_stats.tamper_events++;
                break;
            case LOG_TYPE_OTA:
                log_stats.ota_events++;
                break;
            case LOG_TYPE_ERROR:
                log_stats.error_events++;
                break;
            default:
                break;
        }
    }

    // Release mutex
    if (log_mutex != NULL) {
        xSemaphoreGive(log_mutex);
    }

    return success;
}

bool logging_printf(log_entry_type_t type, log_level_t level, const char* module, const char* format, ...) {
    if (!logging_should_log(level) || format == NULL) {
        return false;
    }

    char message[256];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    return logging_write(type, level, module, message);
}

// ========================================
// SPECIALIZED LOG FUNCTIONS
// ========================================

bool logging_boot_event(const char* event) {
    return logging_write(LOG_TYPE_BOOT, LOG_LEVEL_INFO, "BOOT", event);
}

bool logging_tamper_event(uint8_t tamper_type, const char* description) {
    char message[128];
    snprintf(message, sizeof(message), "Type=%d: %s", tamper_type, description ? description : "Unknown");
    return logging_write(LOG_TYPE_TAMPER, LOG_LEVEL_WARN, "TAMPER", message);
}

bool logging_ota_event(uint8_t ota_status, const char* description) {
    char message[128];
    snprintf(message, sizeof(message), "Status=%d: %s", ota_status, description ? description : "Unknown");
    return logging_write(LOG_TYPE_OTA, LOG_LEVEL_INFO, "OTA", message);
}

bool logging_camera_event(const char* event_type, const char* description) {
    char message[128];
    snprintf(message, sizeof(message), "%s: %s", event_type ? event_type : "EVENT", description ? description : "");
    return logging_write(LOG_TYPE_CAMERA, LOG_LEVEL_INFO, "CAMERA", message);
}

bool logging_wifi_event(const char* event_type, const char* description) {
    char message[128];
    snprintf(message, sizeof(message), "%s: %s", event_type ? event_type : "EVENT", description ? description : "");
    return logging_write(LOG_TYPE_WIFI, LOG_LEVEL_INFO, "WIFI", message);
}

bool logging_system_error(uint32_t error_code, const char* description) {
    char message[128];
    snprintf(message, sizeof(message), "Error 0x%x: %s", error_code, description ? description : "Unknown error");
    return logging_write(LOG_TYPE_ERROR, LOG_LEVEL_ERROR, "SYSTEM", message);
}

// ========================================
// STORAGE FUNCTIONS
// ========================================

static bool logging_write_entry_to_storage(log_entry_t* entry) {
    if (entry == NULL) {
        return false;
    }

    bool success = false;

    // Write to flash storage
    if (flash_storage_available && log_config.enable_flash) {
        if (logging_write_to_flash(entry)) {
            log_stats.flash_writes++;
            success = true;
        }
    }

    // Write to SD storage
    if (sd_storage_available && log_config.enable_sd) {
        if (logging_write_to_sd(entry)) {
            log_stats.sd_writes++;
            success = true;
        }
    }

    return success;
}

bool logging_write_to_flash(log_entry_t* entry) {
    if (entry == NULL || !flash_storage_available) {
        return false;
    }

    // Format log entry
    if (!logging_format_entry(entry, log_buffer, sizeof(log_buffer))) {
        return false;
    }

    // Open/create log file
    String filepath = "/logs/" + current_log_filename;

    // Check if file rotation is needed
    if (log_config.auto_rotate && LittleFS.exists(filepath)) {
        File file = LittleFS.open(filepath, "r");
        if (file && file.size() > log_config.max_file_size) {
            file.close();
            logging_rotate_files();
            current_log_filename = logging_generate_filename();
            filepath = "/logs/" + current_log_filename;
        }
        if (file) file.close();
    }

    // Open file for appending
    File file = LittleFS.open(filepath, "a");
    if (!file) {
        DEBUG_PRINTF("Failed to open log file: %s\n", filepath.c_str());
        return false;
    }

    // Write log entry
    size_t bytes_written = file.print(log_buffer);
    file.close();

    if (bytes_written > 0) {
        log_stats.current_file_size += bytes_written;
        return true;
    }

    return false;
}

bool logging_write_to_sd(log_entry_t* entry) {
    // TODO: Implement SD card writing
    return false;
}

static bool logging_write_to_serial(log_entry_t* entry) {
    if (entry == NULL || !log_config.enable_serial) {
        return false;
    }

    // Format log entry for serial output
    if (!logging_format_entry(entry, log_buffer, sizeof(log_buffer))) {
        return false;
    }

    // Write to serial
    Serial.print(log_buffer);
    return true;
}

// ========================================
// LOG FORMATTING
// ========================================

static bool logging_format_entry(log_entry_t* entry, char* buffer, size_t buffer_size) {
    if (entry == NULL || buffer == NULL) {
        return false;
    }

    String timestamp_str = "";
    if (log_config.timestamp_enabled) {
        char timestamp_buffer[32];
        if (logging_format_timestamp(entry->timestamp, timestamp_buffer, sizeof(timestamp_buffer))) {
            timestamp_str = "[" + String(timestamp_buffer) + "] ";
        }
    }

    String level_str = logging_get_log_level_string(entry->level);
    String type_str = logging_get_entry_type_string(entry->type);

    int result = snprintf(buffer, buffer_size,
        "%s[%s] [%s] [%s] #%u: %s\n",
        timestamp_str.c_str(),
        level_str.c_str(),
        type_str.c_str(),
        entry->module,
        entry->sequence_number,
        entry->message
    );

    return (result > 0 && result < buffer_size);
}

static String logging_get_log_level_string(log_level_t level) {
    switch (level) {
        case LOG_LEVEL_ERROR:   return "ERROR";
        case LOG_LEVEL_WARN:    return "WARN ";
        case LOG_LEVEL_INFO:    return "INFO ";
        case LOG_LEVEL_DEBUG:   return "DEBUG";
        case LOG_LEVEL_VERBOSE: return "VERB ";
        default:                return "UNKN ";
    }
}

static String logging_get_entry_type_string(log_entry_type_t type) {
    switch (type) {
        case LOG_TYPE_BOOT:     return "BOOT ";
        case LOG_TYPE_TAMPER:   return "TAMPR";
        case LOG_TYPE_OTA:      return "OTA  ";
        case LOG_TYPE_CAMERA:   return "CAM  ";
        case LOG_TYPE_WIFI:     return "WIFI ";
        case LOG_TYPE_SYSTEM:   return "SYS  ";
        case LOG_TYPE_ERROR:    return "ERR  ";
        case LOG_TYPE_SECURITY: return "SEC  ";
        default:                return "UNKN ";
    }
}

// ========================================
// CONFIGURATION AND STATISTICS
// ========================================

log_stats_t logging_get_stats() {
    return log_stats;
}

void logging_reset_stats() {
    memset(&log_stats, 0, sizeof(log_stats));
    log_stats.flash_available = flash_storage_available;
    log_stats.sd_available = sd_storage_available;
    DEBUG_PRINTLN("Logging statistics reset");
}

void logging_set_level(log_level_t level) {
    log_config.level = level;
    DEBUG_PRINTF("Log level set to %d\n", level);
}

log_level_t logging_get_level() {
    return log_config.level;
}

void logging_set_output_targets(bool enable_flash, bool enable_sd, bool enable_serial) {
    log_config.enable_flash = enable_flash;
    log_config.enable_sd = enable_sd;
    log_config.enable_serial = enable_serial;

    DEBUG_PRINTF("Log targets: Flash=%s, SD=%s, Serial=%s\n",
                enable_flash ? "On" : "Off",
                enable_sd ? "On" : "Off",
                enable_serial ? "On" : "Off");
}

static bool logging_should_log(log_level_t level) {
    return (level <= log_config.level);
}

// ========================================
// FILE MANAGEMENT
// ========================================

bool logging_rotate_files() {
    if (!flash_storage_available) {
        return false;
    }

    DEBUG_PRINTLN("Rotating log files...");

    // Close current file
    if (current_log_file) {
        current_log_file.close();
    }

    // Rename existing files
    for (int i = log_config.max_files - 1; i >= 1; i--) {
        String old_name = "/logs/" + String(LOG_FILENAME_PREFIX) + String(i) + ".log";
        String new_name = "/logs/" + String(LOG_FILENAME_PREFIX) + String(i + 1) + ".log";

        if (LittleFS.exists(old_name)) {
            if (i == log_config.max_files - 1) {
                // Delete oldest file
                LittleFS.remove(old_name);
            } else {
                // Rename file
                LittleFS.rename(old_name, new_name);
            }
        }
    }

    // Rename current log file
    String current_path = "/logs/" + current_log_filename;
    String archived_path = "/logs/" + String(LOG_FILENAME_PREFIX) + "1.log";

    if (LittleFS.exists(current_path)) {
        LittleFS.rename(current_path, archived_path);
    }

    // Reset file size counter
    log_stats.current_file_size = 0;

    DEBUG_PRINTLN("Log file rotation completed");
    return true;
}

bool logging_cleanup_old_files(uint8_t keep_count) {
    if (!flash_storage_available || keep_count == 0) {
        return false;
    }

    DEBUG_PRINTF("Cleaning up old log files, keeping %d\n", keep_count);

    // Delete files beyond keep_count
    for (int i = keep_count + 1; i <= log_config.max_files; i++) {
        String filename = "/logs/" + String(LOG_FILENAME_PREFIX) + String(i) + ".log";
        if (LittleFS.exists(filename)) {
            LittleFS.remove(filename);
            DEBUG_PRINTF("Deleted old log file: %s\n", filename.c_str());
        }
    }

    return true;
}

uint32_t logging_get_current_file_size() {
    return log_stats.current_file_size;
}

uint8_t logging_get_file_list(char file_list[][64], uint8_t max_files) {
    if (!flash_storage_available || file_list == NULL) {
        return 0;
    }

    uint8_t file_count = 0;
    File root = LittleFS.open("/logs");

    if (!root || !root.isDirectory()) {
        return 0;
    }

    File file = root.openNextFile();
    while (file && file_count < max_files) {
        if (!file.isDirectory()) {
            strncpy(file_list[file_count], file.name(), 63);
            file_list[file_count][63] = '\0';
            file_count++;
        }
        file = root.openNextFile();
    }

    return file_count;
}

// ========================================
// TIMESTAMP FUNCTIONS
// ========================================

uint32_t logging_get_timestamp() {
    return millis();
}

bool logging_format_timestamp(uint32_t timestamp, char* buffer, size_t buffer_size) {
    if (buffer == NULL) {
        return false;
    }

    // Convert milliseconds to seconds and format
    uint32_t seconds = timestamp / 1000;
    uint32_t milliseconds = timestamp % 1000;

    uint32_t minutes = seconds / 60;
    seconds = seconds % 60;

    uint32_t hours = minutes / 60;
    minutes = minutes % 60;

    uint32_t days = hours / 24;
    hours = hours % 24;

    int result = snprintf(buffer, buffer_size, "%ud%02uh%02um%02u.%03us",
                         days, hours, minutes, seconds, milliseconds);

    return (result > 0 && result < buffer_size);
}

void logging_set_system_time(uint32_t timestamp) {
    system_start_time = timestamp;
    DEBUG_PRINTF("System time set: %u\n", timestamp);
}

// ========================================
// UTILITY FUNCTIONS
// ========================================

static String logging_generate_filename() {
    uint32_t timestamp = millis();
    return String(LOG_FILENAME_PREFIX) + String(timestamp) + ".log";
}

void logging_check_storage_availability(bool* flash_available, bool* sd_available) {
    if (flash_available != NULL) {
        *flash_available = flash_storage_available;
    }
    if (sd_available != NULL) {
        *sd_available = sd_storage_available;
    }
}

// ========================================
// EXPORT FUNCTIONS
// ========================================

bool logging_export_json(char* output_buffer, size_t buffer_size, uint32_t max_entries) {
    if (output_buffer == NULL || !flash_storage_available) {
        return false;
    }

    // TODO: Implement JSON export functionality
    // This would read log entries from files and format them as JSON

    strncpy(output_buffer, "{\"logs\": [], \"message\": \"Export not implemented\"}", buffer_size - 1);
    output_buffer[buffer_size - 1] = '\0';

    return false; // Not implemented yet
}

uint32_t logging_read_file(const char* filename, log_entry_t* entries, uint32_t max_entries) {
    if (filename == NULL || entries == NULL || !flash_storage_available) {
        return 0;
    }

    // TODO: Implement log file reading and parsing
    // This would parse log entries from file back into log_entry_t structures

    return 0; // Not implemented yet
}