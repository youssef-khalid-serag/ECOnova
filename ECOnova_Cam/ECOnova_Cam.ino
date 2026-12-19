/*
  ECOnova camera: AI-Thinker ESP32-CAM. Joins the boat's Wi-Fi and streams video.
  Board: "AI Thinker ESP32-CAM". Power: 5V and GND from the boat's 5 V regulator.
  Stream address: http://192.168.4.100:81/stream (the boat page opens it for you).
  Upload with an FTDI adapter: FTDI TX->U0R, RX->U0T, 5V->5V, GND->GND,
  GPIO0->GND, press RESET, upload. Then remove the GPIO0 wire and press RESET.
*/
#include "esp_camera.h"
#include <WiFi.h>
#include "esp_http_server.h"

const char* WIFI_NAME = "ECOnova";
const char* WIFI_PASS = "cleanboat123";
IPAddress camIp(192, 168, 4, 100), gateway(192, 168, 4, 1), mask(255, 255, 255, 0);

// Camera pins, fixed on the AI-Thinker board (no wiring needed)
#define PWDN_GPIO_NUM 32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM 0
#define SIOD_GPIO_NUM 26
#define SIOC_GPIO_NUM 27
#define Y9_GPIO_NUM 35
#define Y8_GPIO_NUM 34
#define Y7_GPIO_NUM 39
#define Y6_GPIO_NUM 36
#define Y5_GPIO_NUM 21
#define Y4_GPIO_NUM 19
#define Y3_GPIO_NUM 18
#define Y2_GPIO_NUM 5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM 23
#define PCLK_GPIO_NUM 22

static esp_err_t streamHandler(httpd_req_t* req) {
  httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=frame");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  char head[90];
  while (true) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) return ESP_FAIL;
    int n = snprintf(head, sizeof(head),
                     "--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", (unsigned)fb->len);
    esp_err_t res = httpd_resp_send_chunk(req, head, n);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char*)fb->buf, fb->len);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, "\r\n", 2);
    esp_camera_fb_return(fb);
    if (res != ESP_OK) return res;       // viewer closed the page
  }
}

void setup() {
  Serial.begin(115200);
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  c.pin_d0 = Y2_GPIO_NUM; c.pin_d1 = Y3_GPIO_NUM; c.pin_d2 = Y4_GPIO_NUM; c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM; c.pin_d5 = Y7_GPIO_NUM; c.pin_d6 = Y8_GPIO_NUM; c.pin_d7 = Y9_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM; c.pin_pclk = PCLK_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM; c.pin_href = HREF_GPIO_NUM;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  c.pin_sccb_sda = SIOD_GPIO_NUM; c.pin_sccb_scl = SIOC_GPIO_NUM;
#else
  c.pin_sscb_sda = SIOD_GPIO_NUM; c.pin_sscb_scl = SIOC_GPIO_NUM;
#endif
  c.pin_pwdn = PWDN_GPIO_NUM; c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_VGA;          // 640x480 for the full-width view; use FRAMESIZE_QVGA if the video lags
  c.jpeg_quality = 12;                   // 10 best, 63 worst
  c.fb_count = psramFound() ? 2 : 1;
  c.grab_mode = CAMERA_GRAB_LATEST;
  if (esp_camera_init(&c) != ESP_OK) Serial.println("Camera failed to start");

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.config(camIp, gateway, mask);
  WiFi.begin(WIFI_NAME, WIFI_PASS);

  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.server_port = 81;
  cfg.ctrl_port = 32769;
  httpd_handle_t server = NULL;
  httpd_uri_t uri = {"/stream", HTTP_GET, streamHandler, NULL};
  if (httpd_start(&server, &cfg) == ESP_OK) httpd_register_uri_handler(server, &uri);
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {   // reconnect if the boat restarts
    WiFi.reconnect();
    delay(5000);
  }
  delay(1000);
}
