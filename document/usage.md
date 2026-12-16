# 框架使用指南（Usage）

本文介绍将 mrX 接入现有应用工程的构建与接入契约，涵盖工具链要求、前置生成顺序、内部
`CMakeLists.txt` 接法（`mrX::mrx` / `mrX::test` 与 `MRX_*` 参数）、手工/IDE
集成、链接段处理以及 `mr_user_init()` 启动流程。

> [!NOTE]
> 下文 `python ./scripts ...` 默认在 **mrX 根目录**（包含 `Kconfig` 与
`CMakeLists.txt` 的目录）下执行；若在外部工程目录中调用，请将脚本路径替换为
`<mrX>/scripts`（未显式传入的默认输入/输出路径仍相对于 **mrX 根目录**
解析，显式传入的相对路径则相对于当前工作目录解析）。

---

## 接入总览与生成顺序

从配置到启动必须严格遵循以下顺序，后一步依赖前一步的产物或配置结果：

```text
1. 安装平台 (platform install，可选)
       │
       ▼
2. 配置功能 (kconfig) ──────────▶ mrX/mr_config.h          [必须在 CMake configure 之前]
       │
       ├──▶ 3. 硬件描述 (htc) ──▶ mrX/mr_hardgen.h          [开启 MR_USE_DRIVER 时必需]
       │
       ▼
4. CMake 配置与编译 (mrX::mrx / mrX::test)
       │
       ▼
5. 注入链接段 (sections，GNU ld 必需) ──▶ 最终链接
       │
       ▼
6. 调用 mr_user_init() 启动框架
```

各生成步骤的严格先后约束如下：

1. **先装平台，再做 Kconfig**：若使用仓库内置平台（`arch/`），`platform install` 会将平台
   `Kconfig` 复制到 `include/mrX/platform/`；先安装才能在 Kconfig
   中看到并启用平台配置项。若外部工程自行提供平台端口，则跳过此步并在 CMake 中设置
   `MRX_PLATFORM_DIR=""`。
2. **Kconfig 必须在 CMake configure（`add_subdirectory`）之前完成**：根
   `CMakeLists.txt` 在配置期即校验 `MRX_INCLUDE_DIRS` 或 `<mrX>/include/` 下是否存在
   `mrX/mr_config.h`，缺失会直接报 `FATAL_ERROR`。
3. **HTC 必须在编译前完成（启用 `MR_USE_DRIVER` 时）**：
   `<mrX/drivers/mr_hardtree.h>` 在 `MR_USE_DRIVER` 开启时会无条件
   `#include <mrX/mr_hardgen.h>`，修改 `.hts` 后需重新生成。
4. **链接段规则必须在最终链接前注入（GNU ld 工程）**：`sections` 原地修改 `.lds`/
   `.ld` 链接脚本，放入各注册段的 `KEEP` 和 `SORT` 规则；Keil MDK（`armlink`）与使用
   `-D__COFF_DOLLAR_SECTIONS__` 的 LLD/COFF 工程无需执行此步。

若采用 **仓库外生成**（推荐，保持 mrX 源码目录只读干净），生成头文件根目录
`<gen_inc>` 下需保持与 `<mrX>/include/` 一致的相对子目录层级：

```text
<gen_inc>/
└── mrX/
    ├── mr_config.h                    # kconfig -o <gen_inc>/mrX/mr_config.h
    └── mr_hardgen.h                   # htc -o <gen_inc>/mrX/mr_hardgen.h
```

再将 `<gen_inc>` 的 **绝对路径**传入 `MRX_INCLUDE_DIRS`，即可优先覆盖仓库内同名头文件。

---

## 工具链要求

