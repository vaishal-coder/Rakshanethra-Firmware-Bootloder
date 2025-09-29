/**
 * ESP32-CAM Security Firmware - Camera Module
 * 
 * Camera initialization, capture, and MJPEG streaming implementation
 * Based on ESP32-CAM_MJPEG2SD reference project
 * 
 * Features:
 * - OV2640 camera initialization and configuration
 * - MJPEG streaming over HTTP
 * - Frame capture and hash calculation
 * - Camera statistics and monitoring
 * - FreeRTOS task-based operation
 */

#include "camera.h"
#include "logging.h"
#include "esp_camera.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "mbedtls/sha256.h"

// ========================================
// STREAM BOUNDARY DEFINITION (must be before handlers use it)
// ========================================

#define STREAM_BOUNDARY "123456789000000000000987654321"
#define _STREAM_CONTENT_TYPE "multipart/x-mixed-replace;boundary=" STREAM_BOUNDARY
#define _STREAM_BOUNDARY "\r\n--" STREAM_BOUNDARY "\r\n"
#define _STREAM_PART "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n"

// ========================================
// GLOBAL VARIABLES
// ========================================

// Task handle for camera task
TaskHandle_t camera_task_handle = NULL;

// HTTP server handle for streaming
httpd_handle_t camera_httpd = NULL;

// Camera statistics
static camera_stats_t camera_stats = {0};

// Camera runtime configuration (separate from esp_camera.h config)
static camera_runtime_config_t camera_cfg = {};

// Camera initialization flag
static bool camera_initialized = false;
static bool camera_streaming = false;

// Frame buffer queue
static QueueHandle_t frame_queue = NULL;

// ========================================
// CAMERA PIN DEFINITIONS (AI-Thinker ESP32-CAM)
// ========================================

#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27

#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

// ========================================
// FORWARD DECLARATIONS
// ========================================

static void camera_task_function(void* parameter);
static camera_config_t* get_camera_config();
static void camera_event_handler(camera_fb_t* fb);
static esp_err_t camera_index_handler(httpd_req_t *req);

// ========================================
// CAMERA INITIALIZATION
// ========================================

