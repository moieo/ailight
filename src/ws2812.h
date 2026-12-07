#ifndef __WS2812_H__
#define __WS2812_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef WS2812_LED_NUM
#define WS2812_LED_NUM      3
#endif

void ws2812_init(void);

void ws2812_set_color(uint16_t index, uint8_t r, uint8_t g, uint8_t b);
void ws2812_fill(uint8_t r, uint8_t g, uint8_t b);
void ws2812_show(void);

#ifdef __cplusplus
}
#endif

#endif /* __WS2812_H__ */