| 组件         | 要求                                                                                   | 说明                                                                                                                                                |
|--------------|----------------------------------------------------------------------------------------|-----------------------------------------------------------------------------------------------------------------------------------------------------|
| **C 编译器** | GCC（`__GNUC__`）、Clang（`__clang__`）或 Arm Compiler / Keil MDK（`__ARMCC_VERSION`） | 必须支持 **C11**（CMake 目标声明 `c_std_11`）及 GNU/Clang 属性语法；**不支持 MSVC（`cl.exe`）**（`include/mrX/libc/mr_compiler.h` 会直接 `#error`） |
| **链接器**   | GNU `ld`、LLD（COFF 配合 `-D__COFF_DOLLAR_SECTIONS__`）或 Keil `armlink`               | 需支持保留并按名称排序自定义注册段（`mr_initcall.*`、`mr_testcase.*`、`mr_driver.*`）；禁止将 mrX 先归档为静态库（`.a`/`.lib`）后按常规方式链接     |
| **构建系统** | CMake ≥ 3.20（使用仓库 `CMakeLists.txt` 时）                                           | 或自行按源码清单组织编译的 Makefile / Ninja / Keil MDK 工程                                                                                         |
| **主机脚本** | Python 3.11+                                                                           | 需在 mrX 根目录安装脚本依赖：`python -m pip install -r ./scripts/requirements.txt`                                                                  |

---

## 1. 安装平台适配

mrX 的 tick、中断开关、控制台输出和硬件驱动后端由平台层提供。

- **使用仓库内置平台**：按 [Platform 文档](platform/platform.md) 选择目标平台安装（文件落盘至
  `<mrX>/platform/` 与 `<mrX>/include/mrX/platform/`）：

```bash
python ./scripts platform install -i ./arch/<vendor>/<target>/install.toml
```

- **由应用工程自备平台端口**：无需执行 `platform install`；使用 CMake 时将
  `MRX_PLATFORM_DIR` 设为空字符串 `""`，并通过应用源码或 `MRX_PORT_TARGET` 提供
  `<mrX/port/mr_port_*.h>` 与可选 `<mrX/platform/mr_platform.h>` 实现。

---

## 2. 配置功能（Kconfig）

mrX 通过两类宏裁剪功能和资源：

- `MR_USE_*`：模块功能开关（是否编译）。
- `MR_CFG_*`：静态资源或参数（缓冲区大小、队列深度、最大对象数等）。

在 mrX 根目录运行交互配置界面（默认读取 `Kconfig` 与 `.config`，生成
`include/mrX/mr_config.h`）：

```bash
python ./scripts kconfig
```

CI 或仓库外自动化构建时，可显式指定外部 `.config` 与仓库外输出路径并跳过交互界面：

```bash
python <mrX>/scripts kconfig --no-ui \
    -k <mrX>/Kconfig \
    -c <app>/app.config \
    -o <gen_inc>/mrX/mr_config.h
```

> [!NOTE]
> `mr_config.h`
是自动生成产物，不要手动修改。更多参数见 [Kconfig 脚本说明](scripts/kconfig/kconfig.md)。

---

## 3. 编译硬件描述（HTC，启用 `MR_USE_DRIVER` 时必需）

若开启了 `MR_USE_DRIVER`，编译前需生成 `mrX/mr_hardgen.h`（不启用驱动框架时可跳过）：

```bash
python <mrX>/scripts htc -i <board>.hts -o <gen_inc>/mrX/mr_hardgen.h
```

常用选项：

- `-I <目录>`：追加 `#include` 搜索路径（可多次指定）。
- `--no-cpp`：环境没有外部 C 预处理器或需跨环境一致性时使用内置预处理器。
- `--strict`：对超出标准 DTS 的 HTC 扩展语法输出告警。

每次修改 `.hts` 或硬件属性后都要重新运行一次 HTC。语法与 `MR_HT_*`
宏详见 [HTC 脚本说明](scripts/htc/htc.md) 和 [驱动框架](drivers/driver.md)。

---

## 4. 纳入应用构建

### 4.1 内部 CMake 接法（推荐）

仓库根目录的 `CMakeLists.txt`（要求 CMake ≥ 3.20）向外部工程暴露两个 `OBJECT`
库目标和四个配置参数。

#### 导出目标：`mrX::mrx` 与 `mrX::test`

| 目标        | 类型     | 源码范围                                                                                 | 接入说明                                                                                                             |
|-------------|----------|------------------------------------------------------------------------------------------|----------------------------------------------------------------------------------------------------------------------|
| `mrX::mrx`  | `OBJECT` | `kernel/`、`libc/`、`drivers/`、`fs/` 与可选 `MRX_PLATFORM_DIR`（不含 `arch/`、`test/`） | 核心框架目标；启用 `c_std_11` 并公开 `<mrX>/include`（及 `MRX_INCLUDE_DIRS`、`MRX_PORT_TARGET`）                     |
| `mrX::test` | `OBJECT` | `test/` 下全部 `.c`                                                                      | 仅在 `MRX_BUILD_TESTS=ON` 时定义；还需在 `mr_config.h` 中开启 `MR_USE_TEST`，启用驱动测试时提供相应的 `mr_hardgen.h` |

