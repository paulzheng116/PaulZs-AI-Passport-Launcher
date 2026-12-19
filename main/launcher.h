// main/launcher.h —— Launcher 的 LVGL 界面：首页、应用列表、应用页（Token 用量 / 敲木鱼 / 番茄钟 /
// 吃什么，其余应用暂为占位页），状态栏（左上角时间、右上角 Wi-Fi 和电量）。
//
// 线程约定：create / apply 只能在 LVGL 任务里调用，或在持有 bsp_lvgl_lock() 时调用。
#pragma once

#include "launcher_nav.h"

#include <stdbool.h>

// 一次性创建全部屏幕并显示首页。battery_ok=false 时电量图标显示为灰色空框，不轮询电量计。
void launcher_ui_create(bool battery_ok);

// 把导航状态机的一步结果画到屏幕上（换屏动画 / 列表选中与滚动 / 交给应用页的按键）。
void launcher_ui_apply(const launcher_nav_t *nav, launcher_step_t step);

// 长按返回时先问当前应用页要不要回它自己的上一层（如日历详情）；处理了返回 true，Launcher 不再换屏。
bool launcher_ui_page_back(const launcher_nav_t *nav);

// 当前屏的确定键是否按下即响应（敲木鱼）。只读常量表，不碰 LVGL，不需要持锁。
bool launcher_ui_instant_ok(const launcher_nav_t *nav);
