#include "CH57x_common.h"
#include "CH572BLEPeri_LIB.h"
#include "ble.h"
#include "buzzer.h"
#include "ws2812.h"
#include <stdio.h>

#define BLE_BUZZER_TONE_HZ          4300UL
#define BLE_BUZZER_ENABLE_UPDATE    0x01
#define BLE_BUZZER_VOLUME_UPDATE    0x02

static const uint8_t ble_service_uuid[ATT_BT_UUID_SIZE] = {
    LO_UINT16(BLE_LIGHT_SERVICE_UUID), HI_UINT16(BLE_LIGHT_SERVICE_UUID)
};
static const uint8_t ble_led_all_uuid[ATT_BT_UUID_SIZE] = {
    LO_UINT16(BLE_LED_ALL_UUID), HI_UINT16(BLE_LED_ALL_UUID)
};
static const uint8_t ble_led_single_uuid[ATT_BT_UUID_SIZE] = {
    LO_UINT16(BLE_LED_SINGLE_UUID), HI_UINT16(BLE_LED_SINGLE_UUID)
};
static const uint8_t ble_buzzer_enable_uuid[ATT_BT_UUID_SIZE] = {
    LO_UINT16(BLE_BUZZER_ENABLE_UUID), HI_UINT16(BLE_BUZZER_ENABLE_UUID)
};
static const uint8_t ble_buzzer_volume_uuid[ATT_BT_UUID_SIZE] = {
    LO_UINT16(BLE_BUZZER_VOLUME_UUID), HI_UINT16(BLE_BUZZER_VOLUME_UUID)
};

static gattAttrType_t ble_service = {
    ATT_BT_UUID_SIZE, ble_service_uuid
};
static uint8_t ble_led_all_properties =
    GATT_PROP_READ | GATT_PROP_WRITE | GATT_PROP_WRITE_NO_RSP;
static uint8_t ble_led_single_properties =
    GATT_PROP_READ | GATT_PROP_WRITE | GATT_PROP_WRITE_NO_RSP;
static uint8_t ble_buzzer_enable_properties =
    GATT_PROP_READ | GATT_PROP_WRITE | GATT_PROP_WRITE_NO_RSP;
static uint8_t ble_buzzer_volume_properties =
    GATT_PROP_READ | GATT_PROP_WRITE | GATT_PROP_WRITE_NO_RSP;
static uint8_t ble_led_all_value[BLE_LED_ALL_LEN];
static uint8_t ble_led_single_value[BLE_LED_SINGLE_LEN];
static uint8_t ble_led_colors[WS2812_LED_NUM][BLE_LED_ALL_LEN];
static uint8_t ble_buzzer_enable_value;
static uint8_t ble_buzzer_volume_value = BUZZER_VOL_MAX;

static gattAttribute_t ble_attributes[] = {
    {
        {ATT_BT_UUID_SIZE, primaryServiceUUID},
        GATT_PERMIT_READ,
        0,
        (uint8_t *)&ble_service
    },
    {
        {ATT_BT_UUID_SIZE, characterUUID},
        GATT_PERMIT_READ,
        0,
        &ble_led_all_properties
    },
    {
        {ATT_BT_UUID_SIZE, ble_led_all_uuid},
        GATT_PERMIT_READ | GATT_PERMIT_WRITE,
        0,
        ble_led_all_value
    },
    {
        {ATT_BT_UUID_SIZE, characterUUID},
        GATT_PERMIT_READ,
        0,
        &ble_led_single_properties
    },
    {
        {ATT_BT_UUID_SIZE, ble_led_single_uuid},
        GATT_PERMIT_READ | GATT_PERMIT_WRITE,
        0,
        ble_led_single_value
    },
    {
        {ATT_BT_UUID_SIZE, characterUUID},
        GATT_PERMIT_READ,
        0,
        &ble_buzzer_enable_properties
    },
    {
        {ATT_BT_UUID_SIZE, ble_buzzer_enable_uuid},
        GATT_PERMIT_READ | GATT_PERMIT_WRITE,
        0,
        &ble_buzzer_enable_value
    },
    {
        {ATT_BT_UUID_SIZE, characterUUID},
        GATT_PERMIT_READ,
        0,
        &ble_buzzer_volume_properties
    },
    {
        {ATT_BT_UUID_SIZE, ble_buzzer_volume_uuid},
        GATT_PERMIT_READ | GATT_PERMIT_WRITE,
        0,
        &ble_buzzer_volume_value
    }
};