> [!IMPORTANT]
> **链接测试可执行程序时必须同时链接 `mrX::mrx` 与 `mrX::test`**。在 CMake 中，
`OBJECT` 库通过 `target_link_libraries(mrx_test PUBLIC mrX::mrx)`
仅传递头文件、编译选项等使用要求， **不会传递目标文件（`.o`）**；只链接 `mrX::test`
会导致链接期缺少内核与框架符号。正确写法如下：
>
> ```cmake
> target_link_libraries(test_app PRIVATE mrX::mrx mrX::test)
> ```
>
> 宿主机上若需运行基于 pthread 的并发测试（`test/kernel/fifo.c`、
`test/fs/concurrency.c`），需在测试目标额外定义 `MR_USE_TEST_PTHREAD` 并链接
`-lpthread`。

#### `MRX_*` 参数与路径基准

| 参数               | 类型与默认值                   | 路径基准与校验规则                                                                                                                                                                                                                                                                                                               |
|--------------------|--------------------------------|----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `MRX_PORT_TARGET`  | `STRING`，默认 `""`            | **CMake 目标名（非路径）**。可选的 `INTERFACE` 目标，用于向 `mrX::mrx` `PUBLIC` 传递芯片 SDK 头文件路径、宏定义与编译/链接选项。非空时该目标**必须在 `add_subdirectory(<mrX>)` 之前已定义**，否则报 `FATAL_ERROR`。**不要依赖此目标提供 `mrX/mr_config.h`**（配置期校验不会检查 `MRX_PORT_TARGET` 的 include 目录）              |
| `MRX_PLATFORM_DIR` | `PATH`，默认 `<mrX>/platform`  | **相对路径以 mrX 根目录为基准解析**（`CMAKE_CURRENT_SOURCE_DIR` of `mrX/CMakeLists.txt`，而非外部应用目录）。包含已安装平台 `.c` 源码的目录；外部工程应传**绝对路径**，或显式置空 `""` 以禁用内置平台源码收集（改由应用侧或 `MRX_PORT_TARGET` 提供端口实现）。非空时该目录必须存在                                               |
| `MRX_INCLUDE_DIRS` | `STRING`（列表），默认 `""`    | **每一项若为相对路径，均以 mrX 根目录为基准解析**。可选的附加头文件目录列表，会以 `BEFORE PUBLIC` 方式插在 `<mrX>/include` 之前，通常用于传入仓库外生成的 `<gen_inc>`（包含 `mrX/mr_config.h` 等）。外部工程应始终传入**绝对路径**。配置期按 `MRX_INCLUDE_DIRS` → `<mrX>/include` 顺序查找 `mrX/mr_config.h`，均未找到则报错终止 |
| `MRX_BUILD_TESTS`  | `BOOL`（`option`），默认 `OFF` | 控制是否定义 `mrX::test` 目标（`ON` / `OFF`）                                                                                                                                                                                                                                                                                    |

> [!NOTE]
> **关于在父级 `CMakeLists.txt` 中设置 `MRX_*`**：`mrX/CMakeLists.txt` 对
`MRX_PORT_TARGET`、`MRX_PLATFORM_DIR` 和 `MRX_INCLUDE_DIRS` 均采用
`if(NOT DEFINED MRX_...)` 判断后再声明 `CACHE` 默认值，因此父级 `CMakeLists.txt`
在 `add_subdirectory` 之前使用普通 `set(MRX_PLATFORM_DIR "")` 或
`set(... CACHE ...)` 均可生效（包括置空覆盖）。若构建目录中已有旧 `CMakeCache.txt`
，请通过 `-DMRX_...=...` 或 `FORCE` 更新缓存。

#### 外部工程 `CMakeLists.txt` 接入示例

以下示例演示仓库外部应用工程消费 `mrX::mrx`（使用仓库外生成的 `<gen_inc>`
，并由应用侧提供自定义端口）：