bool camera_init() {
    DEBUG_PRINTLN("Initializing camera module...");

    if (camera_initialized) {
        DEBUG_PRINTLN("Camera already initialized");
        return true;
    }

    // Initialize camera configuration
    camera_config_t config;
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;
    config.pin_d0 = Y2_GPIO_NUM;
    config.pin_d1 = Y3_GPIO_NUM;
    config.pin_d2 = Y4_GPIO_NUM;
    config.pin_d3 = Y5_GPIO_NUM;
    config.pin_d4 = Y6_GPIO_NUM;
    config.pin_d5 = Y7_GPIO_NUM;
    config.pin_d6 = Y8_GPIO_NUM;
    config.pin_d7 = Y9_GPIO_NUM;
    config.pin_xclk = XCLK_GPIO_NUM;
    config.pin_pclk = PCLK_GPIO_NUM;
    config.pin_vsync = VSYNC_GPIO_NUM;
    config.pin_href = HREF_GPIO_NUM;
    config.pin_sccb_sda = SIOD_GPIO_NUM;
    config.pin_sccb_scl = SIOC_GPIO_NUM;
    config.pin_pwdn = PWDN_GPIO_NUM;
    config.pin_reset = RESET_GPIO_NUM;
    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_JPEG;

    // Frame size and quality configuration
    config.frame_size = CAMERA_FRAME_SIZE;
    config.jpeg_quality = CAMERA_JPEG_QUALITY;
    config.fb_count = CAMERA_FRAME_BUFFER_COUNT;
    config.grab_mode = CAMERA_GRAB_MODE;

    // PSRAM configuration
    if (psramFound()) {
        config.fb_location = CAMERA_FB_IN_PSRAM;
        config.grab_mode = CAMERA_GRAB_LATEST;
        DEBUG_PRINTLN("PSRAM found, using PSRAM for frame buffers");
    } else {
        config.fb_location = CAMERA_FB_IN_DRAM;
        config.fb_count = 1;
        DEBUG_PRINTLN("PSRAM not found, using DRAM for frame buffers");
    }

    // Initialize camera
    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        DEBUG_PRINTF("Camera init failed with error 0x%x\n", err);
        logging_camera_event("INIT_FAILED", "Camera initialization failed");
        return false;
    }

    // Configure camera sensor
    sensor_t* s = esp_camera_sensor_get();
    if (s == NULL) {
        DEBUG_PRINTLN("Failed to get camera sensor");
        logging_camera_event("SENSOR_FAILED", "Failed to get camera sensor");
        return false;
    }

    // Initial sensor settings (based on ESP32-CAM_MJPEG2SD)
    s->set_brightness(s, 0);      // -2 to 2
    s->set_contrast(s, 0);        // -2 to 2
    s->set_saturation(s, 0);      // -2 to 2
    s->set_special_effect(s, 0);  // 0 to 6 (0-No Effect, 1-Negative, 2-Grayscale, 3-Red Tint, 4-Green Tint, 5-Blue Tint, 6-Sepia)
    s->set_whitebal(s, 1);        // 0 = disable , 1 = enable
    s->set_awb_gain(s, 1);        // 0 = disable , 1 = enable
    s->set_wb_mode(s, 0);         // 0 to 4 - if awb_gain enabled (0 - Auto, 1 - Sunny, 2 - Cloudy, 3 - Office, 4 - Home)
    s->set_exposure_ctrl(s, 1);   // 0 = disable , 1 = enable
    s->set_aec2(s, 0);            // 0 = disable , 1 = enable
    s->set_ae_level(s, 0);        // -2 to 2
    s->set_aec_value(s, 300);     // 0 to 1200
    s->set_gain_ctrl(s, 1);       // 0 = disable , 1 = enable
    s->set_agc_gain(s, 0);        // 0 to 30
    s->set_gainceiling(s, (gainceiling_t)0);  // 0 to 6
    s->set_bpc(s, 0);             // 0 = disable , 1 = enable
    s->set_wpc(s, 1);             // 0 = disable , 1 = enable
    s->set_raw_gma(s, 1);         // 0 = disable , 1 = enable
    s->set_lenc(s, 1);            // 0 = disable , 1 = enable
    s->set_hmirror(s, 0);         // 0 = disable , 1 = enable
    s->set_vflip(s, 0);           // 0 = disable , 1 = enable
    s->set_dcw(s, 1);             // 0 = disable , 1 = enable
    s->set_colorbar(s, 0);        // 0 = disable , 1 = enable

    // Store camera configuration
    camera_cfg.frame_size = config.frame_size;
    camera_cfg.jpeg_quality = config.jpeg_quality;
    camera_cfg.frame_buffer_count = config.fb_count;
    camera_cfg.grab_mode = config.grab_mode;
    camera_cfg.psram_enabled = psramFound();

    // Create frame queue
    frame_queue = xQueueCreate(5, sizeof(camera_fb_t*));
    if (frame_queue == NULL) {
        DEBUG_PRINTLN("Failed to create frame queue");
        logging_camera_event("QUEUE_FAILED", "Failed to create frame queue");
        return false;
    }

    // Create camera task
    if (xTaskCreatePinnedToCore(
        camera_task_function,
        "CameraTask",
        CAMERA_TASK_STACK_SIZE,
        NULL,
        CAMERA_TASK_PRIORITY,
        &camera_task_handle,
        1) != pdPASS) {
        DEBUG_PRINTLN("Failed to create camera task");
        logging_camera_event("TASK_FAILED", "Failed to create camera task");
        return false;
    }

    // Initialize statistics
    memset(&camera_stats, 0, sizeof(camera_stats));

    camera_initialized = true;
    DEBUG_PRINTLN("Camera module initialized successfully");
    logging_camera_event("INITIALIZED", "Camera module initialized");

    return true;
}

// ========================================
// CAMERA DEINITIALIZATION
// ========================================

