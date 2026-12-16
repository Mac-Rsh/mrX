# mrX CI 说明

本目录包含 mrX 的本地测试、交叉编译及芯片平台编译检查脚本与配置。GitHub Actions
工作流定义在 [.github/workflows/ci.yml](../.github/workflows/ci.yml)。

## 目录结构

```text
ci/
├── README.md                   # 本文档
├── constraints.txt             # CI Python 依赖版本（包含覆盖率工具及传递依赖）
├── coveragerc                  # Python 覆盖率范围与门槛（scripts/ci >= 60%）
├── run.py                      # 统一 CI 入口及单目标构建执行器
├── scheduler.py                # 本地 CI 矩阵、预检及调度
├── build.py                    # 并发参数与厂商平台对象编译
├── report.py                   # 简洁日志摘要与耗时格式
├── display.py                  # 简洁的阶段及心跳输出
├── toolchain.py                # 编译器发现、能力探测和独立进程环境
├── toolchains.toml             # 自动安装规则及固定归档摘要
├── install.py                  # 显式授权的缺失工具链与依赖安装
├── sdk_cache.py                # 厂商 SDK 头文件缓存及网络重试
├── workspace.py                # CI 私有源码快照与输出目录互斥保护
├── baremetal/                  # 裸机交叉编译资源（无厂商 SDK）
│   ├── Kconfig                 # 裸机 CI 专用 Kconfig（扩展 D/I-cache stub 选项）
│   ├── baremetal.lds           # 裸机交叉编译链接脚本
│   ├── stub.c                  # 裸机最小 port 层桩实现
│   └── configs/
│       ├── minimal.config      # 仅核心内核的最小配置
│       ├── test.config         # 全功能（含驱动、文件系统与测试）32 位裸机配置
│       └── extra.config        # 扩展配置（启用 D/I-cache stub 与内核 trace）
├── consumer/                   # 仓库外部 CMake 消费 mrX::mrx 的最小验证工程
│   ├── CMakeLists.txt          # 外部工程 CMakeLists（add_subdirectory + MRX_* 参数）
│   ├── app.config              # 外部消费最小 Kconfig 配置
│   ├── board.hts               # 外部消费最小 HardTree 描述
│   ├── port.c                  # 应用侧自备最小端口实现
│   ├── main.c                  # 启动与 initcall 注册段验证入口
│   └── run.py                  # 在仓库外临时目录执行生成、配置、编译、链接与启动测试
├── win/                        # Windows 仿真与单元测试资源
│   ├── main.c                  # Windows 测试入口（初始化 mr_user_init 并运行 MR_TEST）
│   ├── sim_test.c              # Windows 仿真外设测试集（GPIO/UART/SPI 等）
│   └── configs/
│       ├── test.config         # Win64 全功能测试（内部 libc 实现）
│       ├── win32.config        # Win32 全功能测试（内部 libc 实现）
│       └── host_libc.config    # Win64 全功能测试（宿主机标准库 libc 回退实现）
└── platforms/                  # 各芯片平台官方 SDK 编译检查（不链接固件）
    ├── compile.py              # CH32 与 Zynq-7000 平台编译检查脚本
    ├── ch32/                   # WCH CH32 HardTree 测试配置（ch32v003 / ch32v203 / ch32v307）
    ├── stm32/                  # ST STM32 编译检查脚本、最小板级头文件及 HardTree 配置（f103 / f407 / h563 / h743）
    └── zynq7000/               # Xilinx Zynq-7000 HardTree 测试配置（zed）
```

## GitHub Actions 流水线

触发条件：

- `push` / `pull_request` 到 `master`、`main`、`develop` 分支；新 push 自动取消同分支旧运行，新
  PR 更新自动取消同 PR 旧运行。
- `workflow_dispatch` 手动触发；默认使用固定 SDK 版本，勾选 `upstream_sdk` 可检查上游最新
  SDK 兼容性。
- `schedule` 每天 `00:00 UTC` 在默认分支运行全部 8 个厂商平台目标的上游 SDK
  兼容性检查及 Win64 Sanitizer 检测。

