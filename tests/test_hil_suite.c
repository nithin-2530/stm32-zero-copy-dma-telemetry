#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cobs_crc16.h"
#include "sched_wdog.h"
#include "ssd1315_oled_spi.h"
#include "stm32_uart_dma.h"
#include "stm32f4_hil_bus.h"
#include "stm32f4_regs.h"
#include "zc_spsc_ring.h"

typedef struct {
    uint16_t expected_seq;
    uint32_t delivered;
    uint32_t mismatches;
} rx_checker_t;

static void on_rx_check(const tlm_packet_t *pkt, void *user) {
    rx_checker_t *chk = (rx_checker_t *)user;
    if (pkt->seq != chk->expected_seq) {
        chk->mismatches++;
    }
    for (uint16_t i = 0U; i < pkt->payload_len; ++i) {
        uint8_t exp_b = (uint8_t)((pkt->seq * 13U + i * 7U) & 0xFFU);
        if (pkt->payload[i] != exp_b) {
            chk->mismatches++;
            break;
        }
    }
    chk->expected_seq++;
    chk->delivered++;
}

static void test_cobs_and_crc(void) {
    /* Verify 255-byte non-zero input (tests 0xFF multi-block COBS boundary) */
    uint8_t src[255];
    uint8_t enc[264];
    uint8_t dec[264];
    for (size_t i = 0U; i < sizeof(src); ++i) {
        src[i] = (uint8_t)((i % 250U) + 1U);
    }

    size_t enc_len = cobs_encode(src, sizeof(src), enc, sizeof(enc));
    assert(enc_len == 257U);
    for (size_t i = 0U; i < enc_len; ++i) {
        assert(enc[i] != 0x00U);
    }

    size_t dec_len = cobs_decode(enc, enc_len, dec, sizeof(dec));
    assert(dec_len == sizeof(src));
    assert(memcmp(src, dec, sizeof(src)) == 0);

    /* All-zero payload */
    uint8_t zeros[16] = {0};
    enc_len = cobs_encode(zeros, sizeof(zeros), enc, sizeof(enc));
    assert(enc_len == 17U);
    dec_len = cobs_decode(enc, enc_len, dec, sizeof(dec));
    assert(dec_len == sizeof(zeros));
    assert(memcmp(zeros, dec, sizeof(zeros)) == 0);

    /* CRC corruption check */
    uint8_t wire[TLM_MAX_WIRE];
    size_t  wlen = tlm_packet_encode_wire(TLM_TYPE_SENSOR_SAMPLE, 0x05U, 42U, zeros, 12U, wire, sizeof(wire));
    assert(wlen > 10U && wire[wlen - 1U] == 0x00U);

    tlm_packet_t pkt;
    assert(tlm_packet_decode_wire(wire, wlen - 1U, &pkt) == 0);
    assert(pkt.seq == 42U && pkt.payload_len == 12U);

    wire[3] ^= 0x01U; /* Flip one bit inside encoded frame */
    int bad = tlm_packet_decode_wire(wire, wlen - 1U, &pkt);
    assert(bad != 0);
    printf("[PASS] Test 1: COBS (incl. 255B 0xFF boundary) + CRC-16 corruption checks\n");
}

static void test_bip_arena_wraparound(void) {
    uint8_t        mem[512];
    zc_bip_arena_t bip;
    assert(zc_bip_init(&bip, mem, sizeof(mem)) == 0);

    uint32_t next_tx_val = 0U;
    uint32_t next_rx_val = 0U;

    for (uint32_t iter = 0U; iter < 2000U; ++iter) {
        uint32_t max_len = 64U;
        uint32_t act_len = 13U + ((iter * 19U) % 45U);
        uint8_t *p = zc_bip_reserve(&bip, max_len);
        if (p) {
            for (uint32_t j = 0U; j < act_len; ++j) {
                p[j] = (uint8_t)((next_tx_val++) & 0xFFU);
            }
            zc_bip_commit(&bip, act_len);
        }

        if ((iter % 3U) == 2U || !p) {
            uint32_t avail = 0U;
            const uint8_t *rptr;
            while ((rptr = zc_bip_peek(&bip, &avail)) != NULL && avail > 0U) {
                for (uint32_t j = 0U; j < avail; ++j) {
                    assert(rptr[j] == (uint8_t)((next_rx_val++) & 0xFFU));
                }
                zc_bip_release(&bip, avail);
            }
        }
    }

    uint32_t rem = 0U;
    const uint8_t *rptr;
    while ((rptr = zc_bip_peek(&bip, &rem)) != NULL && rem > 0U) {
        for (uint32_t j = 0U; j < rem; ++j) {
            assert(rptr[j] == (uint8_t)((next_rx_val++) & 0xFFU));
        }
        zc_bip_release(&bip, rem);
    }
    assert(next_tx_val == next_rx_val);
    printf("[PASS] Test 2: Zero-copy Bip-Buffer wrap-around integrity (2,000 iterations)\n");
}

