// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vietmap/arrow_image.h"

#include "esp32c3/rom/tjpgd.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <algorithm>
#include <cstring>
#include <memory>
#include <new>

namespace waze_hud {
namespace {
constexpr char kTag[] = "ARROW";
constexpr std::size_t kWorkBytes = 4096;  // TJpgDec needs about 3100
constexpr unsigned kMaxSourceSide = 512;

struct Job {
    const uint8_t *data;
    std::size_t left;
    uint8_t *rgb;
    int width;
    int height;
};

UINT readInput(JDEC *decoder, BYTE *output, UINT count) {
    auto *job = static_cast<Job *>(decoder->device);
    const std::size_t take = std::min<std::size_t>(count, job->left);
    if (output) std::memcpy(output, job->data, take);
    job->data += take;
    job->left -= take;
    return static_cast<UINT>(take);
}

UINT writeBlock(JDEC *decoder, void *bitmap, JRECT *rect) {
    auto *job = static_cast<Job *>(decoder->device);
    const auto *source = static_cast<const uint8_t *>(bitmap);
    const int columns = rect->right - rect->left + 1;
    for (int y = rect->top; y <= rect->bottom; ++y, source += columns * 3) {
        if (y >= job->height || rect->left >= job->width) continue;
        const int visible = std::min(columns, job->width - rect->left);
        std::memcpy(job->rgb + (y * job->width + rect->left) * 3, source, visible * 3);
    }
    return 1;
}
}  // namespace

bool arrowMaskFromJpeg(const uint8_t *jpeg, std::size_t size, ArrowMask &mask) {
    if (!jpeg || size < 4 || jpeg[0] != 0xFF || jpeg[1] != 0xD8) {
        ESP_LOGW(kTag, "Picture is not a JPEG (%u bytes)", static_cast<unsigned>(size));
        return false;
    }
    std::unique_ptr<uint8_t[]> work(new (std::nothrow) uint8_t[kWorkBytes]);
    if (!work) return false;
    Job job{jpeg, size, nullptr, 0, 0};
    JDEC decoder{};
    JRESULT result = jd_prepare(&decoder, readInput, work.get(), kWorkBytes, &job);
    if (result != JDR_OK) {
        ESP_LOGW(kTag, "JPEG header rejected: %d", result);
        return false;
    }
    if (decoder.width < 8 || decoder.height < 8 ||
        decoder.width > kMaxSourceSide || decoder.height > kMaxSourceSide) {
        ESP_LOGW(kTag, "Unexpected JPEG size %ux%u", decoder.width, decoder.height);
        return false;
    }
    // The icon has been seen at 60x60; a phone with a denser screen may send more.
    BYTE scale = 0;
    while ((std::max(decoder.width, decoder.height) >> scale) > kArrowMaxSide) ++scale;
    job.width = static_cast<int>(decoder.width >> scale);
    job.height = static_cast<int>(decoder.height >> scale);
    std::unique_ptr<uint8_t[]> rgb(new (std::nothrow) uint8_t[job.width * job.height * 3]());
    if (!rgb) return false;
    job.rgb = rgb.get();
    result = jd_decomp(&decoder, writeBlock, scale);
    if (result != JDR_OK) {
        ESP_LOGW(kTag, "JPEG decoding failed: %d", result);
        return false;
    }
    const bool visible = arrowMaskFromRgb(rgb.get(), job.width, job.height, mask);
    ESP_LOGI(kTag, "Picture %ux%u shown at %dx%d%s", decoder.width, decoder.height,
             job.width, job.height, visible ? "" : " is blank");
    return visible;
}

ArrowStore &ArrowStore::instance() {
    static ArrowStore store;
    return store;
}

bool ArrowStore::init() {
    if (!mutex_) mutex_ = xSemaphoreCreateMutex();
    return mutex_ != nullptr;
}

bool ArrowStore::decode(const uint8_t *jpeg, std::size_t size) {
    lock();
    const bool ok = arrowMaskFromJpeg(jpeg, size, mask_);
    unlock();
    return ok;
}

const ArrowMask &ArrowStore::lock() const {
    xSemaphoreTake(static_cast<SemaphoreHandle_t>(mutex_), portMAX_DELAY);
    return mask_;
}

void ArrowStore::unlock() const { xSemaphoreGive(static_cast<SemaphoreHandle_t>(mutex_)); }

}  // namespace waze_hud
