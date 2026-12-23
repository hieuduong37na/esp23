#include "monitor/monitor_link.h"

#include "monitor/web_page.h"
#include "monitor/web_util.h"

#include "driver/usb_serial_jtag.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "nvs.h"
#include "state/hud_state_store.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace waze_hud {
namespace {
constexpr char kTag[] = "MONITOR";
constexpr int64_t kFreshMs = 5000;
constexpr int64_t kPageMs = 6000;
constexpr int kUdpPort = 4210;
constexpr int64_t kRetryMs = 15000;
constexpr int64_t kBootDelayMs = 10000;       // cho BLE khoi dong xong roi moi bat WiFi
constexpr int64_t kStaFailMs = 120000;        // khong noi duoc WiFi nha 2 phut thi phat WiFi cai dat
constexpr int64_t kSetupWindowMs = 15 * 60 * 1000;   // chua co WiFi: chi phat WiFi cai dat 15 phut dau
constexpr char kApSsid[] = "WazeHUD-Setup";
constexpr char kApPass[] = "12345678";
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

int64_t nowMs() { return esp_timer_get_time() / 1000; }
}  // namespace

MonitorLink &MonitorLink::instance() {
    static MonitorLink link;
    return link;
}

bool MonitorLink::hudLive() const {
    const HudState state = HudStateStore::instance().snapshot();
    return state.connected && state.hasProducerState;
}