static void test_circular_rx_dma_torture(void) {
    hil_bus_reset();
    uart_dma_ctx_t ctx;
    uart_dma_init(&ctx, 96000000U, 921600U);

    uint8_t *stream = malloc(1000U * TLM_MAX_WIRE);
    assert(stream != NULL);
    size_t stream_len = 0U;

    for (uint16_t seq = 0U; seq < 1000U; ++seq) {
        uint8_t  payload[64];
        uint16_t plen = (uint16_t)(4U + (seq * 7U) % 48U);
        for (uint16_t i = 0U; i < plen; ++i) {
            payload[i] = (uint8_t)((seq * 13U + i * 7U) & 0xFFU);
        }
        size_t n = tlm_packet_encode_wire(
            TLM_TYPE_SENSOR_SAMPLE, 0U, seq, payload, plen,
            stream + stream_len, TLM_MAX_WIRE
        );
        assert(n > 0U);
        stream_len += n;
    }

    rx_checker_t chk = {0U, 0U, 0U};
    size_t offset = 0U;
    uint32_t chunk_idx = 0U;
    while (offset < stream_len) {
        size_t chunk = 1U + ((chunk_idx * 11U) % 37U);
        if (offset + chunk > stream_len) {
            chunk = stream_len - offset;
        }
        bool fire_idle = ((chunk_idx % 5U) == 4U) || (offset + chunk == stream_len);
        hil_rx_wire_inject(&ctx, stream + offset, chunk, fire_idle);
        uart_dma_poll_rx(&ctx, on_rx_check, &chk);
        offset += chunk;
        chunk_idx++;
    }

    free(stream);
    assert(chk.delivered == 1000U && chk.mismatches == 0U);
    assert(ctx.rx_overruns == 0U && ctx.crc_errors == 0U && ctx.cobs_errors == 0U);
    assert(ctx.ht_irqs > 0U && ctx.tc_irqs > 0U && ctx.idle_irqs > 0U);
    printf("[PASS] Test 3: 1,000-packet fragmented RX DMA (HT=%lu TC=%lu IDLE=%lu, 0 drops)\n",
           (unsigned long)ctx.ht_irqs, (unsigned long)ctx.tc_irqs, (unsigned long)ctx.idle_irqs);
}

static void test_noisy_wire_recovery(void) {
    hil_bus_reset();
    uart_dma_ctx_t ctx;
    uart_dma_init(&ctx, 96000000U, 921600U);

    uint8_t bad_payload[8]  = {1, 2, 3, 4, 5, 6, 7, 8};
    uint8_t good_payload[8] = {0, 7, 14, 21, 28, 35, 42, 49};
    uint8_t f1[TLM_MAX_WIRE];
    uint8_t f2[TLM_MAX_WIRE];
    uint8_t f3[TLM_MAX_WIRE];

    size_t l1 = tlm_packet_encode_wire(TLM_TYPE_CMD_PING, 1U, 1U, bad_payload, 8U, f1, sizeof(f1));
    size_t l2 = tlm_packet_encode_wire(TLM_TYPE_CMD_PING, 0U, 0U, good_payload, 8U, f2, sizeof(f2));
    size_t l3 = tlm_packet_encode_wire(TLM_TYPE_CMD_PING, 0U, 0U, good_payload, 8U, f3, sizeof(f3));

    /* Frame 1: flip 1 bit in non-zero payload byte (valid COBS, bad CRC); Frame 2: mid-frame 0x00; Frame 3: clean */
    f1[7] ^= 0x01U;
    f2[4U] = 0x00U;

    hil_rx_wire_inject(&ctx, f1, l1, false);
    hil_rx_wire_inject(&ctx, f2, l2, false);
    hil_rx_wire_inject(&ctx, f3, l3, true);

    rx_checker_t chk = {0U, 0U, 0U};
    uart_dma_poll_rx(&ctx, on_rx_check, &chk);

    assert(ctx.crc_errors == 1U);
    assert(ctx.cobs_errors >= 1U);
    assert(chk.delivered == 1U && chk.mismatches == 0U);
    printf("[PASS] Test 4: Noisy-wire CRC/COBS fault rejection & instant resync\n");
}