| Job                 | 运行环境       | 触发时机                                           | 覆盖内容                                                                                                                             | 产物                                         |
|---------------------|----------------|----------------------------------------------------|--------------------------------------------------------------------------------------------------------------------------------------|----------------------------------------------|
| `scripts-test`      | `ubuntu-24.04` | push / PR / 手动                                   | actionlint 工作流检查、`scripts/tests` 单元测试；`scripts` 和 `ci` 的 Python 语句覆盖率 ≥ 60%（不含测试代码），结果写入 Step Summary | `python-coverage`（`coverage.xml`）          |
| `win-sim-test`      | `windows-2025` | push / PR / 手动                                   | `win64`、`win64-host-libc`、`win32`（全量 `--werror`）；前两项 C 行覆盖率分别 ≥ 80% / 83% 并写入 Step Summary                        | `c-coverage-<name>`（HTML + `coverage.xml`） |
| `win-sim-sanitize`  | `windows-2025` | PR / 定时 / 手动                                   | 使用 CLANG64 对 Win64 运行 ASan + UBSan 检测（`--sanitize`），检测失败时 job 标红                                                    | `win64-sanitizer-log`                        |
| `baremetal-compile` | `ubuntu-24.04` | push / PR / 手动                                   | `arm-none-eabi`（单 job 依次编译 `test`/`minimal`/`extra`）与 `riscv32`（`test`）裸机交叉编译链接检查（全量 `--werror`）             | —                                            |
| `stm32-compile`     | `ubuntu-24.04` | PR 检查 `f407`/`h563`；push/定时/手动检查全部 4 颗 | 使用官方 STM32Cube HAL/CMSIS 头文件编译 STM32 平台对象（`f103`/`f407`/`h563`/`h743`）                                                | —                                            |
| `ch32-compile`      | `ubuntu-24.04` | PR 检查 `ch32v003`；push/定时/手动检查全部 3 颗    | 使用官方 WCH EVT 头文件编译 CH32 平台对象（`ch32v003`/`ch32v203`/`ch32v307`）                                                        | —                                            |
| `zynq7000-compile`  | `ubuntu-24.04` | push / PR / 定时 / 手动                            | 使用官方 Xilinx embeddedsw BSP 头文件编译 ZedBoard CPU0 平台对象                                                                     | —                                            |
| `cmake-consumer`    | `ubuntu-24.04` | push / PR / 手动                                   | 在仓库外临时目录消费 `mrX::mrx`，跑完 Kconfig/HTC/sections、CMake 配置、编译、链接与启动校验                                         | —                                            |

平台编译检查仅在临时目录暂存官方头文件并编译代表性驱动与 HardTree
实例的对象文件，不进行固件链接或板上运行。PR、push 与默认手动运行使用脚本中固定的
SDK 提交；定时任务与 `upstream_sdk` 则拉取官方仓库默认分支当次 `HEAD`（STM32 同步使用该
Cube 提交引用的子模块版本），日志会记录实际 SDK 提交以便定位上游变动。

CI 使用 [constraints.txt](constraints.txt) 固定 Python 包版本，外部 GitHub
Actions 固定到完整提交 SHA；runner 固定 OS 系列，系统镜像和 apt/MSYS2 包版本会在日志中记录。

## Kconfig 预设说明

| 预设路径                              | 适用目标                    | 说明                                                                |
|---------------------------------------|-----------------------------|---------------------------------------------------------------------|
| `ci/win/configs/test.config`          | `win64`                     | Win64 默认全功能测试，启用内部 libc、驱动、文件系统与 `MR_USE_TEST` |
| `ci/win/configs/win32.config`         | `win32`                     | Win32 全功能测试，关闭 `MR_USE_ARCH_64B`，验证 32 位指针与对齐逻辑  |
| `ci/win/configs/host_libc.config`     | `win64`                     | 切换至宿主机标准库 libc 回退实现（`*_STD`），同时开启内核 trace     |
| `ci/baremetal/configs/test.config`    | `arm-none-eabi` / `riscv32` | 32 位裸机全功能交叉编译检查（无厂商 SDK）                           |
| `ci/baremetal/configs/minimal.config` | `arm-none-eabi`             | 最小内核裁剪配置（关闭高分辨率时钟、驱动和文件系统）                |
| `ci/baremetal/configs/extra.config`   | `arm-none-eabi`             | 额外启用 `MR_USE_DCACHE`/`MR_USE_ICACHE` stub 与内核 trace          |

Windows 预设均运行 `can` 公共层测试和 `win_sim` 中的 CAN 仿真测试。Win64 默认预设
启用 CAN-FD，Win32 和 Win64 `host_libc` 预设仅启用 Classic CAN。裸机 `test` 和
`extra` 预设分别交叉编译 CAN-FD 和 Classic CAN。

## 本地运行指南

所有命令均在仓库根目录执行。本地 CI 需要 Git（检出目录，不要求提交当前修改）。
Python 3.11+ 和 Git 是基础前提。无参数运行完整本地矩阵，默认只复用本机工具链：