// ---------------- Khoi tao + USB ----------------
esp_err_t MonitorLink::init() {
    loadSettings();

    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    config.rx_buffer_size = 512;
    config.tx_buffer_size = 128;
    const esp_err_t usb = usb_serial_jtag_driver_install(&config);
    if (usb != ESP_OK && usb != ESP_ERR_INVALID_STATE)
        ESP_LOGW(kTag, "USB driver install failed: %s", esp_err_to_name(usb));
    else
        xTaskCreate(usbTask, "monitor_usb", 3072, this, 2, nullptr);

    ESP_LOGW(kTag, "Monitor bat, free heap=%u", static_cast<unsigned>(esp_get_free_heap_size()));
    // WiFi chi duoc khoi tao khi can (xem wifiTask), de khong anh huong BLE
    return xTaskCreate(wifiTask, "monitor_wifi", 5120, this, 2, nullptr) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void MonitorLink::usbTask(void *arg) {
    auto *self = static_cast<MonitorLink *>(arg);
    uint8_t buffer[64];
    for (;;) {
        const int count = usb_serial_jtag_read_bytes(buffer, sizeof(buffer), pdMS_TO_TICKS(100));
        for (int i = 0; i < count; ++i) self->feed(self->usb_, static_cast<char>(buffer[i]), true);
    }
}

void MonitorLink::feed(LineBuf &buf, char byte, bool fromUsb) {
    if (byte == '\r') return;
    if (byte == '\n') {
        buf.data[buf.length] = 0;
        if (buf.length > 2) parseLine(buf.data, fromUsb);
        buf.length = 0;
        return;
    }
    if (buf.length < static_cast<int>(sizeof(buf.data)) - 1) buf.data[buf.length++] = byte;
    else buf.length = 0;   // dong qua dai: bo
}

// ---------------- Phan tich dong ----------------
void MonitorLink::parseLine(char *line, bool fromUsb) {
    if (line[0] == 'W' && line[1] == '|') {            // W|ssid|password (chi tu USB)
        if (!fromUsb) return;
        char *ssid = line + 2;
        char *sep = std::strchr(ssid, '|');
        if (!sep) return;
        *sep = 0;
        setCredentials(ssid, sep + 1);
        return;
    }
    char *save = nullptr;
    char *token = strtok_r(line, "|", &save);
    if (!token || std::strcmp(token, "M") != 0) return;
    token = strtok_r(nullptr, "|", &save);
    if (!token) return;
    int index = -1;
    if (!std::strcmp(token, "PC")) index = 0;
    else if (!std::strcmp(token, "NAS")) index = 1;
    else if (!std::strcmp(token, "AND")) index = 2;
    if (index < 0) return;

    MonitorSlot slot;
    while ((token = strtok_r(nullptr, "|", &save)) != nullptr) {
        char *eq = std::strchr(token, '=');
        if (!eq) continue;
        *eq = 0;
        const char *key = token;
        const char *value = eq + 1;
        if (!std::strcmp(key, "n")) std::snprintf(slot.label, sizeof(slot.label), "%s", value);
        else if (!std::strcmp(key, "t")) std::snprintf(slot.time, sizeof(slot.time), "%s", value);
        else if (!std::strcmp(key, "cpu")) slot.cpu = std::atoi(value);
        else if (!std::strcmp(key, "ram")) slot.ram = std::atoi(value);
        else if (!std::strcmp(key, "gpu")) slot.gpu = std::atoi(value);
        else if (!std::strcmp(key, "cput")) slot.cpuTemp = std::atoi(value);
        else if (!std::strcmp(key, "gput")) slot.gpuTemp = std::atoi(value);
        else if (!std::strcmp(key, "dsk")) slot.disk = std::atoi(value);
        else if (!std::strcmp(key, "bat")) slot.battery = std::atoi(value);
        else if (!std::strcmp(key, "batt")) slot.batteryTemp = std::atoi(value);
        else if (!std::strcmp(key, "chg")) slot.charging = std::atoi(value) != 0;
        else if (!std::strcmp(key, "ramu")) slot.ramUsedGb = std::strtof(value, nullptr);
        else if (!std::strcmp(key, "dn")) slot.down = std::strtof(value, nullptr);
        else if (!std::strcmp(key, "up")) slot.up = std::strtof(value, nullptr);
    }
    portENTER_CRITICAL(&lock);
    slots_[index] = slot;
    lastMs_[index] = nowMs();
    ++version_;
    portEXIT_CRITICAL(&lock);
}

MonitorSnapshot MonitorLink::snapshot() {
    MonitorSnapshot snap;
    int64_t last[kMonitorSlots];
    portENTER_CRITICAL(&lock);
    for (int i = 0; i < kMonitorSlots; ++i) {
        snap.slots[i] = slots_[i];
        last[i] = lastMs_[i];
    }
    snap.version = version_;
    portEXIT_CRITICAL(&lock);

    const int64_t now = nowMs();
    const int only = source_;           // 0 = tat ca, 1..3 = chi mot nguon
    int fresh[kMonitorSlots];
    int count = 0;
    for (int i = 0; i < kMonitorSlots; ++i)
        if (last[i] > 0 && now - last[i] < kFreshMs && (only == 0 || only - 1 == i)) fresh[count++] = i;
    snap.fresh = count > 0;
    if (count > 0) snap.slot = fresh[(now / kPageMs) % count];
    return snap;
}

void MonitorLink::freshness(bool out[kMonitorSlots]) {
    portENTER_CRITICAL(&lock);
    int64_t last[kMonitorSlots] = {lastMs_[0], lastMs_[1], lastMs_[2]};
    portEXIT_CRITICAL(&lock);
    const int64_t now = nowMs();
    for (int i = 0; i < kMonitorSlots; ++i) out[i] = last[i] > 0 && now - last[i] < kFreshMs;
}

// ---------------- Cai dat luu trong NVS ----------------
void MonitorLink::loadSettings() {
    nvs_handle_t nvs;
    if (nvs_open("hudnet", NVS_READONLY, &nvs) != ESP_OK) return;
    size_t size = sizeof(ssid_);
    if (nvs_get_str(nvs, "ssid", ssid_, &size) != ESP_OK) ssid_[0] = 0;
    size = sizeof(pass_);
    if (nvs_get_str(nvs, "pass", pass_, &size) != ESP_OK) pass_[0] = 0;
    uint8_t value = 0;
    if (nvs_get_u8(nvs, "mode", &value) == ESP_OK && value <= 2) mode_ = value;
    if (nvs_get_u8(nvs, "src", &value) == ESP_OK && value <= 3) source_ = value;
    nvs_close(nvs);
}

void MonitorLink::saveMode() {
    nvs_handle_t nvs;
    if (nvs_open("hudnet", NVS_READWRITE, &nvs) != ESP_OK) return;
    nvs_set_u8(nvs, "mode", mode_);
    nvs_set_u8(nvs, "src", source_);
    nvs_commit(nvs);
    nvs_close(nvs);
}

void MonitorLink::setCredentials(const char *ssid, const char *pass) {
    if (std::strlen(ssid) == 0 || std::strlen(ssid) > 32 || std::strlen(pass) > 63) return;
    if (!std::strcmp(ssid, ssid_) && !std::strcmp(pass, pass_)) return;   // khong doi
    std::snprintf(ssid_, sizeof(ssid_), "%s", ssid);
    std::snprintf(pass_, sizeof(pass_), "%s", pass);
    nvs_handle_t nvs;
    if (nvs_open("hudnet", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_str(nvs, "ssid", ssid_);
        nvs_set_str(nvs, "pass", pass_);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
    restartWifi_ = true;
    ESP_LOGW(kTag, "Da luu WiFi moi: %s", ssid_);
}

void MonitorLink::clearCredentials() {
    ssid_[0] = 0;
    pass_[0] = 0;
    nvs_handle_t nvs;
    if (nvs_open("hudnet", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_erase_key(nvs, "ssid");
        nvs_erase_key(nvs, "pass");
        nvs_commit(nvs);
        nvs_close(nvs);
    }
    restartWifi_ = true;
}

void MonitorLink::wifiIp(char *out, size_t size) {
    std::snprintf(out, size, "%s", gotIp_ ? ip_ : "");
}

int MonitorLink::netInfo(char *line1, size_t size1, char *line2, size_t size2) {
    line1[0] = 0;
    line2[0] = 0;
    if (apActive_) {
        std::snprintf(line1, size1, "WiFi: %s  |  MK: %s", kApSsid, kApPass);
        std::snprintf(line2, size2, "Mở trình duyệt: 192.168.4.1");
        return 2;
    }
    if (gotIp_) {
        std::snprintf(line1, size1, "Web: %s  |  BLE: WazeHUD", ip_);
        return 1;
    }
    return 0;
}

// ---------------- WiFi ----------------
bool MonitorLink::initWifi() {
    if (!staNetif_) staNetif_ = esp_netif_create_default_wifi_sta();
    if (!apNetif_) apNetif_ = esp_netif_create_default_wifi_ap();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    const esp_err_t err = esp_wifi_init(&cfg);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(kTag, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return false;
    }
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifiEvent, this);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifiEvent, this);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    ESP_LOGW(kTag, "WiFi san sang, free heap=%u", static_cast<unsigned>(esp_get_free_heap_size()));
    return true;
}

// Giai phong hoan toan WiFi de che do OTA tu khoi tao lai
void MonitorLink::teardown() {
    stopWeb();
    esp_wifi_stop();
    esp_wifi_deinit();
    esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifiEvent);
    esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifiEvent);
    if (staNetif_) { esp_netif_destroy_default_wifi(staNetif_); staNetif_ = nullptr; }
    if (apNetif_) { esp_netif_destroy_default_wifi(apNetif_); apNetif_ = nullptr; }
    gotIp_ = false;
    connecting_ = false;
    apActive_ = false;
}

