"""Compile and run PC HIL tests, multi-threaded lock-free stress tests, and freestanding target check."""

import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
BUILD = ROOT / "sim_build"


def run_cmd(cmd: list[str], label: str) -> None:
    print(f"=== {label} ===")
    res = subprocess.run(cmd, cwd=ROOT)
    if res.returncode != 0:
        raise RuntimeError(f"{label} failed with exit code {res.returncode}")


def main() -> int:
    gcc = shutil.which("gcc")
    if not gcc:
        print("ERROR: gcc not found in PATH.")
        return 1

    BUILD.mkdir(exist_ok=True)
    exe_ext = ".exe" if sys.platform == "win32" else ""

    common_flags = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-O2", "-Iinclude"]
    src_files = [
        "src/zc_spsc_ring.c",
        "src/cobs_crc16.c",
        "src/stm32_uart_dma.c",
        "src/sched_wdog.c",
        "src/ssd1315_oled_spi.c",
    ]

    hil_bin = str(BUILD / f"test_hil_suite{exe_ext}")
    run_cmd(
        [gcc, *common_flags, "-Ihil", *src_files, "hil/stm32f4_hil_bus.c", "tests/test_hil_suite.c", "-o", hil_bin],
        "[1/4] Compile HIL testbench",
    )
    run_cmd([hil_bin], "[2/4] Run 6-suite PC HIL testbench")

    spsc_bin = str(BUILD / f"test_spsc_threads{exe_ext}")
    run_cmd(
        [gcc, *common_flags, "-pthread", "src/zc_spsc_ring.c", "tests/test_spsc_threads.c", "-o", spsc_bin],
        "[3/4] Compile & run multi-threaded SPSC/Bip-Buffer stress test",
    )
    run_cmd([spsc_bin], "[3b/4] Execute 1M+500k lock-free pthread benchmark")

    target_objs = []
    target_srcs = [*src_files, "target/startup_stm32f4.c", "target/main_stm32.c"]
    print("=== [4/4] Freestanding STM32F4 target compile check (-DFW_TARGET_STM32F4) ===")
    for s in target_srcs:
        obj = str(BUILD / f"{Path(s).stem}.o")
        target_objs.append(obj)
        res = subprocess.run(
            [gcc, *common_flags, "-ffreestanding", "-DFW_TARGET_STM32F4", "-c", s, "-o", obj],
            cwd=ROOT,
        )
        if res.returncode != 0:
            raise RuntimeError(f"Freestanding compile failed for {s}")
    print(f"Freestanding STM32F4 compile check OK ({len(target_objs)} objects, 0 warnings).")
    print("\nALL CHECKS PASSED.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
