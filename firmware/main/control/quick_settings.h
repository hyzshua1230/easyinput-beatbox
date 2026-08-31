#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    QUICK_SETTINGS_NORMAL = 0,
    QUICK_SETTINGS_VOLUME,
    QUICK_SETTINGS_BRIGHTNESS,
} quick_settings_mode_t;

void quick_settings_init(void);

/* 长按后按 NORMAL → VOLUME → BRIGHTNESS → NORMAL 循环。 */
quick_settings_mode_t quick_settings_cycle(int64_t now_us);

/* 设置模式下消费一次旋转，并刷新 3 秒无操作计时。 */
bool quick_settings_rotate(int8_t delta, int64_t now_us);

/* 设置模式下刷新 3 秒无操作计时；NORMAL 下无动作。 */
void quick_settings_touch(int64_t now_us);

/* 返回 true 表示本次调用因超时回到了 NORMAL。 */
bool quick_settings_update(int64_t now_us);

bool quick_settings_active(void);
quick_settings_mode_t quick_settings_mode(void);

#ifdef __cplusplus
}
#endif
