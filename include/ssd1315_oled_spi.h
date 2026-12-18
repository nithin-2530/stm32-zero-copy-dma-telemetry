#ifndef SSD1315_OLED_SPI_H
#define SSD1315_OLED_SPI_H

#include <stdint.h>

#define OLED_WIDTH      128U
#define OLED_HEIGHT     64U
#define OLED_PAGES      (OLED_HEIGHT / 8U)
#define OLED_FB_BYTES   (OLED_WIDTH * OLED_PAGES)

typedef struct {
    uint8_t  fb[OLED_FB_BYTES];
    uint32_t flush_count;
} ssd1315_ctx_t;

void ssd1315_init(ssd1315_ctx_t *ctx);
void ssd1315_clear(ssd1315_ctx_t *ctx);
void ssd1315_draw_text(ssd1315_ctx_t *ctx, uint8_t col, uint8_t page, const char *str);
void ssd1315_render_telemetry(
    ssd1315_ctx_t *ctx,
    uint32_t       rx_frames,
    uint32_t       tx_frames,
    uint32_t       crc_errs,
    uint32_t       max_wcet
);
void ssd1315_flush(ssd1315_ctx_t *ctx);

#endif /* SSD1315_OLED_SPI_H */
