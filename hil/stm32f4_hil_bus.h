#ifndef STM32F4_HIL_BUS_H
#define STM32F4_HIL_BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "stm32_uart_dma.h"

void hil_bus_reset(void);
void hil_dwt_advance(uint32_t cycles);

/* Simulates RX bytes arriving on USART1, triggering DMA2_Stream2 HT/TC and IDLE IRQs. */
void hil_rx_wire_inject(
    uart_dma_ctx_t *ctx,
    const uint8_t  *bytes,
    size_t          len,
    bool            fire_idle
);

/* Drains all pending DMA2_Stream7 TX transfers into wire_out, triggering TC7 ISRs. */
size_t hil_tx_wire_drain(uart_dma_ctx_t *ctx, uint8_t *wire_out, size_t wire_cap);

bool hil_iwdg_consume_kick(void);

#endif /* STM32F4_HIL_BUS_H */
