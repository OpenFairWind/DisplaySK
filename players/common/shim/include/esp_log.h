#pragma once
/* ESP_LOGx on the player: "I (12345) tag: text" on stderr, like the board's serial log. */
#include <stdarg.h>
void shim_log(char level, const char *tag, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;
#define ESP_LOGE(tag, ...) shim_log('E', tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) shim_log('W', tag, __VA_ARGS__)
#define ESP_LOGI(tag, ...) shim_log('I', tag, __VA_ARGS__)
#define ESP_LOGD(tag, ...) shim_log('D', tag, __VA_ARGS__)
#define ESP_LOGV(tag, ...) shim_log('V', tag, __VA_ARGS__)
