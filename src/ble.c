#include "CH57x_common.h"
#include "CH572BLEPeri_LIB.h"
#include "ble.h"
#include "ws2812.h"
#include <stdio.h>

#define BLE_MEMHEAP_SIZE            (512U * 7U)
#define BLE_BUFFER_MAX_LEN          27
#define BLE_BUFFER_COUNT            3
#define BLE_TX_NUM_EVENT            1
#define BLE_CALIBRATION_EVENT       0x0001
#define BLE_CALIBRATION_DELAY       800
#define BLE_CALIBRATION_PERIOD_MS   120000
#define BLE_LSI_CLOCK_ACCURACY_PPM  3000
#define BLE_STATUS_LED_TICK_MS      500
#define BLE_LINK_POLL_MS            50
#define BLE_LINK_POLL_TICKS         MS1_TO_SYSTEM_TIME(BLE_LINK_POLL_MS)
#define BLE_RTC_MAX_COUNT           0xA8C00000UL

__attribute__((aligned(4))) static uint32_t ble_mem_buf[BLE_MEMHEAP_SIZE / 4];

uint32_t g_LLE_IRQLibHandlerLocation;

static tmosTaskID ble_task_id = INVALID_TASK_ID;
static uint32_t ble_lsi_frequency;
static uint16_t ble_connection_handle = GAP_CONNHANDLE_INIT;
static uint8_t ble_phy_1m = GAP_PHY_BIT_LE_1M;
static volatile uint8_t ble_status_led_on = TRUE;
static volatile uint8_t ble_status_led_drawn = 0xFF;
static volatile uint8_t ble_link_up;
static volatile uint8_t ble_rf_calibration_pending;
static volatile uint32_t ble_status_led_tick;
static uint32_t ble_link_poll_tick;
static uint8_t ble_link_down_samples;
static void ble_state_changed(gapRole_States_t new_state, gapRoleEvent_t *event);
static tmosEvents ble_process_event(tmosTaskID task_id, tmosEvents events);
static void ble_mark_disconnected(void);

static uint8_t ble_is_connected(void) {
    return ble_link_up;
}

static gapBondCBs_t ble_bond_callbacks = {NULL, NULL, NULL};

static gapRolesCBs_t ble_role_callbacks = {
    ble_state_changed,
    NULL,
    NULL
};

static const uint8_t ble_advertising_data_template[] = {
    0x02, GAP_ADTYPE_FLAGS,
    GAP_ADTYPE_FLAGS_GENERAL | GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED,
    0x03, GAP_ADTYPE_16BIT_COMPLETE,
    LO_UINT16(BLE_LIGHT_SERVICE_UUID), HI_UINT16(BLE_LIGHT_SERVICE_UUID),
    0x0C, GAP_ADTYPE_SERVICE_DATA,
    LO_UINT16(BLE_LIGHT_SERVICE_UUID), HI_UINT16(BLE_LIGHT_SERVICE_UUID),
    'A', 'I', 'L', 'I', 'G', 'H', 'T', 0x00, 0x00
};

static const uint8_t ble_scan_response_data_template[] = {
    0x0C, GAP_ADTYPE_LOCAL_NAME_COMPLETE,
    'A', 'I', 'L', 'I', 'G', 'H', 'T', '0', '0', '0', '0'
};

__HIGH_CODE
static uint32_t ble_rtc_clock_value(void) {
    uint32_t count;

    do {
        count = R32_RTC_CNT_LSI;
    } while(count != R32_RTC_CNT_LSI);

    return count;
}

__HIGH_CODE
static void ble_set_rtc_pending_irq(void) {
    PFIC_SetPendingIRQ(RTC_IRQn);
}

static bleClockConfig_t ble_make_clock_config(uint32_t frequency) {
    bleClockConfig_t config = {0};

    config.ClockAccuracy = BLE_LSI_CLOCK_ACCURACY_PPM;
    config.ClockFrequency = (uint16_t)frequency;
    config.ClockMaxCount = BLE_RTC_MAX_COUNT;
    config.getClockValue = ble_rtc_clock_value;
    config.SetPendingIRQ = ble_set_rtc_pending_irq;
    return config;
}

