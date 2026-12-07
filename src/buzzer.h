#ifndef __BUZZER_H__
#define __BUZZER_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   初始化蜂鸣器输出（PA2 / PWM2，16 位 PWM 模式）。
 *
 * @note    请在系统时钟配置完成后调用。
 *          PA2 同时也是 UART0 RXD 引脚，避免 UART 与蜂鸣器争用该引脚。
 */
void buzzer_init(void);

/* 音量上限，0 = 静音，100 = 满占空比(50% 方波) */
#ifndef BUZZER_VOL_MAX
#define BUZZER_VOL_MAX      100
#endif

/**
 * @brief   在 PA2 上启动方波，或调整当前方波频率。
 *
 * @param   freq_hz 音调频率，单位 Hz，限制在 20 至 20000 之间
 *
 * @note    使用最近一次 buzzer_volume() 设置的音量，默认音量为
 *          BUZZER_VOL_MAX。无需先停止输出即可再次调用以调整音调。
 */
void buzzer_tone(uint32_t freq_hz);

/**
 * @brief   启动音调并同时设置音量。
 *
 * @param   freq_hz 音调频率，单位 Hz，限制在 20 至 20000 之间
 * @param   volume  音量，范围 0 至 BUZZER_VOL_MAX，超出范围时自动限制
 *
 * @note    音量通过调节方波占空比实现，这是无源蜂鸣器可用的振幅控制方式。
 */
void buzzer_tone_vol(uint32_t freq_hz, uint8_t volume);

/**
 * @brief   调整当前正在播放的音调音量。
 *
 * @param   volume  音量，范围 0 至 BUZZER_VOL_MAX
 *
 * @note    如果蜂鸣器当前已停止，将仅保存音量，并在下次调用
 *          buzzer_tone() / buzzer_tone_vol() 时应用。
 */
void buzzer_volume(uint8_t volume);

/**
 * @brief   读取当前音量。
 *
 * @return  当前音量，范围 0 至 BUZZER_VOL_MAX
 */
uint8_t buzzer_get_volume(void);

/**
 * @brief   停止音调，并释放 PA2 为低电平。
 */
void buzzer_off(void);

/**
 * @brief   暂停 PWM 输出，但保留当前音调设置。
 *
 * @note    WS2812 PWM DMA 临时修改 PWM1/2/3 共用时钟和周期时调用。
 */
void buzzer_suspend(void);

/**
 * @brief   恢复由 buzzer_suspend() 暂停的音调。
 */
void buzzer_resume(void);

/**
 * @brief   阻塞式鸣叫。
 *
 * @param   freq_hz 音调频率，单位 Hz
 * @param   ms      鸣叫时长，单位毫秒
 */
void buzzer_beep(uint32_t freq_hz, uint16_t ms);

#ifdef __cplusplus
}
#endif

#endif /* __BUZZER_H__ */
