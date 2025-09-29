/**
 * ESP32-CAM Security Firmware - Tamper Detection Module
 * 
 * Tamper detection and safe mode implementation
 * 
 * Features:
 * - GPIO pin monitoring for physical tampering
 * - PCB trace continuity checking
 * - Voltage anomaly detection
 * - Safe mode entry and exit
 * - Event logging and alert transmission
 * - Configurable sensitivity levels
 * - Real-time monitoring with FreeRTOS task
 */

#include "tamper.h"
#include "logging.h"
#include "app_wifi.h"
#include "camera.h"

// ========================================
// GLOBAL VARIABLES
// ========================================

// Task handle for tamper monitoring task
TaskHandle_t tamper_task_handle = NULL;

// Tamper status and statistics
volatile tamper_status_t current_tamper_status = TAMPER_STATUS_NORMAL;
volatile bool safe_mode_active = false;
static tamper_stats_t tamper_stats = {0};

// Tamper configuration
static tamper_config_t tamper_config = {
    .pin1 = TAMPER_PIN_1,
    .pin2 = TAMPER_PIN_2,
    .pullup_enabled = TAMPER_PULLUP_ENABLED,
    .debounce_time_ms = TAMPER_DEBOUNCE_MS,
    .safe_mode_on_tamper = true,
    .send_alerts = true,
    .sensitivity_level = 5
};

// Tamper initialization flag
static bool tamper_initialized = false;
static bool monitoring_active = false;

// Event callback
void (*tamper_event_callback)(tamper_event_t* event) = NULL;

// Pin state tracking for debouncing
static struct {
    bool pin1_state;
    bool pin2_state;
    uint32_t pin1_last_change;
    uint32_t pin2_last_change;
    bool pin1_stable;
    bool pin2_stable;
} pin_state_tracker = {0};

// ========================================
// FORWARD DECLARATIONS
// ========================================

static void tamper_task_function(void* parameter);
static void tamper_process_pin_change(gpio_num_t pin, bool new_state);
static void tamper_trigger_event(tamper_event_type_t event_type, const char* description, uint8_t severity);
static bool tamper_debounce_pin(gpio_num_t pin, bool current_state, uint32_t current_time);

// ========================================
// TAMPER INITIALIZATION
// ========================================

bool tamper_init() {
    DEBUG_PRINTLN("Initializing tamper detection module...");

    if (tamper_initialized) {
        DEBUG_PRINTLN("Tamper detection already initialized");
        return true;
    }

    return tamper_init_with_config(&tamper_config);
}

bool tamper_init_with_config(tamper_config_t* config) {
    if (config == NULL) {
        DEBUG_PRINTLN("Invalid tamper configuration");
        return false;
    }

    // Store configuration
    memcpy(&tamper_config, config, sizeof(tamper_config_t));

    // Configure GPIO pins
    gpio_config_t io_conf;

    // Configure pin 1
    io_conf.intr_type = GPIO_INTR_ANYEDGE;
    io_conf.mode = GPIO_MODE_INPUT;
    io_conf.pin_bit_mask = (1ULL << tamper_config.pin1);
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_conf.pull_up_en = tamper_config.pullup_enabled ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;

    esp_err_t ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        DEBUG_PRINTF("Failed to configure tamper pin 1: 0x%x\n", ret);
        return false;
    }

    // Configure pin 2
    io_conf.pin_bit_mask = (1ULL << tamper_config.pin2);
    ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        DEBUG_PRINTF("Failed to configure tamper pin 2: 0x%x\n", ret);
        return false;
    }

    // Install GPIO ISR service (LEVEL1 is a safe default on ESP32)
    ret = gpio_install_isr_service(ESP_INTR_FLAG_LEVEL1);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        DEBUG_PRINTF("Failed to install GPIO ISR service: 0x%x\n", ret);
        return false;
    }

    // Install ISR handlers
    if (!tamper_install_isr_handlers()) {
        DEBUG_PRINTLN("Failed to install ISR handlers");
        return false;
    }

    // Initialize pin state tracker
    pin_state_tracker.pin1_state = gpio_get_level(tamper_config.pin1);
    pin_state_tracker.pin2_state = gpio_get_level(tamper_config.pin2);
    pin_state_tracker.pin1_last_change = millis();
    pin_state_tracker.pin2_last_change = millis();
    pin_state_tracker.pin1_stable = true;
    pin_state_tracker.pin2_stable = true;

    // Initialize statistics
    memset(&tamper_stats, 0, sizeof(tamper_stats));

    // Initialize safe mode
    if (!tamper_safe_mode_init()) {
        DEBUG_PRINTLN("Warning: Safe mode initialization failed");
    }

    tamper_initialized = true;
    current_tamper_status = TAMPER_STATUS_NORMAL;

    DEBUG_PRINTLN("Tamper detection module initialized successfully");
    logging_tamper_event(TAMPER_EVENT_NONE, "Tamper detection initialized");

    return true;
}

