#include "zc_spsc_ring.h"

#include <string.h>

int spsc_init(spsc_ring_t *r, uint8_t *backing, uint32_t cap_pow2) {
    if (!r || !backing || cap_pow2 < 2U || (cap_pow2 & (cap_pow2 - 1U)) != 0U) {
        return -1;
    }
    r->buf  = backing;
    r->cap  = cap_pow2;
    r->mask = cap_pow2 - 1U;
    fw_atomic_init(&r->head, 0U);
    fw_atomic_init(&r->tail, 0U);
    return 0;
}

void spsc_reset(spsc_ring_t *r) {
    fw_atomic_store_rel(&r->head, 0U);
    fw_atomic_store_rel(&r->tail, 0U);
}

uint32_t spsc_count(const spsc_ring_t *r) {
    uint32_t h = fw_atomic_load_acq(&r->head);
    uint32_t t = fw_atomic_load_acq(&r->tail);
    return h - t;
}

uint32_t spsc_space(const spsc_ring_t *r) {
    return r->cap - spsc_count(r);
}

size_t spsc_write(spsc_ring_t *r, const uint8_t *data, size_t len) {
    if (!r || (!data && len > 0U) || len == 0U) {
        return 0U;
    }

    uint32_t h     = fw_atomic_load_relaxed(&r->head);
    uint32_t t     = fw_atomic_load_acq(&r->tail);
    uint32_t avail = r->cap - (h - t);
    size_t   n     = (len < (size_t)avail) ? len : (size_t)avail;
    if (n == 0U) {
        return 0U;
    }

    uint32_t idx   = h & r->mask;
    uint32_t first = r->cap - idx;
    if (n <= (size_t)first) {
        memcpy(&r->buf[idx], data, n);
    } else {
        memcpy(&r->buf[idx], data, first);
        memcpy(&r->buf[0], data + first, n - (size_t)first);
    }

    fw_atomic_store_rel(&r->head, h + (uint32_t)n);
    return n;
}

size_t spsc_peek_contiguous(const spsc_ring_t *r, const uint8_t **ptr_out) {
    if (!r || !ptr_out) {
        return 0U;
    }

    uint32_t h     = fw_atomic_load_acq(&r->head);
    uint32_t t     = fw_atomic_load_relaxed(&r->tail);
    uint32_t avail = h - t;
    if (avail == 0U) {
        *ptr_out = NULL;
        return 0U;
    }

    uint32_t idx    = t & r->mask;
    uint32_t contig = r->cap - idx;
    *ptr_out        = &r->buf[idx];
    return (avail < contig) ? (size_t)avail : (size_t)contig;
}

void spsc_consume(spsc_ring_t *r, size_t len) {
    if (!r || len == 0U) {
        return;
    }
    uint32_t t = fw_atomic_load_relaxed(&r->tail);
    fw_atomic_store_rel(&r->tail, t + (uint32_t)len);
}

int zc_bip_init(zc_bip_arena_t *b, uint8_t *backing, uint32_t cap) {
    if (!b || !backing || cap < 16U) {
        return -1;
    }
    b->buf             = backing;
    b->cap             = cap;
    b->pending_pos     = 0U;
    b->pending_len     = 0U;
    b->pending_wrapped = 0U;
    b->reserved_active = 0U;
    fw_atomic_init(&b->wr_idx, 0U);
    fw_atomic_init(&b->rd_idx, 0U);
    fw_atomic_init(&b->end_watermark, cap);
    return 0;
}

void zc_bip_reset(zc_bip_arena_t *b) {
    b->pending_pos     = 0U;
    b->pending_len     = 0U;
    b->pending_wrapped = 0U;
    b->reserved_active = 0U;
    fw_atomic_store_rel(&b->wr_idx, 0U);
    fw_atomic_store_rel(&b->rd_idx, 0U);
    fw_atomic_store_rel(&b->end_watermark, b->cap);
}

uint8_t *zc_bip_reserve(zc_bip_arena_t *b, uint32_t max_len) {
    if (!b || max_len == 0U || b->reserved_active) {
        return NULL;
    }

    uint32_t w = fw_atomic_load_relaxed(&b->wr_idx);
    uint32_t r = fw_atomic_load_acq(&b->rd_idx);

    if (w >= r) {
        if ((b->cap - w) >= max_len) {
            b->pending_pos     = w;
            b->pending_len     = max_len;
            b->pending_wrapped = 0U;
            b->reserved_active = 1U;
            return &b->buf[w];
        }
        /* Keep at least 1 byte gap before rd_idx so w < r remains unambiguous. */
        if (r > max_len) {
            b->pending_pos     = 0U;
            b->pending_len     = max_len;
            b->pending_wrapped = 1U;
            b->reserved_active = 1U;
            return &b->buf[0];
        }
        return NULL;
    }

    if ((r - w) > max_len) {
        b->pending_pos     = w;
        b->pending_len     = max_len;
        b->pending_wrapped = 0U;
        b->reserved_active = 1U;
        return &b->buf[w];
    }

    return NULL;
}

void zc_bip_commit(zc_bip_arena_t *b, uint32_t actual_len) {
    if (!b || !b->reserved_active) {
        return;
    }
    b->reserved_active = 0U;
    if (actual_len == 0U || actual_len > b->pending_len) {
        return;
    }

    if (b->pending_wrapped) {
        uint32_t old_w = fw_atomic_load_relaxed(&b->wr_idx);
        fw_atomic_store_rel(&b->end_watermark, old_w);
        fw_atomic_store_rel(&b->wr_idx, actual_len);
    } else {
        fw_atomic_store_rel(&b->wr_idx, b->pending_pos + actual_len);
    }
}

const uint8_t *zc_bip_peek(zc_bip_arena_t *b, uint32_t *avail_out) {
    if (!b || !avail_out) {
        return NULL;
    }

    uint32_t r = fw_atomic_load_relaxed(&b->rd_idx);
    uint32_t w = fw_atomic_load_acq(&b->wr_idx);

    if (w == r) {
        *avail_out = 0U;
        return NULL;
    }

    if (w > r) {
        *avail_out = w - r;
        return &b->buf[r];
    }

    uint32_t wm = fw_atomic_load_relaxed(&b->end_watermark);
    if (r < wm) {
        *avail_out = wm - r;
        return &b->buf[r];
    }

    /* Upper region drained completely; wrap reader to 0 to expose lower region. */
    fw_atomic_store_rel(&b->rd_idx, 0U);
    if (w == 0U) {
        *avail_out = 0U;
        return NULL;
    }
    *avail_out = w;
    return &b->buf[0];
}

void zc_bip_release(zc_bip_arena_t *b, uint32_t len) {
    if (!b || len == 0U) {
        return;
    }

    uint32_t r    = fw_atomic_load_relaxed(&b->rd_idx);
    uint32_t w    = fw_atomic_load_acq(&b->wr_idx);
    uint32_t next = r + len;

    if (w < r) {
        uint32_t wm = fw_atomic_load_relaxed(&b->end_watermark);
        if (next >= wm) {
            fw_atomic_store_rel(&b->rd_idx, 0U);
            return;
        }
    }

    fw_atomic_store_rel(&b->rd_idx, next);
}
