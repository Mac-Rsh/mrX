# mrX CI 说明

本目录包含 mrX 的本地与 GitHub Actions CI
测试、交叉编译及芯片平台编译检查脚本与配置，工作流定义在 [.github/workflows/ci.yml](../.github/workflows/ci.yml)。

## 目录结构

```text
ci/
├── README.md                   # 本文档
├── constraints.txt             # CI Python 依赖版本（包含覆盖率工具及传递依赖）
├── coveragerc                  # Python 覆盖率范围与门槛（scripts/ci >= 60%）
├── run.py                      # 多目标 CI 主运行脚本（Host CLI、Windows 仿真测试、裸机交叉编译）
├── baremetal/                  # 裸机交叉编译资源（无厂商 SDK）
│   ├── Kconfig                 # 裸机 CI 专用 Kconfig（扩展 D/I-cache stub 选项）
│   ├── baremetal.lds           # 裸机交叉编译链接脚本
│   ├── stub.c                  # 裸机最小 port 层桩实现
│   └── configs/
│       ├── minimal.config      # 仅核心内核的最小配置
│       ├── test.config         # 全功能（含驱动、文件系统、模块与测试）32 位裸机配置
│       └── extra.config        # 扩展配置（启用 D/I-cache stub、RV32C、XTrace CTF、XStore NAND）
├── win/                        # Windows 仿真与单元测试资源
│   ├── main.c                  # Windows 测试入口（初始化 mr_user_init 并运行 MR_TEST）
│   ├── sim_test.c              # Windows 仿真外设测试集（GPIO/UART/SPI 等）
│   └── configs/
│       ├── test.config         # Win64 全功能测试（内部 libc 实现）
│       ├── win32.config        # Win32 全功能测试（内部 libc 实现）
│       ├── host_libc.config    # Win64 全功能测试（宿主机标准库 libc 回退实现）
│       └── xvm_ctf.config      # Win64 XVM RV32C + 私有循环缓存 + XTrace CTF 测试配置
├── platforms/                  # 各芯片平台官方 SDK 编译检查（不链接固件）
│   ├── compile.py              # CH32 与 Zynq-7000 平台编译检查脚本
│   ├── ch32/                   # WCH CH32 HardTree 测试配置（ch32v003 / ch32v203 / ch32v307）
│   ├── stm32/                  # ST STM32 编译检查脚本、最小板级头文件及 HardTree 配置（f103 / f407 / h563 / h743）
│   └── zynq7000/               # Xilinx Zynq-7000 HardTree 测试配置（zed）
└── xvm_isa/                    # 上游 riscv-tests ISA 测试适配
    ├── build.py                # 将 riscv-tests 汇编用例编译为 XVM ROM/RAM 数组
    ├── link.ld                 # 访客 ISA 测试链接脚本
    ├── riscv_test.h            # riscv-tests 宏适配
    └── runner.h                # XVM 运行器封装
```

## GitHub Actions 流水线

触发条件：

- `push` / `pull_request` 到 `master`、`main`、`develop` 分支；新 push 自动取消同分支旧运行，新
  PR 更新自动取消同 PR 旧运行。
- `workflow_dispatch` 手动触发；默认使用固定 SDK 版本，勾选 `upstream_sdk` 可检查上游最新
  SDK 兼容性。
- `schedule` 每天 `00:00 UTC` 在默认分支运行全部 8 个厂商平台目标的上游 SDK
  兼容性检查及 Win64 Sanitizer 检测。

| Job                 | 运行环境       | 触发时机                                           | 覆盖内容                                                                                                                                                    | 产物                                         |
|---------------------|----------------|----------------------------------------------------|-------------------------------------------------------------------------------------------------------------------------------------------------------------|----------------------------------------------|
| `scripts-test`      | `ubuntu-24.04` | push / PR / 手动                                   | `scripts/tests` 单元测试；`scripts` 和 `ci` 的 Python 语句覆盖率 ≥ 60%（不含测试代码）                                                                      | `python-coverage`（`coverage.xml`）          |
| `win-sim-test`      | `windows-2025` | push / PR / 手动                                   | `win64`、`win64-host-libc`、`win64-xvm-ctf`（含 `riscv-tests` `private`/`shared`/`off` 三种循环缓存模式）、`win32`；前三项 C 行覆盖率分别 ≥ 80% / 83% / 80% | `c-coverage-<name>`（HTML + `coverage.xml`） |
| `win-sim-sanitize`  | `windows-2025` | 定时 / 手动                                        | 使用 CLANG64 对 Win64 运行 ASan + UBSan 检测（`--sanitize`），检测失败时 job 标红                                                                           | `win64-sanitizer-log`                        |
| `baremetal-compile` | `ubuntu-24.04` | push / PR / 手动                                   | `arm-none-eabi`（`test`/`minimal`/`extra`）与 `riscv32`（`test`）裸机交叉编译链接检查                                                                       | —                                            |
| `stm32-compile`     | `ubuntu-24.04` | PR 检查 `f407`/`h563`；push/定时/手动检查全部 4 颗 | 使用官方 STM32Cube HAL/CMSIS 头文件编译 STM32 平台对象（`f103`/`f407`/`h563`/`h743`）                                                                       | —                                            |
| `ch32-compile`      | `ubuntu-24.04` | PR 检查 `ch32v003`；push/定时/手动检查全部 3 颗    | 使用官方 WCH EVT 头文件编译 CH32 平台对象（`ch32v003`/`ch32v203`/`ch32v307`）                                                                               | —                                            |
| `zynq7000-compile`  | `ubuntu-24.04` | push / PR / 定时 / 手动                            | 使用官方 Xilinx embeddedsw BSP 头文件编译 ZedBoard CPU0 平台对象                                                                                            | —                                            |

