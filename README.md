# Zero-Copy Bare-Metal STM32 DMA & Lock-Free Telemetry Stack

A bare-metal C11 firmware stack for STM32F4 (`USART1` + `DMA2`, `SPI3` `SSD1315` OLED, `DWT`, `IWDG`) paired with a register-level PC Hardware-in-the-Loop (HIL) simulator and multi-threaded `pthread` concurrency tests.

The whole point is avoiding naive polling, single-byte UART interrupts, and extra buffer copies. Received bytes land in circular DMA RAM via `HT`, `TC`, and `IDLE` interrupts and get scanned directly inside a lock-free SPSC ring buffer; outbound packets are COBS-encoded and CRC-16 signed straight into a lock-free Bip-Buffer so `DMA2_Stream7` streams contiguous bursts with zero intermediate staging copies.

## RX and TX Paths

- **RX (`USART1_RX` -> `DMA2_Stream2` -> SPSC Ring):** `DMA2_Stream2` runs in circular mode into a 256-byte hardware buffer. Half-transfer (`HTIF2`), transfer-complete (`TCIF2`), and UART idle-line (`USART_SR_IDLE`) interrupts call `uart_dma_rx_sync()`, advancing the producer index of a 2,048-byte lock-free SPSC ring (`zc_spsc_ring.c`). The main loop scans contiguous slices in place for `0x00` frame delimiters and runs COBS decode + CRC-16 check directly into the application packet handler.
- **TX (In-Place Encode -> Bip-Buffer -> `DMA2_Stream7` -> `USART1_TX`):** `tlm_packet_encode_wire()` reserves a contiguous slice from a 2,048-byte lock-free Bip-Buffer (`zc_bip_reserve`), writes the COBS-encoded frame and CRC-16 directly into that slice, and commits the actual length. `DMA2_Stream7` points `M0AR` and `NDTR` straight at the committed Bip-Buffer region and chains any queued follow-up region inside the `TCIF7` ISR once transmission finishes.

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

## Directory Structure

- `include/` & `src/` - Portable C11 firmware modules: acquire/release atomics (`fw_arch.h`), STM32F4 register definitions (`stm32f4_regs.h`), lock-free SPSC ring and Bip-Buffer (`zc_spsc_ring`), COBS + CRC-16 framing (`cobs_crc16`), UART DMA driver (`stm32_uart_dma`), DWT cooperative scheduler + `.noinit` watchdog fault logger (`sched_wdog`), and SPI3 SSD1315 OLED driver (`ssd1315_oled_spi`).
- `target/` - Cortex-M4 startup code (`startup_stm32f4.c`), linker script with `NOLOAD` `.noinit` section (`stm32f411ce.ld`), and bare-metal entry loop (`main_stm32.c`).
- `hil/` - Host-side register-level STM32F4 peripheral simulator (`DMA2` Streams 2 & 7, `USART1` `IDLE`, `SPI3`, `IWDG`, `DWT`).
- `tests/` - 6-suite deterministic HIL testbench (`test_hil_suite.c`) and multi-threaded `pthread` concurrency stress test (`test_spsc_threads.c`).
- `run_tests.py` - Builds and runs the HIL suite, `pthread` stress test, and `-ffreestanding -DFW_TARGET_STM32F4` compile check.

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
   - **SPSC Byte Ring:** `1,000,000` variable-length messages (`16.69 MB`) across a `4 KB` ring: `0` errors
   - **Lock-Free Bip-Buffer:** `500,000` variable-length frames (`12.64 MB`) across a `4 KB` arena: `0` errors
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
