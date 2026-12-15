#ifdef M9_FLIPCTL_FOCUS
#include "generated/ui_320x240/fonts.h"
#include "fonts/busy.inc"
#include "fonts/haxrcorp.inc"
#include "fonts/haxrcorp_large.inc"
#include "fonts/helvb.inc"
#include "fonts/sporty.inc"

extern const lv_font_t mui_fallback_14;

// Keep the four font slots used by MUI, including LV_FONT_DEFAULT and native dialogs.
#define PIXEL_FONT(data, height, baseline, next)                                                                                 \
    {.get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,                                                                             \
     .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,                                                                             \
     .line_height = height,                                                                                                      \
     .base_line = baseline,                                                                                                      \
     .underline_position = -1,                                                                                                   \
     .underline_thickness = 1,                                                                                                   \
     .dsc = &(data),                                                                                                             \
     .fallback = &(next)}

const lv_font_t ui_font_montserrat_14 = PIXEL_FONT(busy, 17, 4, mui_fallback_14);
const lv_font_t ui_font_montserrat_12 = PIXEL_FONT(haxrcorp, 15, 4, ui_font_montserrat_14);
const lv_font_t ui_font_montserrat_16 = PIXEL_FONT(sporty, 18, 4, ui_font_montserrat_14);
const lv_font_t ui_font_montserrat_20 = PIXEL_FONT(haxrcorp_large, 26, 6, ui_font_montserrat_14);
const lv_font_t flipctl_button_font = PIXEL_FONT(helvb, 15, 4, ui_font_montserrat_14);
#endif
