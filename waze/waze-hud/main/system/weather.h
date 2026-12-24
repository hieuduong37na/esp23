#pragma once
// Vi tri + nhiet do cho man hinh cho (ip-api.com va open-meteo.com, qua HTTP)
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <strings.h>
#include <sys/time.h>
#include <cstring>
#include <mutex>

#include "cJSON.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "monitor/monitor_link.h"
#include "personal.h"

namespace waze_hud::weather {

struct Data {
    char place[40];
    int temperature;
    int code;            // ma thoi tiet WMO
    bool night;
    int64_t updatedUs;   // 0 = chua co du lieu
};

inline std::mutex gMutex;
inline Data gData{};

inline Data snapshot() {
    std::lock_guard<std::mutex> lock(gMutex);
    return gData;
}

// Chep chuoi UTF-8 vao bo dem, khong cat doi ky tu tieng Viet
inline void copyUtf8(char *dst, size_t size, const char *src) {
    size_t n = std::strlen(src);
    if (n >= size) {
        n = size - 1;
        while (n > 0 && (static_cast<unsigned char>(src[n]) & 0xC0) == 0x80) --n;
    }
    std::memcpy(dst, src, n);
    dst[n] = 0;
}

// Du phong khi NTP (UDP 123) khong chay: lay gio tu header Date cua may chu HTTP
inline esp_err_t onHttpEvent(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_HEADER || strcasecmp(event->header_key, "Date") != 0) return ESP_OK;
    if (std::time(nullptr) > 1700000000) return ESP_OK;   // da co gio dung
    int d = 0, y = 0, hh = 0, mm = 0, ss = 0;
    char mon[4]{};
    if (std::sscanf(event->header_value, "%*3s, %d %3s %d %d:%d:%d", &d, mon, &y, &hh, &mm, &ss) != 6) return ESP_OK;
    const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char *found = std::strstr(months, mon);
    if (found == nullptr || y < 2024) return ESP_OK;
    const int m = static_cast<int>(found - months) / 3 + 1;
    const int yy = y - (m <= 2 ? 1 : 0);   // doi ngay UTC sang so ngay tu 1970
    const int yoe = yy % 400;
    const int doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const int64_t days = static_cast<int64_t>(yy / 400) * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    timeval tv{};
    tv.tv_sec = static_cast<time_t>(days * 86400 + hh * 3600 + mm * 60 + ss);
    settimeofday(&tv, nullptr);
    ESP_LOGW("WEATHER", "Dat gio tu HTTP, epoch=%lld", static_cast<long long>(tv.tv_sec));
    return ESP_OK;
}

inline cJSON *getJson(const char *url) {
    static char body[1024];
    esp_http_client_config_t config{};
    config.url = url;
    config.event_handler = onHttpEvent;
    config.timeout_ms = 6000;
    config.buffer_size = 512;
    config.buffer_size_tx = 256;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) {
        ESP_LOGW("WEATHER", "http init fail, heap=%u", static_cast<unsigned>(esp_get_free_heap_size()));
        return nullptr;
    }
    cJSON *json = nullptr;
    const esp_err_t openErr = esp_http_client_open(client, 0);
    if (openErr == ESP_OK) {
        const int64_t hdr = esp_http_client_fetch_headers(client);
        const int status = esp_http_client_get_status_code(client);
        if (hdr >= 0 && status == 200) {
            int total = 0;
            while (total < static_cast<int>(sizeof(body)) - 1) {
                const int n = esp_http_client_read(client, body + total,
                                                   static_cast<int>(sizeof(body)) - 1 - total);
                if (n <= 0) break;
                total += n;
            }
            body[total] = 0;
            if (total >= static_cast<int>(sizeof(body)) - 1) {
                ESP_LOGW("WEATHER", "HTTP body qua lon (>= %d bytes)", total);
            } else if (total > 0) {
                json = cJSON_Parse(body);
                if (!json) ESP_LOGW("WEATHER", "JSON parse fail (%d bytes)", total);
            } else {
                ESP_LOGW("WEATHER", "HTTP body rong");
            }
        } else {
            ESP_LOGW("WEATHER", "HTTP loi: status=%d hdr=%lld", status, static_cast<long long>(hdr));
        }
        esp_http_client_close(client);
    } else {
        ESP_LOGW("WEATHER", "HTTP open fail: %s", esp_err_to_name(openErr));
    }
    esp_http_client_cleanup(client);
    return json;
}

