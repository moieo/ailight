/* PA2/PWM2 无源蜂鸣器驱动。初始化需在系统时钟配置后调用。 */

#include "CH57x_common.h"
#include "buzzer.h"

#define BUZZER_PIN          GPIO_Pin_2      /* PA2 引脚 */
#define BUZZER_PWM_CH       CH_PWM2         /* PWM2 通道连接 PA2 */

#define BUZZER_TICK_HZ      1000000UL       /* 分频后的 PWM 计数时钟 */
#define BUZZER_MIN_HZ       20UL
#define BUZZER_MAX_HZ       20000UL

/* 初始化时根据系统时钟计算出的实际 PWM 计数频率 */
static uint32_t buzzer_tick_hz = BUZZER_TICK_HZ;

/* 保存当前音调和音量，便于运行中调整音量 */
static uint32_t buzzer_cur_hz = 4000;
static uint8_t  buzzer_cur_vol = BUZZER_VOL_MAX;
static uint8_t  buzzer_running = 0;
static uint8_t  buzzer_suspended = 0;
static uint16_t buzzer_clock_divider = 100;

static uint16_t buzzer_cycle(uint32_t freq_hz) {
    uint32_t cyc;

    if(freq_hz < BUZZER_MIN_HZ) {
        freq_hz = BUZZER_MIN_HZ;
    }
    if(freq_hz > BUZZER_MAX_HZ) {
        freq_hz = BUZZER_MAX_HZ;
    }

    cyc = buzzer_tick_hz / freq_hz;

    /* 确保每个周期至少保留一定数量的计数时钟 */
    if(cyc < 20) {
        cyc = 20;
    }
    if(cyc > 0xFFFF) {
        cyc = 0xFFFF;
    }

    return (uint16_t)cyc;
}

void buzzer_init(void) {
    uint32_t div;

    /* 先将输出置低，避免引脚初始化时出现毛刺 */
    GPIOA_ResetBits(BUZZER_PIN);

    GPIOA_ModeCfg(BUZZER_PIN, GPIO_ModeOut_PP_20mA);

    /* PWM 计数频率 = 系统时钟 / 分频值，尽量接近 1MHz */
    div = GetSysClock() / BUZZER_TICK_HZ;
    if(div < 2) {
        div = 2;
    }
    if(div > 255) {
        div = 255;
    }

    buzzer_clock_divider = (uint16_t)div;
    PWMX_CLKCfg(buzzer_clock_divider);
    buzzer_tick_hz = GetSysClock() / div;

    /* PWM1/2/3 使用 16 位数据宽度 */
    PWM_16bit_CycleEnable();

    /* 输出关闭时先设置安全的周期和占空比 */
    PWMX_16bit_CycleCfg(BUZZER_PWM_CH, 1000);
    R16_PWM2_DATA = 500;

    /* 高电平有效；停止时保持低电平，避免蜂鸣器持续通直流 */
    R8_PWM_POLAR &= ~RB_PWM2_POLAR;

    PWMXOutCfg(BUZZER_PWM_CH, DISABLE);
}

void buzzer_tone_vol(uint32_t freq_hz, uint8_t volume) {
    uint16_t cyc = buzzer_cycle(freq_hz);
    uint32_t duty;

    if(volume > BUZZER_VOL_MAX) {
        volume = BUZZER_VOL_MAX;
    }

    /* 占空比 = (周期 / 2) * 音量 / 100 */
    duty = ((uint32_t)cyc * volume) / (BUZZER_VOL_MAX * 2);

    if(volume && (duty == 0)) {
        duty = 1;
    }
    if(duty >= cyc) {
        duty = cyc - 1;
    }

    buzzer_cur_hz = freq_hz;
    buzzer_cur_vol = volume;
    buzzer_running = 1;
    if(buzzer_suspended) {
        return;
    }

    PWMX_CLKCfg(buzzer_clock_divider);
    PWMX_16bit_CycleCfg(BUZZER_PWM_CH, cyc);
    PWMX_16bit_ACTOUT(BUZZER_PWM_CH, (uint16_t)duty, High_Level, ENABLE);
}

void buzzer_tone(uint32_t freq_hz) {
    buzzer_tone_vol(freq_hz, buzzer_cur_vol);
}

void buzzer_volume(uint8_t volume) {
    if(volume > BUZZER_VOL_MAX) {
        volume = BUZZER_VOL_MAX;
    }

    if(buzzer_running) {
        buzzer_tone_vol(buzzer_cur_hz, volume);
    }
    else {
        buzzer_cur_vol = volume;
    }
}

uint8_t buzzer_get_volume(void) {
    return buzzer_cur_vol;
}

void buzzer_off(void) {
    buzzer_running = 0;

    /* 先将 GPIO 输出锁存值置低，PWM 释放引脚后立即保持低电平 */
    GPIOA_ResetBits(BUZZER_PIN);

    PWMXOutCfg(BUZZER_PWM_CH, DISABLE);
}

void buzzer_suspend(void) {
    if(!buzzer_suspended) {
        buzzer_suspended = 1;
        if(buzzer_running) {
            PWMXOutCfg(BUZZER_PWM_CH, DISABLE);
        }
    }
}

void buzzer_resume(void) {
    if(buzzer_suspended) {
        buzzer_suspended = 0;
        if(buzzer_running) {
            buzzer_tone_vol(buzzer_cur_hz, buzzer_cur_vol);
        }
    }
}

void buzzer_beep(uint32_t freq_hz, uint16_t ms) {
    buzzer_tone(freq_hz);
    mDelaymS(ms);
    buzzer_off();
}
