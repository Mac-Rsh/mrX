# mrX

<p align="left">
  <a href="https://github.com/Mac-Rsh/mrX/stargazers"><img src="https://img.shields.io/github/stars/Mac-Rsh/mrX?style=flat-square&logo=github&label=GitHub%20Stars" alt="GitHub stars"></a>
  <a href="https://github.com/Mac-Rsh/mrX/network/members"><img src="https://img.shields.io/github/forks/Mac-Rsh/mrX?style=flat-square&logo=github&label=GitHub%20Forks" alt="GitHub forks"></a>
  <a href="https://gitee.com/MacRsh/mrX/stargazers"><img src="https://gitee.com/MacRsh/mrX/badge/star.svg?theme=dark" alt="Gitee stars"></a>
  <a href="https://gitee.com/MacRsh/mrX/members"><img src="https://gitee.com/MacRsh/mrX/badge/fork.svg?theme=dark" alt="Gitee forks"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-Apache--2.0-blue?style=flat-square" alt="License"></a>
  <img src="https://img.shields.io/badge/Language-C-00599C?style=flat-square" alt="Language">
  <img src="https://img.shields.io/badge/Python-3.11+-3776AB?style=flat-square&logo=python&logoColor=white" alt="Python">
</p>

[简体中文](README.md) | English

**mrX** is a modular C infrastructure framework and toolchain for embedded
systems. Through unified port contracts and device models, it abstracts
underlying hardware and vendor SDK differences to provide kernel primitives, a
standalone C library, standard peripheral drivers, and a virtual file system for
bare-metal and RTOS firmware.

## Architecture Overview

```text
  +---------------------------------------------------------------------------+
  |              Your Application Project (Business Code / Build)             |
  +-----------------------------+-------------------------------+-------------+
                                | Call API / mr_user_init()     ^ Generate
                                v                               | headers &
  +-------------------------------------------------------------+ linker -----+
  |                               mrX Framework                               |
  |                                                                           |
  |  +---------------------------------------+-----------------------------+  |
  |  | Device Drivers (drivers/)             | File System (fs/)           |  |
  |  | GPIO/UART/I2C/SPI/ADC/DAC/DMA/TMR/PWM | VFS / RootFS / RamFS        |  |
  |  | WDT/FLASH/ETH/CAN/RAM + Ext. Drivers  |                             |  |
  |  +---------------------------------------+-----------------------------+  |
  |  | Kernel Services (kernel/)             | C Library (libc/)           |  |
  |  | Object/Clock/Timer/Work/Wait/IRQ      | malloc / string             |  |
  |  | FIFO/Slab/Hashmap/Log/Printf/Initcall | sprintf / sscanf            |  |
  |  +---------------------------------------+-----------------------------+  |
  |  +---------------------------------------------------------------------+  |
  |  | Platform Layer (platform/, installed from arch/ via platform cmd)   |  |
  |  | Kernel ports mr_port_* (Tick/IRQ/Output/Assert/Cache) + Backends    |  |
  |  +---------------------------------------------------------------------+  |
  +-----------------------------------^-------------------------^-------------+
                                      | platform install        | Pre-build
  +-----------------------------------+------+  +---------------+-------------+
  | Chip Port Repo (arch/)                   |  | Host CLI (python scripts)   |
  | STM32 / CH32 / Zynq-7000 / Windows       |  | kconfig / htc               |
  |                                          |  | platform / sections / mdk   |
  +------------------------------------------+  +-----------------------------+
```

## Key Features

- **On-Demand Configuration & Low Intrusion**: Every feature and resource budget
  is controlled via Kconfig (`MR_USE_*` / `MR_CFG_*`). Your project keeps its
  original directory layout, vendor SDK, and build system—just add the include
  path, compile the framework `.c` files, and call `mr_user_init()` at startup.
- **Unified Object Model & Linker Section Registration**: Built on `mr_object_t`
  with reference counting, class inheritance, and static/dynamic lifecycles.
  Initcalls, drivers, and unit test cases are automatically collected via linker
  sections (`sections.toml`).