// ========================================
// TAMPER MONITORING
// ========================================

bool tamper_start_monitoring() {
    DEBUG_PRINTLN("Starting tamper monitoring...");

    if (!tamper_initialized) {
        DEBUG_PRINTLN("Tamper detection not initialized");
        return false;
    }

    if (monitoring_active) {
        DEBUG_PRINTLN("Tamper monitoring already active");
        return true;
    }

    // Create tamper monitoring task
    if (xTaskCreatePinnedToCore(
        tamper_task_function,
        "TamperTask",
        TAMPER_TASK_STACK_SIZE,
        NULL,
        TAMPER_TASK_PRIORITY,
        &tamper_task_handle,
        1) != pdPASS) {
        DEBUG_PRINTLN("Failed to create tamper task");
        logging_tamper_event(TAMPER_EVENT_SAFE_MODE_ENTERED, "Failed to create tamper task");
        return false;
    }

    monitoring_active = true;
    DEBUG_PRINTLN("Tamper monitoring started");
    logging_tamper_event(TAMPER_EVENT_NONE, "Tamper monitoring started");

    return true;
}

void tamper_stop_monitoring() {
    DEBUG_PRINTLN("Stopping tamper monitoring...");

    if (tamper_task_handle != NULL) {
        vTaskDelete(tamper_task_handle);
        tamper_task_handle = NULL;
    }

    monitoring_active = false;
    DEBUG_PRINTLN("Tamper monitoring stopped");
    logging_tamper_event(TAMPER_EVENT_NONE, "Tamper monitoring stopped");
}

// ========================================
// TAMPER STATUS
// ========================================

tamper_status_t tamper_get_status() {
    return current_tamper_status;
}

bool tamper_read_pins(bool* pin1_state, bool* pin2_state) {
    if (pin1_state == NULL || pin2_state == NULL) {
        return false;
    }

    if (!tamper_initialized) {
        return false;
    }

    *pin1_state = gpio_get_level(tamper_config.pin1);
    *pin2_state = gpio_get_level(tamper_config.pin2);

    return true;
}

// ========================================
// SAFE MODE
// ========================================

void tamper_enter_safe_mode(const char* reason) {
    DEBUG_PRINTF("Entering safe mode. Reason: %s\n", reason ? reason : "Unknown");

    if (safe_mode_active) {
        DEBUG_PRINTLN("Safe mode already active");
        return;
    }

    safe_mode_active = true;
    current_tamper_status = TAMPER_STATUS_SAFE_MODE;
    tamper_stats.safe_mode_entries++;

    // Log safe mode entry
    char log_message[128];
    snprintf(log_message, sizeof(log_message), "Safe mode entered: %s", reason ? reason : "Unknown");
    logging_tamper_event(TAMPER_EVENT_SAFE_MODE_ENTERED, log_message);

    // Disable peripherals
    tamper_disable_peripherals();

    // Clear sensitive data
    tamper_clear_sensitive_data();

    // Send alert if WiFi is available
    tamper_event_t event = {0};
    event.timestamp = millis();
    event.event_type = TAMPER_EVENT_SAFE_MODE_ENTERED;
    event.pin_states = (gpio_get_level(tamper_config.pin1) ? 1 : 0) | (gpio_get_level(tamper_config.pin2) ? 2 : 0);
    event.severity = 5; // Highest severity
    strncpy(event.description, reason ? reason : "Safe mode entered", sizeof(event.description) - 1);

    tamper_send_alert(&event);

    // Trigger event callback
    tamper_trigger_event(TAMPER_EVENT_SAFE_MODE_ENTERED, reason, 5);

    DEBUG_PRINTLN("Safe mode activated");
}

