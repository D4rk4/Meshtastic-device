#pragma once

#include "generated/ui_320x240/styles.h"

namespace graphics
{
// MUI shares these keyboard styles across screens, including dynamically created rows.
inline void initFlipCtlFocus()
{
    const lv_color_t accent = lv_color_hex(0xFF8200);
    const lv_color_t ink = lv_color_hex(0x101010);

    lv_style_t *menu = get_style_main_button_style_MAIN_FOCUS_KEY();
    lv_style_set_bg_color(menu, accent);
    lv_style_set_bg_opa(menu, LV_OPA_COVER);
    lv_style_set_bg_image_recolor(menu, ink);
    lv_style_set_bg_image_recolor_opa(menu, LV_OPA_COVER);
    lv_style_set_border_color(menu, ink);
    lv_style_set_border_opa(menu, LV_OPA_COVER);
    lv_style_set_radius(menu, 4);
    lv_style_set_shadow_width(menu, 0);

    lv_style_t *const tiles[] = {get_style_home_button_style_MAIN_FOCUS_KEY(), get_style_node_button_style_MAIN_FOCUS_KEY(),
                                 get_style_node_panel_style_MAIN_FOCUS_KEY()};
    for (auto *style : tiles) {
        lv_style_set_outline_color(style, accent);
        lv_style_set_outline_opa(style, LV_OPA_COVER);
        lv_style_set_outline_width(style, 2);
        lv_style_set_outline_pad(style, -2);
    }

    lv_style_t *const rows[] = {get_style_new_message_style_MAIN_FOCUS_KEY(), get_style_chat_message_style_MAIN_FOCUS_KEY(),
                                get_style_map_arrow_style_MAIN_FOCUS_KEY()};
    for (auto *style : rows) {
        lv_style_set_border_color(style, accent);
        lv_style_set_border_opa(style, LV_OPA_COVER);
    }
}
} // namespace graphics
