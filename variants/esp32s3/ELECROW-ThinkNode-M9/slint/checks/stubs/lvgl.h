#pragma once
#include <cstdint>
constexpr unsigned LV_IMAGE_HEADER_MAGIC = 25, LV_COLOR_FORMAT_RGB565 = 18;
struct lv_image_dsc_t {
    struct { unsigned magic, cf, w, h, stride; } header;
    unsigned data_size;
    const uint8_t *data;
};
