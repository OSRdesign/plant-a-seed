// Only what differs from LVGL 8.3's defaults.
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16
#define LV_COLOR_16_SWAP 1
#define LV_MEM_SIZE (192U * 1024U)  // from PSRAM
// Taken from the heap at start: a fixed array this big does not fit beside Bluetooth.
#define LV_MEM_POOL_INCLUDE "Arduino.h"
#define LV_MEM_POOL_ALLOC ps_malloc
#define LV_TICK_CUSTOM 1
#define LV_TICK_CUSTOM_INCLUDE "Arduino.h"
#define LV_TICK_CUSTOM_SYS_TIME_EXPR (millis())

// Paths, URLs and commands wrap after these too, not in the middle of a word.
#define LV_TXT_BREAK_CHARS " ,.;:-_/\\|&?=)]}"

#define LV_FONT_MONTSERRAT_10 1
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_28 1  // the T-Display draws at full size and wants the larger ones
#define LV_FONT_MONTSERRAT_32 1
#define LV_FONT_MONTSERRAT_40 1
#define LV_FONT_MONTSERRAT_48 1

#endif