平台编译检查仅在临时目录暂存官方头文件并编译代表性驱动与 HardTree
实例的对象文件，不进行固件链接或板上运行。PR、push 与默认手动运行使用脚本中固定的
SDK 提交；定时任务与 `upstream_sdk` 则拉取官方仓库默认分支当次 `HEAD`（STM32 同步使用该
Cube 提交引用的子模块版本），日志会记录实际 SDK 提交以便定位上游变动。

CI 使用 [constraints.txt](constraints.txt) 固定 Python 包版本，外部 GitHub
Actions 固定到完整提交 SHA；runner 固定 OS 系列，系统镜像和 apt/MSYS2 包版本会在日志中记录。

## Kconfig 预设说明

| 预设路径                              | 适用目标                    | 说明                                                                                        |
|---------------------------------------|-----------------------------|---------------------------------------------------------------------------------------------|
| `ci/win/configs/test.config`          | `win64`                     | Win64 默认全功能测试，启用内部 libc、全部驱动/文件系统/模块与 `MR_USE_TEST`                 |
| `ci/win/configs/win32.config`         | `win32`                     | Win32 全功能测试，关闭 `MR_USE_ARCH_64B`，验证 32 位指针与对齐逻辑                          |
| `ci/win/configs/host_libc.config`     | `win64`                     | 切换至宿主机标准库 libc 回退实现（`*_STD`），同时开启 `XBUS_TRACE`、`XFSM_TRACE`、`SYSVIEW` |
| `ci/win/configs/xvm_ctf.config`       | `win64`                     | 精简运行时，专注验证 XVM RV32C、循环缓存与 XTrace CTF                                       |
| `ci/baremetal/configs/test.config`    | `arm-none-eabi` / `riscv32` | 32 位裸机全功能交叉编译检查（无厂商 SDK）                                                   |
| `ci/baremetal/configs/minimal.config` | `arm-none-eabi`             | 最小内核裁剪配置（关闭高分辨率时钟、驱动、文件系统与模块）                                  |
| `ci/baremetal/configs/extra.config`   | `arm-none-eabi`             | 额外启用 `MR_USE_DCACHE`/`MR_USE_ICACHE` stub、RV32C 与 XTrace CTF                          |

## 本地运行指南

所有命令均在仓库根目录执行。首次运行前请安装 Python 依赖：

```bash
python -m pip install -r scripts/requirements.txt
# 若需与 CI 完全一致的依赖版本（可选加 coverage / gcovr）
python -m pip install -c ci/constraints.txt -r scripts/requirements.txt
```

运行注意事项：

- `ci/run.py` 的 C 构建与测试在同一检出目录内一次仅允许运行一个实例（即使指定不同的
  `--build-dir`）；需要并行时请使用独立检出目录，运行期间勿手动安装或卸载平台。
- 复用 `--build-dir` 并启用 `--coverage` 时，脚本会在构建前清理旧的
  `coverage.xml` 与 `coverage/`，避免构建失败后误读历史报告。

### 1. 仅运行 Python CLI 单元测试

```bash
python ci/run.py --only-scripts
```

### 2. 运行 Windows C 测试套件（需要 MSYS2 MinGW-w64 或 CLANG64）

