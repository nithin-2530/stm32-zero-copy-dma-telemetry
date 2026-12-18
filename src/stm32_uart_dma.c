#include "stm32_uart_dma.h"
#include "stm32f4_regs.h"

#include <string.h>

static void uart_dma_rx_sync(uart_dma_ctx_t *ctx) {
    uint32_t ndtr = DMA2_Stream2->NDTR & 0xFFFFU;
    if (ndtr > UART_RX_DMA_BUF_SZ) {
        ndtr = UART_RX_DMA_BUF_SZ;
    }

    uint16_t pos = (uint16_t)(UART_RX_DMA_BUF_SZ - ndtr);
    if (pos >= UART_RX_DMA_BUF_SZ) {
        pos = 0U;
    }

    uint16_t old_pos = ctx->rx_dma_last_pos;
    if (pos == old_pos) {
        return;
    }

    if (pos > old_pos) {
        size_t len = (size_t)(pos - old_pos);
        size_t wrote = spsc_write(&ctx->rx_ring, &ctx->rx_dma_buf[old_pos], len);
        if (wrote < len) {
            ctx->rx_overruns += (uint32_t)(len - wrote);
        }
    } else {
        size_t tail_len = (size_t)(UART_RX_DMA_BUF_SZ - old_pos);
        size_t w1 = spsc_write(&ctx->rx_ring, &ctx->rx_dma_buf[old_pos], tail_len);
        if (w1 < tail_len) {
            ctx->rx_overruns += (uint32_t)(tail_len - w1);
        }
        if (pos > 0U) {
            size_t w2 = spsc_write(&ctx->rx_ring, &ctx->rx_dma_buf[0], pos);
            if (w2 < pos) {
                ctx->rx_overruns += (uint32_t)(pos - w2);
            }
        }
    }

    ctx->rx_dma_last_pos = pos;
}

static void uart_dma_kick_tx_locked(uart_dma_ctx_t *ctx) {
    uint32_t       avail = 0U;
    const uint8_t *ptr   = zc_bip_peek(&ctx->tx_bip, &avail);
    if (!ptr || avail == 0U) {
        ctx->tx_dma_busy   = 0U;
        ctx->tx_active_len = 0U;
        return;
    }

    if (avail > 0xFFFFU) {
        avail = 0xFFFFU;
    }

    DMA2->HIFCR        = DMA_HIFCR_ALL7;
    DMA2_Stream7->CR  &= ~DMA_SxCR_EN;
    DMA2_Stream7->M0AR = (fw_reg_addr_t)(uintptr_t)ptr;
    DMA2_Stream7->NDTR = avail;
    ctx->tx_active_len = avail;
    ctx->tx_dma_busy   = 1U;
    fw_dmb();
    DMA2_Stream7->CR  |= DMA_SxCR_EN;
}

