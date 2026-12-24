#include "monitor/monitor_link.h"

#include "driver/usb_serial_jtag.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "monitor/web_page.h"
#include "monitor/web_util.h"
#include "nvs.h"
#include "personal.h"
#include "state/hud_state_store.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace waze_hud {
namespace {
constexpr char kTag[] = "MONITOR";
constexpr int64_t kFreshMs = 5000;
constexpr int64_t kPageMs = 6000;
constexpr int kUdpPort = 4210;
constexpr int64_t kRetryMs = 30000;
constexpr int64_t kForceConnectWindowMs = 25000;
constexpr int64_t kApFallbackMs = 25000;
constexpr int64_t kBleCooldownMs = 15000;

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
volatile int64_t forceConnectUntilMs = 0;
volatile bool wifiScanBusy = false;
volatile bool apActive = false;

int64_t nowMs() { return esp_timer_get_time() / 1000; }

void fillStaConfig(wifi_config_t &wc, const char *ssid, const char *pass) {
    wc = {};
    if (!ssid || ssid[0] == 0) return;
    std::memcpy(wc.sta.ssid, ssid, std::min<size_t>(std::strlen(ssid), sizeof(wc.sta.ssid)));
    std::memcpy(wc.sta.password, pass, std::min<size_t>(std::strlen(pass), sizeof(wc.sta.password)));
    wc.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    wc.sta.pmf_cfg.required = false;
    wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
}

void fillApConfig(wifi_config_t &ap) {
    ap = {};
    const size_t nameLen = std::min<size_t>(std::strlen(personal::kWifiName), sizeof(ap.ap.ssid));
    const size_t keyLen = std::min<size_t>(std::strlen(personal::kWifiPass), sizeof(ap.ap.password) - 1);
    std::memcpy(ap.ap.ssid, personal::kWifiName, nameLen);
    std::memcpy(ap.ap.password, personal::kWifiPass, keyLen);
    ap.ap.ssid_len = static_cast<uint8_t>(nameLen);
    ap.ap.channel = 1;
    ap.ap.max_connection = 2;
    ap.ap.beacon_interval = 100;
    ap.ap.authmode = keyLen >= 8 ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    ap.ap.pmf_cfg.capable = true;
    ap.ap.pmf_cfg.required = false;
}

void setupApDhcp() {
    if (!esp_netif_get_handle_from_ifkey("WIFI_AP_DEF")) esp_netif_create_default_wifi_ap();
    vTaskDelay(pdMS_TO_TICKS(300));
    esp_netif_t *apNet = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!apNet) return;
    (void)esp_netif_dhcps_stop(apNet);
    esp_netif_ip_info_t info{};
    IP4_ADDR(&info.ip, 192, 168, 4, 1);
    IP4_ADDR(&info.gw, 192, 168, 4, 1);
    IP4_ADDR(&info.netmask, 255, 255, 255, 0);
    const esp_err_t ipErr = esp_netif_set_ip_info(apNet, &info);
    const esp_err_t dhcpErr = esp_netif_dhcps_start(apNet);
    ESP_LOGW(kTag, "WIFI-AP DHCP: ip=%s start=%s up=%d", esp_err_to_name(ipErr),
             esp_err_to_name(dhcpErr), static_cast<int>(esp_netif_is_netif_up(apNet)));
}

void onTimeSync(struct timeval *tv) {
    ESP_LOGW(kTag, "SNTP OK, epoch=%lld", static_cast<long long>(tv->tv_sec));
}

// Khoi tao (lai) SNTP; goi moi khi vua co IP
void startSntp() {
    esp_netif_sntp_deinit();   // an toan ca khi chua init
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    sntp.sync_cb = onTimeSync;
    const esp_err_t err = esp_netif_sntp_init(&sntp);
    ESP_LOGW(kTag, "Kich hoat SNTP: %s, free heap=%u", esp_err_to_name(err),
             static_cast<unsigned>(esp_get_free_heap_size()));
}

void disableSoftAp() {
    if (esp_netif_t *apNet = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF")) {
        (void)esp_netif_dhcps_stop(apNet);
    }
    if (esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK) {
        apActive = false;
        ESP_LOGW(kTag, "Da tat AP de tiet kiem RAM, heap=%u",
                 static_cast<unsigned>(esp_get_free_heap_size()));
    }
}
}  // namespace