```cmake
cmake_minimum_required(VERSION 3.20)
project(my_mrx_app LANGUAGES C)

# 1. 定义端口 INTERFACE 目标（提供芯片 SDK 头文件、宏定义与编译标志）
add_library(app_port INTERFACE)
target_include_directories(app_port INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/bsp/inc")
target_compile_definitions(app_port INTERFACE USE_HAL_DRIVER)

# 2. 在 add_subdirectory 之前设置参数（普通 set 或 CACHE 均可，路径均为绝对路径）
set(MRX_PORT_TARGET "app_port")
set(MRX_PLATFORM_DIR "")
set(MRX_INCLUDE_DIRS "${CMAKE_CURRENT_BINARY_DIR}/generated/include")
set(MRX_BUILD_TESTS OFF)

# 3. 引入 mrX（外部路径必须指定第二个参数作为 binary_dir）
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../mrX" "${CMAKE_CURRENT_BINARY_DIR}/mrX_build")

# 4. 构建应用并直接链接 mrX::mrx
add_executable(my_app
    src/main.c
    src/port.c
)
target_link_libraries(my_app PRIVATE mrX::mrx)

# 5. GNU ld 工程：传入经 `python scripts sections` 处理后的链接脚本
target_link_options(my_app PRIVATE "-T" "${CMAKE_CURRENT_BINARY_DIR}/app.lds")
set_target_properties(my_app PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/app.lds")
```

### 4.2 手工 / IDE 接入（非 CMake 工程）

若工程未使用 CMake，请按以下规则手动配置头文件路径与源码收集范围：

- **头文件搜索路径**：添加 `<mrX>/include`（若在仓库外生成了 `mr_config.h`、
  `mr_hardgen.h`，将该生成根目录 `<gen_inc>` 排在 `<mrX>/include` 之前）。添加后即可使用
  `#include <mrX.h>` 或按需包含单个头文件（如
  `#include <mrX/kernel/mr_timer.h>`）。
- **源码收集范围**：递归收集以下目录下的全部 `.c` 文件：

```text
<mrX>/kernel/
<mrX>/libc/
<mrX>/drivers/
<mrX>/fs/
<mrX>/platform/    # 若使用应用侧自备端口，替换为应用侧端口源码
```

**四个常见坑**：

1. **必须递归收集**：`drivers/gpio/`、`fs/` 等子目录里才是主体代码，只加顶层目录会漏文件。
2. **不要收集 `arch/`**：`arch/` 是适配源码仓库，真正参与编译的是安装后的
   `platform/`，同时加入会导致符号重定义。
3. **不要收集 `test/`**：除非要运行单元测试（见 [Test 文档](test/test.md)）。
4. **不要先打成静态库（`.a`/`.lib`）再链接**
   ：initcall、驱动实例和测试用例依赖链接段注册；先归档会导致“只被段引用、未被显式调用”的目标文件被链接器丢弃。请以目标文件（
   `.o` / CMake `OBJECT` 库）形式直接参与最终链接。

Keil MDK 工程可使用 `python ./scripts mdk`
自动同步文件列表，详见 [MDK 脚本说明](scripts/mdk/mdk.md)。

应用如需外部组件，在应用的构建中加入对应源码与头文件路径。如果组件提供
Kconfig，可由应用的顶层 Kconfig 分别引入 mrX 和该组件，再通过
`kconfig -k <app>/Kconfig` 生成共用配置。

---

## 5. 链接与注册段

mrX 使用自定义段收集 initcall（`mr_initcall.*`）、测试用例（`mr_testcase.*`）和驱动实例（
`mr_driver.*`）。链接器必须保留并按段名排序聚合这些段，否则框架启动时找不到任何注册项。

- **GNU ld 链接脚本（GCC / Clang）**：在最终链接前运行以下命令原地注入注册段规则（幂等，可重复执行）：

```bash
python ./scripts sections -i <链接脚本>.lds
```

脚本会在 `SECTIONS` 的 `.text` 输出段中插入 `KEEP(*(SORT(mr_initcall.*)))`
等托管规则（定义见根目录 `sections.toml`
，详细说明见 [Sections 脚本说明](scripts/sections/sections.md)）。