```bash
python ci/run.py
python ci/run.py --check
python ci/run.py --list
python ci/run.py --dry-run
python ci/run.py --parallel 2 --jobs 4
python ci/run.py --verbose
python ci/run.py --plain
python ci/run.py --job win64 --job f407
python ci/run.py --install-missing
```

默认矩阵共 18 个验证任务，覆盖 Python 单元测试（含 60% 覆盖率门槛）、Windows 三种配置、
Sanitizer、ARM 三种配置、RV32、四种 STM32、三种 CH32、Zynq 和 CMake Consumer。
本地 Windows x64 支持原生 Windows 测试；其他宿主系统不执行 Windows EXE。
CMake Consumer 在 Windows/Linux x64 上运行。SDK 默认采用固定提交，`--upstream-sdk`
显式选择上游 HEAD。GitHub Actions 专用的 actionlint、上传产物等步骤不属于本地矩阵。

每个 Job 保留独立工作区，完整日志位于 `build/ci/suites/suite-*/<job>.log`。
终端使用类似 CMake/Ninja 的逐行文本输出：`--` 表示状态信息，
`[n/total] PASS/FAIL` 表示已结束的 Job，附耗时及可识别的测试/覆盖率指标。
任务阶段发生变化时及时输出状态，例如平台安装、指定 SDK 仓库的获取与检出、配置生成、
编译、链接和测试；同一阶段的编译计数与等待提示间隔至少 10 秒。预检仍每 10 秒输出
心跳。没有新日志不代表任务故障，也不代表重复执行了测试。不使用动态面板、进度条或控制字符；
交互式终端与重定向输出使用同一格式，`--plain` 保留为兼容参数。
默认仅在 `--check` 或 `--verbose` 时列出编译器完整路径。失败时优先显示实际错误，
省略内部 Runner 前缀及不必要的 Traceback 帧。安装缓存被占用等预检失败归入 BLOCKED。
最终结果另存
`summary.txt`，原始日志不截断。若需在终端查看完整日志，可加 `--verbose`，
每个 Job 完成后集中输出其日志，避免并行任务交错。缺失依赖的 BLOCKED 和执行失败的 FAIL
均使入口返回非零；不支持的宿主目标标记 SKIP（不计为通过）。`--fail-fast` 遇到预检失败时
不启动构建；执行失败后停止调度新任务，已启动任务正常结束。`--parallel` 默认 1，
`--jobs` 控制每个构建任务的编译并发数，包括 Windows、裸机、厂商平台和 CMake Consumer。
矩阵模式下未指定 `--jobs` 时，按逻辑 CPU 数除以 `--parallel` 向下取整，限制在 1～8；
例如 `--parallel 2 --jobs 4` 最多同时运行两个任务，每个任务最多并发编译 4 个源文件。
平台和 Consumer 独立入口也支持 `--jobs` / `-j`。

同一次预检中，相同 Python 依赖组合只复用成功的检查结果；安装依赖或工具链时清空记录。
检查失败的任务仍单独报告，后续任务会重新检查。

### 厂商 SDK 缓存

STM32、CH32、Zynq 的 SDK 头文件共享 `build/ci/sdk-cache/` 缓存，按仓库 URL、
实际 Git commit、头文件选择范围及子模块元数据需求区分条目。每次先校验清单和文件
SHA256，再将完整头文件复制到独立 Job；缓存不保留 Git 对象库，不依赖后续懒加载。
固定 commit 的有效缓存可以离线复用，`--upstream-sdk` 则每次联网解析实际 HEAD，
不会把旧缓存误当成最新版本。STM32 的 CMSIS、HAL、Device 分别缓存。

首次获取或缓存损坏时重新下载，网络相关 fetch/checkout/元数据读取失败最多尝试 3 次，
带退避等待；证书验证错误及非网络错误不盲目重试。Git SSL 验证保持开启，不修改全局配置。
相同缓存键由文件锁保护，下载和校验成功后原子发布；其他 SDK 可并行获取。损坏条目保留为
`invalid-*`，不会被使用。需要清理缓存时，先停止所有 CI，再删除 `build/ci/sdk-cache/`。
此缓存不包含编译产物。终端显示下载、等待或重试状态，结果行注明 SDK 缓存命中数量，
完整诊断保留在 Job 日志中。

### 工具链发现与自动安装