void uart_dma_init(uart_dma_ctx_t *ctx, uint32_t apb2_hz, uint32_t baud) {
    memset(ctx, 0, sizeof(*ctx));
    spsc_init(&ctx->rx_ring, ctx->rx_ring_mem, UART_RX_RING_CAP);
    zc_bip_init(&ctx->tx_bip, ctx->tx_arena_mem, UART_TX_ARENA_CAP);

    RCC->AHB1ENR |= RCC_AHB1ENR_DMA2EN;
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;

    USART1->CR1 = 0U;
    USART1->CR2 = 0U;
    USART1->CR3 = 0U;
    if (baud > 0U) {
        USART1->BRR = (apb2_hz + (baud / 2U)) / baud;
    }

    /* Configure circular RX DMA on DMA2 Stream 2 Channel 4 */
    DMA2_Stream2->CR   = 0U;
    DMA2->LIFCR        = DMA_LIFCR_ALL2;
    DMA2_Stream2->PAR  = (fw_reg_addr_t)(uintptr_t)&USART1->DR;
    DMA2_Stream2->M0AR = (fw_reg_addr_t)(uintptr_t)ctx->rx_dma_buf;
    DMA2_Stream2->NDTR = UART_RX_DMA_BUF_SZ;
    DMA2_Stream2->FCR  = 0U;
    DMA2_Stream2->CR   = DMA_SxCR_CHSEL_4 | DMA_SxCR_MINC | DMA_SxCR_CIRC |
                         DMA_SxCR_HTIE | DMA_SxCR_TCIE | DMA_SxCR_TEIE;
    DMA2_Stream2->CR  |= DMA_SxCR_EN;

    /* Prepare TX DMA on DMA2 Stream 7 Channel 4 (enabled lazily on commit) */
    DMA2_Stream7->CR   = 0U;
    DMA2->HIFCR        = DMA_HIFCR_ALL7;
    DMA2_Stream7->PAR  = (fw_reg_addr_t)(uintptr_t)&USART1->DR;
    DMA2_Stream7->FCR  = 0U;
    DMA2_Stream7->CR   = DMA_SxCR_CHSEL_4 | DMA_SxCR_DIR_M2P | DMA_SxCR_MINC |
                         DMA_SxCR_TCIE | DMA_SxCR_TEIE;

    USART1->CR3 = USART_CR3_DMAR | USART_CR3_DMAT;
    USART1->CR1 = USART_CR1_IDLEIE | USART_CR1_RE | USART_CR1_TE | USART_CR1_UE;
}

void dma2_stream2_irq_handler(uart_dma_ctx_t *ctx) {
    uint32_t lisr = DMA2->LISR;
    if (lisr & DMA_LISR_HTIF2) {
        DMA2->LIFCR = DMA_LIFCR_CHTIF2;
        ctx->ht_irqs++;
    }
    if (lisr & DMA_LISR_TCIF2) {
        DMA2->LIFCR = DMA_LIFCR_CTCIF2;
        ctx->tc_irqs++;
    }
    uart_dma_rx_sync(ctx);
}

void usart1_irq_handler(uart_dma_ctx_t *ctx) {
    uint32_t sr = USART1->SR;
    if (sr & (USART_SR_IDLE | USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)) {
        /* RM0383: reading SR followed by DR clears IDLE and sticky line errors. */
        volatile uint32_t dr = USART1->DR;
        (void)dr;

        if (sr & (USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)) {
            ctx->uart_line_errors++;
        }
        if (sr & USART_SR_IDLE) {
            ctx->idle_irqs++;
        }
        uart_dma_rx_sync(ctx);
    }
}

void dma2_stream7_irq_handler(uart_dma_ctx_t *ctx) {
    uint32_t hisr = DMA2->HISR;
    if (hisr & DMA_HISR_TCIF7) {
        DMA2->HIFCR = DMA_HIFCR_CTCIF7;
        ctx->tx_dma_irqs++;

        uint32_t done_len = ctx->tx_active_len;
        if (done_len > 0U) {
            uint32_t avail = 0U;
            const uint8_t *ptr = zc_bip_peek(&ctx->tx_bip, &avail);
            if (ptr && avail >= done_len) {
                /* Each COBS frame on the wire carries exactly one 0x00 delimiter. */
                for (uint32_t i = 0U; i < done_len; ++i) {
                    if (ptr[i] == 0x00U) {
                        ctx->tx_frames_sent++;
                    }
                }
            }
            ctx->tx_bytes_sent += done_len;
            zc_bip_release(&ctx->tx_bip, done_len);
        }

        DMA2_Stream7->CR &= ~DMA_SxCR_EN;
        uart_dma_kick_tx_locked(ctx);
    }
}