__INTERRUPT
__HIGH_CODE
void RTC_IRQHandler(void) {
    R8_RTC_FLAG_CTRL = RB_RTC_TMR_CLR | RB_RTC_TRIG_CLR;
}

static bStatus_t ble_time_init(void) {
    bleClockConfig_t clock_config;
    bStatus_t status;

    sys_safe_access_enable();
    R8_LSI_CONFIG |= RB_CLK_LSI_PON;
    sys_safe_access_disable();

    ble_lsi_frequency = RTC_InitClock(Count_2047);
    if(ble_lsi_frequency == 0) {
        return FAILURE;
    }
    RTC_InitTime(2021, 1, 28, 0, 0, 0);

    clock_config = ble_make_clock_config(ble_lsi_frequency);
    status = TMOS_TimerInit(&clock_config);
    if(status != SUCCESS) {
        return status;
    }

    sys_safe_access_enable();
    R8_RTC_MODE_CTRL |= RB_RTC_TRIG_EN;
    sys_safe_access_disable();
    PFIC_EnableIRQ(RTC_IRQn);
    return SUCCESS;
}

static void ble_library_status(uint8_t code, uint32_t status) {
    if((code == 0x85) && (status == 0x06) && (ble_task_id != INVALID_TASK_ID)) {
        tmos_set_event(ble_task_id, BLE_CALIBRATION_EVENT);
    }
}

static bStatus_t ble_set_advertising(uint8_t enabled) {
    return GAPRole_SetParameter(GAPROLE_ADVERT_ENABLED, sizeof(enabled), &enabled);
}

static uint8_t ble_read_state(void) {
    uint8_t state = 0xFF;

    if(GAPRole_GetParameter(GAPROLE_STATE, &state) != SUCCESS) {
        return 0xFF;
    }
    return state & GAPROLE_STATE_ADV_MASK;
}

static void ble_mark_disconnected(void) {
    uint32_t now = TMOS_GetSystemClock();

    ble_link_up = FALSE;
    ble_connection_handle = GAP_CONNHANDLE_INIT;
    ble_status_led_on = TRUE;
    ble_status_led_drawn = 0xFF;
    ble_status_led_tick = now;
    ble_link_down_samples = 0;
}

static void ble_calibrate_rf_if_idle(void) {
    if(ble_rf_calibration_pending && !ble_is_connected()) {
        BLE_RegInit();
        ble_rf_calibration_pending = FALSE;
    }
}

static void ble_link_service(void) {
    uint32_t now = TMOS_GetSystemClock();
    uint8_t state;

    if(!ble_is_connected() ||
       (uint32_t)(now - ble_link_poll_tick) < BLE_LINK_POLL_TICKS) {
        return;
    }

    ble_link_poll_tick = now;
    state = ble_read_state();
    if(state == 0xFF ||
       state == GAPROLE_CONNECTED ||
       state == GAPROLE_CONNECTED_ADV) {
        ble_link_down_samples = 0;
        return;
    }

    if(++ble_link_down_samples >= 3) {
        printf("[DBG] link lost while polling GAP state=%u; restarting advertising\r\n",
               (unsigned)state);
        ble_mark_disconnected();
        ble_calibrate_rf_if_idle();
        ble_set_advertising(TRUE);
    }
}

