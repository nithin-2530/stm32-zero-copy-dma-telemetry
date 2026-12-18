#ifndef ZC_SPSC_RING_H
#define ZC_SPSC_RING_H

#include <stddef.h>
#include <stdint.h>
#include "fw_arch.h"

/* Power-of-2 lock-free SPSC byte ring (used between RX DMA ISR and main loop). */
typedef struct {
    uint8_t        *buf;
    uint32_t        cap;
    uint32_t        mask;
    fw_atomic_u32_t head;
    fw_atomic_u32_t tail;
} spsc_ring_t;

int      spsc_init(spsc_ring_t *r, uint8_t *backing, uint32_t cap_pow2);
void     spsc_reset(spsc_ring_t *r);
uint32_t spsc_count(const spsc_ring_t *r);
uint32_t spsc_space(const spsc_ring_t *r);
size_t   spsc_write(spsc_ring_t *r, const uint8_t *data, size_t len);
size_t   spsc_peek_contiguous(const spsc_ring_t *r, const uint8_t **ptr_out);
void     spsc_consume(spsc_ring_t *r, size_t len);

/*
 * Lock-free SPSC Bip-Buffer for zero-copy DMA TX.
 * Producer reserves a single contiguous slice (even across wraps), encodes
 * directly into it, and commits; consumer (TX DMA ISR) peeks contiguous blocks
 * for M0AR/NDTR and releases them upon Transfer Complete.
 */
typedef struct {
    uint8_t        *buf;
    uint32_t        cap;
    fw_atomic_u32_t wr_idx;
    fw_atomic_u32_t rd_idx;
    fw_atomic_u32_t end_watermark;
    uint32_t        pending_pos;
    uint32_t        pending_len;
    uint8_t         pending_wrapped;
    uint8_t         reserved_active;
} zc_bip_arena_t;

int            zc_bip_init(zc_bip_arena_t *b, uint8_t *backing, uint32_t cap);
void           zc_bip_reset(zc_bip_arena_t *b);
uint8_t       *zc_bip_reserve(zc_bip_arena_t *b, uint32_t max_len);
void           zc_bip_commit(zc_bip_arena_t *b, uint32_t actual_len);
const uint8_t *zc_bip_peek(zc_bip_arena_t *b, uint32_t *avail_out);
void           zc_bip_release(zc_bip_arena_t *b, uint32_t len);

#endif /* ZC_SPSC_RING_H */