void MonitorLink::suspendWifi() {
    suspended_ = true;
    for (int i = 0; i < 40 && !tornDown_; ++i) vTaskDelay(pdMS_TO_TICKS(100));
}

void MonitorLink::wifiEvent(void *arg, const char *base, int32_t id, void *data) {
    auto *self = static_cast<MonitorLink *>(arg);
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        self->gotIp_ = false;
        self->connecting_ = false;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto *event = static_cast<ip_event_got_ip_t *>(data);
        std::snprintf(self->ip_, sizeof(self->ip_), IPSTR, IP2STR(&event->ip_info.ip));
        self->gotIp_ = true;
        self->connecting_ = false;
    }
}

// ---------------- May chu web cai dat ----------------
struct WebApi {
    static bool readBody(httpd_req_t *req, char *buf, size_t cap) {
        const size_t length = req->content_len;
        if (length == 0 || length >= cap) return false;
        size_t got = 0;
        int retries = 0;
        while (got < length) {
            const int n = httpd_req_recv(req, buf + got, length - got);
            if (n == HTTPD_SOCK_ERR_TIMEOUT && ++retries < 20) continue;
            if (n <= 0) return false;
            got += static_cast<size_t>(n);
        }
        buf[got] = 0;
        return true;
    }

    static esp_err_t index(httpd_req_t *req) {
        httpd_resp_set_type(req, "text/html; charset=utf-8");
        return httpd_resp_send(req, web::kPage, HTTPD_RESP_USE_STRLEN);
    }

    static esp_err_t status(httpd_req_t *req) {
        MonitorLink &m = MonitorLink::instance();
        bool fresh[kMonitorSlots];
        m.freshness(fresh);
        char json[460];
        size_t pos = static_cast<size_t>(std::snprintf(
            json, sizeof(json),
            "{\"sta\":%s,\"ap\":%s,\"mode\":%u,\"src\":%u,\"heap\":%u,\"f\":[%d,%d,%d],\"ip\":\"%s\",\"ssid\":\"",
            m.gotIp_ ? "true" : "false", m.apActive_ ? "true" : "false",
            static_cast<unsigned>(m.mode_), static_cast<unsigned>(m.source_),
            static_cast<unsigned>(esp_get_free_heap_size()), fresh[0], fresh[1], fresh[2],
            m.gotIp_ ? m.ip_ : ""));
        pos = web::jsonAppend(json, sizeof(json) - 4, pos, m.ssid_);
        std::snprintf(json + pos, sizeof(json) - pos, "\"}");
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    }

