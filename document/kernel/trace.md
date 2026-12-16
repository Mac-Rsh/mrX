# 跟踪（Trace）

轻量级内核事件跟踪接口，通过统一宏采集区间（Begin/End）、瞬时事件（Event）和计数器（Counter）数据，经平台端口
`mr_port_trace()` 交给平台处理；关闭时在编译期裁剪。

| 项目   | 说明                                                    |
|--------|---------------------------------------------------------|
| 功能宏 | `MR_USE_TRACE`                                          |
| 头文件 | `<mrX/kernel/mr_trace.h>`、`<mrX/port/mr_port_trace.h>` |
| 依赖   | [时钟](clock.md)、[平台移植层](../platform/platform.md) |

## 配置

| 配置项                  | 类型 | 默认值 | 说明                                                           |
|-------------------------|------|--------|----------------------------------------------------------------|
| `MR_USE_TRACE`          | bool | n      | 启用内核跟踪框架；关闭时所有 `MR_TRACE_*` 宏展开为 `((void)0)` |
| `MR_CFG_TRACE_ARGS_MAX` | int  | 8      | 单条跟踪事件携带的最大参数个数，范围 4~8                       |
| `MR_USE_INITCALL_TRACE` | bool | n      | 为用户 `initcall` 执行生成跟踪事件                             |
| `MR_USE_CLOCK_TRACE`    | bool | n      | 为时钟忙等待与 tickless 空闲采样生成跟踪事件                   |
| `MR_USE_TIMER_TRACE`    | bool | n      | 为软件定时器启停与超时回调生成跟踪事件                         |
| `MR_USE_WORK_TRACE`     | bool | n      | 为工作队列提交、取消与回调执行生成跟踪事件                     |
| `MR_USE_IRQ_TRACE`      | bool | n      | 为中断处理、延迟执行与开关状态变更生成跟踪事件                 |
| `MR_USE_WAIT_TRACE`     | bool | n      | 为等待队列事件触发、通知与取消生成跟踪事件                     |
| `MR_USE_DRIVER_TRACE`   | bool | n      | 跟踪驱动初始化、关闭与释放回调                                 |

## 快速上手

每个编译单元需在包含 `<mrX/kernel/mr_trace.h>` 前定义 `MR_TRACE_TAG`
字符串宏，否则该文件内的 `MR_TRACE_*` 宏均展开为空语句：

```c
#define MR_TRACE_TAG                    "driver"
#include <mrX/kernel/mr_trace.h>

void spi_transfer(void *dev, mr_size_t len) {
    MR_TRACE_BEGIN("xfer", dev, len);
    /* 执行传输 */
    MR_TRACE_EVENT("dma_done", dev);
    MR_TRACE_COUNTER("tx_bytes", len);
    MR_TRACE_END("xfer", dev, 0);
}
```

运行期可通过掩码按事件类型动态开关跟踪：

```c
/* 仅保留 BEGIN 与 END 区间事件，屏蔽 EVENT 与 COUNTER */
mr_trace_mask_set(MR_TRACE_MASK(MR_TRACE_TYPE_BEGIN)
                  | MR_TRACE_MASK(MR_TRACE_TYPE_END));
```

## 核心机制与约束

- **编译期与运行期双重过滤**：未启用 `MR_USE_TRACE` 或当前编译单元未定义
  `MR_TRACE_TAG` 时，`MR_TRACE_*` 宏在预处理阶段直接替换为 `((void)0)`
  ，不产生任何指令或字符串常量。运行期通过 32 位原子掩码 `__trace_mask`（默认
  `0xffffffffU`，全开）按 `type` 过滤；直接调用 `mr_trace()` 仅受运行期掩码控制。
- **参数数量与类型**：`MR_TRACE_BEGIN`、`MR_TRACE_END`、`MR_TRACE_EVENT` 最多接受 8
  个参数，每个参数在宏内强转为 `mr_uintptr_t`；若传入 `argc` 超过
  `MR_CFG_TRACE_ARGS_MAX`，`mr_trace()` 会截断至 `MR_CFG_TRACE_ARGS_MAX`。
  `MR_TRACE_COUNTER` 固定传入 1 个参数（先转 `mr_intptr_t` 再转 `mr_uintptr_t`）。
- **时间戳来源**：启用 `MR_USE_CLOCK_HIRES` 时读取 `mr_clock_hires_tick()`
  ，否则读取系统节拍 `mr_clock_tick()`。
- **平台端口契约**：`mr_trace()` 最终调用平台实现的
  `mr_port_trace(timestamp, type, tag, name, args, argc)`。由于跟踪宏可能在中断或持锁上下文中调用，
  `mr_port_trace()` 必须保证非阻塞且中断安全；`args` 指针指向 `mr_trace()`
  栈上临时数组，端口层不得在返回后异步引用该指针。
- **异常输入**：`mr_trace()` 遇到 `type >= 32`、`tag` 或 `name` 为 `MR_NULL` 或空字符串
  `""` 时直接忽略。

## 内置探针参数

