#include "sched_wdog.h"
#include "ssd1315_oled_spi.h"
#include "stm32_uart_dma.h"
#include "stm32f4_regs.h"

static uart_dma_ctx_t g_uart;
static ssd1315_ctx_t  g_oled;
static sched_ctx_t    g_sched;
static volatile uint32_t g_systick_ms = 0U;
static uint16_t       g_tx_seq = 0U;

void SysTick_Handler(void) {
    g_systick_ms++;
}

void USART1_IRQHandler(void) {
    usart1_irq_handler(&g_uart);
}

void DMA2_Stream2_IRQHandler(void) {
    dma2_stream2_irq_handler(&g_uart);
}

void DMA2_Stream7_IRQHandler(void) {
    dma2_stream7_irq_handler(&g_uart);
}

static void on_rx_packet(const tlm_packet_t *pkt, void *user) {
    (void)user;
    if (pkt->type == TLM_TYPE_CMD_PING) {
        uart_dma_send_telemetry(
            &g_uart, TLM_TYPE_CMD_ACK, 0U, pkt->seq, pkt->payload, pkt->payload_len
        );
    }
}

static void task_rx_poll(void *ctx) {
    (void)ctx;
    uart_dma_poll_rx(&g_uart, on_rx_packet, NULL);
    sched_mark_alive(&g_sched, 0U);
}

static void task_telemetry_tx(void *ctx) {
    (void)ctx;
    uint8_t sample[8];
    uint32_t cyc = DWT->CYCCNT;
    sample[0] = (uint8_t)(g_systick_ms >> 24);
    sample[1] = (uint8_t)(g_systick_ms >> 16);
    sample[2] = (uint8_t)(g_systick_ms >> 8);
    sample[3] = (uint8_t)(g_systick_ms & 0xFFU);
    sample[4] = (uint8_t)(cyc >> 24);
    sample[5] = (uint8_t)(cyc >> 16);
    sample[6] = (uint8_t)(cyc >> 8);
    sample[7] = (uint8_t)(cyc & 0xFFU);

    uart_dma_send_telemetry(&g_uart, TLM_TYPE_SENSOR_SAMPLE, 0U, g_tx_seq++, sample, sizeof(sample));
    sched_mark_alive(&g_sched, 1U);
}

static void task_oled_refresh(void *ctx) {
    (void)ctx;
    uint32_t wcet = g_sched.tasks[0].max_wcet_cycles;
    ssd1315_render_telemetry(
        &g_oled, g_uart.rx_frames, g_uart.tx_frames_sent, g_uart.crc_errors, wcet
    );
    ssd1315_flush(&g_oled);
}

int main(void) {
    uart_dma_init(&g_uart, 96000000U, 921600U);
    ssd1315_init(&g_oled);
    sched_init(&g_sched, 250U);

    fault_breadcrumb_t fault;
    if (fault_log_check_on_boot(&fault)) {
        uart_dma_send_telemetry(
            &g_uart, TLM_TYPE_FAULT_REPORT, 1U, g_tx_seq++, (const uint8_t *)&fault, sizeof(fault)
        );
    }

    sched_add_task(&g_sched, "rx_poll", task_rx_poll, NULL, 1U, true);
    sched_add_task(&g_sched, "tlm_tx",  task_telemetry_tx, NULL, 10U, true);
    sched_add_task(&g_sched, "oled",    task_oled_refresh, NULL, 100U, false);

    while (1) {
        uint32_t now = g_systick_ms;
        sched_run_due(&g_sched, now);
        sched_wdog_service(&g_sched, now);
    }
}
