#include "sv_usb_hdlc.h"

#include "pw_hdlc/decoder.h"
#include "pw_hdlc/encoder.h"
#include "pw_stream/memory_stream.h"

namespace {
std::byte storage[SV_USB_PAYLOAD_MAX + 6];  // short address, UI control, CRC32
pw::hdlc::Decoder decoder(storage);

bool valid_address(uint64_t address) {
    return address >= SV_USB_DEVICE && address <= SV_USB_MAINTENANCE;
}
}

void sv_usb_hdlc_reset(void) {
    decoder = pw::hdlc::Decoder(storage);
}

void sv_usb_hdlc_receive(const uint8_t *data, size_t size, sv_usb_frame_fn dispatch, void *ctx) {
    if (!data || !dispatch) return;
    for (size_t i = 0; i < size; ++i) {
        auto frame = decoder.Process(static_cast<std::byte>(data[i]));
        if (!frame.ok() || !valid_address(frame->address()) ||
            frame->control() != std::byte{0x03}) continue;
        const auto payload = frame->data();
        dispatch(static_cast<uint8_t>(frame->address()),
                 reinterpret_cast<const uint8_t *>(payload.data()), payload.size(), ctx);
    }
}

size_t sv_usb_hdlc_encode(uint8_t address, const void *data, size_t size,
                          uint8_t *output, size_t capacity) {
    if (!valid_address(address) || (!data && size) || size > SV_USB_PAYLOAD_MAX || !output)
        return 0;
    pw::stream::MemoryWriter writer({reinterpret_cast<std::byte *>(output), capacity});
    auto status = pw::hdlc::WriteUIFrame(address, {static_cast<const std::byte *>(data), size}, writer);
    return status.ok() ? writer.size() : 0;
}