- 优先使用显式 `--cc`、目标环境变量 `MRX_CC_WIN64`、`MRX_CC_WIN32`、
  `MRX_CC_SANITIZE`、`MRX_CC_ARM_NONE_EABI`、`MRX_CC_RISCV32`、
  `MRX_CC_CH32`、`MRX_CC_NATIVE`，其次扫描 PATH 和现有 MSYS2。
  自定义 MSYS2 目录可设置 `MSYS2_ROOT` 或 `MSYS2_LOCATION`。
- 显式编译器及环境变量指定的路径在切换独立工作区前解析为绝对路径。
  先校验编译目标和最小编译/链接/运行能力（交叉编译不运行固件），Windows 子进程
  排除识别出的冲突工具链 bin 目录并尽量避免系统错误弹窗。不会修改全局 PATH。
  Job 启动后仅追加所需的 Python 依赖路径，不重新插入其他缓存工具链目录。
- `--install-missing` 仅在全量或 `--job` 模式下授权安装；`--check`、`--list`、
  `--dry-run` 不安装。默认不自动修改机器环境。
  安装阶段沿用 `--` 状态行和 10 秒心跳，显示下载、校验、解压或包管理器操作；
  pip、pacman、apt 的完整输出保存在 `build/ci/install-logs/`。
- Python 缺失依赖按 `ci/constraints.txt` 安装到 `build/ci/python-deps/`，
  不修改全局 site-packages。已安装的 Python 依赖优先复用。
- Windows 利用现有 MSYS2 的 pacman 安装 GCC、Clang、交叉工具链等。
  Linux 支持已具备权限的 apt-get，不调用 sudo；无权限或没有支持的包管理器时，
  明确提示用户手动准备环境。包管理器验证仓库签名，具体版本取决于本机仓库；
  不自动升级整个 MSYS2 或操作系统。
- WCH GCC12 的 x64 Linux 1.92 和 Windows 1.91 归档固定下载地址和 SHA256
  （见 `ci/toolchains.toml`），安装到 `build/ci/toolchains/`。Windows 1.92
  未提供可核对的摘要，故采用有摘要的 1.91；亦可通过 `MRX_CC_CH32` 指定其他
  经能力验证的版本。所有安装完成后重新验证，不将安装成功等同于测试通过。
  请不要在其他 CI 正在使用同一系统工具链时进行包管理器安装。

也可以手动准备 Python 依赖：

```bash
python -m pip install -c ci/constraints.txt -r scripts/requirements.txt coverage gcovr
```

运行注意事项：

- `ci/run.py`、芯片平台编译入口与外部 CMake 消费检查为每次执行创建独立源码快照，复制当前检出目录中的已跟踪文件
  及未被 Git 忽略的新增文件，包含尚未提交的修改，不使用 Git HEAD 的内容。准备快照期间不要修改源码。
- 快照不复制原仓库已安装的平台、安装状态及生成配置/硬件头文件。Windows 和厂商平台在各自快照内
  自动安装，裸机目标使用干净快照；原仓库的安装状态不受影响。任务完成后自动删除快照。
- 默认输出目录为 `build/ci/<target>/job-*`（Sanitizer 为
  `build/ci/win64-sanitizers/job-*`，
  仅脚本测试为 `build/ci/scripts/job-*`）。可并行运行多个任务；显式指定相同
  `--build-dir`
  的并发任务会被拒绝，而不是覆盖对方的产物。日志打印实际输出目录。
  `--jobs` 仍可控制单次构建内部的并行编译。
- 仓库内的输出路径必须是 `build/` 的子目录，不能使用源码目录、仓库根目录或其祖先目录。
  外部输出路径必须是尚不存在、空的或已由 CI 使用的专用目录；输出目录内的符号链接、
  Windows 重解析点及硬链接文件会被拒绝。请勿手动将多个 Job 的输出目录设置成父子关系。
- 使用 `--keep-workspace` 可保留快照，便于调试构建产物或检查已安装平台；
  旧参数 `--keep-platform` 是其别名，不再保留或修改原仓库中的平台。
  默认清理快照后，构建产物中记录的临时源码路径可能不存在。
- 复用 `--build-dir` 并启用 `--coverage` 时，脚本会在构建前清理旧的
  `coverage.xml` 与 `coverage/`，避免构建失败后误读历史报告。

### 1. 仅运行 Python CLI 单元测试

```bash
python ci/run.py --only-scripts
```

### 2. 运行 Windows C 测试套件（需要 MSYS2 MinGW-w64 或 CLANG64）

