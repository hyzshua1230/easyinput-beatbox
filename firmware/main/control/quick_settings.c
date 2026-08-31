#include "quick_settings.h"

static quick_settings_mode_t s_mode = QUICK_SETTINGS_NORMAL;
static int64_t s_last_activity_us;

#define QUICK_SETTINGS_TIMEOUT_US 3000000LL

void quick_settings_init(void)
{
    s_mode = QUICK_SETTINGS_NORMAL;
    s_last_activity_us = 0;
}

quick_settings_mode_t quick_settings_cycle(int64_t now_us)
{
    switch (s_mode) {
    case QUICK_SETTINGS_NORMAL:
        s_mode = QUICK_SETTINGS_VOLUME;
        break;
    case QUICK_SETTINGS_VOLUME:
        s_mode = QUICK_SETTINGS_BRIGHTNESS;
        break;
    case QUICK_SETTINGS_BRIGHTNESS:
    default:
        s_mode = QUICK_SETTINGS_NORMAL;
        break;
    }
    s_last_activity_us = now_us;
    return s_mode;
}

bool quick_settings_rotate(int8_t delta, int64_t now_us)
{
    if (!quick_settings_active() || delta == 0) {
        return false;
    }
    quick_settings_touch(now_us);
    return true;
}

void quick_settings_touch(int64_t now_us)
{
    if (quick_settings_active()) {
        s_last_activity_us = now_us;
    }
}

bool quick_settings_update(int64_t now_us)
{
    if (!quick_settings_active() || now_us - s_last_activity_us < QUICK_SETTINGS_TIMEOUT_US) {
        return false;
    }
    s_mode = QUICK_SETTINGS_NORMAL;
    return true;
}

bool quick_settings_active(void)
{
    return s_mode != QUICK_SETTINGS_NORMAL;
}

quick_settings_mode_t quick_settings_mode(void)
{
    return s_mode;
}