static void ble_state_changed(gapRole_States_t new_state, gapRoleEvent_t *event) {
    uint8_t opcode = (event != NULL) ? event->gap.opcode : 0xFF;
    uint8_t state = (uint8_t)(new_state & GAPROLE_STATE_ADV_MASK);

    if(opcode == GAP_LINK_TERMINATED_EVENT && event != NULL) {
        printf("[DBG] link terminated: handle=%u reason=0x%02X role_state=%u\r\n",
             (unsigned)event->linkTerminate.connectionHandle,
             (unsigned)event->linkTerminate.reason, (unsigned)state);
        ble_mark_disconnected();
        ble_calibrate_rf_if_idle();
        ble_set_advertising(TRUE);
        return;
    }

    if(opcode == GAP_LINK_PARAM_UPDATE_EVENT && event != NULL) {
        printf("[DBG] connection parameters: status=%u handle=%u interval=%u latency=%u timeout=%u\r\n",
             (unsigned)event->linkUpdate.status,
             (unsigned)event->linkUpdate.connectionHandle,
             (unsigned)event->linkUpdate.connInterval,
             (unsigned)event->linkUpdate.connLatency,
             (unsigned)event->linkUpdate.connTimeout);
    }

    if(opcode == GAP_PHY_UPDATE_EVENT && event != NULL) {
        printf("[DBG] PHY update: status=%u tx=%u rx=%u\r\n",
             (unsigned)event->linkPhyUpdate.status,
             (unsigned)event->linkPhyUpdate.connTxPHYS,
             (unsigned)event->linkPhyUpdate.connRxPHYS);
    }

    if(ble_is_connected() &&
       state != GAPROLE_CONNECTED &&
       state != GAPROLE_CONNECTED_ADV) {
        ble_mark_disconnected();
        ble_calibrate_rf_if_idle();
        ble_set_advertising(TRUE);
    }

    switch(state) {
        case GAPROLE_STARTED: {
            uint8_t address[6];
            if(GAPRole_GetParameter(GAPROLE_BD_ADDR, address) == SUCCESS) {
                GAP_ConfigDeviceAddr(ADDRTYPE_STATIC, address);
            }
            break;
        }

        case GAPROLE_CONNECTED:
        case GAPROLE_CONNECTED_ADV:
            if(opcode == GAP_LINK_ESTABLISHED_EVENT) {
                uint16_t new_handle = event->linkCmpl.connectionHandle;

                printf("[DBG] link established: handle=%u interval=%u latency=%u timeout=%u accuracy=%u\r\n",
                     (unsigned)new_handle,
                     (unsigned)event->linkCmpl.connInterval,
                     (unsigned)event->linkCmpl.connLatency,
                     (unsigned)event->linkCmpl.connTimeout,
                     (unsigned)event->linkCmpl.clockAccuracy);
                if(ble_connection_handle == GAP_CONNHANDLE_INIT ||
                   ble_connection_handle == new_handle) {
                    ble_link_up = TRUE;
                    ble_connection_handle = new_handle;
                    ble_link_poll_tick = TMOS_GetSystemClock();
                    ble_link_down_samples = 0;
                    ble_status_led_drawn = 0xFF;
                    ble_gatt_clear_leds();
                    printf("[DBG] connection accepted; LED state cleared\r\n");
                } else {
                    printf("[DBG] rejecting unexpected connection handle=%u (active=%u)\r\n",
                           (unsigned)new_handle,
                           (unsigned)ble_connection_handle);
                    GAPRole_TerminateLink(new_handle);
                }
            }
            break;

        default:
            break;
    }
}

static tmosEvents ble_process_event(tmosTaskID task_id, tmosEvents events) {
    if(events & SYS_EVENT_MSG) {
        uint8_t *message = tmos_msg_receive(task_id);

        if(message != NULL) {
            tmos_msg_deallocate(message);
        }
        return events ^ SYS_EVENT_MSG;
    }

    if(events & BLE_CALIBRATION_EVENT) {
        if(ble_is_connected()) {
            ble_rf_calibration_pending = TRUE;
        } else {
            uint32_t calibrated_frequency = RTC_InitClock(Count_2047);
            if(calibrated_frequency == 0) {
                printf("[DBG] LSI recalibration failed\r\n");
            } else {
                bStatus_t status;
                bleClockConfig_t clock_config = ble_make_clock_config(calibrated_frequency);
                status = TMOS_TimerSet(&clock_config);
                if(status != SUCCESS) {
                    printf("[DBG] BLE clock update failed: status=%u\r\n",
                           (unsigned)status);
                } else {
                    ble_lsi_frequency = calibrated_frequency;
                }
            }
            BLE_RegInit();
        }
        tmos_start_task(task_id, BLE_CALIBRATION_EVENT,
                        MS1_TO_SYSTEM_TIME(BLE_CALIBRATION_PERIOD_MS));
        return events ^ BLE_CALIBRATION_EVENT;
    }

    return 0;
}