// ---------------- Trang cai dat ----------------
struct WebHandlers {
    static MonitorLink &link() { return MonitorLink::instance(); }

    static bool allowed(httpd_req_t *req) {
        char plain[80];
        char code[120];
        char got[140]{};
        std::snprintf(plain, sizeof(plain), "admin:%s", personal::kWifiPass);
        if (web::base64(plain, code, sizeof(code)) &&
            httpd_req_get_hdr_value_str(req, "Authorization", got, sizeof(got)) == ESP_OK &&
            std::strncmp(got, "Basic ", 6) == 0 && std::strcmp(got + 6, code) == 0)
            return true;
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"WazeHUD\"");
        httpd_resp_send(req, "Can dang nhap", HTTPD_RESP_USE_STRLEN);
        return false;
    }

    static esp_err_t sendText(httpd_req_t *req, const char *type, const char *text) {
        httpd_resp_set_type(req, type);
        return httpd_resp_send(req, text, HTTPD_RESP_USE_STRLEN);
    }

    static bool readBody(httpd_req_t *req, char *body, size_t size) {
        if (req->content_len >= size) return false;
        size_t got = 0;
        while (got < req->content_len) {
            const int n = httpd_req_recv(req, body + got, req->content_len - got);
            if (n <= 0) return false;
            got += static_cast<size_t>(n);
        }
        body[got] = 0;
        return true;
    }

    static esp_err_t page(httpd_req_t *req) {
        if (!allowed(req)) return ESP_OK;
        return sendText(req, "text/html; charset=utf-8", web::kPage);
    }

    static esp_err_t status(httpd_req_t *req) {
        if (!allowed(req)) return ESP_OK;
        MonitorLink &self = link();
        char ssidRaw[33]{};
        char ipRaw[16]{};
        bool hasIp = false;
        int64_t last[kMonitorSlots];
        portENTER_CRITICAL(&lock);
        std::snprintf(ssidRaw, sizeof(ssidRaw), "%.32s", self.ssid_);
        hasIp = self.gotIp_;
        if (hasIp) std::snprintf(ipRaw, sizeof(ipRaw), "%.15s", self.ip_);
        for (int i = 0; i < kMonitorSlots; ++i) last[i] = self.lastMs_[i];
        portEXIT_CRITICAL(&lock);

        char ssidJson[128];
        web::jsonAppend(ssidJson, sizeof(ssidJson), 0, ssidRaw);
        const int64_t now = nowMs();
        const auto fresh = [&](int i) { return (last[i] > 0 && now - last[i] < kFreshMs) ? 1 : 0; };
        char json[384];
        std::snprintf(json, sizeof(json),
                      "{\"sta\":%s,\"ssid\":\"%s\",\"ip\":\"%s\",\"ap\":%s,\"f\":[%d,%d,%d],"
                      "\"heap\":%u,\"mode\":%d,\"src\":%d}",
                      hasIp ? "true" : "false", ssidJson, ipRaw,
                      apActive ? "true" : "false", fresh(0), fresh(1), fresh(2),
                      static_cast<unsigned>(esp_get_free_heap_size()), self.mode_, self.source_);
        return sendText(req, "application/json", json);
    }

    static esp_err_t scan(httpd_req_t *req) {
        if (!allowed(req)) return ESP_OK;
        MonitorLink &self = link();
        wifiScanBusy = true;
        if (!self.gotIp_) {
            esp_wifi_disconnect();
            self.connecting_ = false;
            vTaskDelay(pdMS_TO_TICKS(150));
        }
        wifi_scan_config_t scanCfg{};
        scanCfg.show_hidden = false;
        const esp_err_t scanErr = esp_wifi_scan_start(&scanCfg, true);
        wifiScanBusy = false;
        if (scanErr != ESP_OK) {
            ESP_LOGW(kTag, "WIFI scan failed: %s", esp_err_to_name(scanErr));
            return httpd_resp_send_500(req);
        }

        constexpr uint16_t kMax = 12;
        constexpr size_t kCap = 1800;
        uint16_t count = kMax;
        auto *records = static_cast<wifi_ap_record_t *>(std::calloc(kMax, sizeof(wifi_ap_record_t)));
        auto *json = static_cast<char *>(std::malloc(kCap));
        esp_err_t result = ESP_FAIL;
        if (records && json && esp_wifi_scan_get_ap_records(&count, records) == ESP_OK) {
            size_t pos = static_cast<size_t>(std::snprintf(json, kCap, "["));
            bool first = true;
            for (int i = 0; i < count && pos + 250 < kCap; ++i) {
                pos += std::snprintf(json + pos, kCap - pos, "%s{\"s\":\"", first ? "" : ",");
                pos = web::jsonAppend(json, kCap - 24, pos, reinterpret_cast<const char *>(records[i].ssid));
                pos += std::snprintf(json + pos, kCap - pos, "\",\"r\":%d}", records[i].rssi);
                first = false;
            }
            std::snprintf(json + pos, kCap - pos, "]");
            result = sendText(req, "application/json", json);
        } else {
            result = httpd_resp_send_500(req);
        }
        std::free(records);
        std::free(json);
        return result;
    }

    static esp_err_t wifi(httpd_req_t *req) {
        if (!allowed(req)) return ESP_OK;
        char body[400];
        char ssid[33]{};
        char pass[65]{};
        if (!readBody(req, body, sizeof(body)) || !web::getParam(body, "ssid", ssid, sizeof(ssid)))
            return httpd_resp_send_500(req);
        (void)web::getParam(body, "pass", pass, sizeof(pass));
        const esp_err_t result = sendText(req, "text/plain", "OK");
        vTaskDelay(pdMS_TO_TICKS(200));
        link().setCredentials(ssid, pass);
        return result;
    }

    static esp_err_t mode(httpd_req_t *req) {
        if (!allowed(req)) return ESP_OK;
        char body[64];
        char value[8];
        if (!readBody(req, body, sizeof(body))) return httpd_resp_send_500(req);
        MonitorLink &self = link();
        if (web::getParam(body, "mode", value, sizeof(value))) self.mode_ = std::clamp(std::atoi(value), 0, 2);
        if (web::getParam(body, "source", value, sizeof(value))) self.source_ = std::clamp(std::atoi(value), 0, 3);
        nvs_handle_t nvs;
        if (nvs_open("hudnet", NVS_READWRITE, &nvs) == ESP_OK) {
            nvs_set_u8(nvs, "mode", static_cast<uint8_t>(self.mode_));
            nvs_set_u8(nvs, "src", static_cast<uint8_t>(self.source_));
            nvs_commit(nvs);
            nvs_close(nvs);
        }
        return sendText(req, "text/plain", "OK");
    }

    static esp_err_t forget(httpd_req_t *req) {
        if (!allowed(req)) return ESP_OK;
        MonitorLink &self = link();
        const esp_err_t result = sendText(req, "text/plain", "OK");
        vTaskDelay(pdMS_TO_TICKS(200));
        nvs_handle_t nvs;
        if (nvs_open("hudnet", NVS_READWRITE, &nvs) == ESP_OK) {
            nvs_erase_key(nvs, "ssid");
            nvs_erase_key(nvs, "pass");
            nvs_commit(nvs);
            nvs_close(nvs);
        }
        portENTER_CRITICAL(&lock);
        self.ssid_[0] = 0;
        self.pass_[0] = 0;
        portEXIT_CRITICAL(&lock);
        forceConnectUntilMs = 0;
        self.restartWifi_ = true;
        return result;
    }
};