int uart_dma_send_telemetry(
    uart_dma_ctx_t *ctx,
    uint8_t         type,
    uint8_t         flags,
    uint16_t        seq,
    const uint8_t  *payload,
    uint16_t        payload_len
) {
    if (!ctx || payload_len > TLM_MAX_PAYLOAD) {
        return -1;
    }

    uint8_t *slot = zc_bip_reserve(&ctx->tx_bip, TLM_MAX_WIRE);
    if (!slot) {
        return -2;
    }

    size_t wire_len = tlm_packet_encode_wire(
        type, flags, seq, payload, payload_len, slot, TLM_MAX_WIRE
    );
    if (wire_len == 0U) {
        zc_bip_commit(&ctx->tx_bip, 0U);
        return -1;
    }

    zc_bip_commit(&ctx->tx_bip, (uint32_t)wire_len);
    ctx->tx_frames_queued++;

    uint32_t key = fw_irq_save();
    if (!ctx->tx_dma_busy) {
        uart_dma_kick_tx_locked(ctx);
    }
    fw_irq_restore(key);

    return (int)wire_len;
}

static void process_completed_frame(
    uart_dma_ctx_t     *ctx,
    const uint8_t      *frame,
    size_t              frame_len,
    uart_rx_frame_cb_t  cb,
    void               *user,
    size_t             *delivered_count
) {
    if (ctx->rx_frame_drop) {
        ctx->rx_frame_drop = 0U;
        ctx->rx_frame_len  = 0U;
        ctx->cobs_errors++;
        return;
    }

    if (frame_len == 0U) {
        /* Empty back-to-back 0x00 delimiter: stay synced without faulting. */
        return;
    }

    tlm_packet_t pkt;
    int rc = tlm_packet_decode_wire(frame, frame_len, &pkt);
    if (rc == 0) {
        ctx->rx_frames++;
        (*delivered_count)++;
        if (cb) {
            cb(&pkt, user);
        }
    } else if (rc == -1) {
        ctx->cobs_errors++;
    } else {
        ctx->crc_errors++;
    }
}

size_t uart_dma_poll_rx(uart_dma_ctx_t *ctx, uart_rx_frame_cb_t cb, void *user) {
    if (!ctx) {
        return 0U;
    }

    size_t delivered = 0U;
    const uint8_t *ptr = NULL;
    size_t avail = 0U;

    while ((avail = spsc_peek_contiguous(&ctx->rx_ring, &ptr)) > 0U) {
        const uint8_t *zero = (const uint8_t *)memchr(ptr, 0x00, avail);
        if (!zero) {
            if (!ctx->rx_frame_drop) {
                if ((size_t)ctx->rx_frame_len + avail <= UART_RX_FRAME_BUF_SZ) {
                    memcpy(&ctx->rx_frame_buf[ctx->rx_frame_len], ptr, avail);
                    ctx->rx_frame_len += (uint16_t)avail;
                } else {
                    ctx->rx_frame_drop = 1U;
                    ctx->rx_frame_len  = 0U;
                }
            }
            spsc_consume(&ctx->rx_ring, avail);
            continue;
        }

        size_t chunk_len = (size_t)(zero - ptr);
        if (ctx->rx_frame_len == 0U && !ctx->rx_frame_drop) {
            /* Zero-copy fast path: entire COBS frame lies contiguously in the ring. */
            process_completed_frame(ctx, ptr, chunk_len, cb, user, &delivered);
        } else {
            if (!ctx->rx_frame_drop) {
                if ((size_t)ctx->rx_frame_len + chunk_len <= UART_RX_FRAME_BUF_SZ) {
                    if (chunk_len > 0U) {
                        memcpy(&ctx->rx_frame_buf[ctx->rx_frame_len], ptr, chunk_len);
                        ctx->rx_frame_len += (uint16_t)chunk_len;
                    }
                    process_completed_frame(
                        ctx, ctx->rx_frame_buf, ctx->rx_frame_len, cb, user, &delivered
                    );
                } else {
                    ctx->rx_frame_drop = 1U;
                    process_completed_frame(ctx, NULL, 0U, cb, user, &delivered);
                }
            } else {
                process_completed_frame(ctx, NULL, 0U, cb, user, &delivered);
            }
            ctx->rx_frame_len = 0U;
        }

        spsc_consume(&ctx->rx_ring, chunk_len + 1U);
    }

    return delivered;
}