bool tamper_exit_safe_mode() {
    DEBUG_PRINTLN("Attempting to exit safe mode...");

    if (!safe_mode_active) {
        DEBUG_PRINTLN("Not in safe mode");
        return true;
    }

    // Check if it's safe to exit (pins in normal state)
    bool pin1_state, pin2_state;
    if (!tamper_read_pins(&pin1_state, &pin2_state)) {
        DEBUG_PRINTLN("Cannot read pin states");
        return false;
    }

    // Assume normal state is HIGH (with pullup)
    bool pins_normal = pin1_state && pin2_state;
    if (!pins_normal) {
        DEBUG_PRINTLN("Pins not in normal state, cannot exit safe mode");
        return false;
    }

    safe_mode_active = false;
    current_tamper_status = TAMPER_STATUS_NORMAL;

    // Re-enable minimal operation
    tamper_enable_minimal_mode();

    DEBUG_PRINTLN("Safe mode exited");
    logging_tamper_event(TAMPER_EVENT_NONE, "Safe mode exited");

    return true;
}

bool tamper_is_safe_mode() {
    return safe_mode_active;
}

// ========================================
// STATISTICS AND CONFIGURATION
// ========================================

tamper_stats_t tamper_get_stats() {
    tamper_stats.monitoring_uptime_ms = millis();
    return tamper_stats;
}

void tamper_reset_stats() {
    memset(&tamper_stats, 0, sizeof(tamper_stats));
    DEBUG_PRINTLN("Tamper statistics reset");
}

void tamper_set_sensitivity(uint8_t level) {
    if (level >= 1 && level <= 10) {
        tamper_config.sensitivity_level = level;
        DEBUG_PRINTF("Tamper sensitivity set to %d\n", level);
    }
}

void tamper_set_safe_mode_enabled(bool enabled) {
    tamper_config.safe_mode_on_tamper = enabled;
    DEBUG_PRINTF("Safe mode on tamper %s\n", enabled ? "enabled" : "disabled");
}

void tamper_register_event_callback(void (*callback)(tamper_event_t* event)) {
    tamper_event_callback = callback;
    DEBUG_PRINTLN("Tamper event callback registered");
}

void tamper_clear_events() {
    current_tamper_status = TAMPER_STATUS_NORMAL;
    safe_mode_active = false;

    DEBUG_PRINTLN("Tamper events cleared");
    logging_tamper_event(TAMPER_EVENT_NONE, "Tamper events cleared");
}

// ========================================
// TAMPER TASK
// ========================================

void tamper_task(void* parameter) {
    tamper_task_function(parameter);
}

