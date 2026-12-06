
#include "esp_camera.h"
#include <WiFi.h>
#include "esp_http_server.h"

// =====================================================
// ESP32-S3 WROOM CAM + OV5640
// CAMERA PIN CONFIGURATION
// =====================================================

#define PWDN_GPIO_NUM     -1
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM     15
#define SIOD_GPIO_NUM     4
#define SIOC_GPIO_NUM     5

#define Y2_GPIO_NUM       11
#define Y3_GPIO_NUM       9
#define Y4_GPIO_NUM       8
#define Y5_GPIO_NUM       10
#define Y6_GPIO_NUM       12
#define Y7_GPIO_NUM       18
#define Y8_GPIO_NUM       17
#define Y9_GPIO_NUM       16

#define VSYNC_GPIO_NUM    6
#define HREF_GPIO_NUM     7
#define PCLK_GPIO_NUM     13

// =====================================================
// WIFI ACCESS POINT
// =====================================================

const char* ssid = "ESP32S3CAM";
const char* password = "helloesp32";

httpd_handle_t camera_httpd = NULL;
httpd_handle_t stream_httpd = NULL;

// =====================================================
// WEB PAGE
// =====================================================

static const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP32 Camera</title>

<style>
body {
    font-family: Arial;
    background: #151515;
    color: white;
    text-align: center;
    margin: 0;
    padding: 15px;
}

h2 {
    margin-top: 10px;
}

img {
    width: 100%;
    max-width: 800px;
    border-radius: 8px;
    background: black;
}

button, select {
    padding: 10px;
    margin: 5px;
    font-size: 15px;
    border-radius: 5px;
    border: none;
}

button {
    background: #1684db;
    color: white;
}

.controls {
    margin: 15px auto;
    max-width: 500px;
    background: #252525;
    padding: 15px;
    border-radius: 8px;
}

label {
    display: block;
    margin-top: 12px;
}

input[type=range] {
    width: 90%;
}
</style>
</head>

<body>

<h2>ESP32-S3 CAMERA SERVER</h2>

<img id="camera" src="">

<div>
    <button onclick="startStream()">START STREAM</button>
    <button onclick="stopStream()">STOP STREAM</button>
    <button onclick="capture()">CAPTURE PHOTO</button>
</div>

<div class="controls">

    <label>Resolution</label>
    <select id="framesize" onchange="setControl('framesize', this.value)">
        <option value="5">QVGA 320x240</option>
        <option value="8">VGA 640x480</option>
        <option value="9" selected>SVGA 800x600</option>
        <option value="10">XGA 1024x768</option>
        <option value="12">SXGA 1280x1024</option>
        <option value="13">UXGA 1600x1200</option>
    </select>

    <label>Brightness</label>
    <input type="range" min="-2" max="2" value="0"
        onchange="setControl('brightness', this.value)">

    <label>Contrast</label>
    <input type="range" min="-2" max="2" value="0"
        onchange="setControl('contrast', this.value)">

    <label>Saturation</label>
    <input type="range" min="-2" max="2" value="0"
        onchange="setControl('saturation', this.value)">

</div>

<script>

const camera = document.getElementById("camera");

function startStream() {
    camera.src = "http://" + location.hostname + ":81/stream";
}

function stopStream() {
    camera.src = "";
}

function capture() {
    camera.src = "/capture?t=" + new Date().getTime();
}

function setControl(variable, value) {
    fetch("/control?var=" + variable + "&val=" + value);
}

window.onload = startStream;

</script>

</body>
</html>
)rawliteral";

// =====================================================
// WEB PAGE HANDLER
// =====================================================

static esp_err_t index_handler(httpd_req_t *req) {

    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(
        req,
        INDEX_HTML,
        HTTPD_RESP_USE_STRLEN
    );
}

// =====================================================
// CAMERA CAPTURE HANDLER
// =====================================================

