// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vietmap/vietmap_link.h"

#include "bluetooth/ble_transport.h"
#include "esp_rom_md5.h"
#include "esp_timer.h"
#include "state/hud_state_store.h"

namespace waze_hud {
namespace {
constexpr uint8_t kCmdHudInfo = 0x0E;
constexpr char kHudInfo[] = "MODEL:H50,HW:1.0.0,FW:1.0.0,PROTOCOL:2.2.2,OBDV:0_1.0,SID:VMEMU0000001";

uint64_t nowMs() { return static_cast<uint64_t>(esp_timer_get_time() / 1000); }

bool checksum(const uint8_t *data, std::size_t size, const uint8_t *uid, uint8_t *output) {
    uint8_t digest[16];
    md5_context_t context;
    esp_rom_md5_init(&context);
    esp_rom_md5_update(&context, data, size);
    esp_rom_md5_update(&context, uid, 16);
    esp_rom_md5_final(digest, &context);
    vmhud::put32(output, vmhud::be32(digest) + vmhud::be32(digest + 4) +
                             vmhud::be32(digest + 8) + vmhud::be32(digest + 12));
    return true;
}
}  // namespace

void VietmapLink::reset() {
    active_ = false;
    receiver_.reset();
    decoder_.connected();
}

void VietmapLink::feed(bool h50, const uint8_t *data, std::size_t length) {
    active_ = true;
    h50_ = h50;
    receiver_.feed(data, length, checksum, frameEntry, this);
}

void VietmapLink::frameEntry(const vmhud::Frame &frame, void *context) {
    auto &self = *static_cast<VietmapLink *>(context);
    if (frame.command == kCmdHudInfo) {
        uint8_t reply[sizeof(kHudInfo) + 32];
        const std::size_t size = vmhud::build(kCmdHudInfo, reinterpret_cast<const uint8_t *>(kHudInfo),
                                              sizeof(kHudInfo) - 1, frame.timestamp, reply, sizeof(reply),
                                              checksum, frame.legacy);
        if (size) (void)BleTransport::instance().notifyVietmap(self.h50_, reply, size);
        return;
    }
    if (self.decoder_.handle(frame, nowMs())) HudStateStore::instance().publish(self.decoder_.state());
}

void VietmapLink::tick() {
    if (active_ && decoder_.tick(nowMs())) HudStateStore::instance().publish(decoder_.state());
}

}  // namespace waze_hud