- **Hardware Description Decoupled from Drivers**: Includes a DTS-like Hardware
  Tree Compiler (HTC) that compiles board-level `.hts` / `.htsi` files into
  `mr_hardgen.h`. Drivers instantiate by node path, `compatible`, `label`, and
  `alias`.
- **Unified Device Driver Framework**: Provides standardized device interfaces
  and lifecycle management across 14 peripheral classes (GPIO, UART, I2C, SPI,
  ADC, DAC, DMA, TMR, PWM, WDT, FLASH, ETH, CAN, RAM), supporting decoupled
  platform backends, GPIO bit-banged buses, and seamless integration of external
  expansion IC drivers.
- **Lightweight Virtual File System**: Provides uniform file and directory
  interfaces, RootFS, and the in-memory RamFS.
- **Comprehensive Tests & Documentation**: Built-in gtest-style unit test
  framework covering all subsystems, paired with structured documentation (quick
  start, API references, and peripheral `porting.md` contracts).

## Directory Structure

```text
mrX/
├── kernel/         # Kernel services: object, clock, timer, work, wait, FIFO, slab, hashmap, log, etc.
├── libc/           # Standalone C library: malloc, string, sprintf, sscanf
├── drivers/        # Device driver framework, standard peripherals, and external chip drivers
├── fs/             # Virtual file system (VFS), RootFS, and RamFS
├── include/        # Public headers and subsystem Kconfig files
├── arch/           # Installable platform port repository (not compiled directly)
├── platform/       # Active installed platform working copy (compiled into target)
├── scripts/        # Host-side Python CLI toolchain (Python 3.11+)
├── test/           # Unit test framework and subsystem test suites
├── benchmark/      # Standalone performance & image-size benchmark suite
├── document/       # Full documentation (Chinese)
├── Kconfig         # Top-level Kconfig entry
├── CMakeLists.txt  # CMake integration entry (exports mrX::mrx / mrX::test)
└── sections.toml   # Linker section definitions (initcall / driver / testcase)
```

## Supported Platforms

Platform ports live in `arch/` and are installed into `platform/` via
`python scripts platform install`:

| Platform             | Path                   | Description                                                                           | Docs                                             |
|:---------------------|:-----------------------|:--------------------------------------------------------------------------------------|:-------------------------------------------------|
| **STM32 (Generic)**  | `arch/st/stm32`        | Based on HAL/Cube projects; auto-detects peripheral registers & cache at compile time | [STM32 Port](arch/st/stm32/README.md)            |
| **WCH CH32**         | `arch/wch/ch32`        | Based on EVT SDK; covers CH32V00x / VM00X / V10x / V20x / V205 / V30x / V4x7          | [WCH CH32 Port](arch/wch/ch32/README.md)         |
| **Xilinx Zynq-7000** | `arch/xilinx/zynq7000` | Classic Vitis Standalone BSP for CPU0, with GIC and on-chip peripherals               | [Zynq-7000 Port](arch/xilinx/zynq7000/README.md) |
| **Windows (Host)**   | `arch/win`             | Host simulation and unit test execution                                               | [Windows Port](arch/win/README.md)               |

## Quick Start

> The commands below assume your working directory is the `mrX/` root and
> **Python 3.11+** is installed on the host.

### 1. Install Host Tool Dependencies

```bash
python -m pip install -r scripts/requirements.txt
```

### 2. Install a Target Platform

You must install a platform before running Kconfig so platform-specific options
appear in the menu (using STM32 as an example; substitute the corresponding
`install.toml` for CH32 or Windows):

```bash
python scripts platform install -i arch/st/stm32/install.toml
```

### 3. Configure Features & Generate Headers

```bash
# Open interactive menuconfig and generate include/mrX/mr_config.h
python scripts kconfig

# (Optional) Compile board-level .hts into include/mrX/mr_hardgen.h for hardware-tree drivers
python scripts htc -i <board>.hts
```

### 4. Integrate into Your Build & Linker Script