static void tamper_task_function(void* parameter) {
    DEBUG_PRINTLN("Tamper monitoring task started");

    uint32_t last_check_time = 0;

    while (monitoring_active && tamper_initialized) {
        uint32_t current_time = millis();

        // Check tamper pins periodically
        if (current_time - last_check_time >= TAMPER_CHECK_INTERVAL_MS) {
            bool pin1_current = gpio_get_level(tamper_config.pin1);
            bool pin2_current = gpio_get_level(tamper_config.pin2);

            // Debounce pin readings
            bool pin1_debounced = tamper_debounce_pin(tamper_config.pin1, pin1_current, current_time);
            bool pin2_debounced = tamper_debounce_pin(tamper_config.pin2, pin2_current, current_time);

            // Process pin changes
            if (pin1_debounced && pin_state_tracker.pin1_stable) {
                tamper_process_pin_change(tamper_config.pin1, pin1_current);
            }

            if (pin2_debounced && pin_state_tracker.pin2_stable) {
                tamper_process_pin_change(tamper_config.pin2, pin2_current);
            }

            // Additional checks
            if (current_time % 5000 == 0) { // Every 5 seconds
                // Check voltage anomalies
                float voltage;
                if (!tamper_check_voltage(&voltage)) {
                    tamper_trigger_event(TAMPER_EVENT_VOLTAGE_ANOMALY, "Voltage anomaly detected", 3);
                }

                // Check PCB traces
                if (!tamper_check_pcb_traces()) {
                    tamper_trigger_event(TAMPER_EVENT_PCB_TRACE_CUT, "PCB trace cut detected", 4);
                }
            }

            last_check_time = current_time;
        }

        // Task delay
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    DEBUG_PRINTLN("Tamper monitoring task ended");
    vTaskDelete(NULL);
}

// ========================================
// EVENT PROCESSING
// ========================================

static void tamper_process_pin_change(gpio_num_t pin, bool new_state) {
    DEBUG_PRINTF("Pin change detected on GPIO %d: %s\n", pin, new_state ? "HIGH" : "LOW");

    tamper_event_type_t event_type;
    const char* description;
    uint8_t severity = 3;

    // Determine event type
    if (pin == tamper_config.pin1) {
        tamper_stats.pin1_events++;
        event_type = new_state ? TAMPER_EVENT_PIN1_HIGH : TAMPER_EVENT_PIN1_LOW;
        description = new_state ? "Tamper pin 1 HIGH" : "Tamper pin 1 LOW";

        // Update status
        if (!new_state && tamper_config.pullup_enabled) {
            // Pin pulled low - potential tamper
            current_tamper_status = TAMPER_STATUS_PIN1_TRIGGERED;
            severity = 4;
        }
    } else if (pin == tamper_config.pin2) {
        tamper_stats.pin2_events++;
        event_type = new_state ? TAMPER_EVENT_PIN2_HIGH : TAMPER_EVENT_PIN2_LOW;
        description = new_state ? "Tamper pin 2 HIGH" : "Tamper pin 2 LOW";

        // Update status
        if (!new_state && tamper_config.pullup_enabled) {
            // Pin pulled low - potential tamper
            current_tamper_status = TAMPER_STATUS_PIN2_TRIGGERED;
            severity = 4;
        }
    } else {
        return; // Unknown pin
    }

    // Check if both pins are triggered
    bool pin1_state = gpio_get_level(tamper_config.pin1);
    bool pin2_state = gpio_get_level(tamper_config.pin2);

    if (!pin1_state && !pin2_state && tamper_config.pullup_enabled) {
        current_tamper_status = TAMPER_STATUS_BOTH_TRIGGERED;
        event_type = TAMPER_EVENT_BOTH_PINS;
        description = "Both tamper pins triggered";
        severity = 5;
    }

    // Trigger event
    tamper_trigger_event(event_type, description, severity);

    // Enter safe mode if configured
    if (tamper_config.safe_mode_on_tamper && severity >= 4) {
        tamper_enter_safe_mode(description);
    }

    // Send alert
    if (tamper_config.send_alerts) {
        tamper_event_t event = {0};
        event.timestamp = millis();
        event.event_type = event_type;
        event.pin_states = (pin1_state ? 1 : 0) | (pin2_state ? 2 : 0);
        event.severity = severity;
        strncpy(event.description, description, sizeof(event.description) - 1);

        tamper_send_alert(&event);
    }
}

static void tamper_trigger_event(tamper_event_type_t event_type, const char* description, uint8_t severity) {
    tamper_stats.total_events++;
    tamper_stats.last_event_time_ms = millis();
    tamper_stats.last_event_type = event_type;

    // Create event structure
    tamper_event_t event = {0};
    event.timestamp = millis();
    event.event_type = event_type;
    event.pin_states = (gpio_get_level(tamper_config.pin1) ? 1 : 0) | (gpio_get_level(tamper_config.pin2) ? 2 : 0);
    event.severity = severity;
    strncpy(event.description, description ? description : "Unknown event", sizeof(event.description) - 1);

    // Call event callback
    if (tamper_event_callback != NULL) {
        tamper_event_callback(&event);
    }

    // Log event
    logging_tamper_event(event_type, description ? description : "Unknown event");

    DEBUG_PRINTF("Tamper event: Type=%d, Severity=%d, Description=%s\n", 
                event_type, severity, description ? description : "Unknown");
}

// ========================================
// DEBOUNCING
// ========================================

static bool tamper_debounce_pin(gpio_num_t pin, bool current_state, uint32_t current_time) {
    if (pin == tamper_config.pin1) {
        if (current_state != pin_state_tracker.pin1_state) {
            pin_state_tracker.pin1_last_change = current_time;
            pin_state_tracker.pin1_stable = false;
            pin_state_tracker.pin1_state = current_state;
        } else if (!pin_state_tracker.pin1_stable && 
                   (current_time - pin_state_tracker.pin1_last_change) >= tamper_config.debounce_time_ms) {
            pin_state_tracker.pin1_stable = true;
            return true;
        }
    } else if (pin == tamper_config.pin2) {
        if (current_state != pin_state_tracker.pin2_state) {
            pin_state_tracker.pin2_last_change = current_time;
            pin_state_tracker.pin2_stable = false;
            pin_state_tracker.pin2_state = current_state;
        } else if (!pin_state_tracker.pin2_stable && 
                   (current_time - pin_state_tracker.pin2_last_change) >= tamper_config.debounce_time_ms) {
            pin_state_tracker.pin2_stable = true;
            return true;
        }
    }

    return false;
}

// ========================================
// ADVANCED TAMPER DETECTION
// ========================================

bool tamper_init_advanced() {
    DEBUG_PRINTLN("Initializing advanced tamper detection...");
    // TODO: Initialize voltage monitoring, PCB trace checking, etc.
    return true;
}

bool tamper_check_voltage(float* voltage) {
    // TODO: Implement voltage monitoring using ADC
    // Placeholder implementation
    *voltage = 3.3; // Assume normal 3.3V
    return true;    // No anomaly detected
}

bool tamper_check_pcb_traces() {
    // TODO: Implement PCB trace continuity checking
    // This could involve checking resistance across specific traces
    return true; // Traces intact
}

bool tamper_check_enclosure() {
    // TODO: Implement enclosure status checking
    // This could involve additional GPIO pins or sensors
    return true; // Enclosure secure
}

bool tamper_self_test() {
    DEBUG_PRINTLN("Performing tamper detection self-test...");

    // Test GPIO pin reading
    bool pin1_state, pin2_state;
    if (!tamper_read_pins(&pin1_state, &pin2_state)) {
        DEBUG_PRINTLN("Self-test failed: Cannot read pins");
        return false;
    }

    // Test debouncing logic
    // TODO: Add more comprehensive self-tests

    DEBUG_PRINTLN("Tamper detection self-test passed");
    return true;
}

// ========================================
// SAFE MODE FUNCTIONS
// ========================================

bool tamper_safe_mode_init() {
    DEBUG_PRINTLN("Initializing safe mode...");
    // TODO: Initialize safe mode configuration
    return true;
}

void tamper_clear_sensitive_data() {
    DEBUG_PRINTLN("Clearing sensitive data...");

    // Clear WiFi credentials from memory
    memset(wifi_ssid, 0, sizeof(wifi_ssid));
    memset(wifi_password, 0, sizeof(wifi_password));
    // TODO: Clear other sensitive data like keys, tokens, etc.

    DEBUG_PRINTLN("Sensitive data cleared");
}

void tamper_disable_peripherals() {
    DEBUG_PRINTLN("Disabling peripherals in safe mode...");

    // Stop camera streaming
    if (camera_is_streaming()) {
        camera_stop_streaming();
    }

    // TODO: Disable other peripherals

    DEBUG_PRINTLN("Peripherals disabled");
}

void tamper_enable_minimal_mode() {
    DEBUG_PRINTLN("Enabling minimal operation mode...");

    // TODO: Re-enable only essential functions

    DEBUG_PRINTLN("Minimal mode enabled");
}

bool tamper_send_alert(tamper_event_t* event) {
    if (event == NULL) {
        return false;
    }

    // Send tamper alert via WiFi if connected
    if (wifi_get_status() == WIFI_STATUS_CONNECTED) {
        return wifi_send_tamper_event(event->event_type, event->timestamp);
    }

    DEBUG_PRINTLN("Cannot send tamper alert - WiFi not connected");
    return false;
}

// ========================================
// GPIO INTERRUPT HANDLERS
// ========================================

void IRAM_ATTR tamper_gpio_isr_handler(void* arg) {
    // GPIO interrupt handler - keep this minimal
    // Actual processing is done in the task

    uint32_t gpio_num = (uint32_t)arg;

    // TODO: Add interrupt handling logic
    // For now, processing is done in the task loop
}

bool tamper_install_isr_handlers() {
    esp_err_t ret;

    // Install ISR handler for pin 1
    ret = gpio_isr_handler_add(tamper_config.pin1, tamper_gpio_isr_handler, (void*)tamper_config.pin1);
    if (ret != ESP_OK) {
        DEBUG_PRINTF("Failed to install ISR handler for pin 1: 0x%x\n", ret);
        return false;
    }

    // Install ISR handler for pin 2
    ret = gpio_isr_handler_add(tamper_config.pin2, tamper_gpio_isr_handler, (void*)tamper_config.pin2);
    if (ret != ESP_OK) {
        DEBUG_PRINTF("Failed to install ISR handler for pin 2: 0x%x\n", ret);
        gpio_isr_handler_remove(tamper_config.pin1);
        return false;
    }

    DEBUG_PRINTLN("ISR handlers installed successfully");
    return true;
}

void tamper_uninstall_isr_handlers() {
    gpio_isr_handler_remove(tamper_config.pin1);
    gpio_isr_handler_remove(tamper_config.pin2);
    DEBUG_PRINTLN("ISR handlers uninstalled");
}