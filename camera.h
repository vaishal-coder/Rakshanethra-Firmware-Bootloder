#ifndef CAMERA_H
#define CAMERA_H

#include "config.h"
#include "esp_camera.h"
#include "esp_http_server.h"

// ========================================
// CAMERA MODULE
// ========================================

/**
 * Camera initialization and streaming module
 * Based on ESP32-CAM_MJPEG2SD reference implementation
 */

// Runtime camera configuration (separate from esp_camera.h's camera_config_t)
typedef struct {
    framesize_t frame_size;
    int jpeg_quality;
    int frame_buffer_count;
    camera_grab_mode_t grab_mode;
    bool psram_enabled;
} camera_runtime_config_t;

// Camera statistics structure
typedef struct {
    uint32_t frames_captured;
    uint32_t frames_streamed;
    uint32_t capture_errors;
    uint32_t stream_errors;
    uint32_t last_frame_time_ms;
    size_t last_frame_size;
} camera_stats_t;

// ========================================
// CAMERA FUNCTIONS
// ========================================

/**
 * Initialize camera module with OV2640 configuration
 * @return true if successful, false otherwise
 */
bool camera_init();

/**
 * Deinitialize camera module and free resources
 */
void camera_deinit();

/**
 * Start MJPEG streaming server on specified port
 * @param port Server port number
 * @return true if successful, false otherwise
 */
bool camera_start_streaming(uint16_t port);

/**
 * Stop MJPEG streaming server
 */
void camera_stop_streaming();

/**
 * Capture a single frame
 * @return Pointer to camera frame buffer, NULL if failed
 */
camera_fb_t* camera_capture_frame();

/**
 * Release frame buffer back to camera
 * @param fb Frame buffer to release
 */
void camera_release_frame(camera_fb_t* fb);

/**
 * Get camera statistics
 * @return Camera statistics structure
 */
camera_stats_t camera_get_stats();

/**
 * Reset camera statistics
 */
void camera_reset_stats();

/**
 * Check if camera is streaming
 * @return true if streaming, false otherwise
 */
bool camera_is_streaming();

/**
 * Get current camera configuration (runtime summary)
 * @return Camera runtime configuration structure
 */
camera_runtime_config_t camera_get_config();

/**
 * Set camera LED brightness (0-255)
 * @param brightness LED brightness level
 */
void camera_set_led_brightness(uint8_t brightness);

/**
 * Calculate frame hash for security purposes
 * @param fb Frame buffer
 * @param hash_output Output buffer for hash (32 bytes for SHA256)
 * @return true if successful, false otherwise
 */
bool camera_calculate_frame_hash(camera_fb_t* fb, uint8_t* hash_output);

/**
 * Camera task for FreeRTOS
 * @param parameter Task parameter (unused)
 */
void camera_task(void* parameter);

// ========================================
// STREAMING HANDLERS (Internal)
// ========================================

/**
 * HTTP handler for MJPEG stream
 * @param req HTTP request
 * @return ESP_OK if successful
 */
esp_err_t camera_stream_handler(httpd_req_t *req);

/**
 * HTTP handler for single frame capture
 * @param req HTTP request  
 * @return ESP_OK if successful
 */
esp_err_t camera_capture_handler(httpd_req_t *req);

/**
 * HTTP handler for camera status
 * @param req HTTP request
 * @return ESP_OK if successful  
 */
esp_err_t camera_status_handler(httpd_req_t *req);

// ========================================
// CAMERA TASK HANDLE
// ========================================
extern TaskHandle_t camera_task_handle;

#endif // CAMERA_H