#pragma once

#include "lvgl.h"
#include <array>
#include <span>

namespace flipctl
{
using Icon = std::span<const lv_image_dsc_t>;

namespace icons
{
// Both the descriptors and their alpha planes must outlive LVGL's deferred draw tasks.
template <unsigned W, unsigned H, unsigned Stride, size_t N> constexpr auto frames(const uint8_t (&pixels)[N])
{
    static_assert(Stride >= W && N % (Stride * H) == 0);
    std::array<lv_image_dsc_t, N / (Stride * H)> result{};
    for (size_t i = 0; i < result.size(); ++i) {
        auto &frame = result[i];
        frame.header.magic = LV_IMAGE_HEADER_MAGIC;
        frame.header.cf = LV_COLOR_FORMAT_A8;
        frame.header.w = W;
        frame.header.h = H;
        frame.header.stride = Stride;
        frame.data_size = Stride * H;
        frame.data = pixels + i * Stride * H;
    }
    return result;
}

#include "icons/flipctl-apps.inc"
#include "icons/flipctl-slint.inc"

// M9-specific channel states and the filter checkmark have no matching FlipCTL asset.
struct LocalMask {
    alignas(4) uint8_t pixels[14 * 16]{};
    constexpr LocalMask(std::array<uint16_t, 14> rows)
    {
        for (size_t y = 0; y < rows.size(); ++y)
            for (unsigned x = 0; x < 14; ++x)
                pixels[16 * y + x] = rows[y] & (0x2000U >> x) ? 255 : 0;
    }
};

inline constexpr LocalMask lockMask({0x03c0, 0x07e0, 0x0c30, 0x0c30, 0x0c30, 0x0c30, 0x1ff8, 0x300c, 0x318c, 0x318c, 0x318c,
                                     0x300c, 0x1ff8, 0});
inline constexpr LocalMask openMask({0x03c0, 0x07e0, 0x0c30, 0x0c30, 0x0c00, 0x0c00, 0x1ff8, 0x300c, 0x318c, 0x318c, 0x318c,
                                     0x300c, 0x1ff8, 0});
inline constexpr LocalMask keyMask({0, 0, 0, 0x0f00, 0x1f80, 0x30c0, 0x30ff, 0x30ff, 0x30db, 0x1f83, 0x0f00, 0, 0, 0});
inline constexpr LocalMask checkMask({0, 0, 0, 0x0006, 0x000e, 0x001c, 0x0038, 0x3070, 0x38e0, 0x1dc0, 0x0f80, 0x0700, 0, 0});
inline constexpr auto Lock = frames<14, 14, 16>(lockMask.pixels);
inline constexpr auto OpenLock = frames<14, 14, 16>(openMask.pixels);
inline constexpr auto Key = frames<14, 14, 16>(keyMask.pixels);
inline constexpr auto Check = frames<14, 14, 16>(checkMask.pixels);
} // namespace icons

struct IconAnimation {
    lv_area_t area{};
    uint32_t lastTick = 0;
    unsigned frame = 1;
    unsigned count = 0;

    void advance(lv_obj_t *root)
    {
        constexpr unsigned FRAME_MS = 200;
        if (count < 2)
            return;
        const auto steps = lv_tick_elaps(lastTick) / FRAME_MS;
        if (steps) {
            lastTick += steps * FRAME_MS;
            frame = (frame + steps) % count;
            lv_obj_invalidate_area(root, &area);
        }
    }
};
} // namespace flipctl
