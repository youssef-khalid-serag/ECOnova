/*
  ECOnova camera: AI-Thinker ESP32-CAM. Joins the boat's Wi-Fi and streams video.
  Board: "AI Thinker ESP32-CAM". Power: 5V and GND from the boat's 5 V regulator.
  Stream address: http://192.168.4.100:81/stream (the boat page opens it for you).
  Upload with an FTDI adapter: FTDI TX->U0R, RX->U0T, 5V->5V, GND->GND,
  GPIO0->GND, press RESET, upload. Then remove the GPIO0 wire and press RESET.
*/
#include "esp_camera.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <lwip/sockets.h>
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
  int fd = httpd_req_to_sockfd(req);
  if (fd >= 0) {
    int nodelay = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
    struct timeval tv = {3, 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
  }
  httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=frame");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store, no-cache");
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
  c.frame_size = FRAMESIZE_QVGA;         // 320x240 for smooth low-latency video over ESP32 Wi-Fi
  c.jpeg_quality = 18;                   // 10 best, 63 worst (18 keeps frames small & crisp)
  c.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.fb_count = psramFound() ? 2 : 1;
  c.grab_mode = CAMERA_GRAB_LATEST;
  if (esp_camera_init(&c) != ESP_OK) Serial.println("Camera failed to start");
  else Serial.println("Camera OK");

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  esp_wifi_set_ps(WIFI_PS_NONE);
  WiFi.setTxPower(WIFI_POWER_19_5dBm);
  WiFi.config(camIp, gateway, mask);
  WiFi.begin(WIFI_NAME, WIFI_PASS);

  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.server_port = 81;
  cfg.ctrl_port = 32769;
  cfg.lru_purge_enable = true;
  cfg.max_open_sockets = 3;
  httpd_handle_t server = NULL;
  httpd_uri_t uri = {"/stream", HTTP_GET, streamHandler, NULL};
  if (httpd_start(&server, &cfg) == ESP_OK) httpd_register_uri_handler(server, &uri);
  Serial.println("ECOnova Cam ready -> joining ECOnova Wi-Fi");
}

void loop() {
  static bool announced = false;
  if (WiFi.status() != WL_CONNECTED) {   // reconnect if the boat restarts
    announced = false;
    WiFi.reconnect();
    delay(5000);
  } else if (!announced) {
    announced = true;
    Serial.println("Stream ready: http://192.168.4.100:81/stream");
  }
  delay(1000);
}