- **CMake Integration (recommended, CMake ≥ 3.20)**: Set `MRX_PORT_TARGET`,
  `MRX_PLATFORM_DIR`, `MRX_INCLUDE_DIRS`, and `MRX_BUILD_TESTS` as needed before
  `add_subdirectory(<mrX> ...)`, then link `mrX::mrx` (or both
  `mrX::mrx mrX::test` when building unit tests).
- **Manual / IDE Integration**: Add `<mrX>/include` to your compiler include
  paths and recursively collect `.c` source files from `kernel/`, `libc/`,
  `drivers/`, `fs/`, and `platform/` to link directly (**do not** include
  `arch/` or `test/`, and **do not** archive them into a static library first,
  or linker-section registrations will be stripped).
- **GNU ld Linker Script** (not needed for Keil MDK / armlink):

```bash
python scripts sections -i <linker_script>.lds
```

### 5. Initialize the Framework in Your Application

Call `mr_user_init()` once after low-level clocks and basic hardware
initialization are complete:

```c
#include <mrX.h>

int main(void) {
    /* 1. Complete board-level clock and startup initialization */

    /* 2. Initialize platform, enabled kernel services, and all registered initcalls */
    mr_user_init();

    /* 3. Enter application main loop */
    while (1) {
    }
}
```

For the complete integration guide, troubleshooting checklist, and Keil MDK
synchronization, see [Usage Guide](document/usage.md).

## Host CLI Quick Reference

The unified entry point is `python scripts` (`scripts/__main__.py`; run without
arguments to launch an interactive shell):

| Command                                             | Description                                                   |
|:----------------------------------------------------|:--------------------------------------------------------------|
| `python scripts platform install -i <install.toml>` | Install the specified platform port into `platform/`          |
| `python scripts kconfig [--no-ui]`                  | Launch menuconfig or generate `mr_config.h` non-interactively |
| `python scripts htc -i <board>.hts`                 | Compile `.hts` / `.htsi` into `mr_hardgen.h`                  |
| `python scripts sections -i <link>.lds`             | Idempotently inject mrX registration sections into GNU ld     |
| `python scripts mdk ...`                            | Synchronize or maintain Keil MDK project files                |
| `python scripts list`                               | List all available subcommands                                |

## Documentation Navigation

For the full index and peripheral `porting.md` guides, see
the [Documentation Index](document/README.md) (documents are currently written
in Chinese):

| Category             | Documents                                                                                                                                                                                                                             | Description                                                                    |
|:---------------------|:--------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|:-------------------------------------------------------------------------------|
| **Overview & Setup** | [Usage Guide](document/usage.md) · [Documentation Index](document/README.md)                                                                                                                                                          | End-to-end integration, build troubleshooting, Keil MDK sync, full index       |
| **Platform & Arch**  | [Platform Layer](document/platform/platform.md) · [ST Porting](document/arch/st/st.md) · [WCH Porting](document/arch/wch/wch.md)                                                                                                      | `platform install` spec, `mr_port_*` contracts, vendor conventions             |
| **Kernel & C Lib**   | [Kernel Services](document/kernel/README.md) · [C Library](document/libc/README.md) · [Malloc](document/libc/malloc.md) · [String](document/libc/string.md) · [Sprintf](document/libc/sprintf.md) · [Sscanf](document/libc/sscanf.md) | Object, Clock, Timer, Work, Wait, IRQ, Slab, FIFO, and standalone C library    |
| **Drivers & FS**     | [Driver Framework](document/drivers/driver.md) · [Driver Examples](document/drivers/examples.md) · [Virtual File System](document/fs/fs.md)                                                                                           | Unified device model, 14 standard peripherals, external ICs, VFS/RootFS/RamFS  |
| **Tools & Tests**    | [Host Scripts](document/scripts/README.md) · [Test Framework](document/test/test.md) · [Benchmarks](benchmark/README.md) · [Doc Style Guide](document/documentation.md)                                                               | `python scripts` CLI, unit tests, performance/size benchmarks, doc conventions |

## License

This project is licensed under the [Apache-2.0](LICENSE) License.
