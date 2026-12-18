#include "stm32f4_hil_bus.h"
#include "stm32f4_regs.h"

#include <string.h>

RCC_TypeDef        hil_rcc_regs;
DMA_TypeDef        hil_dma2_regs;
DMA_Stream_TypeDef hil_dma2_s2_regs;
DMA_Stream_TypeDef hil_dma2_s7_regs;
USART_TypeDef      hil_usart1_regs;
SPI_TypeDef        hil_spi3_regs;
IWDG_TypeDef       hil_iwdg_regs;
DWT_TypeDef        hil_dwt_regs;

void hil_bus_reset(void) {
    memset(&hil_rcc_regs, 0, sizeof(hil_rcc_regs));
    memset(&hil_dma2_regs, 0, sizeof(hil_dma2_regs));
    memset(&hil_dma2_s2_regs, 0, sizeof(hil_dma2_s2_regs));
    memset(&hil_dma2_s7_regs, 0, sizeof(hil_dma2_s7_regs));
    memset(&hil_usart1_regs, 0, sizeof(hil_usart1_regs));
    memset(&hil_spi3_regs, 0, sizeof(hil_spi3_regs));
    memset(&hil_iwdg_regs, 0, sizeof(hil_iwdg_regs));
    memset(&hil_dwt_regs, 0, sizeof(hil_dwt_regs));

    /* Hardware reset state: SPI TXE=1 and USART TXE=1 */
    hil_spi3_regs.SR   = SPI_SR_TXE;
    hil_usart1_regs.SR = USART_SR_TXE | USART_SR_TC;
}

void hil_dwt_advance(uint32_t cycles) {
    if (hil_dwt_regs.CTRL & DWT_CTRL_CYCCNTENA) {
        hil_dwt_regs.CYCCNT += cycles;
    }
}

void hil_rx_wire_inject(
    uart_dma_ctx_t *ctx,
    const uint8_t  *bytes,
    size_t          len,
    bool            fire_idle
) {
    if (!ctx || (!bytes && len > 0U)) {
        return;
    }
    if ((USART1->CR1 & (USART_CR1_UE | USART_CR1_RE)) != (USART_CR1_UE | USART_CR1_RE)) {
        return;
    }
    if ((USART1->CR3 & USART_CR3_DMAR) == 0U || (DMA2_Stream2->CR & DMA_SxCR_EN) == 0U) {
        return;
    }

    uint8_t *dma_buf = (uint8_t *)DMA2_Stream2->M0AR;
    for (size_t i = 0U; i < len; ++i) {
        uint32_t ndtr = DMA2_Stream2->NDTR;
        if (ndtr == 0U || ndtr > UART_RX_DMA_BUF_SZ) {
            ndtr = UART_RX_DMA_BUF_SZ;
        }

        uint32_t idx = UART_RX_DMA_BUF_SZ - ndtr;
        dma_buf[idx] = bytes[i];
        ndtr--;

        if (ndtr == (UART_RX_DMA_BUF_SZ / 2U)) {
            DMA2_Stream2->NDTR = ndtr;
            DMA2->LISR |= DMA_LISR_HTIF2;
            if (DMA2_Stream2->CR & DMA_SxCR_HTIE) {
                dma2_stream2_irq_handler(ctx);
            }
        } else if (ndtr == 0U) {
            DMA2_Stream2->NDTR = UART_RX_DMA_BUF_SZ;
            DMA2->LISR |= DMA_LISR_TCIF2;
            if (DMA2_Stream2->CR & DMA_SxCR_TCIE) {
                dma2_stream2_irq_handler(ctx);
            }
        } else {
            DMA2_Stream2->NDTR = ndtr;
        }
    }

    if (fire_idle) {
        USART1->SR |= USART_SR_IDLE;
        if (USART1->CR1 & USART_CR1_IDLEIE) {
            usart1_irq_handler(ctx);
        }
        /* SR+DR read in usart1_irq_handler clears IDLE in hardware. */
        USART1->SR &= ~USART_SR_IDLE;
    }
}

size_t hil_tx_wire_drain(uart_dma_ctx_t *ctx, uint8_t *wire_out, size_t wire_cap) {
    if (!ctx || !wire_out) {
        return 0U;
    }
    if ((USART1->CR3 & USART_CR3_DMAT) == 0U) {
        return 0U;
    }

    size_t total = 0U;
    while ((DMA2_Stream7->CR & DMA_SxCR_EN) && DMA2_Stream7->NDTR > 0U) {
        const uint8_t *src = (const uint8_t *)DMA2_Stream7->M0AR;
        uint32_t       n   = DMA2_Stream7->NDTR;
        if (total + n > wire_cap) {
            break;
        }
        memcpy(wire_out + total, src, n);
        total += n;

        DMA2_Stream7->NDTR = 0U;
        DMA2_Stream7->CR  &= ~DMA_SxCR_EN;
        DMA2->HISR        |= DMA_HISR_TCIF7;
        if (DMA2_Stream7->CR & DMA_SxCR_TCIE) {
            dma2_stream7_irq_handler(ctx);
        }
    }

    return total;
}

bool hil_iwdg_consume_kick(void) {
    if (IWDG->KR == IWDG_KR_RELOAD) {
        IWDG->KR = 0U;
        return true;
    }
    return false;
}