    static esp_err_t scan(httpd_req_t *req) {
        httpd_resp_set_type(req, "application/json");
        wifi_scan_config_t config{};
        if (esp_wifi_scan_start(&config, true) != ESP_OK) return httpd_resp_send(req, "[]", HTTPD_RESP_USE_STRLEN);
        uint16_t count = 0;
        esp_wifi_scan_get_ap_num(&count);
        count = std::min<uint16_t>(count, 12);
        auto *records = static_cast<wifi_ap_record_t *>(std::malloc(sizeof(wifi_ap_record_t) * (count ? count : 1)));
        auto *json = static_cast<char *>(std::malloc(1100));
        if (!records || !json) {
            std::free(records);
            std::free(json);
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Het bo nho");
        }
        esp_wifi_scan_get_ap_records(&count, records);
        size_t pos = 0;
        json[pos++] = '[';
        for (uint16_t i = 0; i < count; ++i) {
            if (!records[i].ssid[0] || pos + 90 > 1100) continue;
            if (pos > 1) json[pos++] = ',';
            pos += static_cast<size_t>(std::snprintf(json + pos, 1100 - pos, "{\"s\":\""));
            pos = web::jsonAppend(json, 1100 - 40, pos, reinterpret_cast<const char *>(records[i].ssid));
            pos += static_cast<size_t>(std::snprintf(json + pos, 1100 - pos, "\",\"r\":%d}", records[i].rssi));
        }
        json[pos++] = ']';
        json[pos] = 0;
        const esp_err_t result = httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
        std::free(records);
        std::free(json);
        return result;
    }

    static esp_err_t postWifi(httpd_req_t *req) {
        char body[200], ssid[40], pass[70];
        if (!readBody(req, body, sizeof(body)) || !web::getParam(body, "ssid", ssid, sizeof(ssid)))
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Thieu ten WiFi");
        if (!web::getParam(body, "pass", pass, sizeof(pass))) pass[0] = 0;
        httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
        MonitorLink::instance().setCredentials(ssid, pass);
        return ESP_OK;
    }

    static esp_err_t postMode(httpd_req_t *req) {
        char body[80], value[8];
        if (!readBody(req, body, sizeof(body))) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Loi");
        MonitorLink &m = MonitorLink::instance();
        if (web::getParam(body, "mode", value, sizeof(value)) && std::atoi(value) >= 0 && std::atoi(value) <= 2)
            m.mode_ = static_cast<uint8_t>(std::atoi(value));
        if (web::getParam(body, "source", value, sizeof(value)) && std::atoi(value) >= 0 && std::atoi(value) <= 3)
            m.source_ = static_cast<uint8_t>(std::atoi(value));
        m.saveMode();
        HudStateStore::instance().refresh();
        return httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
    }

    static esp_err_t postForget(httpd_req_t *req) {
        httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
        MonitorLink::instance().clearCredentials();
        return ESP_OK;
    }
};

void MonitorLink::startWeb() {
    if (httpd_) return;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 5120;
    config.max_uri_handlers = 8;
    config.max_open_sockets = 3;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 5;
    httpd_handle_t handle = nullptr;
    if (httpd_start(&handle, &config) != ESP_OK) {
        ESP_LOGW(kTag, "Khong bat duoc may chu web");
        return;
    }
    auto add = [&](const char *uri, httpd_method_t method, esp_err_t (*fn)(httpd_req_t *)) {
        httpd_uri_t item{};
        item.uri = uri;
        item.method = method;
        item.handler = fn;
        httpd_register_uri_handler(handle, &item);
    };
    add("/", HTTP_GET, WebApi::index);
    add("/api/status", HTTP_GET, WebApi::status);
    add("/api/scan", HTTP_GET, WebApi::scan);
    add("/api/wifi", HTTP_POST, WebApi::postWifi);
    add("/api/mode", HTTP_POST, WebApi::postMode);
    add("/api/forget", HTTP_POST, WebApi::postForget);
    httpd_ = handle;
}

void MonitorLink::stopWeb() {
    if (!httpd_) return;
    httpd_stop(static_cast<httpd_handle_t>(httpd_));
    httpd_ = nullptr;
}