void camera_deinit() {
    DEBUG_PRINTLN("Deinitializing camera module...");

    if (!camera_initialized) {
        return;
    }

    // Stop streaming if active
    camera_stop_streaming();

    // Delete camera task
    if (camera_task_handle != NULL) {
        vTaskDelete(camera_task_handle);
        camera_task_handle = NULL;
    }

    // Delete frame queue
    if (frame_queue != NULL) {
        vQueueDelete(frame_queue);
        frame_queue = NULL;
    }

    // Deinitialize camera
    esp_camera_deinit();

    camera_initialized = false;
    DEBUG_PRINTLN("Camera module deinitialized");
    logging_camera_event("DEINITIALIZED", "Camera module deinitialized");
}

// ========================================
// MJPEG STREAMING
// ========================================

bool camera_start_streaming(uint16_t port) {
    DEBUG_PRINTF("Starting MJPEG streaming on port %d...\n", port);

    if (!camera_initialized) {
        DEBUG_PRINTLN("Camera not initialized");
        return false;
    }

    if (camera_streaming) {
        DEBUG_PRINTLN("Camera streaming already active");
        return true;
    }

    // HTTP server configuration
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = port;
    config.ctrl_port = port + 1;
    config.max_uri_handlers = 16;
    config.max_resp_headers = 16;
    config.task_priority = 5;
    config.stack_size = 8192;

    // Start HTTP server
    esp_err_t err = httpd_start(&camera_httpd, &config);
    if (err != ESP_OK) {
        DEBUG_PRINTF("Failed to start HTTP server: 0x%x\n", err);
        logging_camera_event("HTTP_START_FAILED", "Failed to start HTTP server");
        return false;
    }

    // Register URI handlers
    httpd_uri_t stream_uri = {
        .uri = "/stream",
        .method = HTTP_GET,
        .handler = camera_stream_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(camera_httpd, &stream_uri);

    httpd_uri_t capture_uri = {
        .uri = "/capture",
        .method = HTTP_GET,
        .handler = camera_capture_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(camera_httpd, &capture_uri);

    httpd_uri_t status_uri = {
        .uri = "/status",
        .method = HTTP_GET,
        .handler = camera_status_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(camera_httpd, &status_uri);

    // Index route to show HTML with <img src="/stream">
    httpd_uri_t index_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = camera_index_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(camera_httpd, &index_uri);

    httpd_uri_t index_html_uri = {
        .uri = "/index.html",
        .method = HTTP_GET,
        .handler = camera_index_handler,
        .user_ctx = NULL
    };
    httpd_register_uri_handler(camera_httpd, &index_html_uri);

    camera_streaming = true;
    DEBUG_PRINTF("MJPEG streaming started on port %d\n", port);
    logging_camera_event("STREAMING_STARTED", "MJPEG streaming started");

    return true;
}

void camera_stop_streaming() {
    DEBUG_PRINTLN("Stopping MJPEG streaming...");

    if (camera_httpd != NULL) {
        httpd_stop(camera_httpd);
        camera_httpd = NULL;
    }

    camera_streaming = false;
    DEBUG_PRINTLN("MJPEG streaming stopped");
    logging_camera_event("STREAMING_STOPPED", "MJPEG streaming stopped");
}

// ========================================
// FRAME CAPTURE
// ========================================

camera_fb_t* camera_capture_frame() {
    if (!camera_initialized) {
        DEBUG_PRINTLN("Camera not initialized");
        camera_stats.capture_errors++;
        return NULL;
    }

    camera_fb_t* fb = esp_camera_fb_get();
    if (fb == NULL) {
        DEBUG_PRINTLN("Failed to capture frame");
        camera_stats.capture_errors++;
        logging_camera_event("CAPTURE_FAILED", "Failed to capture frame");
        return NULL;
    }

    // Update statistics
    camera_stats.frames_captured++;
    camera_stats.last_frame_time_ms = millis();
    camera_stats.last_frame_size = fb->len;

    return fb;
}

void camera_release_frame(camera_fb_t* fb) {
    if (fb != NULL) {
        esp_camera_fb_return(fb);
    }
}

// ========================================
// CAMERA STATISTICS
// ========================================

camera_stats_t camera_get_stats() {
    return camera_stats;
}

void camera_reset_stats() {
    memset(&camera_stats, 0, sizeof(camera_stats));
    DEBUG_PRINTLN("Camera statistics reset");
}

bool camera_is_streaming() {
    return camera_streaming;
}

camera_runtime_config_t camera_get_config() {
    return camera_cfg;
}

// ========================================
// LED CONTROL
// ========================================

void camera_set_led_brightness(uint8_t brightness) {
    // Configure LED GPIO as output
    gpio_set_direction(CAMERA_LED_PIN, GPIO_MODE_OUTPUT);

    // Set LED brightness using PWM (0-255)
    if (brightness > 0) {
        // Simple on/off control (can be enhanced with PWM)
        gpio_set_level(CAMERA_LED_PIN, 1);
    } else {
        gpio_set_level(CAMERA_LED_PIN, 0);
    }
}

// ========================================
// FRAME HASHING
// ========================================

bool camera_calculate_frame_hash(camera_fb_t* fb, uint8_t* hash_output) {
    if (fb == NULL || hash_output == NULL) {
        return false;
    }

#if CRYPTO_ENABLED && FRAME_HASHING_ENABLED
    mbedtls_sha256_context sha256_ctx;
    mbedtls_sha256_init(&sha256_ctx);
    // In this SDK the non _ret variants return void
    mbedtls_sha256_starts(&sha256_ctx, 0); // 0 for SHA256
    mbedtls_sha256_update(&sha256_ctx, fb->buf, fb->len);
    mbedtls_sha256_finish(&sha256_ctx, hash_output);
    mbedtls_sha256_free(&sha256_ctx);
    return true;
#else
    // If crypto is disabled, just fill with zeros
    memset(hash_output, 0, 32);
    return false;
#endif
}

// ========================================
// CAMERA TASK
// ========================================

void camera_task(void* parameter) {
    camera_task_function(parameter);
}

static void camera_task_function(void* parameter) {
    DEBUG_PRINTLN("Camera task started");

    uint32_t frame_counter = 0;

    while (camera_initialized) {
        // Capture frame periodically for processing
        camera_fb_t* fb = camera_capture_frame();
        if (fb != NULL) {
            frame_counter++;

            // Process frame (calculate hash, etc.)
            camera_event_handler(fb);

            // Add frame to queue for streaming (optional)
            if (frame_queue != NULL && uxQueueSpacesAvailable(frame_queue) > 0) {
                xQueueSend(frame_queue, &fb, 0);
            } else {
                // Release frame immediately if queue is full
                camera_release_frame(fb);
            }

            // Debug output every 100 frames
            if (frame_counter % 100 == 0) {
                DEBUG_PRINTF("Processed %d frames\n", frame_counter);
            }
        }

        // Task delay
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    DEBUG_PRINTLN("Camera task ended");
    vTaskDelete(NULL);
}

static void camera_event_handler(camera_fb_t* fb) {
    if (fb == NULL) return;

    // Calculate frame hash if enabled
#if CRYPTO_ENABLED && FRAME_HASHING_ENABLED
    uint8_t frame_hash[32];
    if (camera_calculate_frame_hash(fb, frame_hash)) {
        // TODO: Send frame hash to server
        // wifi_send_frame_hash(frame_hash, fb->len, millis());
    }
#endif

    // Additional frame processing can be added here
}

// ========================================
// HTTP HANDLERS
// ========================================

static const char* INDEX_HTML =
    "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>ESP32-CAM Stream</title>"
    "<style>body{margin:0;background:#111;color:#eee;font-family:Arial,Helvetica,sans-serif;}"
    "#c{display:block;margin:0 auto;max-width:100%;height:auto;background:#000}</style>"
    "</head><body>"
    "<h3 style=\"text-align:center;margin:12px 0;\">ESP32-CAM Live Stream</h3>"
    "<img id=\"c\" src=\"/stream\" alt=\"stream\">"
    "</body></html>";

static esp_err_t camera_index_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

esp_err_t camera_stream_handler(httpd_req_t *req) {
    camera_fb_t *fb = NULL;
    esp_err_t res = ESP_OK;
    size_t jpg_len = 0;
    uint8_t *jpg_buf = NULL;
    char hdr_buf[64];
    size_t hlen = 0;

    // Set response headers
    res = httpd_resp_set_type(req, _STREAM_CONTENT_TYPE);
    if (res != ESP_OK) return res;
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store, no-cache, must-revalidate, max-age=0");
    httpd_resp_set_hdr(req, "Pragma", "no-cache");

    while (true) {
        fb = esp_camera_fb_get();
        if (!fb) {
            DEBUG_PRINTLN("Camera capture failed");
            res = ESP_FAIL;
            break;
        }

        // Prepare JPEG buffer
        if (fb->format == PIXFORMAT_JPEG) {
            jpg_buf = fb->buf;
            jpg_len = fb->len;
        } else {
            bool jpeg_converted = frame2jpg(fb, 80, &jpg_buf, &jpg_len);
            // Return the original frame buffer after conversion
            esp_camera_fb_return(fb);
            fb = NULL;
            if (!jpeg_converted) {
                DEBUG_PRINTLN("JPEG compression failed");
                res = ESP_FAIL;
                break;
            }
        }

        // Send boundary
        res = httpd_resp_send_chunk(req, _STREAM_BOUNDARY, strlen(_STREAM_BOUNDARY));
        if (res != ESP_OK) goto stream_cleanup;

        // Send headers for this part
        hlen = snprintf(hdr_buf, sizeof(hdr_buf), _STREAM_PART, (unsigned)jpg_len);
        res = httpd_resp_send_chunk(req, hdr_buf, hlen);
        if (res != ESP_OK) goto stream_cleanup;

        // Send JPEG data
        res = httpd_resp_send_chunk(req, (const char *)jpg_buf, jpg_len);
        if (res != ESP_OK) goto stream_cleanup;

        camera_stats.frames_streamed++;

    stream_cleanup:
        if (fb) {
            esp_camera_fb_return(fb);
            fb = NULL;
        } else if (jpg_buf) {
            free(jpg_buf);
        }
        jpg_buf = NULL;
        jpg_len = 0;

        if (res != ESP_OK) {
            break;
        }
    }

    return res;
}

esp_err_t camera_capture_handler(httpd_req_t *req) {
    camera_fb_t *fb = NULL;
    esp_err_t res = ESP_OK;

    fb = esp_camera_fb_get();
    if (!fb) {
        DEBUG_PRINTLN("Camera capture failed");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
    esp_camera_fb_return(fb);

    return res;
}

esp_err_t camera_status_handler(httpd_req_t *req) {
    static char json_response[1024];

    camera_stats_t stats = camera_get_stats();

    snprintf(json_response, sizeof(json_response),
        "{"
        "\"status\": \"active\","
        "\"streaming\": %s,"
        "\"frames_captured\": %u,"
        "\"frames_streamed\": %u,"
        "\"capture_errors\": %u,"
        "\"stream_errors\": %u,"
        "\"last_frame_time\": %u,"
        "\"last_frame_size\": %u,"
        "\"frame_size\": \"%s\","
        "\"jpeg_quality\": %d,"
        "\"free_heap\": %u"
        "}",
        camera_streaming ? "true" : "false",
        stats.frames_captured,
        stats.frames_streamed,
        stats.capture_errors,
        stats.stream_errors,
        stats.last_frame_time_ms,
        stats.last_frame_size,
        "VGA", // TODO: Convert frame size enum to string
        CAMERA_JPEG_QUALITY,
        ESP.getFreeHeap()
    );

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, json_response, strlen(json_response));
}

// ========================================
// STREAM BOUNDARY DEFINITION
// ========================================

// (moved to top of file)

// ========================================
// SERVER REGISTRATION (ensure index is registered)
// ========================================
