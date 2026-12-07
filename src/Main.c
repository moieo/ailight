#include <stdio.h>

#include "CH57x_common.h"
#include "ws2812.h"
#include "buzzer.h"
#include "ble.h"

/* Match this to the board's crystal if BLE scanning is unreliable. */
#ifndef HSE_CAP
#define HSE_CAP             HSECap_18p
#endif

int main(void) {
    FlashLock();

    R16_PIN_ALTERNATE &= ~RB_PIN_DEBUG_EN;

    HSECFG_Capacitance(HSE_CAP);
    SetSysClock(CLK_SOURCE_HSE_PLL_100MHz);

    /* Debug UART: TX=PA0, RX=PA1, 115200-8N1. */
    #ifdef DEBUG
    GPIOA_SetBits(GPIO_Pin_0);
    GPIOA_ModeCfg(GPIO_Pin_0, GPIO_ModeOut_PP_5mA);
    UART_Remap(ENABLE, UART_TX_REMAP_PA0, UART_RX_REMAP_PA1);
    UART_DefInit();
    #endif
    printf("[DBG] boot: HSE cap=%u, system clock=%lu Hz\r\n",
           (unsigned)HSE_CAP, (unsigned long)GetSysClock());

    buzzer_init();
    printf("[DBG] buzzer initialized\r\n");
    ws2812_init();
    printf("[DBG] WS2812 initialized\r\n");

    {
        uint8_t status = ble_init();
        if(status != 0) {
            printf("[DBG] BLE initialization failed: status=%u\r\n",
                   (unsigned)status);
            while(1) {
                ws2812_fill(0xFF, 0, 0);
                ws2812_show();
                mDelaymS(200);
                ws2812_fill(0, 0, 0);
                ws2812_show();
                mDelaymS(200);
            }
        }
    }

    printf("[DBG] BLE initialized; entering main loop\r\n");
    while(1) {
        ble_process();
    }
}
