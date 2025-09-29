#ifndef TAMPER_H
#define TAMPER_H

#include "config.h"
#include "driver/gpio.h"

// ========================================
// TAMPER DETECTION MODULE
// ========================================

/**
 * Tamper detection and safe mode module
 * Monitors GPIO pins and PCB traces for physical tampering
 */

// Tamper detection status enumeration
typedef enum {
    TAMPER_STATUS_NORMAL = 0,
    TAMPER_STATUS_PIN1_TRIGGERED,
    TAMPER_STATUS_PIN2_TRIGGERED,
    TAMPER_STATUS_BOTH_TRIGGERED,
    TAMPER_STATUS_SAFE_MODE,
    TAMPER_STATUS_ERROR
} tamper_status_t;

// Tamper event types
typedef enum {
    TAMPER_EVENT_NONE = 0,
    TAMPER_EVENT_PIN1_LOW,
    TAMPER_EVENT_PIN1_HIGH,
    TAMPER_EVENT_PIN2_LOW,
    TAMPER_EVENT_PIN2_HIGH,
    TAMPER_EVENT_BOTH_PINS,
    TAMPER_EVENT_ENCLOSURE_OPEN,
    TAMPER_EVENT_PCB_TRACE_CUT,
    TAMPER_EVENT_VOLTAGE_ANOMALY,
    TAMPER_EVENT_SAFE_MODE_ENTERED
} tamper_event_type_t;

// Tamper configuration structure
typedef struct {
    gpio_num_t pin1;
    gpio_num_t pin2;
    bool pullup_enabled;
    uint32_t debounce_time_ms;
    bool safe_mode_on_tamper;
    bool send_alerts;
    uint8_t sensitivity_level;  // 1-10, higher = more sensitive
} tamper_config_t;

// Tamper statistics structure
typedef struct {
    uint32_t total_events;
    uint32_t pin1_events;
    uint32_t pin2_events;
    uint32_t false_positives;
    uint32_t safe_mode_entries;
    uint32_t last_event_time_ms;
    tamper_event_type_t last_event_type;
    uint32_t monitoring_uptime_ms;
} tamper_stats_t;

// Tamper event structure for logging
typedef struct {
    uint32_t timestamp;
    tamper_event_type_t event_type;
    uint8_t pin_states;  // Bit 0: Pin1, Bit 1: Pin2
    uint8_t severity;    // 1-5, higher = more severe
    char description[64];
} tamper_event_t;

// ========================================
// TAMPER DETECTION FUNCTIONS
// ========================================

/**
 * Initialize tamper detection module
 * @return true if successful, false otherwise
 */
bool tamper_init();

/**
 * Initialize tamper detection with custom configuration
 * @param config Tamper configuration structure
 * @return true if successful, false otherwise
 */
bool tamper_init_with_config(tamper_config_t* config);

/**
 * Start tamper monitoring
 * @return true if successful, false otherwise
 */
bool tamper_start_monitoring();

/**
 * Stop tamper monitoring
 */
void tamper_stop_monitoring();

/**
 * Check current tamper status
 * @return Current tamper status
 */
tamper_status_t tamper_get_status();

/**
 * Read current pin states
 * @param pin1_state Pointer to store pin1 state
 * @param pin2_state Pointer to store pin2 state
 * @return true if successful, false otherwise
 */
bool tamper_read_pins(bool* pin1_state, bool* pin2_state);

/**
 * Enter safe mode (disable camera, clear memory, etc.)
 * @param reason Reason for entering safe mode
 */
void tamper_enter_safe_mode(const char* reason);

/**
 * Exit safe mode and resume normal operation
 * @return true if successful, false otherwise
 */
bool tamper_exit_safe_mode();

/**
 * Check if device is in safe mode
 * @return true if in safe mode, false otherwise
 */
bool tamper_is_safe_mode();

/**
 * Get tamper statistics
 * @return Tamper statistics structure
 */
tamper_stats_t tamper_get_stats();

/**
 * Reset tamper statistics
 */
void tamper_reset_stats();

/**
 * Set tamper sensitivity level
 * @param level Sensitivity level (1-10)
 */
void tamper_set_sensitivity(uint8_t level);

/**
 * Enable/disable safe mode on tamper detection
 * @param enabled true to enable, false to disable
 */
void tamper_set_safe_mode_enabled(bool enabled);

/**
 * Register tamper event callback
 * @param callback Callback function pointer
 */
void tamper_register_event_callback(void (*callback)(tamper_event_t* event));

/**
 * Clear all tamper events and reset to normal status
 */
void tamper_clear_events();

/**
 * Tamper monitoring task for FreeRTOS
 * @param parameter Task parameter (unused)
 */
void tamper_task(void* parameter);

// ========================================
// ADVANCED TAMPER DETECTION
// ========================================

/**
 * Initialize advanced tamper detection (voltage monitoring, etc.)
 * @return true if successful, false otherwise
 */
bool tamper_init_advanced();

/**
 * Check power supply voltage for anomalies
 * @param voltage Pointer to store current voltage
 * @return true if voltage normal, false if anomaly detected
 */
bool tamper_check_voltage(float* voltage);

/**
 * Perform PCB trace continuity check
 * @return true if traces intact, false if cut detected
 */
bool tamper_check_pcb_traces();

/**
 * Check enclosure status (if available)
 * @return true if enclosure secure, false if opened
 */
bool tamper_check_enclosure();

/**
 * Perform self-test of tamper detection system
 * @return true if self-test passed, false otherwise
 */
bool tamper_self_test();

// ========================================
// SAFE MODE FUNCTIONS
// ========================================

/**
 * Initialize safe mode configuration
 * @return true if successful, false otherwise
 */
bool tamper_safe_mode_init();

/**
 * Clear sensitive data from memory
 */
void tamper_clear_sensitive_data();

/**
 * Disable all peripherals (camera, WiFi, etc.)
 */
void tamper_disable_peripherals();

/**
 * Enable minimal operation mode
 */
void tamper_enable_minimal_mode();

/**
 * Send tamper alert to server
 * @param event Tamper event structure
 * @return true if alert sent successfully, false otherwise
 */
bool tamper_send_alert(tamper_event_t* event);

// ========================================
// GPIO INTERRUPT HANDLERS
// ========================================

/**
 * GPIO interrupt handler for tamper pins
 * @param arg GPIO interrupt argument
 */
void IRAM_ATTR tamper_gpio_isr_handler(void* arg);

/**
 * Install GPIO interrupt handlers
 * @return true if successful, false otherwise
 */
bool tamper_install_isr_handlers();

/**
 * Uninstall GPIO interrupt handlers
 */
void tamper_uninstall_isr_handlers();

// ========================================
// TAMPER TASK HANDLE
// ========================================
extern TaskHandle_t tamper_task_handle;

// ========================================
// TAMPER EVENT CALLBACK
// ========================================
extern void (*tamper_event_callback)(tamper_event_t* event);

// ========================================
// TAMPER STATUS GLOBALS
// ========================================
extern volatile tamper_status_t current_tamper_status;
extern volatile bool safe_mode_active;

#endif // TAMPER_H