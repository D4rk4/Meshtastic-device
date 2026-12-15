#pragma once

#include <algorithm>
#include <cstdint>
#include <esp_heap_caps.h>
#include "lvgl.h"

namespace flipctl::slint
{
enum Mode : int32_t { Dashboard, Tiles, Atlas };
struct Marker {
    int32_t x, y;
    uint32_t flags;
};

// Keep in sync with src/lib.rs. Strings are borrowed only until m9_render returns.
struct Frame {
    Mode mode;
    int32_t selected, gridX, gridY;
    const char *heading, *extra, *name, *radio;
    const char *titles[6], *details[6], *buttons[4];
    uint32_t count;
    Marker markers[32];
};
static_assert(sizeof(Marker) == 12 && sizeof(Frame) == (sizeof(void *) == 4 ? 484 : 568));

extern "C" void *m9_create();
extern "C" bool m9_render(void *, const Frame *, uint16_t *);

class Display
{
    static constexpr int stride = 320;
    void *handle = nullptr;
    uint16_t *pixels = nullptr;
    lv_image_dsc_t full{}, top{}, bottom{};
    bool attempted = false;

    void band(lv_image_dsc_t &src, int start, int height)
    {
        src.header.magic = LV_IMAGE_HEADER_MAGIC;
        src.header.cf = LV_COLOR_FORMAT_RGB565;
        src.header.w = stride;
        src.header.h = height;
        src.header.stride = stride * sizeof(uint16_t);
        src.data = reinterpret_cast<const uint8_t *>(pixels + start * stride);
        src.data_size = height * src.header.stride;
    }

  public:
    bool available()
    {
        if (!attempted) {
            attempted = true;
            pixels = static_cast<uint16_t *>(heap_caps_malloc(stride * 224 * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (!pixels)
                return false;
            handle = m9_create();
            if (!handle) {
                heap_caps_free(pixels);
                pixels = nullptr;
                return false;
            }
            band(full, 0, 224);
            band(top, 0, 20);
            band(bottom, 201, 23);
        }
        return handle != nullptr;
    }

    bool render(const Frame &frame) { return available() && m9_render(handle, &frame, pixels); }

    template <class Painter> void draw(Painter &p, bool tiles) const
    {
        if (tiles) {
            p.image(top, 16);
            p.image(bottom, 217);
        } else {
            p.image(full, 16);
        }
    }
};
} // namespace flipctl::slint
