#include <string.h>

#include "CH57x_common.h"
#include "ws2812.h"

#define WS2812_PIN                  GPIO_Pin_7
#define WS2812_SPI_CLOCK_DIV        40U
#define WS2812_RESET_US             500UL
#define WS2812_RESET_LOOP_NS        180UL
#define WS2812_RESET_LOOPS          ((WS2812_RESET_US * 1000UL) / WS2812_RESET_LOOP_NS)
#define WS2812_ENCODED_BYTES_PER_LED 9U

#define WS2812_SPI_ZERO             0x4U
#define WS2812_SPI_ONE              0x6U

#define NOP1()                      __asm__ volatile ("nop")
#define NOP2()                      do { NOP1(); NOP1(); } while(0)
#define NOP4()                      do { NOP2(); NOP2(); } while(0)
#define NOP8()                      do { NOP4(); NOP4(); } while(0)
#define NOP16()                     do { NOP8(); NOP8(); } while(0)

static uint8_t ws2812_encoded_buf[WS2812_LED_NUM * WS2812_ENCODED_BYTES_PER_LED]
    __attribute__((aligned(4)));
static uint8_t ws2812_dma_buf[WS2812_LED_NUM * WS2812_ENCODED_BYTES_PER_LED]
    __attribute__((aligned(4)));
static uint8_t ws2812_buffer_initialized;

/* Upper bound (~20 ms) so a stalled SPI DMA can never freeze the BLE link layer. */
#define WS2812_DMA_GUARD          2000000UL
/* The DMA read phase must stay inside the interrupt-off window (it shares the
 * DMA engine with the radio), so it gets a tight ~2 ms bound instead. */
#define WS2812_XFER_GUARD         200000UL

static void ws2812_encode_byte(uint8_t value, uint8_t *output) {
    uint32_t packed = 0;
    uint8_t packed_bits = 0;
    uint8_t output_index = 0;
    uint8_t mask;

    for(mask = 0x80; mask != 0; mask >>= 1) {
        packed = (packed << 3) | ((value & mask) ? WS2812_SPI_ONE : WS2812_SPI_ZERO);
        packed_bits += 3;

        if(packed_bits >= 8) {
            packed_bits -= 8;
            output[output_index++] = (uint8_t)(packed >> packed_bits);
            packed &= (1UL << packed_bits) - 1UL;
        }
    }
}

static void ws2812_initialize_buffer(void) {
    uint16_t led;

    if(ws2812_buffer_initialized) {
        return;
    }

    for(led = 0; led < WS2812_LED_NUM; led++) {
        uint8_t *output = &ws2812_encoded_buf[led * WS2812_ENCODED_BYTES_PER_LED];
        ws2812_encode_byte(0, output);
        ws2812_encode_byte(0, output + 3);
        ws2812_encode_byte(0, output + 6);
    }
    ws2812_buffer_initialized = 1;
}

void ws2812_init(void) {
    GPIOA_ResetBits(WS2812_PIN);
    GPIOA_ModeCfg(WS2812_PIN, GPIO_ModeOut_PP_20mA);
    GPIOADigitalCfg(ENABLE, (uint16_t)WS2812_PIN);

    SPI_MasterDefInit();
    SPI_DataMode(Mode0_HighBitINFront);
    SPI_CLKCfg(WS2812_SPI_CLOCK_DIV);
}

void ws2812_set_color(uint16_t index, uint8_t r, uint8_t g, uint8_t b) {
    if(index >= WS2812_LED_NUM) {
        return;
    }

    ws2812_initialize_buffer();
    {
        uint8_t *output = &ws2812_encoded_buf[index * WS2812_ENCODED_BYTES_PER_LED];
        ws2812_encode_byte(g, output);
        ws2812_encode_byte(r, output + 3);
        ws2812_encode_byte(b, output + 6);
    }
}

void ws2812_fill(uint8_t r, uint8_t g, uint8_t b) {
    uint16_t index;

    for(index = 0; index < WS2812_LED_NUM; index++) {
        uint8_t *output = &ws2812_encoded_buf[index * WS2812_ENCODED_BYTES_PER_LED];
        ws2812_encode_byte(g, output);
        ws2812_encode_byte(r, output + 3);
        ws2812_encode_byte(b, output + 6);
    }
    ws2812_buffer_initialized = 1;
}

static void ws2812_dma_start(const uint8_t *buffer, uint16_t length) {
    R8_SPI_CTRL_MOD &= ~RB_SPI_FIFO_DIR;
    R16_SPI_DMA_BEG = (uint16_t)(uint32_t)buffer;
    R16_SPI_DMA_END = (uint16_t)(uint32_t)(buffer + length);
    R16_SPI_TOTAL_CNT = length;
    R8_SPI_INT_FLAG = RB_SPI_IF_CNT_END | RB_SPI_IF_DMA_END;
    R8_SPI_CTRL_CFG |= RB_SPI_DMA_ENABLE;
}

void ws2812_show(void) {
    uint32_t reset_count;
    uint32_t guard;
    uint32_t irq_state;

    ws2812_initialize_buffer();

    /*
     * The DMA read phase has to run with interrupts masked because the SPI DMA
     * shares the DMA engine with the radio; it is bounded so a stalled transfer
     * can never wedge the link layer. Only the FIFO drain is awaited with
     * interrupts enabled.
     */
    irq_state = __risc_v_disable_irq();
    memcpy(ws2812_dma_buf, ws2812_encoded_buf, sizeof(ws2812_dma_buf));
    ws2812_dma_start(ws2812_dma_buf, (uint16_t)sizeof(ws2812_dma_buf));
    guard = WS2812_XFER_GUARD;
    while(!(R8_SPI_INT_FLAG & RB_SPI_IF_CNT_END) && --guard) {
    }
    R8_SPI_CTRL_CFG &= ~RB_SPI_DMA_ENABLE;
    __risc_v_enable_irq(irq_state);

    guard = WS2812_DMA_GUARD;
    while(!(R8_SPI_INT_FLAG & RB_SPI_FREE) && --guard) {
    }

    GPIOA_ResetBits(WS2812_PIN);

    reset_count = WS2812_RESET_LOOPS;
    while(reset_count--) {
        NOP16();
    }
}