// ---------------- Tac vu WiFi ----------------
void MonitorLink::wifiTask(void *arg) {
    auto *self = static_cast<MonitorLink *>(arg);
    bool ready = false, running = false, curAp = false, apOn = false, hadIp = false;
    int sock = -1;
    int64_t nextTry = 0, staStart = 0;
    char buffer[300];

    auto closeSocket = [&]() {
        if (sock >= 0) { close(sock); sock = -1; }
    };
    auto stopRadio = [&]() {
        closeSocket();
        self->stopWeb();
        if (running) esp_wifi_stop();
        running = false;
        self->gotIp_ = false;
        self->connecting_ = false;
        self->apActive_ = false;
        HudStateStore::instance().refresh();
    };

    for (;;) {
        const int64_t now = nowMs();

        if (self->suspended_) {                       // nhuong WiFi cho che do OTA
            if (!self->tornDown_) {
                closeSocket();
                self->teardown();
                running = ready = false;
                self->tornDown_ = true;
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        const bool hasCreds = self->ssid_[0] != 0;
        // Khi dien thoai dang gui HUD thi tat WiFi cho do nhieu BLE (tru khi chon "Chi bang thong so")
        const bool allowed = self->mode_ == 2 || !self->hudLive();
        if (!allowed || now < kBootDelayMs) {
            if (running) stopRadio();
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        if (!ready) {
            ready = self->initWifi();
            if (!ready) { vTaskDelay(pdMS_TO_TICKS(30000)); continue; }
        }

        // Quyet dinh co phat WiFi cai dat hay khong
        if (!hasCreds) apOn = now < kSetupWindowMs;
        else if (self->gotIp_) apOn = false;
        else if (staStart && now - staStart > kStaFailMs) apOn = true;

        if (running && (self->restartWifi_ || apOn != curAp)) {
            stopRadio();
            staStart = 0;
        }
        self->restartWifi_ = false;

        if (!running && (hasCreds || apOn)) {
            esp_wifi_set_mode(apOn ? WIFI_MODE_APSTA : WIFI_MODE_STA);
            if (hasCreds) {
                wifi_config_t sta{};
                std::memcpy(sta.sta.ssid, self->ssid_, std::min<size_t>(std::strlen(self->ssid_), sizeof(sta.sta.ssid)));
                std::memcpy(sta.sta.password, self->pass_, std::min<size_t>(std::strlen(self->pass_), sizeof(sta.sta.password)));
                sta.sta.threshold.authmode = self->pass_[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
                esp_wifi_set_config(WIFI_IF_STA, &sta);
            }
            if (apOn) {
                wifi_config_t ap{};
                std::memcpy(ap.ap.ssid, kApSsid, sizeof(kApSsid) - 1);
                ap.ap.ssid_len = sizeof(kApSsid) - 1;
                std::memcpy(ap.ap.password, kApPass, sizeof(kApPass) - 1);
                ap.ap.channel = 1;
                ap.ap.max_connection = 2;
                ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
                esp_wifi_set_config(WIFI_IF_AP, &ap);
            }
            if (esp_wifi_start() == ESP_OK) {
                running = true;
                curAp = apOn;
                self->apActive_ = apOn;
                self->connecting_ = false;
                nextTry = 0;
                staStart = hasCreds ? now : 0;
                HudStateStore::instance().refresh();
            } else {
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
        }
        if (!running) {                               // khong co gi can lam
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        self->startWeb();

        if (hasCreds && !self->gotIp_ && !self->connecting_ && now >= nextTry) {
            self->connecting_ = true;
            nextTry = now + kRetryMs;
            if (esp_wifi_connect() != ESP_OK) self->connecting_ = false;
        }

        const bool haveIp = self->gotIp_;
        if (haveIp != hadIp) {                        // doi trang thai: ve lai man hinh cho
            hadIp = haveIp;
            if (haveIp) staStart = 0;
            else if (hasCreds) staStart = now;
            HudStateStore::instance().refresh();
        }

        if (haveIp) {
            if (sock < 0) {
                sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
                if (sock >= 0) {
                    sockaddr_in addr{};
                    addr.sin_family = AF_INET;
                    addr.sin_port = htons(kUdpPort);
                    addr.sin_addr.s_addr = htonl(INADDR_ANY);
                    timeval timeout{0, 300000};
                    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
                    if (bind(sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) closeSocket();
                }
            }
            if (sock >= 0) {
                const int n = recvfrom(sock, buffer, sizeof(buffer), 0, nullptr, nullptr);
                for (int i = 0; i < n; ++i) self->feed(self->udp_, buffer[i], false);
                if (n > 0) self->feed(self->udp_, '\n', false);
                continue;
            }
        } else {
            closeSocket();
        }
        vTaskDelay(pdMS_TO_TICKS(300));
    }
}

}  // namespace waze_hud
