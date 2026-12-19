// main/sfx_synth.c —— 见 sfx_synth.h。参数与模拟页 SFX 一一对应：
// tone(f, d, type, vol, delay, f2)：频率 f（有 f2 时在 d 内指数滑到 f2），音量从 vol
// 指数衰减到 0.0001，从 delay 开始响 d 秒。音频任务按 256 采样一块边合成边播放。
#include "sfx_synth.h"

#include <math.h>

typedef enum { OSC_SQUARE, OSC_SINE, OSC_TRIANGLE } osc_t;

typedef struct {
    float f, d, vol, delay, f2;
    osc_t osc;
} tone_t;

typedef struct {
    const tone_t *tones;
    int count;
} sound_t;

#define TONE(f_, d_, osc_, vol_, delay_, f2_) { (f_), (d_), (vol_), (delay_), (f2_), (osc_) }

static const tone_t MOVE[] = { TONE(1200, .025f, OSC_SQUARE, .025f, 0, 0) };
static const tone_t OK[] = { TONE(880, .04f, OSC_SQUARE, .04f, 0, 0), TONE(1320, .05f, OSC_SQUARE, .04f, .04f, 0) };
static const tone_t BACK[] = { TONE(900, .04f, OSC_SQUARE, .04f, 0, 0), TONE(600, .06f, OSC_SQUARE, .04f, .04f, 0) };
static const tone_t KNOCK[] = { TONE(1150, .12f, OSC_SINE, .35f, 0, 560), TONE(2600, .015f, OSC_SQUARE, .03f, 0, 0) };
static const tone_t TICK[] = { TONE(1800, .012f, OSC_SQUARE, .03f, 0, 0) };
static const tone_t WIN[] = {
    TONE(784, .09f, OSC_SQUARE, .035f, 0, 0), TONE(988, .09f, OSC_SQUARE, .035f, .07f, 0),
    TONE(1175, .09f, OSC_SQUARE, .035f, .14f, 0), TONE(1568, .09f, OSC_SQUARE, .035f, .21f, 0),
};
static const tone_t CHIME[] = {
    TONE(784, .18f, OSC_TRIANGLE, .07f, 0, 0), TONE(988, .18f, OSC_TRIANGLE, .07f, .16f, 0),
    TONE(1175, .18f, OSC_TRIANGLE, .07f, .32f, 0), TONE(988, .18f, OSC_TRIANGLE, .07f, .48f, 0),
    TONE(1175, .18f, OSC_TRIANGLE, .07f, .64f, 0), TONE(1568, .18f, OSC_TRIANGLE, .07f, .80f, 0),
};

#define SOUND(t) { (t), (int)(sizeof(t) / sizeof((t)[0])) }
static const sound_t SOUNDS[SFX_COUNT] = {
    [SFX_MOVE] = SOUND(MOVE), [SFX_OK] = SOUND(OK), [SFX_BACK] = SOUND(BACK),
    [SFX_KNOCK] = SOUND(KNOCK), [SFX_TICK] = SOUND(TICK), [SFX_WIN] = SOUND(WIN),
    [SFX_CHIME] = SOUND(CHIME),
};

// 浏览器里 0.35 的正弦已经很响；按它约到 0.55 满幅来换算，方波/三角波随之等比。
#define MASTER_GAIN 1.6f
#define TAIL_S      0.02f
#define TWO_PI      6.28318530718f

size_t sfx_length(sfx_id_t id) {
    if ((unsigned)id >= SFX_COUNT) return 0;
    float end = 0;
    for (int i = 0; i < SOUNDS[id].count; i++) {
        const tone_t *t = &SOUNDS[id].tones[i];
        if (t->delay + t->d > end) end = t->delay + t->d;
    }
    return (size_t)((end + TAIL_S) * SFX_RATE + 0.5f);
}

// 正弦查表（首次使用时生成，257 项含回绕点，线性插值）：C3 没有 FPU，sinf 每个采样算太贵。
#define SINE_N 256
static float s_sine[SINE_N + 1];
static int s_sine_ready;

static float osc_value(osc_t osc, float phase) {  // phase in [0, 1)
    switch (osc) {
    case OSC_SINE: {
        const float x = phase * SINE_N;
        const int i = (int)x;
        return s_sine[i] + (s_sine[i + 1] - s_sine[i]) * (x - (float)i);
    }
    case OSC_TRIANGLE: return phase < .5f ? 4 * phase - 1 : 3 - 4 * phase;
    default:           return phase < .5f ? 1.f : -1.f;
    }
}

// 相位（周期数）的闭式解，只在每次调用的起点用一次，块内改用递推：
//   恒定频率 f：f·t；指数滑音 f→f2（时长 d，r=f2/f）：f·d/ln r · (r^(t/d) − 1)。
static float tone_cycles(const tone_t *t, float sec) {
    if (t->f2 <= 0) return t->f * sec;
    const float r = t->f2 / t->f;
    return t->f * t->d / logf(r) * (powf(r, sec / t->d) - 1.f);
}

void sfx_render(sfx_id_t id, size_t offset, int16_t *out, size_t n) {
    for (size_t i = 0; i < n; i++) out[i] = 0;
    const size_t len = sfx_length(id);
    if (len == 0 || offset >= len) return;
    if (!s_sine_ready) {
        for (int i = 0; i <= SINE_N; i++) s_sine[i] = sinf(TWO_PI * (float)i / SINE_N);
        s_sine_ready = 1;
    }
    const size_t end = offset + n < len ? offset + n : len;

    for (int k = 0; k < SOUNDS[id].count; k++) {
        const tone_t *t = &SOUNDS[id].tones[k];
        const size_t t0 = (size_t)(t->delay * SFX_RATE + 0.5f);
        const size_t count = (size_t)(t->d * SFX_RATE + 0.5f);
        const size_t a = offset > t0 ? offset : t0;
        const size_t b = end < t0 + count ? end : t0 + count;
        if (a >= b) continue;

        // 每到 SFX_RESYNC 的整数倍（以及调用起点）用闭式解重新定位，其间每个采样只做乘加：
        // 音量按 (0.0001/vol)^(1/count) 衰减，滑音频率按 (f2/f)^(1/count) 变化。
        // 这样按 SFX_RESYNC 对齐分块播放与整段渲染逐采样一致。
        const float decay = .0001f / t->vol;
        const float gain_k = powf(decay, 1.f / (float)count);
        const float inc_k = t->f2 > 0 ? powf(t->f2 / t->f, 1.f / (float)count) : 1.f;
        float gain = 0, phase = 0, inc = 0;
        for (size_t s = a; s < b; s++) {
            if (s == a || s % SFX_RESYNC == 0) {
                const size_t j = s - t0;
                const float u = (float)j / (float)count;
                gain = t->vol * powf(decay, u) * MASTER_GAIN;
                phase = tone_cycles(t, (float)j / SFX_RATE);
                phase -= floorf(phase);
                inc = (t->f2 > 0 ? t->f * powf(t->f2 / t->f, u) : t->f) / SFX_RATE;
            }
            float v = out[s - offset] / 32767.f + osc_value(t->osc, phase) * gain;
            if (v > 1.f) v = 1.f;
            if (v < -1.f) v = -1.f;
            out[s - offset] = (int16_t)(v * 32767.f);
            gain *= gain_k;
            phase += inc;
            if (phase >= 1.f) phase -= 1.f;
            inc *= inc_k;
        }
    }
}