按 `tag + name + type` 解析，表中参数从 `args[0]` 起排列。区间的两列分别为 BEGIN 和 END，
瞬时事件只看第一列参数。完整记录需要 `MR_CFG_TRACE_ARGS_MAX >= 6`；配置为 4 或 5 时只保留
前缀，解析器须先检查 `argc`。本表调整了旧版的参数位置，旧采集文件应按原固件版本解析。

| tag.name | EVENT / BEGIN 参数 | END 参数 |
|---|---|---|
| `timer.start` | timer, entry, param, itick | — |
| `timer.set` / `timer.stop` | timer, tick / timer | — |
| `timer.exec` | timer, entry, param, lateness | timer, entry, param |
| `timer.overrun` | timer, entry, param, lateness | — |
| `work.queue` | queue, work, entry, param | — |
| `work.delay` | queue, work, entry, param, tick | — |
| `work.ready` / `work.cancel` | queue, work | — |
| `work.queue_fail` / `work.delay_fail` | queue, work, ret | — |
| `work.wakeup` / `work.suspend` | queue | — |
| `work.exec` | queue, work, entry, param | queue, work, entry, param |
| `irq.enable` / `irq.disable` / `irq.spurious` | irq, irq_obj（可为空） | — |
| `irq.handle` | irq, action, entry, owner | irq, action, entry, owner, irq_ret |
| `irq.defer_queue` | irq, action, work, defer_entry, owner | — |
| `irq.defer_busy` | irq, action, work, defer_entry, owner, ret | — |
| `irq.defer` | irq, action, entry, owner, work | irq, action, entry, owner, work |
| `wait.wait` | able, waiter, entry, param, event | — |
| `wait.raise` | able, event, data | — |
| `wait.notify` | able, waiter, entry, param, event_edge, data | able, waiter, entry, param |
| `wait.cancel` / `wait.cancel_all` | able, waiter / able | — |
| `driver.setup` / `driver.shutdown` | drv, clazz, type, entry | drv, clazz, type, ret |
| `driver.release` | drv, clazz, type, entry | drv, clazz, type |

- `entry` 为函数地址，`param`、`owner`、`data` 为上下文值，只用于关联，不应解引用。
  地址可能在对象释放后复用。`irq` 为中断号，共享中断按 `action` 区分处理实例。
- 工作队列内部定时器的 `param` 是 `queue`；中断延迟工作的 `param` 是 `action`，
  其 `work` 与 `irq.defer_queue` 的第三个参数相同。
- `timer.start` 的 `itick` 和 `timer.set` 的 `tick` 保留 `MR_TIMER_PERIODIC` 标志。
  `lateness` 为本轮检查采样节拍减去到期节拍。`work.ready` 表示延迟工作转入就绪队列。
- `work.cancel` 和 `wait.cancel` 记录实际解除的挂起或等待关系，包括删除、批量解绑等路径；
  重复取消空闲对象不会生成这两类事件。

## API 速查

### 事件类型与跟踪宏

事件类型常量：`MR_TRACE_TYPE_BEGIN` (0)、`MR_TRACE_TYPE_END` (1)、
`MR_TRACE_TYPE_EVENT` (2)、`MR_TRACE_TYPE_COUNTER` (3)。

| 宏                              | 说明                                                 |
|---------------------------------|------------------------------------------------------|
| `MR_TRACE_BEGIN(_name, ...)`    | 记录区间开始事件，支持 0~8 个附加参数                |
| `MR_TRACE_END(_name, ...)`      | 记录区间结束事件，支持 0~8 个附加参数                |
| `MR_TRACE_EVENT(_name, ...)`    | 记录瞬时事件，支持 0~8 个附加参数                    |
| `MR_TRACE_COUNTER(_name, _val)` | 记录计数器采样值                                     |
| `MR_TRACE_MASK(_type)`          | 生成对应类型的位掩码 `1U << (_type)`（`_type < 32`） |

### 函数接口与数据结构

| API / 类型                                                                                                                                 | 说明                                                                      |
|--------------------------------------------------------------------------------------------------------------------------------------------|---------------------------------------------------------------------------|
| `mr_trace_event_t`                                                                                                                         | 事件结构体，字段依次为 `timestamp`、`type`、`tag`、`name`、`args`、`argc` |
| `void mr_trace(mr_uint32_t type, const char *tag, const char *name, mr_size_t argc, ...)`                                                  | 发送指定类型的跟踪事件（受运行期掩码过滤）                                |
| `void mr_trace_mask_set(mr_uint32_t mask)`                                                                                                 | 设置运行期 32 位事件类型掩码（对应位置 1 开启，置 0 关闭）                |
| `mr_uint32_t mr_trace_mask(void)`                                                                                                          | 获取当前运行期事件类型掩码                                                |
| `void mr_port_trace(mr_uint64_t timestamp, mr_uint32_t type, const char *tag, const char *name, const mr_uintptr_t *args, mr_size_t argc)` | 平台移植端口（`<mrX/port/mr_port_trace.h>`），接收并转发事件              |