void MonitorLink::startWeb() {
    if (server_) return;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 3584;
    config.max_open_sockets = 2;
    config.lru_purge_enable = true;
    httpd_handle_t server = nullptr;
    if (httpd_start(&server, &config) != ESP_OK) return;
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = &WebHandlers::page, .user_ctx = nullptr},
        {.uri = "/api/status", .method = HTTP_GET, .handler = &WebHandlers::status, .user_ctx = nullptr},
        {.uri = "/api/scan", .method = HTTP_GET, .handler = &WebHandlers::scan, .user_ctx = nullptr},
        {.uri = "/api/wifi", .method = HTTP_POST, .handler = &WebHandlers::wifi, .user_ctx = nullptr},
        {.uri = "/api/mode", .method = HTTP_POST, .handler = &WebHandlers::mode, .user_ctx = nullptr},
        {.uri = "/api/forget", .method = HTTP_POST, .handler = &WebHandlers::forget, .user_ctx = nullptr},
    };
    for (const auto &route : routes) httpd_register_uri_handler(server, &route);
    server_ = server;
}

void MonitorLink::stopWeb() {
    if (!server_) return;
    httpd_stop(static_cast<httpd_handle_t>(server_));
    server_ = nullptr;
}

MonitorLink &MonitorLink::instance() {
    static MonitorLink link;
    return link;
}