```powershell
# 默认 win64 全量测试（自动探测 PATH 或 C:\msys64\ucrt64\bin\gcc.exe）
python ci/run.py --target win64

# 指定配置与编译选项（如 host-libc + -O2 + -Werror）
python ci/run.py --skip-scripts --target win64 --config ci/win/configs/host_libc.config --optimize --werror

# 使用 CLANG64 运行 ASan + UBSan 检查
python ci/run.py --skip-scripts --sanitize --cc C:\msys64\clang64\bin\clang.exe

# 运行单个测试套件或用例
python ci/run.py --skip-scripts --target win64 --suite xvm
python ci/run.py --skip-scripts --target win64 --case xvm rv32_add

# 运行上游 riscv-tests（需本地已有 checkout 与 riscv64-unknown-elf-gcc）
python ci/run.py --skip-scripts --target win64 --config ci/win/configs/xvm_ctf.config --riscv-tests build/upstream/riscv-tests --riscv-tests-loop private --suite xvm_riscv_tests
```

### 3. 裸机交叉编译检查

```bash
python ci/run.py --skip-scripts --target arm-none-eabi --config ci/baremetal/configs/test.config
python ci/run.py --skip-scripts --target riscv32 --config ci/baremetal/configs/test.config
```

### 4. 芯片平台编译检查

需先安装对应交叉工具链与 mrX 平台包；切换目标平台或改跑裸机交叉编译前，需先执行
`python scripts/cli.py platform uninstall` 卸载当前已安装平台：

```bash
# STM32（支持目标：f103 / f407 / h563 / h743）
python scripts/cli.py platform install -i arch/st/stm32/install.toml
python ci/platforms/stm32/compile.py h563

# CH32（支持目标：ch32v003 / ch32v203 / ch32v307）
python scripts/cli.py platform install -i arch/wch/ch32/install.toml
python ci/platforms/compile.py ch32v003

# Zynq-7000（支持目标：zed）
python scripts/cli.py platform install -i arch/xilinx/zynq7000/install.toml
python ci/platforms/compile.py zed
```

在任一平台编译命令后追加 `--upstream-sdk`，即可在本地复现与每日定时任务相同的上游默认分支
`HEAD` SDK 检查；也可用 `--cc` 显式指定交叉编译器路径。

## 常用脚本参数速查

### `ci/run.py`

| 参数                                           | 说明                                                              |
|------------------------------------------------|-------------------------------------------------------------------|
| `--target {arm-none-eabi,riscv32,win32,win64}` | 指定目标配置（默认 `win64`）                                      |
| `--cc CC`                                      | 指定 C 编译器可执行文件路径                                       |
| `--config CONFIG`                              | 指定 Kconfig `.config` 预设路径                                   |
| `--build-dir BUILD_DIR`                        | 指定构建输出目录（默认 `build/ci/<target>`）                      |
| `--jobs`, `-j JOBS`                            | 并行编译任务数                                                    |
| `--skip-scripts` / `--only-scripts`            | 跳过或仅运行 Python `scripts/tests`                               |
| `--keep-platform`                              | 运行结束后保留已安装的 `platform/` 文件                           |
| `--pthread` / `--no-pthread`                   | 启用（默认）或关闭 `MR_USE_TEST_PTHREAD` 并发测试（仅宿主机目标） |
| `--coverage` / `--coverage-min-lines PERCENT`  | 生成 gcov/gcovr C 行覆盖率报告并校验最低百分比（仅宿主机目标）    |
| `--sanitize`                                   | 使用 MSYS2 CLANG64 启用 ASan 与 UBSan 检测（Win64 host-libc）     |
| `--optimize` / `--werror`                      | 为 Windows C 测试启用 `-O2` 优化 / `-Werror`                      |
| `--suite SUITE` / `--case SUITE NAME`          | 仅运行指定的单个 `MR_TEST` 套件或用例                             |
| `--test-timeout TEST_TIMEOUT`                  | C 测试运行超时秒数（默认 `600`）                                  |
| `--riscv-tests RISCV_TESTS`                    | 指定上游 `riscv-tests` 本地检出目录并编译注册访客 ISA 测试        |
| `--riscv-tests-loop {off,shared,private}`      | 覆盖上游 RV32 测试构建的 XVM 循环缓存模式                         |

### 平台编译脚本（`ci/platforms/compile.py`、`ci/platforms/stm32/compile.py`）

| 参数             | 说明                                                                                                                  |
|------------------|-----------------------------------------------------------------------------------------------------------------------|
| 位置参数         | 目标芯片标识（`stm32/compile.py`：`f103`/`f407`/`h563`/`h743`；`compile.py`：`ch32v003`/`ch32v203`/`ch32v307`/`zed`） |
| `--cc CC`        | 指定交叉编译器可执行文件路径                                                                                          |
| `--upstream-sdk` | 使用官方 SDK 仓库默认分支的最新 `HEAD` 进行编译检查                                                                   |
