# 格式化输出（Printf）

提供轻量级 `printf` 能力：启用内置 `MR_USE_SPRINTF` 时通过 `mr_vcbprintf()`
分段流式输出到
`mr_port_output()`；使用外部 `sprintf` 时通过 `mr_vsnprintf()` 展开到临时缓冲后输出。

| 项目   | 说明                                                            |
|--------|-----------------------------------------------------------------|
| 功能宏 | `MR_USE_PRINTF`                                                 |
| 头文件 | `<mrX/kernel/mr_printf.h>`                                      |
| 依赖   | [格式化 sprintf](../libc/sprintf.md)、移植层 `mr_port_output()` |
| 测试   | `test/kernel/printf.c`                                          |

## 配置

| 配置项                   | 类型 | 默认值 | 说明                                                                                           |
|--------------------------|------|--------|------------------------------------------------------------------------------------------------|
| `MR_USE_PRINTF`          | bool | y      | 启用格式化输出                                                                                 |
| `MR_CFG_PRINTF_BUF_SIZE` | int  | 64     | 缓冲字节数（8~65535）；`MR_USE_SPRINTF` 下为流式分块大小，否则单次最多输出 `BUF_SIZE - 1` 字符 |
| `MR_USE_PRINTF_COLOR`    | bool | n      | 启用 ANSI 颜色转义宏；关闭时颜色常量宏展开为空，`MR_COLOR` 原样展开 `_str`                     |
| `MR_USE_PRINTF_SAFE`     | bool | n      | 仅在未启用 `MR_USE_SPRINTF` 时生效：改用 `mr_malloc()` 分配临时缓冲以减少栈占用                |

## 快速上手

```c
#include <mrX/kernel/mr_printf.h>

void print_demo(int code) {
    mr_printf("boot ok, status=%s\n", "ready");
    mr_printf(MR_COLOR(MR_COLOR_RED, "error code: %d\n"), code);
}
```

## 核心机制与约束

- **流式输出与截断行为**：启用内置 `MR_USE_SPRINTF`（默认）时，`mr_vprintf()` 通过
  `mr_vcbprintf()` 在栈上以 `MR_CFG_PRINTF_BUF_SIZE` 为块大小分段刷新到
  `mr_port_output()`
  ， **不会截断超长输出**（此时也不使用 `MR_USE_PRINTF_SAFE`）。未启用
  `MR_USE_SPRINTF`
  时退回 `mr_vsnprintf()` 一次性展开，超出 `MR_CFG_PRINTF_BUF_SIZE - 1` 的部分会被截断。
- **缓冲与线程安全**：两种路径默认均使用函数内栈缓冲（无全局 `static`
  共享缓冲竞争）；未启用 `MR_USE_SPRINTF` 且开启 `MR_USE_PRINTF_SAFE` 时改用
  `mr_malloc()`
  申请临时缓冲以降低栈压力。整体线程/中断安全性取决于 `mr_port_output()`（及可选
  `mr_malloc()`）的实现。
- **返回值**：`fmt` 为 `MR_NULL` 或 `""`、或底层格式化返回负数时返回 `-MR_EINVAL`
  ；开启
  `MR_USE_PRINTF_SAFE` 且堆分配失败时返回 `-MR_ENOMEM`；其余情况返回实际输出字节数（或透传
  `mr_port_output()` 返回的负错误码）。
- **换行与颜色**：模块不会自动追加 `\n`；`MR_COLOR(_color, _str)` 仅在开启
  `MR_USE_PRINTF_COLOR` 时拼接 ANSI 前后缀，否则原样展开 `_str`。

## API 速查

| API                                                    | 说明                                                      |
|--------------------------------------------------------|-----------------------------------------------------------|
| `int mr_printf(const char *fmt, ...)`                  | 格式化并输出到平台通道                                    |
| `int mr_vprintf(const char *fmt, mr_va_list args)`     | `va_list` 版本格式化输出（适合封装自定义前缀打印）        |
| `MR_COLOR(_color, _str)`                               | 用指定颜色宏包裹字符串字面量，并自动附加 `MR_COLOR_RESET` |
| `MR_COLOR_RESET`                                       | 重置终端颜色（`\033[0m`）                                 |
| `MR_COLOR_BLACK` / `RED` / `GREEN` / `YELLOW` / `BLUE` | 对应前景色 ANSI 转义串（`\033[30m` ~ `\033[34m`）         |
