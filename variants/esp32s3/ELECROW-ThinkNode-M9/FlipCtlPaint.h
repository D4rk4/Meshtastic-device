#pragma once

#include "generated/ui_320x240/fonts.h"
#include <algorithm>
#include <cstring>
#include <string>

extern "C" const lv_font_t flipctl_button_font;

namespace flipctl
{
constexpr int BUTTON_FONT = 13;
constexpr uint32_t AMBER = 0xff8200;
constexpr uint32_t INK = 0x0c0803;
constexpr uint32_t SHADE = 0xe57500;
constexpr uint32_t LINE = 0xb55c00;
constexpr uint32_t MUTED = 0x4e2900;
constexpr int WIDTH = 320;
constexpr int HEIGHT = 240;

inline const lv_font_t *font(int size)
{
    switch (size) {
    case BUTTON_FONT:
        return &flipctl_button_font;
    case 20:
        return &ui_font_montserrat_20;
    case 16:
        return &ui_font_montserrat_16;
    case 14:
        return &ui_font_montserrat_14;
    default:
        return &ui_font_montserrat_12;
    }
}

inline int measure(const char *s, int size)
{
    lv_point_t bounds;
    lv_text_get_size(&bounds, s, font(size), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return bounds.x;
}

inline size_t wrappedPrefix(const std::string &text, int width, int height)
{
    size_t start = 0, end = text.size();
    while (start < end) {
        size_t mid = (start + end + 1) / 2;
        while (mid < end && (static_cast<unsigned char>(text[mid]) & 0xc0) == 0x80)
            ++mid;
        lv_point_t bounds;
        lv_text_get_size(&bounds, text.substr(0, mid).c_str(), font(14), 0, 0, width, LV_TEXT_FLAG_NONE);
        if (bounds.y <= height) {
            start = mid;
        } else {
            end = mid - 1;
            while (end > start && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80)
                --end;
        }
    }
    return start;
}

inline std::string fit(std::string s, int width, int size)
{
    std::replace(s.begin(), s.end(), '\n', ' ');
    if (measure(s.c_str(), size) <= width)
        return s;
    const int limit = width - measure("...", size);
    size_t start = 0, end = s.size();
    while (start < end) {
        size_t mid = (start + end + 1) / 2;
        while (mid > start && (static_cast<unsigned char>(s[mid]) & 0xc0) == 0x80)
            --mid;
        if (mid == start)
            break;
        if (measure(s.substr(0, mid).c_str(), size) <= limit)
            start = mid;
        else
            end = mid - 1;
    }
    return s.substr(0, start) + "...";
}

enum class Icon { Chat, Node, Channel, Lock, OpenLock, Key, Map, Settings, Tool, Check, Clock, Mail, Pin, Screen };

class Paint
{
    lv_layer_t *layer;
    lv_area_t origin;

  public:
    explicit Paint(lv_event_t *event) : layer(lv_event_get_layer(event))
    {
        lv_obj_get_coords(lv_event_get_target_obj(event), &origin);
    }

    void box(int x, int y, int w, int h, uint32_t color = INK, int radius = 0, int border = 0)
    {
        if (w <= 0 || h <= 0)
            return;
        const lv_area_t area{origin.x1 + x, origin.y1 + y, origin.x1 + x + w - 1, origin.y1 + y + h - 1};
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.radius = radius;
        d.bg_opa = border ? LV_OPA_TRANSP : LV_OPA_COVER;
        d.bg_color = d.border_color = lv_color_hex(color);
        d.border_opa = LV_OPA_COVER;
        d.border_width = border;
        lv_draw_rect(layer, &d, &area);
    }

    void text(int x, int y, int w, const std::string &s, int size = 14, uint32_t color = INK,
              lv_text_align_t align = LV_TEXT_ALIGN_LEFT, int wrapHeight = 0)
    {
        if (w <= 0 || s.empty())
            return;
        const auto line = wrapHeight ? s : fit(s, w, size);
        const int h = wrapHeight ? wrapHeight : font(size)->line_height;
        const lv_area_t area{origin.x1 + x, origin.y1 + y, origin.x1 + x + w - 1, origin.y1 + y + h - 1};
        lv_draw_label_dsc_t d;
        lv_draw_label_dsc_init(&d);
        d.text = line.c_str();
        d.text_local = 1;
        d.font = font(size);
        d.align = align;
        d.color = lv_color_hex(color);
        lv_draw_label(layer, &d, &area);
    }

    void right(int end, int y, int w, const std::string &s, int size = 12, uint32_t color = INK)
    {
        text(end - w, y, w, s, size, color, LV_TEXT_ALIGN_RIGHT);
    }

    void icon(Icon kind, int x, int y)
    {
        // Original 14-pixel glyphs. Each run is a single draw operation.
        auto bar = [&](int dx, int dy, int w, int h) { box(x + dx, y + dy, w, h); };
        switch (kind) {
        case Icon::Chat:
            box(x, y, 14, 11, INK, 3, 1);
            bar(3, 10, 2, 3);
            bar(5, 10, 1, 2);
            bar(3, 3, 8, 1);
            bar(3, 6, 5, 1);
            break;
        case Icon::Node:
            box(x + 5, y + 4, 4, 4, INK, 2);
            bar(6, 8, 2, 6);
            for (int i = 0; i < 2; ++i) {
                bar(i * 3, 3 + i, 1, 6 - 2 * i);
                bar(13 - i * 3, 3 + i, 1, 6 - 2 * i);
                bar(1 + i * 10, 1, 2, 2);
                bar(1 + i * 10, 9, 2, 2);
            }
            break;
        case Icon::Channel:
            bar(4, 0, 1, 14);
            bar(9, 0, 1, 14);
            bar(1, 4, 12, 1);
            bar(1, 9, 12, 1);
            break;
        case Icon::Lock:
        case Icon::OpenLock:
            box(x + 1, y + 6, 12, 8, INK, 2, 1);
            bar(6, 8, 2, 3);
            bar(3, 2, 2, 5);
            bar(4, 0, 6, 2);
            bar(9, 2, 2, kind == Icon::Lock ? 5 : 2);
            break;
        case Icon::Key:
            box(x, y + 3, 8, 8, INK, 4, 2);
            bar(7, 6, 7, 2);
            bar(12, 7, 2, 4);
            bar(9, 7, 1, 3);
            break;
        case Icon::Map:
            for (int i = 0; i < 3; ++i)
                box(x + i * 4, y + (i % 2 ? 0 : 2), 5, 11, INK, 0, 1);
            break;
        case Icon::Settings:
            for (int i = 0; i < 3; ++i) {
                bar(0, i * 5 + 2, 14, 1);
                bar(i == 1 ? 9 : 3, i * 5 + 1, 3, 3);
            }
            break;
        case Icon::Check:
            for (int i = 0; i < 4; ++i)
                bar(1 + i, 6 + i, 2, 2);
            for (int i = 0; i < 8; ++i)
                bar(5 + i, 10 - i, 2, 2);
            break;
        case Icon::Clock:
            box(x, y, 14, 14, INK, 7, 1);
            bar(6, 3, 1, 5);
            bar(6, 7, 4, 1);
            break;
        case Icon::Mail:
            box(x, y + 1, 14, 11, INK, 1, 1);
            for (int i = 0; i < 3; ++i) {
                bar(1 + i * 2, 3 + i, 2, 1);
                bar(11 - i * 2, 3 + i, 2, 1);
            }
            break;
        case Icon::Pin:
            box(x + 2, y, 10, 10, INK, 5, 2);
            bar(5, 9, 4, 2);
            bar(6, 11, 2, 2);
            break;
        case Icon::Screen:
            box(x, y + 1, 14, 10, INK, 2, 1);
            bar(4, 12, 6, 1);
            break;
        case Icon::Tool:
            for (int i = 0; i < 11; ++i) {
                bar(1 + i, 1 + i, 2, 2);
                bar(11 - i, 1 + i, 2, 2);
            }
            break;
        }
    }

    void title(const std::string &name, const std::string &extra)
    {
        box(0, 16, WIDTH, 20, SHADE);
        text(5, 17, 14, ">", 16);
        const int w = std::min(measure(extra.c_str(), 12), 126);
        text(20, 17, 290 - w, name, 16);
        right(314, 19, w, extra);
    }

    void row(int y, int h, bool selected, Icon symbol, const std::string &name, const std::string &value = {},
             const std::string &sub = {})
    {
        if (selected) {
            box(4, y, 312, h - 1, INK, 5, 1);
            box(8, y + h - 2, 304, 2);
        } else {
            box(9, y + h - 1, 302, 1, LINE);
        }
        icon(symbol, 11, y + (h - 14) / 2);
        const int w = std::min(measure(value.c_str(), 12), 111);
        const int top = y + (sub.empty() ? (h - 17) / 2 : 1);
        text(33, top, 258 - w, name, sub.empty() ? 16 : 14);
        right(297, top + 2, w, value);
        text(303, y + (h - 17) / 2, 11, ">");
        text(33, top + 16, 262, sub, 12, MUTED);
    }

    void footer(const char *a, const char *b, const char *c, const char *d)
    {
        const char *cells[] = {a, b, c, d};
        box(0, 217, WIDTH, 23, AMBER);
        for (int i = 0; i < 4; ++i) {
            box(i * 80 + 1, 219, 79, 25, INK, 4, 1);
            text(i * 80 + 3, 222, 75, cells[i], BUTTON_FONT, INK, LV_TEXT_ALIGN_CENTER);
        }
    }
};
} // namespace flipctl
