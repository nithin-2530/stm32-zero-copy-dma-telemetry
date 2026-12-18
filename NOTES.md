# Implementation & Interview Notes

Quick notes on the hardware and concurrency quirks baked into this codebase.

## 1. Why STM32 Circular UART DMA Needs `HT`, `TC`, and `IDLE`

- `HT` (Half-Transfer) and `TC` (Transfer-Complete) only fire when the DMA fills 50% or 100% of `rx_dma_buf[256]`. If a burst stops at 43 bytes and the wire goes quiet, neither DMA IRQ fires on its own.
- Enabling `USART_CR1_IDLEIE` triggers `USART1_IRQHandler` after 1 character time of idle line, letting `uart_dma_rx_sync()` immediately flush the tail `[last_dma_pos .. 256 - NDTR)` into the lock-free SPSC ring.
- On STM32F4 (`RM0383`), clearing `USART_SR_IDLE` (as well as `ORE`/`FE`/`NE`/`PE`) is not a write-1-to-clear bit—it requires reading `USART1->SR` followed strictly by reading `USART1->DR`. Leaving `IDLE` un-cleared causes an immediate IRQ storm.

## 2. Why a Lock-Free Bip-Buffer Fits DMA TX Better Than a Classic Ring

Standard DMA controllers without scatter-gather descriptors take one linear `(M0AR, NDTR)` region per transfer. If a classic circular ring holds 30 bytes wrapping `[2040..2048)` + `[0..22)`, you cannot launch a single DMA transfer without either two sequential descriptors per packet or copying into a temporary linear buffer.

`zc_bip_arena_t` solves this with zero copies:
- `zc_bip_reserve(b, TLM_MAX_WIRE)` checks whether `[wr_idx .. cap)` fits `TLM_MAX_WIRE`. If not and `rd_idx > TLM_MAX_WIRE`, it skips the tail and hands the caller a contiguous pointer starting at `buf[0]` without moving `wr_idx` yet.
- Once `tlm_packet_encode_wire()` finishes encoding directly into that slice, `zc_bip_commit(b, actual_len)` publishes `end_watermark` (with release semantics) **before** updating `wr_idx` back near `0` (with release semantics).
- Because the TX DMA ISR reads `wr_idx` with acquire semantics, whenever it observes `wr_idx < rd_idx`, `end_watermark` is guaranteed visible so it drains `[rd_idx .. end_watermark)` cleanly before wrapping `rd_idx` back to `0`.

## 3. `volatile` Is Not a Memory Barrier

In bare-metal C, `volatile` stops the compiler from caching or eliding accesses to a variable, **not** from reordering non-volatile buffer writes around a pointer update (and on out-of-order/weakly ordered cores, hardware store buffers can also reorder writes).
- On host (`FW_HOST_HIL`), `fw_arch.h` uses C11 `_Atomic uint32_t` with explicit `memory_order_acquire` / `memory_order_release`.
- On Cortex-M4 (`FW_TARGET_STM32F4`), `fw_dmb()` emits `dmb 0xF` around index updates so packet bytes in SRAM are committed before `head`/`wr_idx` becomes visible to the consumer/DMA.

## 4. `.noinit` Watchdog Breadcrumbs

Instead of blinking an LED forever when a task stalls, `sched_wdog_service()` writes a `fault_breadcrumb_t` struct (stalled task ID, tick, max `DWT->CYCCNT` delta, CRC-16) into the `NOLOAD` `.noinit` SRAM section and withholds the `IWDG->KR = 0xAAAA` refresh. After the hardware watchdog resets the MCU, `Reset_Handler` zeroes `.bss` and copies `.data`, leaving `.noinit` untouched so `fault_log_check_on_boot()` can recover the breadcrumb and emit a `TLM_TYPE_FAULT_REPORT` packet over UART.