inline bool update() {
    double lat = personal::kWeatherLat;
    double lon = personal::kWeatherLon;
    char place[40];
    copyUtf8(place, sizeof(place), personal::kWeatherPlace);

    if (place[0] == 0) {   // tu doan vi tri theo dia chi IP
        cJSON *json = getJson("http://ip-api.com/json/?fields=status,city,lat,lon");
        const cJSON *city = cJSON_GetObjectItem(json, "city");
        const cJSON *la = cJSON_GetObjectItem(json, "lat");
        const cJSON *lo = cJSON_GetObjectItem(json, "lon");
        const bool ok = cJSON_IsString(city) && cJSON_IsNumber(la) && cJSON_IsNumber(lo);
        if (ok) {
            copyUtf8(place, sizeof(place), city->valuestring);
            lat = la->valuedouble;
            lon = lo->valuedouble;
            ESP_LOGW("WEATHER", "Vi tri IP: %s (%.4f, %.4f)", place, lat, lon);
        } else {
            ESP_LOGW("WEATHER", "Khong lay duoc vi tri tu ip-api.com");
        }
        cJSON_Delete(json);
        if (!ok) return false;
    }

    char url[180];
    std::snprintf(url, sizeof(url),
                  "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,weather_code,is_day",
                  lat, lon);
    cJSON *json = getJson(url);
    const cJSON *current = cJSON_GetObjectItem(json, "current");
    const cJSON *temp = cJSON_GetObjectItem(current, "temperature_2m");
    const bool ok = cJSON_IsNumber(temp);
    if (ok) {
        const cJSON *code = cJSON_GetObjectItem(current, "weather_code");
        const cJSON *isDay = cJSON_GetObjectItem(current, "is_day");
        const int rounded = static_cast<int>(temp->valuedouble + (temp->valuedouble < 0 ? -0.5 : 0.5));
        const int wmoCode = cJSON_IsNumber(code) ? code->valueint : 0;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            std::snprintf(gData.place, sizeof(gData.place), "%s", place);
            gData.temperature = rounded;
            gData.code = wmoCode;
            gData.night = cJSON_IsNumber(isDay) && isDay->valueint == 0;
            gData.updatedUs = esp_timer_get_time();
        }
        ESP_LOGW("WEATHER", "Cap nhat OK: %s %dC code=%d heap=%u", place, rounded, wmoCode,
                 static_cast<unsigned>(esp_get_free_heap_size()));
    } else {
        ESP_LOGW("WEATHER", "Khong lay duoc nhiet do tu open-meteo.com");
    }
    cJSON_Delete(json);
    return ok;
}

inline void task(void *) {
    for (;;) {
        char ip[16]{};
        MonitorLink::instance().wifiIp(ip, sizeof(ip));
        if (ip[0] == 0 || std::strcmp(ip, "0.0.0.0") == 0) {
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }
        // HTTP thuong (khong TLS) chi can ~5KB RAM tam, nguong 8192B an toan cho ESP32-C3
        if (esp_get_free_heap_size() < 8192) {
            ESP_LOGW("WEATHER", "RAM thap (%u), doi 10s...",
                     static_cast<unsigned>(esp_get_free_heap_size()));
            vTaskDelay(pdMS_TO_TICKS(10000));
            continue;
        }
        const bool ok = update();
        ESP_LOGI("WEATHER", "stack con trong: %u byte",
                 static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        vTaskDelay(pdMS_TO_TICKS(ok ? 15 * 60 * 1000 : 30 * 1000));
    }
}

inline void start() {
    if (std::getenv("TZ") == nullptr) {   // gio Viet Nam
        setenv("TZ", "ICT-7", 1);
        tzset();
    }
    static TaskHandle_t handle = nullptr;
    if (handle != nullptr) return;   // tranh tao 2 task dung chung bo dem body
    if (xTaskCreate(task, "weather", 5120, nullptr, 3, &handle) != pdPASS) {
        handle = nullptr;
        ESP_LOGE("WEATHER", "Khong tao duoc task, heap=%u",
                 static_cast<unsigned>(esp_get_free_heap_size()));
    }
}

}  // namespace waze_hud::weather
