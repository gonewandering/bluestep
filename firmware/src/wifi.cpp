#include "wifi.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "command.h"
#include "controller.h"

namespace wifi {

namespace {

const char* TAG = "wifi";
constexpr size_t kMaxCommand = 200;
constexpr uint64_t kRetry_us = 5000000;

bool s_ready = false;       // stack initialised
bool s_started = false;     // esp_wifi_start() done
bool s_configured = false;  // a network is stored
bool s_connected = false;
char s_ip[16] = "";
portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
esp_timer_handle_t s_retry = nullptr;
httpd_handle_t s_httpd = nullptr;
char s_reply[controller::kReplySize];  // the HTTP server handles one request at a time

void setIp(const char* text) {
  portENTER_CRITICAL(&s_lock);
  strlcpy(s_ip, text, sizeof(s_ip));
  portEXIT_CRITICAL(&s_lock);
}

esp_err_t getStatus(httpd_req_t* req) {
  controller::execute("status", s_reply, sizeof(s_reply));
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_sendstr(req, s_reply);
}

esp_err_t postCmd(httpd_req_t* req) {
  char line[kMaxCommand + 1];
  if (req->content_len == 0 || req->content_len > kMaxCommand) {
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body must be one command line");
  }
  size_t got = 0;
  while (got < req->content_len) {
    const int n = httpd_req_recv(req, line + got, req->content_len - got);
    if (n <= 0) return ESP_FAIL;  // closes the connection
    got += static_cast<size_t>(n);
  }
  line[got] = '\0';
  controller::execute(line, s_reply, sizeof(s_reply));
  httpd_resp_set_type(req, s_reply[0] == '{' ? "application/json" : "text/plain");
  if (strncmp(s_reply, "err", 3) == 0) httpd_resp_set_status(req, "400 Bad Request");
  return httpd_resp_sendstr(req, s_reply);
}

esp_err_t getRoot(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/plain");
  httpd_resp_sendstr_chunk(req, "BT-Step\nGET /status\nPOST /cmd with one command as the body:\n");
  httpd_resp_sendstr_chunk(req, cmd::kHelpText);
  httpd_resp_sendstr_chunk(req, "\n");
  return httpd_resp_sendstr_chunk(req, nullptr);
}

void startHttp() {
  if (s_httpd) return;
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.stack_size = 6144;
  if (httpd_start(&s_httpd, &cfg) != ESP_OK) {
    ESP_LOGE(TAG, "HTTP server did not start");
    s_httpd = nullptr;
    return;
  }
  static const httpd_uri_t status = {"/status", HTTP_GET, getStatus, nullptr};
  static const httpd_uri_t command = {"/cmd", HTTP_POST, postCmd, nullptr};
  static const httpd_uri_t root = {"/", HTTP_GET, getRoot, nullptr};
  httpd_register_uri_handler(s_httpd, &status);
  httpd_register_uri_handler(s_httpd, &command);
  httpd_register_uri_handler(s_httpd, &root);
}

void retryConnect(void*) {
  if (s_started && !s_connected) esp_wifi_connect();
}

void onEvent(void*, esp_event_base_t base, int32_t id, void* data) {
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    if (s_connected) ESP_LOGW(TAG, "disconnected");
    s_connected = false;
    setIp("");
    // Try again in a while rather than at once: a missing network must not keep the
    // radio busy, BLE shares it.
    if (s_started && s_retry) {
      esp_timer_stop(s_retry);
      esp_timer_start_once(s_retry, kRetry_us);
    }
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    const ip_event_got_ip_t* e = static_cast<const ip_event_got_ip_t*>(data);
    char text[16];
    snprintf(text, sizeof(text), IPSTR, IP2STR(&e->ip_info.ip));
    setIp(text);
    s_connected = true;
    ESP_LOGI(TAG, "connected, http://%s/", text);
    startHttp();
  }
}

bool begin() {
  if (s_started) return true;
  if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) return false;
  if (esp_wifi_start() != ESP_OK) return false;
  s_started = true;
  return true;
}