- **LLD（Windows COFF）**：若未使用 GNU ld 链接脚本而使用 `lld-link` /
  `clang -fuse-ld=lld`，可全局定义 `-D__COFF_DOLLAR_SECTIONS__`，使
  `MR_SECTION_SORT` 切换为 `$` 分段命名以利用 COFF 子段排序。
- **Keil MDK（`armlink`）**：无需运行 `sections`。注册段符号带有 `MR_USED`（`used`
  属性），`armlink` 会自动保留并按段名连续排列。
- **其他链接器**：参考根目录 `sections.toml`，按对应链接器语法实现保留与起止符号聚合。

---

## 6. 启动框架

在应用完成底层时钟和基础硬件初始化后，调用一次：

```c
mr_user_init();
```

`mr_user_init()` 会依次调用 `mr_kernel_init()`（初始化平台、堆、定时器、中断、文件系统等内核服务）以及所有注册的
`MR_INIT_EXPORT` initcall， **不需要**再手动调用 `mr_kernel_init()` 或
`mr_platform_init()`。

如果启用了 `MR_USE_ENTRY`（见 [Entry 文档](kernel/entry.md)），框架会在 `main()`
之前完成内核初始化，但应用层的用户 initcall 仍需在 `main()` 中调用
`mr_user_init()` 触发。

> [!WARNING]
> 注册到 initcall 中的函数必须初始化完就返回，不要在里面写死循环或无限等待，否则后续模块将永远不会被初始化。

---

## 常见问题排查

| 现象                                                              | 排查方向                                                                                                                                                                        |
|-------------------------------------------------------------------|---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| CMake 报错找不到 `mrX/mr_config.h`                                | 确认 `kconfig` 已在 CMake configure 之前执行；确认 `MRX_INCLUDE_DIRS` 传的是**绝对路径**（非相对应用目录的路径），且其下存在 `mrX/mr_config.h`（不能靠 `MRX_PORT_TARGET` 提供） |
| CMake 报错 `MRX_PLATFORM_DIR` 不存在或报错 `MRX_PORT_TARGET` 无效 | 检查是否在 `add_subdirectory` 前设置了参数（已有旧缓存时需用 `-D` 覆盖）；外部工程禁用内置平台时传 `MRX_PLATFORM_DIR=""`；`MRX_PORT_TARGET` 需在 `add_subdirectory` 前已定义    |
| 链接 `mrX::test` 报未定义内核符号                                 | CMake `OBJECT` 库不传递 `.o`，测试目标必须同时链接 `mrX::mrx` 与 `mrX::test`                                                                                                    |
| 编译报错 `#error "Compiler not supported"`                        | 确认未使用 MSVC，改用 GCC、Clang 或 Arm Compiler                                                                                                                                |
| 编译报错找不到 `mrX/mr_hardgen.h`                                 | 开启 `MR_USE_DRIVER` 时需先运行 `htc`                                                                                                                                           |
| 编译找不到 `mrX/port/mr_port_*.h` 或平台实现                      | 是否已执行 `platform install`，且工程收集了 `platform/`（或外部工程自备端口实现）                                                                                               |
| Initcall / 驱动未执行或报错                                       | 是否调用了 `mr_user_init()`；是否误把 mrX 打成了静态库；GNU ld 脚本是否运行了 `sections`                                                                                        |
| 链接时报重复符号                                                  | 检查是否误将 `arch/` 和 `platform/` 同时加入了编译                                                                                                                              |
| 没有 `printf` 或日志输出                                          | 检查 `MR_USE_PRINTF` / `MR_USE_LOG`、日志级别过滤以及 `mr_port_output` 是否接通                                                                                                 |

---

## CLI 常用命令速查

```bash
python ./scripts list                                   # 查看所有可用子命令
python ./scripts help <command>                         # 查看某条命令的详细参数
python ./scripts                                        # 不带参数进入交互式 Shell
python ./scripts platform install -i <install.toml>     # 安装平台适配
python ./scripts kconfig                                # 启动配置 UI
python ./scripts kconfig --no-ui                        # 根据 .config 直接生成 mr_config.h
python ./scripts htc -i board.hts                       # 编译硬件描述文件
python ./scripts sections -i link.lds                   # 注入 GNU ld 注册段规则
```

更多用法见 [CLI 总览](scripts/cli/cli.md)。
