// main/sfx.h —— 音效播放：独立音频任务边合成边写 I2S，调用方只发通知、立即返回。
// 新音效会打断正在播的那个（连敲木鱼时不会排队拖尾）。
#pragma once

#include "esp_err.h"
#include "sfx_synth.h"

// 初始化 codec（16 kHz / 16 bit / 单声道）并启动音频任务。失败时保持静音，sfx_play 成为空操作。
esp_err_t sfx_init(void);
// 任意任务可调用；非阻塞。
void sfx_play(sfx_id_t id);
// 音量百分比，0 = 静音；从下一个音效起生效。任意任务可调用；非阻塞（由音频任务去写 codec）。
void sfx_set_volume(uint8_t percent);
