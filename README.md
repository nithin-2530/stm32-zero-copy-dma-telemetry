# Zero-Copy Bare-Metal STM32 DMA & Lock-Free Telemetry Stack

A bare-metal C11 firmware stack for STM32F4 (`USART1` + `DMA2`, `SPI3` `SSD1315` OLED, `DWT`, `IWDG`) paired with a register-level PC Hardware-in-the-Loop (HIL) simulator and multi-threaded `pthread` concurrency tests.

The whole point is avoiding naive polling, single-byte UART interrupts, and extra buffer copies. Received bytes land in circular DMA RAM via `HT`, `TC`, and `IDLE` interrupts and get scanned directly inside a lock-free SPSC ring buffer; outbound packets are COBS-encoded and CRC-16 signed straight into a lock-free Bip-Buffer so `DMA2_Stream7` streams contiguous bursts with zero intermediate staging copies.

## Data Flow

```text
RX path:
  USART1->DR --(DMA2 Stream 2, CIRC)--> rx_dma_buf[256]
       |  (HTIF2 / TCIF2 / USART IDLE)
       v
  uart_dma_rx_sync() --(spsc_write)--> rx_ring (2048B lock-free SPSC)
                                            |  (spsc_peek_contiguous + memchr 0x00)
                                            v
                                       COBS decode + CRC-16 --> on_rx_packet()

TX path:
  tlm_packet_encode_wire() --(in-place COBS + CRC-16)--> tx_bip (2048B Bip-Buffer)
                                                              |  (zc_bip_peek -> M0AR/NDTR)
                                                              v
                                                         DMA2 Stream 7 --(TCIF7 ISR chaining)--> USART1->DR
```

## Wire Packet Format

Every frame is COBS-encoded and terminated with a `0x00` delimiter byte so damaged packets resync cleanly on the next `0x00`:

| Field | Size | Notes |
| :--- | :---: | :--- |
| `type` | 1 B | `0x01` sensor sample, `0x02` ping, `0x03` ack, `0x7F` boot fault report |
| `flags` | 1 B | Frame flags |
| `seq` | 2 B | Big-endian sequence number |
| `payload_len` | 2 B | Big-endian payload byte count (`0..256`) |
| `payload` | N B | Raw binary payload |
| `crc16` | 2 B | Big-endian CRC-16-CCITT (`poly 0x1021`, `init 0xFFFF`) over header + payload |

## Repo Layout

```text
stm32-zero-copy-dma-telemetry/
├── include/
│   ├── fw_arch.h            # Acquire/release atomics (C11 stdatomic on host, DMB on ARM)
│   ├── stm32f4_regs.h       # RM0383 register structs (physical MMIO or host HIL externs)
│   ├── zc_spsc_ring.h       # Lock-free SPSC byte ring & zero-copy Bip-Buffer APIs
│   ├── cobs_crc16.h         # COBS framing & CRC-16-CCITT packet helpers
│   ├── stm32_uart_dma.h     # Circular RX DMA + Bip-Buffer TX DMA driver context
│   ├── sched_wdog.h         # Cooperative DWT WCET scheduler + IWDG .noinit fault log
│   └── ssd1315_oled_spi.h   # SPI3 128x64 page buffer OLED driver
├── src/                     # Portable C11 firmware implementations
├── target/
│   ├── stm32f411ce.ld       # Flash/SRAM + NOLOAD .noinit linker script
│   ├── startup_stm32f4.c    # Cortex-M4 Reset_Handler and NVIC vector table
│   └── main_stm32.c         # Bare-metal main loop (fault recovery, RX/TX, OLED, IWDG)
├── hil/
│   ├── stm32f4_hil_bus.h    # PC register-level peripheral simulator interface
│   └── stm32f4_hil_bus.c    # DMA2 Stream2/7, USART1 IDLE, SPI3, IWDG, DWT simulation
├── tests/
│   ├── test_hil_suite.c     # 6-suite deterministic HIL testbench
│   └── test_spsc_threads.c  # Multi-threaded C11 atomics + pthread throughput stress test
└── run_tests.py             # Builds & runs HIL, pthread stress, and freestanding target check
```

## Verified Results (`python run_tests.py`)

Compiled with GCC 15.1.0 using `-std=c11 -Wall -Wextra -Werror -O2` (zero warnings across all host and `-ffreestanding -DFW_TARGET_STM32F4` builds):

1. **6-Suite PC HIL Testbench (`tests/test_hil_suite.c`):**
   - COBS multi-block (`255`-byte `0xFF` boundary + all-zero payloads) and CRC-16 corruption checks
   - Zero-copy Bip-Buffer wrap-around contiguity check across `2,000` variable-size reservations
   - `1,000`-packet fragmented circular RX DMA torture test (`HT=292`, `TC=291`, `IDLE=395`, `0` drops)
   - Noisy-wire fault injection (corrupted CRC + mid-frame `0x00`) with instant next-packet resync
   - Zero-copy TX DMA ISR descriptor chaining (`1,088` bytes / `32` frames) looped straight back into RX DMA
   - Cooperative `DWT->CYCCNT` WCET profiling, `IWDG` kick checks, simulated task hang writing a CRC-protected `.noinit` fault breadcrumb, warm-reset recovery on boot, and `SPI3` `SSD1315` `1,024`-byte framebuffer flush
2. **Multi-Threaded Lock-Free Concurrency Stress (`tests/test_spsc_threads.c` with `pthread`):**
   - **SPSC Byte Ring:** `1,000,000` variable-length messages (`16.69 MB`) across a `4 KB` ring — `0` errors
   - **Lock-Free Bip-Buffer:** `500,000` variable-length frames (`12.64 MB`) across a `4 KB` arena — `0` errors
3. **Freestanding Target Build Check:**
   - All 7 target `.c` translation units compile cleanly with `-ffreestanding -DFW_TARGET_STM32F4 -Wall -Wextra -Werror`.

## Building & Running

```bash
# Run HIL suite, pthread stress test, and freestanding STM32F4 compile check
python run_tests.py

# Or link a real STM32F411CE ELF image when arm-none-eabi-gcc is available:
arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -std=c11 -O2 -Wall -Wextra -Werror \
  -DFW_TARGET_STM32F4 -Iinclude -T target/stm32f411ce.ld -nostartfiles \
  src/*.c target/startup_stm32f4.c target/main_stm32.c -o sim_build/firmware.elf
```

Implementation notes on DMA `IDLE` handling, the lock-free Bip-Buffer wrap invariant, and `.noinit` post-mortem logging are in [NOTES.md](NOTES.md).