bool MonitorLink::hudLive() const {
    const HudState state = HudStateStore::instance().snapshot();
    // Che do 2: giu WiFi; che do khac: chi can BLE ket noi la nhuong song cho Waze
    return mode_ != 2 && state.connected;
}

// ---------------- USB ----------------
esp_err_t MonitorLink::init() {
    loadCredentials();

    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    config.rx_buffer_size = 512;
    config.tx_buffer_size = 128;
    const esp_err_t usb = usb_serial_jtag_driver_install(&config);
    if (usb != ESP_OK && usb != ESP_ERR_INVALID_STATE)
        ESP_LOGW(kTag, "USB driver install failed: %s", esp_err_to_name(usb));
    else
        xTaskCreate(usbTask, "monitor_usb", 3072, this, 2, nullptr);

    ESP_LOGW(kTag, "Monitor bat, free heap=%u", static_cast<unsigned>(esp_get_free_heap_size()));
    return xTaskCreate(wifiTask, "monitor_wifi", 3584, this, 2, nullptr) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

bool MonitorLink::initWifi() {
    if (!esp_netif_get_handle_from_ifkey("WIFI_STA_DEF")) esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    const esp_err_t err = esp_wifi_init(&cfg);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(kTag, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return false;
    }
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifiEvent, this);
    esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, &wifiEvent, this);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    ESP_LOGW(kTag, "WiFi san sang, free heap=%u", static_cast<unsigned>(esp_get_free_heap_size()));
    return true;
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
    else buf.length = 0;
}