```powershell
# 单独运行 win64（动态探测兼容工具链）
python ci/run.py --target win64

# 指定配置与编译选项（如 host-libc + -O2 + -Werror）
python ci/run.py --skip-scripts --target win64 --config ci/win/configs/host_libc.config --optimize --werror

# 使用 CLANG64 运行 ASan + UBSan 检查
python ci/run.py --skip-scripts --sanitize

# 运行单个测试套件或用例
python ci/run.py --skip-scripts --target win64 --suite fifo
python ci/run.py --skip-scripts --target win64 --case fifo push_pop
```

### 3. 裸机交叉编译检查

```bash
python ci/run.py --skip-scripts --target arm-none-eabi --config ci/baremetal/configs/test.config
python ci/run.py --skip-scripts --target riscv32 --config ci/baremetal/configs/test.config
```

### 4. 芯片平台编译检查

需先安装对应交叉工具链。脚本会在各自的临时源码快照中自动安装 mrX 平台包，
不需要手动安装或卸载原仓库的平台：

```bash
# STM32（支持目标：f103 / f407 / h563 / h743）
python ci/platforms/stm32/compile.py h563

# CH32（支持目标：ch32v003 / ch32v203 / ch32v307）
python ci/platforms/compile.py ch32v003

# Zynq-7000（支持目标：zed）
python ci/platforms/compile.py zed
```

在任一平台编译命令后追加 `--upstream-sdk`，即可在本地复现与每日定时任务相同的上游默认分支
`HEAD` SDK 检查；也可用 `--cc` 显式指定交叉编译器路径。

### 5. 外部 CMake 消费检查

安装 CMake、宿主机 GCC 和 Python 依赖后运行：

```bash
python ci/consumer/run.py
```

脚本在干净的源码快照和仓库外临时目录完成配置、构建和启动验证，不读取或修改原仓库已安装的平台。
显式指定 `--work-dir` 时，保留外部构建目录及该次源码快照，以便 CMake 后续访问源码；
同一外部工作目录不允许并发写入。

## 常用脚本参数速查

### `ci/run.py`

| 参数                                           | 说明                                                                                 |
|------------------------------------------------|--------------------------------------------------------------------------------------|
| `--target {arm-none-eabi,riscv32,win32,win64}` | 单目标配置（无参数则运行完整矩阵）                                                   |
| `--cc CC`                                      | 指定 C 编译器可执行文件路径                                                          |
| `--config CONFIG`                              | 指定 Kconfig `.config` 预设路径                                                      |
| `--build-dir BUILD_DIR`                        | 指定构建输出目录（默认在目标目录下自动创建唯一的 `job-*` 子目录）                    |
| `--jobs`, `-j JOBS`                            | 并行编译任务数                                                                       |
| `--skip-scripts` / `--only-scripts`            | 跳过或仅运行 Python `scripts/tests`                                                  |
| `--python-coverage`                            | 与 `--only-scripts` 配合，执行 Python 覆盖率检查（≥ 60%）                             |
| `--keep-workspace` / `--keep-platform`         | 保留本次任务的私有源码快照和平台（不影响原仓库）                                     |
| `--pthread` / `--no-pthread`                   | 启用（默认）或关闭 `MR_USE_TEST_PTHREAD` 并发测试（仅宿主机目标）                    |
| `--coverage` / `--coverage-min-lines PERCENT`  | 生成 gcov/gcovr C 行覆盖率报告；最低百分比参数需配合 `--coverage`（仅 Windows 目标） |
| `--sanitize`                                   | 使用 MSYS2 CLANG64 启用 ASan 与 UBSan 检测（Win64 host-libc）                        |
| `--optimize` / `--werror`                      | Windows C 测试启用 `-O2` / 所有 C 构建将警告视为错误                                 |
| `--suite SUITE` / `--case SUITE NAME`          | 仅运行指定的单个 `MR_TEST` 套件或用例（仅 Windows 目标）                             |
| `--test-timeout TEST_TIMEOUT`                  | C 测试运行超时秒数（默认 `600`）                                                     |

### 平台编译脚本（`ci/platforms/compile.py`、`ci/platforms/stm32/compile.py`）

| 参数             | 说明                                                                                                                  |
|------------------|-----------------------------------------------------------------------------------------------------------------------|
| 位置参数         | 目标芯片标识（`stm32/compile.py`：`f103`/`f407`/`h563`/`h743`；`compile.py`：`ch32v003`/`ch32v203`/`ch32v307`/`zed`） |
| `--cc CC`        | 指定交叉编译器可执行文件路径                                                                                          |
| `--upstream-sdk` | 使用官方 SDK 仓库默认分支的最新 `HEAD` 进行编译检查                                                                   |
