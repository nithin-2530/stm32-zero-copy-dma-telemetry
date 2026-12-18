#ifndef SCHED_WDOG_H
#define SCHED_WDOG_H

#include <stdbool.h>
#include <stdint.h>

#define SCHED_MAX_TASKS    8U
#define FAULT_LOG_MAGIC    0xFA017B00U
#define FAULT_REASON_HANG  1U
#define FAULT_REASON_PANIC 2U

typedef void (*sched_task_fn_t)(void *ctx);

typedef struct {
    const char     *name;
    sched_task_fn_t fn;
    void           *ctx;
    uint32_t        period_ticks;
    uint32_t        next_run_tick;
    uint32_t        last_cycles;
    uint32_t        max_wcet_cycles;
    uint32_t        runs;
    uint8_t         required_wdog;
    uint8_t         alive_flag;
} sched_task_t;

typedef struct {
    sched_task_t tasks[SCHED_MAX_TASKS];
    uint8_t      num_tasks;
    uint32_t     last_wdog_kick_tick;
    uint32_t     wdog_window_ticks;
    uint32_t     wdog_kicks;
    uint32_t     wdog_starves;
} sched_ctx_t;

typedef struct {
    uint32_t magic;
    uint32_t fault_reason;
    uint32_t stalled_task_id;
    uint32_t tick_at_fault;
    uint32_t wcet_snapshot;
    uint16_t crc16;
    uint16_t reserved;
} fault_breadcrumb_t;

void sched_init(sched_ctx_t *s, uint32_t wdog_window_ticks);
int  sched_add_task(
    sched_ctx_t     *s,
    const char      *name,
    sched_task_fn_t  fn,
    void            *ctx,
    uint32_t         period_ticks,
    bool             required_wdog
);
void sched_run_due(sched_ctx_t *s, uint32_t now_tick);
void sched_mark_alive(sched_ctx_t *s, uint8_t task_id);

/* Checks required alive flags, kicks IWDG if healthy, or logs .noinit fault. */
bool sched_wdog_service(sched_ctx_t *s, uint32_t now_tick);

void fault_log_record(uint32_t reason, uint32_t task_id, uint32_t tick, uint32_t wcet);
bool fault_log_check_on_boot(fault_breadcrumb_t *out_rec);

#endif /* SCHED_WDOG_H */
