#pragma once
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

LV_FONT_DECLARE(ui_font_cn_14);
LV_FONT_DECLARE(ui_font_cn_16);
LV_FONT_DECLARE(ui_font_num_60);
LV_FONT_DECLARE(ui_font_ext_14);
LV_FONT_DECLARE(ui_font_ext_16);
LV_FONT_DECLARE(ui_font_ipa_26);
LV_FONT_DECLARE(ui_font_vocab_cn_22);

void ui_font_ext_reload(void);

#ifdef __cplusplus
}
#endif
