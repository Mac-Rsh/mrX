# mrX 性能基准

在仓库根目录执行。`benchmark/` 是独立应用，所有用例、入口、配置、统计和自测都在本目录。
构建工具复用仓库现有的工作区快照、编译器发现和裸机构建命令，mrX 无需引入基准代码。
建议关闭其他构建任务，保持相同的 CPU、电源模式、工具链和配置。基准独立于正确性矩阵。

```powershell
python benchmark/run.py
python benchmark/run.py --suite timer
python benchmark/run.py --size
python benchmark/run.py --size --target arm-none-eabi -j 4
python benchmark/run.py --compare build/benchmark/run-XXXXXXXX/results.json
python -m unittest benchmark.test_report
```

每次在 `build/benchmark/run-*/` 新建目录，保留 `summary.txt`、`results.json`、构建日志、
配置和二进制。Win64 另存 `win64/samples.csv`、`win64/irq.csv` 和 `win64/heap.csv`。CSV 各列依次是
指标名、原始计数、每样本操作数、每操作有效字节数；操作数为 0 表示独立数值。
JSON 记录 Git HEAD、工作区是否有修改、工具链、配置摘要及机器信息。有未提交修改时，
HEAD 不能完整标识源码。把选定的 `results.json` 保存为基线，再用同一组参数加 `--compare`
比较 P50 百分比、堆用量或镜像字节差（正值表示耗时或占用增加）。结果只报告，不设置性能门槛。

## Win64 测量口径

使用 x86-64 MinGW GCC、`-O2`、mrX 内部堆和 RAMFS；不启用测试、覆盖率或 Sanitizer。
预热 32 次后每项采样 1000 次。用 Windows QPC 校准 TSC 频率，扣除一对空读数的
最小开销，负值截为 0，再除以每样本操作数。报告以 ns/op 表示最小值、均值、
最近秩 P50/P95/P99 和实测最大值。批量项目的分位数和最大值针对批均值。
TSC 是参考时间，不是 CPU 核心周期。系统抢占、频率和缓存都会影响结果；Max 不代表 WCET。

| `--suite` | 测量内容 |
|---|---|
| `object` | 每批 64 次 Get + Put，每对算一次操作，不含对象初始化与析构 |
| `timer` | 0、1、16、64 个长时背景定时器下，最早/最晚到期插入及停止最早项；空表只测一种插入 |
| `work` | 预绑定后提交、立即调用 execute 到返回、从提交开始到回调入口；后两项包含额外时间戳读数 |
| `fifo` | 每批 32 次写入再读出 1/64/127/256 字节；127 字节会跨环边界。MB/s 按单程有效载荷除以往返耗时计算 |
| `slab` | 每批连续分配 16 个 32 字节块，再按原顺序释放，分别计时 |
| `malloc` | 申请 64 个 32～80 字节块，隔项释放，再测 128 字节申请和释放。记录探测前的空闲字节、最大空闲块及分配器外部碎片率（千分比） |
| `irq` | 禁用与恢复配对开销。另一次带探针运行记录所选负载中最外层模拟临界区的最大持有时间 `irq.max_masked_ns`，排除等待获取锁的时间，包含可能的线程抢占 |
| `vfs` | 私有 RAMFS 中已有文件的打开、关闭、64 字节读写；不含定位和首次扩容 |

### Win64 运行时堆用量

单独链接并运行堆探针，避免影响常规计时和 IRQ 测量。`results.json` 的 `gauges` 包含：

| 指标 | 含义 |
|---|---|
| `heap.reserved_bytes` | Win64 配置给 mrX 内置堆的容量 |
| `heap.used_after_init_bytes` | `mr_user_init()` 返回后、基准挂载 RAMFS 之前已分配的字节数 |
| `heap.peak_bytes` | 从启动到指定套件结束（含初始化、预热和清理）观测到的最大已分配字节数 |

探针在 Win64 端口恢复中断前读取 `mr_heap_information(MR_TRUE).used_bytes`，按分配器的块大小
计数，包含对齐填充，不含块头。已用量是预留堆的一部分，不应再加到 RAM 总量里。这些数据只代表
当前 Win64 配置和负载；裸机 `--size` 仅分析 ELF，无法给出 MCU 运行时用量。

## 裸机静态占用

`--size` 使用 `ci/baremetal/configs/` 的 minimal 和 test 预设，关闭 MR_USE_TEST，
不编入基准用例。针对 Cortex-M4 与 RV32IMAC 以 `-Os --gc-sections` 链接。
按 `ci/baremetal/baremetal.lds` 和 ELF32 PT_LOAD 计算 Flash 加载及 RAM 运行地址
相对各区域起点的最高占用，包含对齐空隙；初始化数据既占 Flash 又占 RAM。
`results.json` 的 `sizes` 和 `summary.txt` 按字节分别列出：

| 指标 | 含义 |
|---|---|
| `flash_bytes` | Flash 加载镜像占用 |
| `static_ram_bytes` | 扣除预留堆后的静态 RAM，仍包含堆管理结构、端口桩及对齐 |
| `heap_reserved_bytes` | 从实际链接 ELF 的 `__heap` 符号读取的内置堆容量，符号表保存为 `symbols.txt` |
| `ram_bytes` | 总静态 RAM = `static_ram_bytes` + `heap_reserved_bytes` |

例如 ARM Minimal 的 4152 B RAM 中，4096 B 预留给堆，其余 56 B 为静态开销。
未分配的部分仍由堆独占，不能同时用于其他静态变量。

结果代表 `mr_ci_entry` 调用 `mr_user_init` 的最小启动镜像，包含端口桩和静态堆，
未引用的功能会被裁剪；full 表示配置开启，不等于所有 API 的体积。未测运行时栈峰值。

## 开发板接入

1. 按正常应用配置 mrX，按需启用 Timer、Work、内部堆及 RAMFS。
2. 将 `benchmark/` 加入应用头文件搜索路径，编译 `benchmark.c` 及本目录下
   `kernel/`、`libc/`、`fs/` 的 C 文件。`win64/` 仅供宿主机使用。
3. 在 `mr_user_init()` 后调用下例。提供自由运行的 32 位计数器 `read_counter` 和采样接收器
   `save_sample`，类型见 `benchmark.h`。若使用 CPU 周期计数器，
   每次采样须短于其回绕周期。`gauge` 可选。采样接收器应快速缓冲数据，避免阻塞。

```c
#include "benchmark.h"

const mr_benchmark_t config = {
    .now = read_counter,
    .emit = save_sample,
    .samples = 1000,
};
mr_bool_t ok = mr_benchmark_run(&config, "object"); /* MR_NULL 运行全部 */
```

在专用测试环境串行执行。Timer 使用静态的 64 项背景数组，需保证测量期间背景定时器
不会到期。VFS 需预先挂载可写 RAMFS，独占创建 `/mrx-benchmark.tmp` 并在结束时删除。
Windows 的 GNU ld IRQ 探针依赖该端口的嵌套深度语义，不能直接作为 MCU 关中断时间。

新增套件时在 `benchmark.h` 声明函数，在 `benchmark.c` 的 `cases` 表添加名称和函数指针。通过
`bench->now()` 两次无符号读数之差计时，`bench->emit("suite.metric", ticks, count, bytes)`
提交结果。初始化、清理、日志均放在计时区外。