static bStatus_t ble_read_attribute(uint16_t conn_handle, gattAttribute_t *attribute,
                                    uint8_t *value, uint16_t *length, uint16_t offset,
                                    uint16_t max_length, uint8_t method);
static bStatus_t ble_write_attribute(uint16_t conn_handle, gattAttribute_t *attribute,
                                     uint8_t *value, uint16_t length, uint16_t offset,
                                     uint8_t method);

static gattServiceCBs_t ble_service_callbacks = {
    ble_read_attribute,
    ble_write_attribute,
    NULL
};

static uint8_t ble_value_length(uint16_t uuid, uint16_t *length) {
    switch(uuid) {
        case BLE_LED_ALL_UUID:
            *length = BLE_LED_ALL_LEN;
            return TRUE;

        case BLE_LED_SINGLE_UUID:
            *length = BLE_LED_SINGLE_LEN;
            return TRUE;

        case BLE_BUZZER_ENABLE_UUID:
            *length = 1;
            return TRUE;

        case BLE_BUZZER_VOLUME_UUID:
            *length = 1;
            return TRUE;

        default:
            return FALSE;
    }
}

static volatile uint8_t ble_led_update_pending;
static volatile uint8_t ble_buzzer_update_pending;

void ble_gatt_request_led_update(void) {
    ble_led_update_pending = 1;
}

void ble_gatt_process(void) {
    if(ble_led_update_pending) {
        ble_led_update_pending = 0;
        ws2812_show();
    }

    if(ble_buzzer_update_pending) {
        uint8_t updates = ble_buzzer_update_pending;

        ble_buzzer_update_pending = 0;
        if(updates & BLE_BUZZER_ENABLE_UPDATE) {
            if(ble_buzzer_enable_value) {
                buzzer_tone_vol(BLE_BUZZER_TONE_HZ, ble_buzzer_volume_value);
            } else {
                buzzer_off();
            }
        }

        if(updates & BLE_BUZZER_VOLUME_UPDATE) {
            if(ble_buzzer_enable_value) {
                if(!(updates & BLE_BUZZER_ENABLE_UPDATE)) {
                    buzzer_tone_vol(BLE_BUZZER_TONE_HZ, ble_buzzer_volume_value);
                }
            } else {
                buzzer_volume(ble_buzzer_volume_value);
            }
        }
    }
}

void ble_gatt_clear_leds(void) {
    tmos_memset(ble_led_all_value, 0, sizeof(ble_led_all_value));
    tmos_memset(ble_led_single_value, 0, sizeof(ble_led_single_value));
    tmos_memset(ble_led_colors, 0, sizeof(ble_led_colors));
    ws2812_fill(0, 0, 0);
    ble_gatt_request_led_update();
}

static bStatus_t ble_read_attribute(uint16_t conn_handle, gattAttribute_t *attribute,
                                    uint8_t *value, uint16_t *length, uint16_t offset,
                                    uint16_t max_length, uint8_t method) {
    uint16_t uuid;
    uint16_t stored;
    uint16_t available;
    uint16_t read_length;
    uint8_t *buffer;

    (void)conn_handle;
    (void)method;

    if(attribute->type.len != ATT_BT_UUID_SIZE) {
        return ATT_ERR_INVALID_HANDLE;
    }

    uuid = BUILD_UINT16(attribute->type.uuid[0], attribute->type.uuid[1]);
    if(!ble_value_length(uuid, &stored)) {
        return ATT_ERR_ATTR_NOT_FOUND;
    }
    if(attribute->pValue == NULL) {
        return ATT_ERR_INVALID_HANDLE;
    }

    if(uuid == BLE_LED_SINGLE_UUID) {
        stored = sizeof(ble_led_colors);
        buffer = &ble_led_colors[0][0];
    }
    else {
        buffer = attribute->pValue;
    }

    if(offset > stored) {
        return ATT_ERR_INVALID_OFFSET;
    }

    available = stored - offset;
    read_length = (max_length < available) ? max_length : available;

    if(read_length != 0) {
        tmos_memcpy(value, buffer + offset, read_length);
    }
    *length = read_length;
    return SUCCESS;
}

