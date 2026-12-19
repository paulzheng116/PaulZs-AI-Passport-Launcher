// main/app_store.h —— 应用数据的 NVS 存取（命名空间 "launcher"）。
//
// 只在 NVS 能直接初始化时使用：不会为了初始化而擦除 NVS（里面可能还有官方固件的数据，
// 见 docs/development/engineering/firmware-layout.md）。不可用时读返回默认值、写返回 false。
// 会写 flash，只能在工作任务里调用，不要在按键回调或 LVGL 任务里调用。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool app_store_init(void);
uint32_t app_store_get_u32(const char *key, uint32_t fallback);
bool app_store_set_u32(const char *key, uint32_t value);
// 字符串：读不到返回 false 且 buf 置空串；erase 不存在的键也算成功。
bool app_store_get_str(const char *key, char *buf, size_t len);
bool app_store_set_str(const char *key, const char *value);
bool app_store_erase(const char *key);