static void test_zero_copy_tx_loopback(void) {
    hil_bus_reset();
    uart_dma_ctx_t ctx;
    uart_dma_init(&ctx, 96000000U, 921600U);

    for (uint16_t seq = 0U; seq < 32U; ++seq) {
        uint8_t pl[24];
        for (uint16_t i = 0U; i < sizeof(pl); ++i) {
            pl[i] = (uint8_t)((seq * 13U + i * 7U) & 0xFFU);
        }
        int rc = uart_dma_send_telemetry(&ctx, TLM_TYPE_SENSOR_SAMPLE, 0U, seq, pl, sizeof(pl));
        assert(rc > 0);
    }

    uint8_t wire_buf[4096];
    size_t  tx_len = hil_tx_wire_drain(&ctx, wire_buf, sizeof(wire_buf));
    assert(tx_len > 0U);
    assert(ctx.tx_dma_busy == 0U);
    assert(ctx.tx_frames_sent == 32U && ctx.tx_frames_queued == 32U);

    /* Loop TX wire directly back into RX DMA and verify all 32 packets decode identically */
    hil_rx_wire_inject(&ctx, wire_buf, tx_len, true);
    rx_checker_t chk = {0U, 0U, 0U};
    uart_dma_poll_rx(&ctx, on_rx_check, &chk);
    assert(chk.delivered == 32U && chk.mismatches == 0U);
    printf("[PASS] Test 5: Zero-copy TX DMA chaining (%lu bytes, %lu frames, loopback verified)\n",
           (unsigned long)tx_len, (unsigned long)ctx.tx_frames_sent);
}

typedef struct {
    sched_ctx_t *sched;
    uint8_t      task_id;
    bool         hang;
    uint32_t     sim_cycles;
} dummy_task_ctx_t;

static void dummy_task(void *arg) {
    dummy_task_ctx_t *d = (dummy_task_ctx_t *)arg;
    hil_dwt_advance(d->sim_cycles);
    if (!d->hang) {
        sched_mark_alive(d->sched, d->task_id);
    }
}

static void test_scheduler_wdog_noinit_and_oled(void) {
    hil_bus_reset();

    sched_ctx_t sched;
    sched_init(&sched, 20U);

    dummy_task_ctx_t t0 = { &sched, 0U, false, 420U };
    dummy_task_ctx_t t1 = { &sched, 1U, false, 1350U };
    sched_add_task(&sched, "rx_poll", dummy_task, &t0, 5U, true);
    sched_add_task(&sched, "tlm_tx",  dummy_task, &t1, 10U, true);

    for (uint32_t tick = 0U; tick <= 45U; ++tick) {
        sched_run_due(&sched, tick);
        assert(sched_wdog_service(&sched, tick) == true);
    }
    assert(sched.wdog_kicks >= 2U);
    assert(hil_iwdg_consume_kick() == true);
    assert(sched.tasks[0].max_wcet_cycles == 420U);
    assert(sched.tasks[1].max_wcet_cycles == 1350U);

    /* Simulate task 1 hanging; watchdog must withhold kick and log .noinit breadcrumb */
    t1.hang = true;
    bool starved = false;
    for (uint32_t tick = 46U; tick <= 80U; ++tick) {
        sched_run_due(&sched, tick);
        if (!sched_wdog_service(&sched, tick)) {
            starved = true;
            break;
        }
    }
    assert(starved && sched.wdog_starves == 1U);
    assert(hil_iwdg_consume_kick() == false);

    /* Simulate warm reset: reboot and verify fault_log_check_on_boot recovers breadcrumb */
    hil_bus_reset();
    fault_breadcrumb_t rec;
    assert(fault_log_check_on_boot(&rec) == true);
    assert(rec.fault_reason == FAULT_REASON_HANG && rec.stalled_task_id == 1U);
    assert(rec.wcet_snapshot == 1350U);
    /* Second check must return false (magic cleared so fault isn't re-sent) */
    assert(fault_log_check_on_boot(&rec) == false);

    /* OLED SPI3 framebuffer flush check */
    ssd1315_ctx_t oled;
    ssd1315_init(&oled);
    ssd1315_render_telemetry(&oled, 1000U, 32U, 1U, 1350U);
    ssd1315_flush(&oled);
    assert(oled.flush_count == 1U);
    uint32_t non_zero = 0U;
    for (size_t i = 0U; i < OLED_FB_BYTES; ++i) {
        if (oled.fb[i] != 0U) non_zero++;
    }
    assert(non_zero > 50U);
    printf("[PASS] Test 6: DWT WCET + IWDG .noinit crash breadcrumb + SPI3 OLED flush\n");
}

int main(void) {
    test_cobs_and_crc();
    test_bip_arena_wraparound();
    test_circular_rx_dma_torture();
    test_noisy_wire_recovery();
    test_zero_copy_tx_loopback();
    test_scheduler_wdog_noinit_and_oled();
    printf("ALL 6 HIL SUITES PASSED.\n");
    return 0;
}
