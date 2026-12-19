// main/sfx_synth.h —— 音效合成（纯逻辑，host 可测）：照搬模拟页 SFX 的振荡器参数，
// 生成 16 kHz / 16 bit 单声道 PCM。
#pragma once

#include <stddef.h>
#include <stdint.h>

#define SFX_RATE 16000

typedef enum {
    SFX_MOVE = 0,   // 列表移动、木鱼切换视图
    SFX_OK,         // 进入应用
    SFX_BACK,       // 返回
    SFX_KNOCK,      // 敲木鱼
    SFX_TICK,       // 吃什么：转盘每过一格
    SFX_WIN,        // 吃什么：停下
    SFX_CHIME,      // 番茄钟：一段结束
    SFX_COUNT,
} sfx_id_t;

// 该音效需要的采样数（含 20 ms 收尾）。
size_t sfx_length(sfx_id_t id);
// 写入第 [offset, offset + n) 个采样（超出音效长度的部分补 0）。无状态，可分块流式调用；
// offset 按 SFX_RESYNC 对齐时分块结果与一次性渲染逐采样一致。只在一个任务里调用。
#define SFX_RESYNC 256
void sfx_render(sfx_id_t id, size_t offset, int16_t *out, size_t n);