// ---------------- Phan tich dong ----------------
void MonitorLink::parseLine(char *line, bool fromUsb) {
    if (line[0] == 'W' && line[1] == '|') {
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
    int fresh[kMonitorSlots];
    int count = 0;
    for (int i = 0; i < kMonitorSlots; ++i)
        if (mode_ != 1 && (source_ == 0 || source_ == i + 1) && last[i] > 0 && now - last[i] < kFreshMs)
            fresh[count++] = i;
    snap.fresh = count > 0;
    if (count > 0) snap.slot = fresh[(now / kPageMs) % count];
    return snap;
}

// ---------------- WiFi ----------------
void MonitorLink::loadCredentials() {
    nvs_handle_t nvs;
    if (nvs_open("hudnet", NVS_READONLY, &nvs) != ESP_OK) return;
    char ssidBuf[33]{};
    char passBuf[65]{};
    size_t size = sizeof(ssidBuf);
    if (nvs_get_str(nvs, "ssid", ssidBuf, &size) != ESP_OK) ssidBuf[0] = 0;
    size = sizeof(passBuf);
    if (nvs_get_str(nvs, "pass", passBuf, &size) != ESP_OK) passBuf[0] = 0;
    uint8_t modeVal = 0;
    uint8_t srcVal = 0;
    const bool hasMode = nvs_get_u8(nvs, "mode", &modeVal) == ESP_OK;
    const bool hasSrc = nvs_get_u8(nvs, "src", &srcVal) == ESP_OK;
    nvs_close(nvs);

    portENTER_CRITICAL(&lock);
    std::snprintf(ssid_, sizeof(ssid_), "%s", ssidBuf);
    std::snprintf(pass_, sizeof(pass_), "%s", passBuf);
    portEXIT_CRITICAL(&lock);
    if (hasMode) mode_ = std::clamp<int>(modeVal, 0, 2);
    if (hasSrc) source_ = std::clamp<int>(srcVal, 0, 3);
}

void MonitorLink::setCredentials(const char *ssid, const char *pass) {
    if (std::strlen(ssid) == 0 || std::strlen(ssid) > 32 || std::strlen(pass) > 63) return;
    bool changed = false;
    portENTER_CRITICAL(&lock);
    changed = std::strcmp(ssid, ssid_) != 0 || std::strcmp(pass, pass_) != 0;
    if (changed) {
        std::snprintf(ssid_, sizeof(ssid_), "%s", ssid);
        std::snprintf(pass_, sizeof(pass_), "%s", pass);
    }
    portEXIT_CRITICAL(&lock);

    if (changed) {
        nvs_handle_t nvs;
        if (nvs_open("hudnet", NVS_READWRITE, &nvs) == ESP_OK) {
            nvs_set_str(nvs, "ssid", ssid);
            nvs_set_str(nvs, "pass", pass);
            nvs_commit(nvs);
            nvs_close(nvs);
        }
    }
    forceConnectUntilMs = nowMs() + kForceConnectWindowMs;
    restartWifi_ = true;
    ESP_LOGW(kTag, "Ap dung WiFi nha: %s", ssid);
}

void MonitorLink::wifiIp(char *out, size_t size) {
    if (!out || size == 0) return;
    portENTER_CRITICAL(&lock);
    std::snprintf(out, size, "%s", gotIp_ ? ip_ : "");
    portEXIT_CRITICAL(&lock);
}

void MonitorLink::suspendWifi() {
    suspended_ = true;
    stopWeb();
    (void)esp_wifi_disconnect();
    (void)esp_wifi_stop();
    apActive = false;
    portENTER_CRITICAL(&lock);
    gotIp_ = false;
    ip_[0] = 0;
    portEXIT_CRITICAL(&lock);
    connecting_ = false;
}

void MonitorLink::wifiEvent(void *arg, const char *base, int32_t id, void *data) {
    auto *self = static_cast<MonitorLink *>(arg);
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_AP_STACONNECTED) {
            ESP_LOGW(kTag, "WIFI-AP: dien thoai da vao");
        } else if (id == WIFI_EVENT_AP_STADISCONNECTED) {
            const auto *info = static_cast<const wifi_event_ap_stadisconnected_t *>(data);
            ESP_LOGW(kTag, "WIFI-AP: dien thoai roi ra, reason=%d", static_cast<int>(info->reason));
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            const auto *info = static_cast<const wifi_event_sta_disconnected_t *>(data);
            ESP_LOGW(kTag, "WIFI nha ngat ket noi, reason=%d", static_cast<int>(info->reason));
            portENTER_CRITICAL(&lock);
            self->gotIp_ = false;
            self->ip_[0] = 0;
            portEXIT_CRITICAL(&lock);
            self->connecting_ = false;
        }
    } else if (base == IP_EVENT) {
        if (id == IP_EVENT_ASSIGNED_IP_TO_CLIENT) {
            ESP_LOGW(kTag, "WIFI-AP: da cap IP cho dien thoai");
        } else if (id == IP_EVENT_STA_GOT_IP) {
            const auto *event = static_cast<ip_event_got_ip_t *>(data);
            char ipBuf[16]{};
            std::snprintf(ipBuf, sizeof(ipBuf), IPSTR, IP2STR(&event->ip_info.ip));
            esp_netif_dns_info_t dns{};
            dns.ip.type = ESP_IPADDR_TYPE_V4;
            IP4_ADDR(&dns.ip.u_addr.ip4, 8, 8, 8, 8);
            const esp_err_t dnsErr = esp_netif_set_dns_info(event->esp_netif, ESP_NETIF_DNS_MAIN, &dns);
            IP4_ADDR(&dns.ip.u_addr.ip4, 1, 1, 1, 1);
            (void)esp_netif_set_dns_info(event->esp_netif, ESP_NETIF_DNS_BACKUP, &dns);
            portENTER_CRITICAL(&lock);
            std::snprintf(self->ip_, sizeof(self->ip_), "%s", ipBuf);
            self->gotIp_ = true;
            portEXIT_CRITICAL(&lock);
            forceConnectUntilMs = 0;
            self->connecting_ = false;
            ESP_LOGW(kTag, "WIFI nha: ip=%s dns=%s heap=%u", ipBuf, esp_err_to_name(dnsErr),
                     static_cast<unsigned>(esp_get_free_heap_size()));
        }
    }
}

