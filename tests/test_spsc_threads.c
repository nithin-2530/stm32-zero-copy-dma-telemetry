#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include "zc_spsc_ring.h"

#define RING_MSGS 1000000U
#define BIP_FRAMES 500000U

typedef struct {
    spsc_ring_t *ring;
    uint64_t     bytes_transferred;
} ring_arg_t;

typedef struct {
    zc_bip_arena_t *bip;
    uint64_t        bytes_transferred;
} bip_arg_t;

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void *ring_producer(void *arg) {
    ring_arg_t *a = (ring_arg_t *)arg;
    uint8_t payload[36];
    uint64_t total = 0U;

    for (uint32_t seq = 0U; seq < RING_MSGS; ++seq) {
        uint8_t len = (uint8_t)(4U + (seq % 28U));
        payload[0] = len;
        payload[1] = (uint8_t)(seq & 0xFFU);
        payload[2] = (uint8_t)((seq >> 8) & 0xFFU);
        payload[3] = (uint8_t)((seq >> 16) & 0xFFU);
        for (uint8_t i = 4U; i < len; ++i) {
            payload[i] = (uint8_t)((seq * 17U + i) & 0xFFU);
        }

        size_t off = 0U;
        while (off < len) {
            off += spsc_write(a->ring, payload + off, len - off);
        }
        total += len;
    }

    a->bytes_transferred = total;
    return NULL;
}

static void *ring_consumer(void *arg) {
    ring_arg_t *a = (ring_arg_t *)arg;
    uint8_t msg[36];
    size_t  have = 0U;
    uint32_t seq = 0U;

    while (seq < RING_MSGS) {
        const uint8_t *ptr = NULL;
        size_t avail = spsc_peek_contiguous(a->ring, &ptr);
        if (avail == 0U) {
            continue;
        }

        size_t idx = 0U;
        while (idx < avail && seq < RING_MSGS) {
            size_t need = (have == 0U) ? 1U : (size_t)msg[0];
            size_t take = (avail - idx < need - have) ? (avail - idx) : (need - have);
            for (size_t k = 0U; k < take; ++k) {
                msg[have + k] = ptr[idx + k];
            }
            have += take;
            idx  += take;

            if (have >= 1U && have == (size_t)msg[0]) {
                uint8_t len = msg[0];
                assert(len == (uint8_t)(4U + (seq % 28U)));
                assert(msg[1] == (uint8_t)(seq & 0xFFU));
                assert(msg[2] == (uint8_t)((seq >> 8) & 0xFFU));
                assert(msg[3] == (uint8_t)((seq >> 16) & 0xFFU));
                for (uint8_t i = 4U; i < len; ++i) {
                    assert(msg[i] == (uint8_t)((seq * 17U + i) & 0xFFU));
                }
                seq++;
                have = 0U;
            }
        }
        spsc_consume(a->ring, idx);
    }
    return NULL;
}

static void *bip_producer(void *arg) {
    bip_arg_t *a = (bip_arg_t *)arg;
    uint64_t total = 0U;

    for (uint32_t seq = 0U; seq < BIP_FRAMES; ++seq) {
        uint8_t len = (uint8_t)(6U + (seq % 42U));
        uint8_t *slot = NULL;
        while ((slot = zc_bip_reserve(a->bip, 48U)) == NULL) {
        }
        slot[0] = len;
        slot[1] = (uint8_t)(seq & 0xFFU);
        slot[2] = (uint8_t)((seq >> 8) & 0xFFU);
        slot[3] = (uint8_t)((seq >> 16) & 0xFFU);
        for (uint8_t i = 4U; i < len; ++i) {
            slot[i] = (uint8_t)((seq * 31U + i) & 0xFFU);
        }
        zc_bip_commit(a->bip, len);
        total += len;
    }

    a->bytes_transferred = total;
    return NULL;
}

static void *bip_consumer(void *arg) {
    bip_arg_t *a = (bip_arg_t *)arg;
    uint8_t  frame[48];
    size_t   have = 0U;
    uint32_t seq  = 0U;

    while (seq < BIP_FRAMES) {
        uint32_t avail = 0U;
        const uint8_t *ptr = zc_bip_peek(a->bip, &avail);
        if (!ptr || avail == 0U) {
            continue;
        }

        uint32_t idx = 0U;
        while (idx < avail && seq < BIP_FRAMES) {
            size_t need = (have == 0U) ? 1U : (size_t)frame[0];
            size_t take = ((size_t)(avail - idx) < need - have) ? (size_t)(avail - idx) : (need - have);
            for (size_t k = 0U; k < take; ++k) {
                frame[have + k] = ptr[idx + k];
            }
            have += take;
            idx  += (uint32_t)take;

            if (have >= 1U && have == (size_t)frame[0]) {
                uint8_t len = frame[0];
                assert(len == (uint8_t)(6U + (seq % 42U)));
                assert(frame[1] == (uint8_t)(seq & 0xFFU));
                assert(frame[2] == (uint8_t)((seq >> 8) & 0xFFU));
                assert(frame[3] == (uint8_t)((seq >> 16) & 0xFFU));
                for (uint8_t i = 4U; i < len; ++i) {
                    assert(frame[i] == (uint8_t)((seq * 31U + i) & 0xFFU));
                }
                seq++;
                have = 0U;
            }
        }
        zc_bip_release(a->bip, idx);
    }
    return NULL;
}

int main(void) {
    static uint8_t ring_buf[4096];
    spsc_ring_t ring;
    assert(spsc_init(&ring, ring_buf, sizeof(ring_buf)) == 0);

    ring_arg_t r_prod = { &ring, 0U };
    ring_arg_t r_cons = { &ring, 0U };

    pthread_t tp, tc;
    double t0 = now_sec();
    pthread_create(&tp, NULL, ring_producer, &r_prod);
    pthread_create(&tc, NULL, ring_consumer, &r_cons);
    pthread_join(tp, NULL);
    pthread_join(tc, NULL);
    double dt_ring = now_sec() - t0;
    double mb_ring = (double)r_prod.bytes_transferred / (1024.0 * 1024.0);
    printf("[PASS] SPSC Byte Ring: %u msgs (%.2f MB) in %.3f s -> %.1f MB/s (%.2f M msgs/s)\n",
           RING_MSGS, mb_ring, dt_ring, mb_ring / dt_ring, (double)RING_MSGS / 1e6 / dt_ring);

    static uint8_t bip_buf[4096];
    zc_bip_arena_t bip;
    assert(zc_bip_init(&bip, bip_buf, sizeof(bip_buf)) == 0);

    bip_arg_t b_prod = { &bip, 0U };
    bip_arg_t b_cons = { &bip, 0U };

    t0 = now_sec();
    pthread_create(&tp, NULL, bip_producer, &b_prod);
    pthread_create(&tc, NULL, bip_consumer, &b_cons);
    pthread_join(tp, NULL);
    pthread_join(tc, NULL);
    double dt_bip = now_sec() - t0;
    double mb_bip = (double)b_prod.bytes_transferred / (1024.0 * 1024.0);
    printf("[PASS] Lock-Free Bip-Buffer: %u frames (%.2f MB) in %.3f s -> %.1f MB/s (%.2f M frames/s)\n",
           BIP_FRAMES, mb_bip, dt_bip, mb_bip / dt_bip, (double)BIP_FRAMES / 1e6 / dt_bip);

    return 0;
}