static esp_err_t capture_handler(httpd_req_t *req) {

    camera_fb_t *fb = esp_camera_fb_get();

    if (!fb) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(
        req,
        "Content-Disposition",
        "inline; filename=capture.jpg"
    );

    esp_err_t result = httpd_resp_send(
        req,
        (const char *)fb->buf,
        fb->len
    );

    esp_camera_fb_return(fb);

    return result;
}

// =====================================================
// CAMERA CONTROL HANDLER
// =====================================================

static esp_err_t control_handler(httpd_req_t *req) {

    char query[100];

    if (httpd_req_get_url_query_str(
        req, query, sizeof(query)
    ) != ESP_OK) {
        return httpd_resp_send_err(
            req, HTTPD_400_BAD_REQUEST, "Missing parameters"
        );
    }

    char variable[32];
    char value[16];

    if (httpd_query_key_value(
        query, "var", variable, sizeof(variable)
    ) != ESP_OK ||
        httpd_query_key_value(
        query, "val", value, sizeof(value)
    ) != ESP_OK) {
        return httpd_resp_send_err(
            req, HTTPD_400_BAD_REQUEST, "Invalid parameters"
        );
    }

    int val = atoi(value);

    sensor_t *sensor = esp_camera_sensor_get();

    if (!sensor) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    if (!strcmp(variable, "framesize")) {
        if (val < 0 || val > 13) {
            return httpd_resp_send_err(
                req, HTTPD_400_BAD_REQUEST, "Invalid resolution"
            );
        }
        sensor->set_framesize(sensor, (framesize_t)val);
    }

    else if (!strcmp(variable, "brightness")) {
        if (val < -2 || val > 2) {
            return httpd_resp_send_err(
                req, HTTPD_400_BAD_REQUEST, "Invalid brightness"
            );
        }
        sensor->set_brightness(sensor, val);
    }

    else if (!strcmp(variable, "contrast")) {
        if (val < -2 || val > 2) {
            return httpd_resp_send_err(
                req, HTTPD_400_BAD_REQUEST, "Invalid contrast"
            );
        }
        sensor->set_contrast(sensor, val);
    }

    else if (!strcmp(variable, "saturation")) {
        if (val < -2 || val > 2) {
            return httpd_resp_send_err(
                req, HTTPD_400_BAD_REQUEST, "Invalid saturation"
            );
        }
        sensor->set_saturation(sensor, val);
    }

    else {
        return httpd_resp_send_err(
            req, HTTPD_400_BAD_REQUEST, "Unknown control"
        );
    }

    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
}

// =====================================================
// MJPEG STREAM HANDLER
// =====================================================

#define PART_BOUNDARY "123456789000000000000987654321"

static const char* STREAM_CONTENT_TYPE =
    "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;

static const char* STREAM_BOUNDARY =
    "\r\n--" PART_BOUNDARY "\r\n";

static const char* STREAM_PART =
    "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

static esp_err_t stream_handler(httpd_req_t *req) {

    camera_fb_t *fb = NULL;
    esp_err_t result = ESP_OK;

    char part_buf[64];

    result = httpd_resp_set_type(
        req, STREAM_CONTENT_TYPE
    );

    if (result != ESP_OK) {
        return result;
    }

    httpd_resp_set_hdr(
        req,
        "Access-Control-Allow-Origin",
        "*"
    );

    while (true) {

        fb = esp_camera_fb_get();

        if (!fb) {
            result = ESP_FAIL;
            break;
        }

        if (fb->format != PIXFORMAT_JPEG) {
            esp_camera_fb_return(fb);
            result = ESP_FAIL;
            break;
        }

        result = httpd_resp_send_chunk(
            req,
            STREAM_BOUNDARY,
            strlen(STREAM_BOUNDARY)
        );

        if (result == ESP_OK) {

            size_t hlen = snprintf(
                part_buf,
                sizeof(part_buf),
                STREAM_PART,
                fb->len
            );

            result = httpd_resp_send_chunk(
                req,
                part_buf,
                hlen
            );
        }

        if (result == ESP_OK) {
            result = httpd_resp_send_chunk(
                req,
                (const char *)fb->buf,
                fb->len
            );
        }

        esp_camera_fb_return(fb);
        fb = NULL;

        if (result != ESP_OK) {
            break;
        }
    }

    return result;
}