uint8_t ble_init(void) {
    bStatus_t status;
    bleConfig_t config;
    uint8_t address[6];
    uint8_t advertising_enabled = TRUE;
    uint8_t pairing_mode = GAPBOND_PAIRING_MODE_NO_PAIRING;
    uint8_t bonding_enabled = FALSE;
    uint16_t advertising_interval = 80;
    uint16_t minimum_connection_interval = 6;
    uint16_t maximum_connection_interval = 100;
    uint8_t advertising_data[sizeof(ble_advertising_data_template)];
    uint8_t scan_response_data[sizeof(ble_scan_response_data_template)];
    static const uint8_t hex_digits[] = "0123456789ABCDEF";
    uint8_t *device_name = &scan_response_data[2];

    if(tmos_memcmp(VER_LIB, VER_FILE, strlen((const char *)VER_FILE)) == FALSE) {
        printf("[DBG] BLE library version mismatch\r\n");
        return FAILURE;
    }

    FlashUnlock();
    if(__SysTick_Config(SysTick_LOAD_RELOAD_Msk) != 0) {
        printf("[DBG] SysTick configuration failed\r\n");
        return FAILURE;
    }
    sys_safe_access_enable();
    R32_MISC_CTRL = (R32_MISC_CTRL & ~(0x3FUL << 24)) | (0x0EUL << 24);
    sys_safe_access_disable();
    g_LLE_IRQLibHandlerLocation = (uint32_t)LLE_IRQLibHandler;
    PFIC_SetPriority(BLEL_IRQn, 0xF0);

    tmos_memset(&config, 0, sizeof(config));
    config.MEMAddr = (uint32_t)ble_mem_buf;
    config.MEMLen = BLE_MEMHEAP_SIZE;
    config.BufMaxLen = BLE_BUFFER_MAX_LEN;
    config.BufNumber = BLE_BUFFER_COUNT;
    config.TxNumEvent = BLE_TX_NUM_EVENT;
    config.TxPower = LL_TX_PWR_7_DBM;
    config.WindowWidening = 120;
    config.srandCB = SYS_GetSysTickCnt;
    config.staCB = ble_library_status;
    GetMACAddress(address);
    tmos_memcpy(config.MacAddr, address, sizeof(address));

    tmos_memcpy(advertising_data, ble_advertising_data_template,
                sizeof(advertising_data));
    tmos_memcpy(scan_response_data, ble_scan_response_data_template,
                sizeof(scan_response_data));
    device_name[7] = hex_digits[address[1] >> 4];
    device_name[8] = hex_digits[address[1] & 0x0F];
    device_name[9] = hex_digits[address[0] >> 4];
    device_name[10] = hex_digits[address[0] & 0x0F];
    advertising_data[18] = address[1];
    advertising_data[19] = address[0];

    printf("[DBG] BLE init: address=%02X:%02X:%02X:%02X:%02X:%02X tx_power=%u dBm\r\n",
           address[5], address[4], address[3], address[2], address[1], address[0],
           (unsigned)config.TxPower);
    status = BLE_LibInit(&config);
    if(status != SUCCESS) {
        printf("[DBG] BLE_LibInit failed: status=%u\r\n", (unsigned)status);
        return status;
    }

    /*
     * 7 dBm 需要把 RF LDO 电压升到 7 档，否则发射欠压会导致丢包/断链
     * （与官方 HAL/MCU.c CH57x_BLEInit 一致）。
     */
    sys_safe_access_enable();
    if(config.TxPower > LL_TX_PWR_6_DBM) {
        R32_MISC_CTRL |= (7UL << 6);
    } else {
        R32_MISC_CTRL = (R32_MISC_CTRL & ~(7UL << 6)) | (5UL << 6);
    }
    sys_safe_access_disable();

    status = ble_time_init();
    if(status != SUCCESS) {
        printf("[DBG] BLE clock initialization failed: status=%u\r\n",
               (unsigned)status);
        return status;
    }
    ble_task_id = TMOS_ProcessEventRegister(ble_process_event);
    if(ble_task_id == INVALID_TASK_ID) {
        printf("[DBG] TMOS event registration failed\r\n");
        return FAILURE;
    }

    status = GAPRole_PeripheralInit();
    if(status != SUCCESS) {
        printf("[DBG] GAP peripheral initialization failed: status=%u\r\n",
               (unsigned)status);
        return status;
    }

    status = GGS_AddService(GATT_ALL_SERVICES);
    if(status == SUCCESS) {
        status = GATTServApp_AddService(GATT_ALL_SERVICES);
    }
    if(status == SUCCESS) {
        status = ble_gatt_init();
    }
    if(status == SUCCESS) {
        status = GGS_SetParameter(GGS_DEVICE_NAME_ATT, sizeof(scan_response_data) - 2,
                                  device_name);
    }
    if(status != SUCCESS) {
        printf("[DBG] GATT service initialization failed: status=%u\r\n",
               (unsigned)status);
        return status;
    }

    status = GAPBondMgr_SetParameter(GAPBOND_PERI_PAIRING_MODE,
                                     sizeof(pairing_mode), &pairing_mode);
    if(status == SUCCESS) {
        status = GAPBondMgr_SetParameter(GAPBOND_PERI_BONDING_ENABLED,
                                         sizeof(bonding_enabled), &bonding_enabled);
    }
    if(status == SUCCESS) {
        status = GAPRole_SetParameter(GAPROLE_ADVERT_ENABLED,
                                      sizeof(advertising_enabled), &advertising_enabled);
    }
    if(status == SUCCESS) {
        status = GAPRole_SetParameter(GAPROLE_ADVERT_DATA,
                                      sizeof(advertising_data), advertising_data);
    }
    if(status == SUCCESS) {
        status = GAPRole_SetParameter(GAPROLE_SCAN_RSP_DATA,
                                      sizeof(scan_response_data), scan_response_data);
    }
    if(status == SUCCESS) {
        status = GAPRole_SetParameter(GAPROLE_MIN_CONN_INTERVAL,
                                      sizeof(minimum_connection_interval),
                                      &minimum_connection_interval);
    }
    if(status == SUCCESS) {
        status = GAPRole_SetParameter(GAPROLE_MAX_CONN_INTERVAL,
                                      sizeof(maximum_connection_interval),
                                      &maximum_connection_interval);
    }
    if(status == SUCCESS) {
        status = GAPRole_SetParameter(GAPROLE_PHY_TX_SUPPORTED,
                                      sizeof(ble_phy_1m), &ble_phy_1m);
    }
    if(status == SUCCESS) {
        status = GAPRole_SetParameter(GAPROLE_PHY_RX_SUPPORTED,
                                      sizeof(ble_phy_1m), &ble_phy_1m);
    }
    if(status != SUCCESS) {
        printf("[DBG] BLE role parameter configuration failed: status=%u\r\n",
               (unsigned)status);
        return status;
    }

    status = GAP_SetParamValue(TGAP_DISC_ADV_INT_MIN, advertising_interval);
    if(status == SUCCESS) {
        status = GAP_SetParamValue(TGAP_DISC_ADV_INT_MAX, advertising_interval);
    }
    if(status != SUCCESS) {
        printf("[DBG] advertising interval configuration failed: status=%u\r\n",
               (unsigned)status);
        return status;
    }

    status = GAPRole_PeripheralStartDevice(ble_task_id, &ble_bond_callbacks,
                                           &ble_role_callbacks);
    if(status != SUCCESS) {
        printf("[DBG] BLE advertising start failed: status=%u\r\n",
               (unsigned)status);
        return status;
    }

    printf("[DBG] BLE advertising started: name=%.*s interval=%u\r\n",
           (int)(sizeof(scan_response_data) - 2), (char *)device_name,
           (unsigned)advertising_interval);
    ble_status_led_on = TRUE;
    ble_status_led_drawn = 0xFF;
    ble_status_led_tick = TMOS_GetSystemClock();
    tmos_start_task(ble_task_id, BLE_CALIBRATION_EVENT, BLE_CALIBRATION_DELAY);
    return SUCCESS;
}

void ble_process(void) {
    uint32_t now;

    TMOS_SystemProcess();
    ble_gatt_process();
    ble_link_service();

    if(ble_is_connected()) {
        return;
    }

    now = TMOS_GetSystemClock();
    if((uint32_t)(now - ble_status_led_tick) >= MS1_TO_SYSTEM_TIME(BLE_STATUS_LED_TICK_MS)) {
        ble_status_led_on = !ble_status_led_on;
        ble_status_led_tick = now;
    }

    if(ble_status_led_drawn != (ble_status_led_on ? 1 : 0)) {
        ws2812_fill(0, 0, ble_status_led_on ? 255 : 0);
        ws2812_show();
        ble_status_led_drawn = ble_status_led_on ? 1 : 0;
    }
}
