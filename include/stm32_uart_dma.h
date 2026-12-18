#ifndef STM32_UART_DMA_H
#define STM32_UART_DMA_H

#include <stddef.h>
#include <stdint.h>
#include "cobs_crc16.h"
#include "zc_spsc_ring.h"

#define UART_RX_DMA_BUF_SZ   256U
#define UART_RX_RING_CAP     2048U
#define UART_TX_ARENA_CAP    2048U
#define UART_RX_FRAME_BUF_SZ (TLM_MAX_WIRE + 16U)

typedef void (*uart_rx_frame_cb_t)(const tlm_packet_t *pkt, void *user);

typedef struct {
    /* DMA circular RX target buffer + SPSC byte ring */
    uint8_t       rx_dma_buf[UART_RX_DMA_BUF_SZ];
    uint16_t      rx_dma_last_pos;
    uint8_t       rx_ring_mem[UART_RX_RING_CAP];
    spsc_ring_t   rx_ring;

    /* Partial COBS accumulator for main-loop zero-copy peeking */
    uint8_t       rx_frame_buf[UART_RX_FRAME_BUF_SZ];
    uint16_t      rx_frame_len;
    uint8_t       rx_frame_drop;

    /* Zero-copy Bip-Buffer TX arena + active DMA burst tracking */
    uint8_t        tx_arena_mem[UART_TX_ARENA_CAP];
    zc_bip_arena_t tx_bip;
    volatile uint32_t tx_dma_busy;
    volatile uint32_t tx_active_len;

    /* Diagnostics and IRQ counters */
    volatile uint32_t rx_frames;
    volatile uint32_t tx_frames_queued;
    volatile uint32_t tx_frames_sent;
    volatile uint32_t tx_bytes_sent;
    volatile uint32_t tx_dma_irqs;
    volatile uint32_t crc_errors;
    volatile uint32_t cobs_errors;
    volatile uint32_t rx_overruns;
    volatile uint32_t uart_line_errors;
    volatile uint32_t ht_irqs;
    volatile uint32_t tc_irqs;
    volatile uint32_t idle_irqs;
} uart_dma_ctx_t;

void uart_dma_init(uart_dma_ctx_t *ctx, uint32_t apb2_hz, uint32_t baud);

/* Called from DMA2 Stream 2 (HT/TC) and USART1 (IDLE) ISRs */
void dma2_stream2_irq_handler(uart_dma_ctx_t *ctx);
void usart1_irq_handler(uart_dma_ctx_t *ctx);
void dma2_stream7_irq_handler(uart_dma_ctx_t *ctx);

/* Zero-copy TX: reserves Bip-Buffer slice, encodes COBS+CRC16 in-place, kicks DMA. */
int uart_dma_send_telemetry(
    uart_dma_ctx_t *ctx,
    uint8_t         type,
    uint8_t         flags,
    uint16_t        seq,
    const uint8_t  *payload,
    uint16_t        payload_len
);

/* Drains RX SPSC ring, validates COBS + CRC16, invokes cb per valid packet. */
size_t uart_dma_poll_rx(uart_dma_ctx_t *ctx, uart_rx_frame_cb_t cb, void *user);

#endif /* STM32_UART_DMA_H */