// =====================================================
// START CAMERA WEB SERVER
// =====================================================

void startCameraServer() {

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    config.server_port = 80;
    config.ctrl_port = 32768;
    config.max_uri_handlers = 8;

    httpd_uri_t index_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = index_handler,
        .user_ctx = NULL
    };

    httpd_uri_t capture_uri = {
        .uri = "/capture",
        .method = HTTP_GET,
        .handler = capture_handler,
        .user_ctx = NULL
    };

    httpd_uri_t control_uri = {
        .uri = "/control",
        .method = HTTP_GET,
        .handler = control_handler,
        .user_ctx = NULL
    };

    if (httpd_start(&camera_httpd, &config) == ESP_OK) {

        httpd_register_uri_handler(camera_httpd, &index_uri);
        httpd_register_uri_handler(camera_httpd, &capture_uri);
        httpd_register_uri_handler(camera_httpd, &control_uri);

        Serial.println("Camera web server started");
    }

    httpd_config_t stream_config = HTTPD_DEFAULT_CONFIG();

    stream_config.server_port = 81;
    stream_config.ctrl_port = 32769;
    stream_config.max_uri_handlers = 4;

    httpd_uri_t stream_uri = {
        .uri = "/stream",
        .method = HTTP_GET,
        .handler = stream_handler,
        .user_ctx = NULL
    };

    if (httpd_start(&stream_httpd, &stream_config) == ESP_OK) {

        httpd_register_uri_handler(stream_httpd, &stream_uri);

        Serial.println("Camera stream server started");
    }
}

// =====================================================
// CAMERA INITIALIZATION
// =====================================================

bool initCamera() {

    camera_config_t config = {};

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

    if (psramFound()) {
        config.frame_size = FRAMESIZE_SVGA;
        config.jpeg_quality = 10;
        config.fb_count = 2;
        config.fb_location = CAMERA_FB_IN_PSRAM;
        config.grab_mode = CAMERA_GRAB_LATEST;
    } else {
        config.frame_size = FRAMESIZE_VGA;
        config.jpeg_quality = 12;
        config.fb_count = 1;
        config.fb_location = CAMERA_FB_IN_DRAM;
        config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
    }

    esp_err_t err = esp_camera_init(&config);

    if (err != ESP_OK) {
        Serial.printf(
            "Camera initialization failed: 0x%x\n",
            err
        );
        return false;
    }

    sensor_t *sensor = esp_camera_sensor_get();

    if (sensor) {
        sensor->set_brightness(sensor, 0);
        sensor->set_contrast(sensor, 0);
        sensor->set_saturation(sensor, 0);
    }

    return true;
}

// =====================================================
// SETUP
// =====================================================

void setup() {

    Serial.begin(115200);
    delay(1000);

    Serial.println();
    Serial.println("ESP32-S3 CAMERA WEB SERVER");

    if (!initCamera()) {
        Serial.println("Camera initialization error!");
        while (true) {
            delay(1000);
        }
    }

    Serial.println("Camera initialized successfully");

    WiFi.mode(WIFI_AP);

    WiFi.softAP(
        ssid,
        password
    );

    Serial.println();
    Serial.println("WiFi Access Point started");
    Serial.print("SSID: ");
    Serial.println(ssid);
    Serial.print("Password: ");
    Serial.println(password);
    Serial.print("IP Address: ");
    Serial.println(WiFi.softAPIP());

    startCameraServer();

    Serial.println();
    Serial.println("CAMERA SERVER READY");
}

// =====================================================
// LOOP
// =====================================================

void loop() {
    delay(1000);
}
