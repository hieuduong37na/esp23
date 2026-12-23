#pragma once
// Vi tri + nhiet do cho man hinh cho (ip-api.com va open-meteo.com, qua HTTP)
#include <cstdio>
#include <mutex>

#include "cJSON.h"
#include "esp_http_client.h"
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

inline cJSON *getJson(const char *url) {
    esp_http_client_config_t config{};
    config.url = url;
    config.timeout_ms = 5000;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) return nullptr;
    cJSON *json = nullptr;
    if (esp_http_client_open(client, 0) == ESP_OK) {
        (void)esp_http_client_fetch_headers(client);
        char body[1024];
        const int length = esp_http_client_read_response(client, body, sizeof(body) - 1);
        if (length > 0 && esp_http_client_get_status_code(client) == 200) {
            body[length] = 0;
            json = cJSON_Parse(body);
        }
    }
    esp_http_client_cleanup(client);
    return json;
}

inline bool update() {
    double lat = personal::kWeatherLat;
    double lon = personal::kWeatherLon;
    char place[40];
    std::snprintf(place, sizeof(place), "%s", personal::kWeatherPlace);

    if (place[0] == 0) {   // tu doan vi tri theo dia chi IP
        cJSON *json = getJson("http://ip-api.com/json/?fields=status,city,lat,lon");
        const cJSON *city = cJSON_GetObjectItem(json, "city");
        const cJSON *la = cJSON_GetObjectItem(json, "lat");
        const cJSON *lo = cJSON_GetObjectItem(json, "lon");
        const bool ok = cJSON_IsString(city) && cJSON_IsNumber(la) && cJSON_IsNumber(lo);
        if (ok) {
            std::snprintf(place, sizeof(place), "%s", city->valuestring);
            lat = la->valuedouble;
            lon = lo->valuedouble;
        }
        cJSON_Delete(json);
        if (!ok) return false;
    }

    char url[160];
    std::snprintf(url, sizeof(url),
                  "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,weather_code,is_day",
                  lat, lon);
    cJSON *json = getJson(url);
    const cJSON *temp = cJSON_GetObjectItem(cJSON_GetObjectItem(json, "current"), "temperature_2m");
    const bool ok = cJSON_IsNumber(temp);
    if (ok) {
        std::lock_guard<std::mutex> lock(gMutex);
        std::snprintf(gData.place, sizeof(gData.place), "%s", place);
        gData.temperature = static_cast<int>(temp->valuedouble + (temp->valuedouble < 0 ? -0.5 : 0.5));
        const cJSON *current = cJSON_GetObjectItem(json, "current");
        const cJSON *code = cJSON_GetObjectItem(current, "weather_code");
        const cJSON *isDay = cJSON_GetObjectItem(current, "is_day");
        gData.code = cJSON_IsNumber(code) ? code->valueint : 0;
        gData.night = cJSON_IsNumber(isDay) && isDay->valueint == 0;
        gData.updatedUs = esp_timer_get_time();
    }
    cJSON_Delete(json);
    return ok;
}

inline void task(void *) {
    for (;;) {
        char ip[16];
        MonitorLink::instance().wifiIp(ip, sizeof(ip));
        const bool ok = ip[0] != 0 && update();
        vTaskDelay(pdMS_TO_TICKS(ok ? 15 * 60 * 1000 : 30 * 1000));
    }
}

inline void start() { (void)xTaskCreate(task, "weather", 6144, nullptr, 3, nullptr); }

}  // namespace waze_hud::weather
