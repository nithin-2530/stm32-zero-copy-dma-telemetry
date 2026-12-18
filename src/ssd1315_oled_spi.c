#include "ssd1315_oled_spi.h"
#include "stm32f4_regs.h"

#include <stdio.h>
#include <string.h>

/* Compact 5x7 ASCII font subset covering space, digits, punctuation, and uppercase */
static void get_glyph_5x7(char c, uint8_t out[5]) {
    memset(out, 0, 5U);
    if (c >= 'a' && c <= 'z') {
        c = (char)(c - ('a' - 'A'));
    }
    switch (c) {
        case '0': out[0]=0x3E; out[1]=0x51; out[2]=0x49; out[3]=0x45; out[4]=0x3E; break;
        case '1': out[0]=0x00; out[1]=0x42; out[2]=0x7F; out[3]=0x40; out[4]=0x00; break;
        case '2': out[0]=0x42; out[1]=0x61; out[2]=0x51; out[3]=0x49; out[4]=0x46; break;
        case '3': out[0]=0x21; out[1]=0x41; out[2]=0x45; out[3]=0x4B; out[4]=0x31; break;
        case '4': out[0]=0x18; out[1]=0x14; out[2]=0x12; out[3]=0x7F; out[4]=0x10; break;
        case '5': out[0]=0x27; out[1]=0x45; out[2]=0x45; out[3]=0x45; out[4]=0x39; break;
        case '6': out[0]=0x3C; out[1]=0x4A; out[2]=0x49; out[3]=0x49; out[4]=0x30; break;
        case '7': out[0]=0x01; out[1]=0x71; out[2]=0x09; out[3]=0x05; out[4]=0x03; break;
        case '8': out[0]=0x36; out[1]=0x49; out[2]=0x49; out[3]=0x49; out[4]=0x36; break;
        case '9': out[0]=0x06; out[1]=0x49; out[2]=0x49; out[3]=0x29; out[4]=0x1E; break;
        case ':': out[0]=0x00; out[1]=0x36; out[2]=0x36; out[3]=0x00; out[4]=0x00; break;
        case '-': out[0]=0x08; out[1]=0x08; out[2]=0x08; out[3]=0x08; out[4]=0x08; break;
        case 'C': out[0]=0x3E; out[1]=0x41; out[2]=0x41; out[3]=0x41; out[4]=0x22; break;
        case 'E': out[0]=0x7F; out[1]=0x49; out[2]=0x49; out[3]=0x49; out[4]=0x41; break;
        case 'M': out[0]=0x7F; out[1]=0x02; out[2]=0x0C; out[3]=0x02; out[4]=0x7F; break;
        case 'R': out[0]=0x7F; out[1]=0x09; out[2]=0x19; out[3]=0x29; out[4]=0x46; break;
        case 'S': out[0]=0x46; out[1]=0x49; out[2]=0x49; out[3]=0x49; out[4]=0x31; break;
        case 'T': out[0]=0x01; out[1]=0x01; out[2]=0x7F; out[3]=0x01; out[4]=0x01; break;
        case 'W': out[0]=0x3F; out[1]=0x40; out[2]=0x38; out[3]=0x40; out[4]=0x3F; break;
        case 'X': out[0]=0x63; out[1]=0x14; out[2]=0x08; out[3]=0x14; out[4]=0x63; break;
        default:  out[0]=0x00; out[1]=0x00; out[2]=0x00; out[3]=0x00; out[4]=0x00; break;
    }
}

static void spi3_tx_byte(uint8_t byte) {
    while ((SPI3->SR & SPI_SR_TXE) == 0U) {
    }
    SPI3->DR = byte;
}

void ssd1315_init(ssd1315_ctx_t *ctx) {
    memset(ctx, 0, sizeof(*ctx));
    RCC->APB1ENR |= RCC_APB1ENR_SPI3EN;
    SPI3->CR1 = SPI_CR1_MSTR | SPI_CR1_BR_DIV8 | SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_SPE;

    static const uint8_t init_cmds[] = {
        0xAEU, 0xD5U, 0x80U, 0xA8U, 0x3FU, 0xD3U, 0x00U,
        0x40U, 0x8DU, 0x14U, 0x20U, 0x00U, 0xAFU
    };
    for (uint32_t i = 0U; i < sizeof(init_cmds); ++i) {
        spi3_tx_byte(init_cmds[i]);
    }
}

void ssd1315_clear(ssd1315_ctx_t *ctx) {
    memset(ctx->fb, 0, sizeof(ctx->fb));
}

void ssd1315_draw_text(ssd1315_ctx_t *ctx, uint8_t col, uint8_t page, const char *str) {
    if (!ctx || !str || page >= OLED_PAGES) {
        return;
    }

    uint16_t x = col;
    for (size_t i = 0U; str[i] != '\0'; ++i) {
        if ((x + 6U) > OLED_WIDTH) {
            break;
        }
        uint8_t glyph[5];
        get_glyph_5x7(str[i], glyph);
        for (uint8_t g = 0U; g < 5U; ++g) {
            ctx->fb[(uint16_t)page * OLED_WIDTH + x + g] = glyph[g];
        }
        ctx->fb[(uint16_t)page * OLED_WIDTH + x + 5U] = 0x00U;
        x += 6U;
    }
}

void ssd1315_render_telemetry(
    ssd1315_ctx_t *ctx,
    uint32_t       rx_frames,
    uint32_t       tx_frames,
    uint32_t       crc_errs,
    uint32_t       max_wcet
) {
    char line[24];
    ssd1315_clear(ctx);

    snprintf(line, sizeof(line), "STM32 TLM");
    ssd1315_draw_text(ctx, 0U, 0U, line);

    snprintf(line, sizeof(line), "RX:%lu", (unsigned long)rx_frames);
    ssd1315_draw_text(ctx, 0U, 2U, line);

    snprintf(line, sizeof(line), "TX:%lu", (unsigned long)tx_frames);
    ssd1315_draw_text(ctx, 0U, 3U, line);

    snprintf(line, sizeof(line), "CRC:%lu", (unsigned long)crc_errs);
    ssd1315_draw_text(ctx, 0U, 4U, line);

    snprintf(line, sizeof(line), "WCET:%lu", (unsigned long)max_wcet);
    ssd1315_draw_text(ctx, 0U, 5U, line);
}

void ssd1315_flush(ssd1315_ctx_t *ctx) {
    for (uint8_t page = 0U; page < OLED_PAGES; ++page) {
        spi3_tx_byte((uint8_t)(0xB0U | page));
        spi3_tx_byte(0x00U);
        spi3_tx_byte(0x10U);
        for (uint16_t col = 0U; col < OLED_WIDTH; ++col) {
            spi3_tx_byte(ctx->fb[(uint16_t)page * OLED_WIDTH + col]);
        }
    }
    ctx->flush_count++;
}