void MonitorLink::wifiTask(void *arg) {
    auto *self = static_cast<MonitorLink *>(arg);
    bool running = false;
    bool ready = false;
    bool sntpTriggered = false;
    int sock = -1;
    int64_t nextTry = 0;
    int64_t staStartedAt = 0;
    int64_t gotIpAt = 0;
    int64_t sntpCheckAt = 0;
    int64_t bleCooldownUntil = 0;
    char buffer[300];
    char ssidCopy[33]{};
    char passCopy[65]{};

    auto snapshotCreds = [&]() {
        portENTER_CRITICAL(&lock);
        std::snprintf(ssidCopy, sizeof(ssidCopy), "%s", self->ssid_);
        std::snprintf(passCopy, sizeof(passCopy), "%s", self->pass_);
        portEXIT_CRITICAL(&lock);
    };

    for (;;) {
        if (self->suspended_) {
            if (sock >= 0) { close(sock); sock = -1; }
            running = false;
            sntpTriggered = false;
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        snapshotCreds();
        const bool live = self->hudLive();
        if (live) bleCooldownUntil = nowMs() + kBleCooldownMs;
        const bool want = !live && nowMs() >= bleCooldownUntil;

        if (self->restartWifi_ && running) {
            self->restartWifi_ = false;
            if (sock >= 0) { close(sock); sock = -1; }
            esp_wifi_disconnect();
            portENTER_CRITICAL(&lock);
            self->gotIp_ = false;
            self->ip_[0] = 0;
            portEXIT_CRITICAL(&lock);
            self->connecting_ = false;
            sntpTriggered = false;
            gotIpAt = 0;
            if (ssidCopy[0] == 0) {
                esp_wifi_stop();
                running = false;
                apActive = false;
            } else {
                wifi_config_t wc{};
                fillStaConfig(wc, ssidCopy, passCopy);
                const esp_err_t staErr = esp_wifi_set_config(WIFI_IF_STA, &wc);
                ESP_LOGW(kTag, "Cap nhat STA '%s': %s", ssidCopy, esp_err_to_name(staErr));
                staStartedAt = nowMs();
                nextTry = 0;
            }
        } else {
            self->restartWifi_ = false;
        }

        if (want && !ready) {
            if (nowMs() < 8000) {
                vTaskDelay(pdMS_TO_TICKS(500));
                continue;
            }
            ready = self->initWifi();
            if (!ready) {
                vTaskDelay(pdMS_TO_TICKS(30000));
                continue;
            }
        }

        if (want && !running) {
            const bool needAp = (ssidCopy[0] == 0);
            wifi_config_t wc{};
            fillStaConfig(wc, ssidCopy, passCopy);
            esp_err_t modeErr = ESP_OK;
            esp_err_t apErr = ESP_OK;
            if (needAp) {
                if (!esp_netif_get_handle_from_ifkey("WIFI_AP_DEF")) esp_netif_create_default_wifi_ap();
                wifi_config_t ap{};
                fillApConfig(ap);
                modeErr = esp_wifi_set_mode(WIFI_MODE_APSTA);
                apErr = esp_wifi_set_config(WIFI_IF_AP, &ap);
            } else {
                modeErr = esp_wifi_set_mode(WIFI_MODE_STA);
            }
            const esp_err_t staErr = esp_wifi_set_config(WIFI_IF_STA, &wc);
            const esp_err_t startErr = esp_wifi_start();
            ESP_LOGW(kTag, "WIFI(%s): mode=%s ap=%s sta=%s start=%s heap=%u",
                     needAp ? "APSTA" : "STA", esp_err_to_name(modeErr), esp_err_to_name(apErr),
                     esp_err_to_name(staErr), esp_err_to_name(startErr),
                     static_cast<unsigned>(esp_get_free_heap_size()));
            if (startErr == ESP_OK) {
                esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
                apActive = needAp;
                if (needAp) setupApDhcp();
                if (!self->suspended_) self->startWeb();
                ESP_LOGW(kTag, "Web server: %s, free heap=%u", self->server_ ? "OK" : "LOI",
                         static_cast<unsigned>(esp_get_free_heap_size()));
                running = true;
                self->connecting_ = false;
                staStartedAt = nowMs();
                gotIpAt = 0;
                nextTry = 0;
            }
        } else if (!want && running) {
            if (sock >= 0) { close(sock); sock = -1; }
            self->stopWeb();
            esp_wifi_disconnect();
            esp_wifi_stop();
            running = false;
            apActive = false;
            portENTER_CRITICAL(&lock);
            self->gotIp_ = false;
            self->ip_[0] = 0;
            portEXIT_CRITICAL(&lock);
            self->connecting_ = false;
            sntpTriggered = false;
            gotIpAt = 0;
        }

        // Neu da qua 25s khong vao duoc WiFi nha thi tu mo them AP WazeHUD-Setup de cau hinh
        if (running && !apActive && !self->gotIp_ && nowMs() - staStartedAt >= kApFallbackMs) {
            if (!esp_netif_get_handle_from_ifkey("WIFI_AP_DEF")) esp_netif_create_default_wifi_ap();
            wifi_config_t ap{};
            fillApConfig(ap);
            if (esp_wifi_set_mode(WIFI_MODE_APSTA) == ESP_OK &&
                esp_wifi_set_config(WIFI_IF_AP, &ap) == ESP_OK) {
                apActive = true;
                setupApDhcp();
                ESP_LOGW(kTag, "Khong thay WiFi nha -> da bat AP '%s', heap=%u", personal::kWifiName,
                         static_cast<unsigned>(esp_get_free_heap_size()));
            }
        }

        wifi_sta_list_t clients{};
        const bool apBusy = running && apActive && esp_wifi_ap_get_sta_list(&clients) == ESP_OK && clients.num > 0;
        const bool forceTry = nowMs() < forceConnectUntilMs;
        if (apBusy && !forceTry && !self->gotIp_ && self->connecting_) {
            esp_wifi_disconnect();
            self->connecting_ = false;
        }
        if (running && !wifiScanBusy && (!apBusy || forceTry) && ssidCopy[0] && !self->gotIp_ &&
            !self->connecting_ && nowMs() >= nextTry) {
            self->connecting_ = true;
            nextTry = nowMs() + (forceTry ? 7000 : kRetryMs);
            ESP_LOGW(kTag, "Dang noi WiFi nha '%s'...", ssidCopy);
            const esp_err_t connErr = esp_wifi_connect();
            if (connErr != ESP_OK) {
                ESP_LOGW(kTag, "esp_wifi_connect failed: %s", esp_err_to_name(connErr));
                self->connecting_ = false;
            }
        }

        if (running && self->gotIp_) {
            staStartedAt = nowMs();   // mat mang thi cho du 25s moi bat lai AP
            if (gotIpAt == 0) gotIpAt = nowMs();
            if (!sntpTriggered) {
                sntpTriggered = true;
                startSntp();
                sntpCheckAt = nowMs() + 5000;
            }
            if (sntpCheckAt > 0 && nowMs() >= sntpCheckAt) {
                sntpCheckAt = 0;
                ESP_LOGW(kTag, "Kiem tra gio: epoch=%lld heap=%u",
                         static_cast<long long>(std::time(nullptr)),
                         static_cast<unsigned>(esp_get_free_heap_size()));
            }
            // Sau khi vao WiFi nha 5s va dien thoai da roi AP -> tat AP + DHCP giai phong ~15KB RAM
            if (apActive && !apBusy && nowMs() - gotIpAt >= 5000) {
                disableSoftAp();
            }
            if (sock < 0) {
                sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
                if (sock >= 0) {
                    sockaddr_in addr{};
                    addr.sin_family = AF_INET;
                    addr.sin_port = htons(kUdpPort);
                    addr.sin_addr.s_addr = htonl(INADDR_ANY);
                    timeval timeout{0, 300000};
                    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
                    if (bind(sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
                        close(sock);
                        sock = -1;
                    }
                }
            }
            if (sock >= 0) {
                const int n = recvfrom(sock, buffer, sizeof(buffer), 0, nullptr, nullptr);
                for (int i = 0; i < n; ++i) self->feed(self->udp_, buffer[i], false);
                if (n > 0) self->feed(self->udp_, '\n', false);
                continue;
            }
        } else {
            sntpTriggered = false;
            sntpCheckAt = 0;
            gotIpAt = 0;
            if (sock >= 0) {
                close(sock);
                sock = -1;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void MonitorLink::setDisplay(int mode, int source) {
    mode_ = std::clamp(mode, 0, 2);
    source_ = std::clamp(source, 0, 3);
    nvs_handle_t nvs;
    if (nvs_open("hudnet", NVS_READWRITE, &nvs) != ESP_OK) return;
    nvs_set_u8(nvs, "mode", static_cast<uint8_t>(mode_));
    nvs_set_u8(nvs, "src", static_cast<uint8_t>(source_));
    nvs_commit(nvs);
    nvs_close(nvs);
}

}  // namespace waze_hud
