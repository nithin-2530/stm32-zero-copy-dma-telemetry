#include "sched_wdog.h"
#include "cobs_crc16.h"
#include "fw_arch.h"
#include "stm32f4_regs.h"

#include <stddef.h>
#include <string.h>

static fault_breadcrumb_t g_noinit_fault FW_NOINIT;

static uint16_t compute_fault_crc(const fault_breadcrumb_t *rec) {
    return crc16_ccitt((const uint8_t *)rec, offsetof(fault_breadcrumb_t, crc16));
}

void fault_log_record(uint32_t reason, uint32_t task_id, uint32_t tick, uint32_t wcet) {
    g_noinit_fault.magic           = FAULT_LOG_MAGIC;
    g_noinit_fault.fault_reason    = reason;
    g_noinit_fault.stalled_task_id = task_id;
    g_noinit_fault.tick_at_fault   = tick;
    g_noinit_fault.wcet_snapshot   = wcet;
    g_noinit_fault.reserved        = 0U;
    g_noinit_fault.crc16           = compute_fault_crc(&g_noinit_fault);
    fw_dmb();
}

bool fault_log_check_on_boot(fault_breadcrumb_t *out_rec) {
    if (g_noinit_fault.magic != FAULT_LOG_MAGIC) {
        return false;
    }

    uint16_t expected = compute_fault_crc(&g_noinit_fault);
    if (g_noinit_fault.crc16 != expected) {
        g_noinit_fault.magic = 0U;
        return false;
    }

    if (out_rec) {
        *out_rec = g_noinit_fault;
    }
    g_noinit_fault.magic = 0U;
    return true;
}

void sched_init(sched_ctx_t *s, uint32_t wdog_window_ticks) {
    memset(s, 0, sizeof(*s));
    s->wdog_window_ticks = wdog_window_ticks;

    /* Enable Cortex-M DWT cycle counter for per-task WCET measurement */
    DWT->CTRL |= DWT_CTRL_CYCCNTENA;

    /* Start STM32 IWDG (~1s timeout at default LSI/prescaler on real silicon) */
    IWDG->KR = IWDG_KR_START;
    IWDG->KR = IWDG_KR_UNLOCK;
    IWDG->PR = 4U;
    IWDG->RLR = 500U;
    IWDG->KR = IWDG_KR_RELOAD;
}

int sched_add_task(
    sched_ctx_t     *s,
    const char      *name,
    sched_task_fn_t  fn,
    void            *ctx,
    uint32_t         period_ticks,
    bool             required_wdog
) {
    if (!s || !fn || s->num_tasks >= SCHED_MAX_TASKS) {
        return -1;
    }
    uint8_t idx = s->num_tasks++;
    sched_task_t *t = &s->tasks[idx];
    t->name          = name;
    t->fn            = fn;
    t->ctx           = ctx;
    t->period_ticks  = (period_ticks == 0U) ? 1U : period_ticks;
    t->next_run_tick = 0U;
    t->required_wdog = required_wdog ? 1U : 0U;
    t->alive_flag    = 1U;
    return (int)idx;
}

void sched_mark_alive(sched_ctx_t *s, uint8_t task_id) {
    if (s && task_id < s->num_tasks) {
        s->tasks[task_id].alive_flag = 1U;
    }
}

void sched_run_due(sched_ctx_t *s, uint32_t now_tick) {
    for (uint8_t i = 0U; i < s->num_tasks; ++i) {
        sched_task_t *t = &s->tasks[i];
        if ((int32_t)(now_tick - t->next_run_tick) >= 0) {
            uint32_t start = DWT->CYCCNT;
            t->fn(t->ctx);
            uint32_t end = DWT->CYCCNT;
            uint32_t dt  = end - start;
            t->last_cycles = dt;
            if (dt > t->max_wcet_cycles) {
                t->max_wcet_cycles = dt;
            }
            t->runs++;
            t->next_run_tick = now_tick + t->period_ticks;
        }
    }
}

bool sched_wdog_service(sched_ctx_t *s, uint32_t now_tick) {
    if ((uint32_t)(now_tick - s->last_wdog_kick_tick) < s->wdog_window_ticks) {
        return true;
    }

    for (uint8_t i = 0U; i < s->num_tasks; ++i) {
        sched_task_t *t = &s->tasks[i];
        if (t->required_wdog && !t->alive_flag) {
            s->wdog_starves++;
            fault_log_record(FAULT_REASON_HANG, i, now_tick, t->max_wcet_cycles);
            return false;
        }
    }

    for (uint8_t i = 0U; i < s->num_tasks; ++i) {
        s->tasks[i].alive_flag = 0U;
    }

    IWDG->KR = IWDG_KR_RELOAD;
    s->last_wdog_kick_tick = now_tick;
    s->wdog_kicks++;
    return true;
}