// Work handed over by setCredentials() and forget().
struct Job {
  bool forget;
  char ssid[33];
  char password[65];
};
QueueHandle_t s_jobs = nullptr;

void doSet(const Job& job) {
  wifi_config_t cfg = {};
  memcpy(cfg.sta.ssid, job.ssid, strnlen(job.ssid, sizeof(cfg.sta.ssid)));
  memcpy(cfg.sta.password, job.password, strnlen(job.password, sizeof(cfg.sta.password)));
  if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK ||
      esp_wifi_set_config(WIFI_IF_STA, &cfg) != ESP_OK) {
    ESP_LOGE(TAG, "network not accepted");
    return;
  }
  if (s_started) {
    esp_wifi_disconnect();  // the disconnect event schedules a retry as well
    esp_wifi_connect();
  } else if (!begin()) {
    ESP_LOGE(TAG, "Wi-Fi did not start");
  }
}

void doForget() {
  if (s_retry) esp_timer_stop(s_retry);
  if (s_started) {
    s_started = false;
    esp_wifi_disconnect();
    esp_wifi_stop();
  }
  esp_wifi_restore();  // back to factory Wi-Fi settings: erases the stored network
  s_connected = false;
  setIp("");
  ESP_LOGI(TAG, "network forgotten, Wi-Fi off");
}

void worker(void*) {
  Job job;
  for (;;) {
    if (xQueueReceive(s_jobs, &job, portMAX_DELAY) != pdTRUE) continue;
    if (job.forget) doForget(); else doSet(job);
  }
}

}  // namespace

void start(const char* hostname) {
  if (esp_netif_init() != ESP_OK || esp_event_loop_create_default() != ESP_OK) {
    ESP_LOGE(TAG, "network stack init failed");
    return;
  }
  esp_netif_t* netif = esp_netif_create_default_wifi_sta();
  if (netif && hostname) esp_netif_set_hostname(netif, hostname);

  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  if (esp_wifi_init(&init) != ESP_OK) {
    ESP_LOGE(TAG, "Wi-Fi init failed");
    return;
  }
  esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr, nullptr);
  esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr, nullptr);

  esp_timer_create_args_t timer = {};
  timer.callback = retryConnect;
  timer.name = "wifi_retry";
  esp_timer_create(&timer, &s_retry);
  s_jobs = xQueueCreate(2, sizeof(Job));
  if (!s_jobs || xTaskCreate(worker, "wifi_cmd", 4096, nullptr, 2, nullptr) != pdPASS) {
    ESP_LOGE(TAG, "Wi-Fi task not started");
    return;
  }
  s_ready = true;

  // The Wi-Fi driver keeps the network in its own NVS entries.
  wifi_config_t cfg = {};
  esp_wifi_set_mode(WIFI_MODE_STA);
  if (esp_wifi_get_config(WIFI_IF_STA, &cfg) == ESP_OK && cfg.sta.ssid[0] != 0) {
    s_configured = true;
    ESP_LOGI(TAG, "stored network found, connecting");
    begin();
  } else {
    ESP_LOGI(TAG, "no network stored: Wi-Fi stays off (use the wifi command)");
  }
}

bool setCredentials(const char* ssid, const char* password) {
  if (!s_ready || !ssid || !password) return false;
  Job job = {};
  job.forget = false;
  strlcpy(job.ssid, ssid, sizeof(job.ssid));
  strlcpy(job.password, password, sizeof(job.password));
  if (xQueueSend(s_jobs, &job, 0) != pdTRUE) return false;
  s_configured = true;
  return true;
}

void forget() {
  if (!s_ready) return;
  Job job = {};
  job.forget = true;
  xQueueSend(s_jobs, &job, 0);
  s_configured = false;
}

bool configured() { return s_configured; }

void ip(char* out, size_t size) {
  if (!out || size == 0) return;
  portENTER_CRITICAL(&s_lock);
  strlcpy(out, s_ip, size);
  portEXIT_CRITICAL(&s_lock);
}

}  // namespace wifi
