#ifndef __BLE_H__
#define __BLE_H__

#include <stdint.h>
#include "CH572BLEPeri_LIB.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 自定义灯控服务及四个读写特征的 16 位 UUID */
#define BLE_LIGHT_SERVICE_UUID       0xFFE0
#define BLE_LED_ALL_UUID             0xFFE1
#define BLE_LED_SINGLE_UUID          0xFFE2
#define BLE_BUZZER_ENABLE_UUID       0xFFE3
#define BLE_BUZZER_VOLUME_UUID       0xFFE4

/* 特征值长度（字节） */
#define BLE_LED_ALL_LEN              3
#define BLE_LED_SINGLE_LEN           4

/*
 * GATT values are read/written as one complete packet:
 * LED all    : 3 bytes  R G B       每通道 0-255，写入后整条灯带统一变色
 * LED single : 4 bytes  index R G B index 取 0 .. WS2812_LED_NUM-1
 * buzzer en  : 1 byte   0 关闭，1 开启
 * buzzer vol : 1 byte   0-100
 */
uint8_t ble_init(void);
void ble_process(void);

/* BLE 内部使用：注册控制服务，并在连接后清空灯色特征值。 */
bStatus_t ble_gatt_init(void);
void ble_gatt_clear_leds(void);
void ble_gatt_request_led_update(void);
void ble_gatt_process(void);

#ifdef __cplusplus
}
#endif

#endif /* __BLE_H__ */
