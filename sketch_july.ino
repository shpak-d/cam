/****************************************************
 *  ESP32-CAM Pan & Tilt Control 
 *  Виправлена версія для стабільної роботи
 ****************************************************/

#include "esp_camera.h"
#include <WiFi.h>
#include "esp_timer.h"
#include "img_converters.h"
#include "Arduino.h"
#include "fb_gfx.h"

// Disable brownout
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

#include "esp_http_server.h"
#include <ESP32Servo.h>

/* ========= WiFi Credentials ========= */
const char* ssid = "S";
const char* password = "k3306B0,";

/* ========= MJPEG Stream Boundary ========= */
#define PART_BOUNDARY "123456789000000000000987654321"

/* ========= Camera Model ========= */
#define CAMERA_MODEL_AI_THINKER

#if defined(CAMERA_MODEL_AI_THINKER)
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
#endif

/* ========= Servo Pins ========= */
#define SERVO_1  4     // Tilt
#define SERVO_2  15    // Pan

Servo servo1;
Servo servo2;

int servo1Pos = 90;   // стартова позиція по центру
int servo2Pos = 90;

/* ========= Streaming Variables ========= */
static const char* _STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* _STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char* _STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

httpd_handle_t camera_httpd = NULL;

/* ========= HTML ========= */
static const char PROGMEM INDEX_HTML[] = R"rawliteral(
<html>
<head>
<title>ESP32-CAM</title>
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
body { font-family: Arial; text-align: center; margin-top: 30px; }
.button {
  background-color: #2f4468;
  color: white;
  padding: 10px 20px;
  font-size: 18px;
  margin: 6px;
  border: none;
  cursor: pointer;
} 
img { max-width: 100%; height: auto; border: 2px solid #2f4468; }
</style>
</head>
<body>
<h1>ESP32-CAM Live View</h1>
<img src="" id="photo">

<table align="center">
<tr><td colspan="3"><button class="button" onclick="move('up')">Up</button></td></tr>
<tr>
<td><button class="button" onclick="move('left')">Left</button></td>
<td></td>
<td><button class="button" onclick="move('right')">Right</button></td>
</tr>
<tr><td colspan="3"><button class="button" onclick="move('down')">Down</button></td></tr>
</table>

<script>
function move(dir) {
  fetch('/action?go=' + dir);
}
window.onload = () => {
  document.getElementById("photo").src = window.location.href + "stream";
}
</script>
</body>
</html>
)rawliteral";

/* ========= Handlers ========= */
static esp_err_t index_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, INDEX_HTML, strlen(INDEX_HTML));
}

static esp_err_t stream_handler(httpd_req_t *req) {
  camera_fb_t *fb = NULL;
  esp_err_t res = ESP_OK;

  httpd_resp_set_type(req, _STREAM_CONTENT_TYPE);

  while (true) {
    fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("Camera capture failed");
      break;
    }

    size_t hlen = snprintf(NULL, 0, _STREAM_PART, fb->len);
    char header[hlen + 1];
    snprintf(header, sizeof(header), _STREAM_PART, fb->len);

    httpd_resp_send_chunk(req, header, hlen);
    httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
    httpd_resp_send_chunk(req, _STREAM_BOUNDARY, strlen(_STREAM_BOUNDARY));

    esp_camera_fb_return(fb);
  }
  return res;
}

static esp_err_t cmd_handler(httpd_req_t *req) {
  char query[32];
  httpd_req_get_url_query_str(req, query, sizeof(query));

  if (strstr(query, "up") && servo1Pos <= 170) servo1Pos += 15;
  if (strstr(query, "down") && servo1Pos >= 10) servo1Pos -= 15;
  if (strstr(query, "left") && servo2Pos <= 170) servo2Pos += 15;
  if (strstr(query, "right") && servo2Pos >= 10) servo2Pos -= 15;

  servo1.write(servo1Pos);
  servo2.write(servo2Pos);

  return httpd_resp_send(req, NULL, 0);
}

/* ========= Start Server (спрощений) ========= */
void startCameraServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 80;

  httpd_uri_t index_uri = { "/", HTTP_GET, index_handler, NULL };
  httpd_uri_t cmd_uri   = { "/action", HTTP_GET, cmd_handler, NULL };
  httpd_uri_t stream_uri = { "/stream", HTTP_GET, stream_handler, NULL };

  if (httpd_start(&camera_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(camera_httpd, &index_uri);
    httpd_register_uri_handler(camera_httpd, &cmd_uri);
    httpd_register_uri_handler(camera_httpd, &stream_uri);
    Serial.println("HTTP server started successfully on port 80");
  } else {
    Serial.println("Failed to start HTTP server!");
  }
}

/* ========= Setup ========= */
void setup() {
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);

  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== ESP32-CAM START ===");

  servo1.setPeriodHertz(50);
  servo2.setPeriodHertz(50);
  servo1.attach(SERVO_1, 1000, 2000);
  servo2.attach(SERVO_2, 1000, 2000);

  // Camera config
  camera_config_t config = {};
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;

  config.xclk_freq_hz = 12000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = FRAMESIZE_SVGA;
  config.jpeg_quality = 12;
  config.fb_count = 1;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed 0x%x\n", err);
  } else {
    Serial.println("Camera initialized OK!");
  }

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected!");
  Serial.print("IP: ");
  Serial.println(WiFi.localIP());

  startCameraServer();
}

void loop() {
  // порожньо
}