static bStatus_t ble_write_attribute(uint16_t conn_handle, gattAttribute_t *attribute,
                                     uint8_t *value, uint16_t length, uint16_t offset,
                                     uint8_t method) {
    uint16_t uuid;
    uint16_t stored;

    (void)conn_handle;
    (void)method;

    if(offset != 0) {
        printf("[DBG] GATT write rejected: nonzero offset=%u\r\n",
               (unsigned)offset);
        return ATT_ERR_ATTR_NOT_LONG;
    }
    if(attribute->type.len != ATT_BT_UUID_SIZE) {
        printf("[DBG] GATT write rejected: invalid UUID length=%u\r\n",
               (unsigned)attribute->type.len);
        return ATT_ERR_INVALID_HANDLE;
    }

    uuid = BUILD_UINT16(attribute->type.uuid[0], attribute->type.uuid[1]);
    if(!ble_value_length(uuid, &stored)) {
        printf("[DBG] GATT write rejected: unsupported UUID=0x%04X\r\n",
               (unsigned)uuid);
        return ATT_ERR_ATTR_NOT_FOUND;
    }
    if(attribute->pValue == NULL) {
        printf("[DBG] GATT write rejected: null value pointer uuid=0x%04X\r\n",
               (unsigned)uuid);
        return ATT_ERR_INVALID_HANDLE;
    }

    if(length != stored) {
        printf("[DBG] GATT write rejected: uuid=0x%04X length=%u expected=%u\r\n",
               (unsigned)uuid, (unsigned)length, (unsigned)stored);
        return ATT_ERR_INVALID_VALUE_SIZE;
    }

    switch(uuid) {
        case BLE_LED_ALL_UUID:
            printf("[DBG] GATT LED all: RGB=(%u,%u,%u)\r\n",
                   (unsigned)value[0], (unsigned)value[1], (unsigned)value[2]);
            tmos_memcpy(attribute->pValue, value, stored);
            {
                uint16_t index;
                for(index = 0; index < WS2812_LED_NUM; index++) {
                    tmos_memcpy(ble_led_colors[index], value, BLE_LED_ALL_LEN);
                }
            }
            ws2812_fill(attribute->pValue[0], attribute->pValue[1],
                        attribute->pValue[2]);
            ble_gatt_request_led_update();
            break;

        case BLE_LED_SINGLE_UUID:
            if(value[0] >= WS2812_LED_NUM) {
                printf("[DBG] GATT LED single rejected: index=%u count=%u\r\n",
                       (unsigned)value[0], (unsigned)WS2812_LED_NUM);
                return ATT_ERR_INVALID_VALUE;
            }
            printf("[DBG] GATT LED single: index=%u RGB=(%u,%u,%u)\r\n",
                   (unsigned)value[0], (unsigned)value[1],
                   (unsigned)value[2], (unsigned)value[3]);
            tmos_memcpy(attribute->pValue, value, stored);
            tmos_memcpy(ble_led_colors[value[0]], &value[1], BLE_LED_ALL_LEN);
            ws2812_set_color(attribute->pValue[0], attribute->pValue[1],
                             attribute->pValue[2], attribute->pValue[3]);
            ble_gatt_request_led_update();
            break;

        case BLE_BUZZER_ENABLE_UUID:
            if(value[0] > 1) {
                printf("[DBG] GATT buzzer enable rejected: value=%u\r\n",
                       (unsigned)value[0]);
                return ATT_ERR_INVALID_VALUE;
            }
            printf("[DBG] GATT buzzer: enabled=%u\r\n", (unsigned)value[0]);
            attribute->pValue[0] = value[0];
            ble_buzzer_update_pending |= BLE_BUZZER_ENABLE_UPDATE;
            break;

        case BLE_BUZZER_VOLUME_UUID:
            if(value[0] > BUZZER_VOL_MAX) {
                printf("[DBG] GATT buzzer volume rejected: value=%u max=%u\r\n",
                       (unsigned)value[0], (unsigned)BUZZER_VOL_MAX);
                return ATT_ERR_INVALID_VALUE;
            }
            printf("[DBG] GATT buzzer: volume=%u\r\n", (unsigned)value[0]);
            attribute->pValue[0] = value[0];
            ble_buzzer_update_pending |= BLE_BUZZER_VOLUME_UPDATE;
            break;

        default:
            printf("[DBG] GATT write rejected: unhandled UUID=0x%04X\r\n",
                   (unsigned)uuid);
            return ATT_ERR_ATTR_NOT_FOUND;
    }

    return SUCCESS;
}

bStatus_t ble_gatt_init(void) {
    return GATTServApp_RegisterService(ble_attributes,
                                      GATT_NUM_ATTRS(ble_attributes),
                                      GATT_MAX_ENCRYPT_KEY_SIZE,
                                      &ble_service_callbacks);
}
