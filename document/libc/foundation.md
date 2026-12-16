# C 库基础原语（Foundation）

集中提供与硬件和宿主环境解耦的基础数据类型、标准错误码、断言与
panic、原子操作以及编译器属性宏，是 mrX 内核与驱动层的公共基础设施。

| 项目   | 说明                                                                                                                                             |
|--------|--------------------------------------------------------------------------------------------------------------------------------------------------|
| 功能宏 | 始终编译；各子项默认使用内置宏（如 `MR_USE_TYPES`、`MR_USE_ERRNO`、`MR_USE_ASSERT`、`MR_USE_ATOMIC`），并支持通过 `*_STD` / `*_3RD` 切换实现后端 |
| 头文件 | `<mrX/libc/mr_types.h>`、`mr_errno.h`、`mr_assert.h`、`mr_atomic.h`、`mr_compiler.h`                                                             |
| 依赖   | 平台断言接口（`mr_port_assert`）、平台中断开关（`mr_port_irq`）                                                                                  |
| 测试   | `test/libc/`（按各子项随框架测试运行）                                                                                                           |

## 配置

以下配置项均可在 `Kconfig` 中选择内置实现（默认）、宿主标准库转发（`*_STD`
）或平台/第三方覆盖（`*_3RD`）：

| 配置项                                                                             | 类型   | 默认值 | 说明                                                                       |
|------------------------------------------------------------------------------------|--------|--------|----------------------------------------------------------------------------|
| `MR_USE_ARCH_32B` / `MR_USE_ARCH_64B`                                              | choice | 32B    | 选择 `mr_size_t` / `mr_ssize_t` 位宽（32 位 MCU 或 64 位处理器）           |
| `MR_USE_TYPES` / `MR_USE_TYPES_STD`                                                | choice | INT    | 内置基础整型/布尔类型，或映射至 `<stdint.h>` / `<stdbool.h>`               |
| `MR_USE_ERRNO` / `MR_USE_ERRNO_STD` / `MR_USE_ERRNO_3RD`                           | choice | INT    | 内置 POSIX 兼容错误码、`errno.h`，或平台 `<mrX/platform/libc/mr_errno.h>`  |
| `MR_USE_ASSERT` / `MR_USE_ASSERT_STD` / `MR_USE_ASSERT_3RD` / `MR_USE_ASSERT_NONE` | choice | INT    | 调用 `mr_port_assert()` 后停机、映射至 `<assert.h>`、第三方实现或完全裁剪  |
| `MR_USE_ATOMIC` / `MR_USE_ATOMIC_3RD`                                              | choice | INT    | 基于关中断临界区模拟原子操作，或使用平台 `<mrX/platform/libc/mr_atomic.h>` |

## 核心机制与约束

- **基础类型（`mr_types.h`）**：提供定宽整数 `mr_int8_t`~`mr_uint64_t`、指针大小整数
  `mr_intptr_t`/`mr_uintptr_t`、`mr_size_t`/`mr_ssize_t`、布尔型 `mr_bool_t`（
  `MR_TRUE`/`MR_FALSE`、`MR_ENABLE`/`MR_DISABLE`）及空指针 `MR_NULL` 与对应极值常量（如
  `MR_UINT32_MAX`）。
- **错误码（`mr_errno.h`）**：定义 `mr_err_t` 与 `MR_E*` 系列正值常量（如
  `MR_EPERM`、`MR_ENOENT`、`MR_EIO`、`MR_ENODEV`、`MR_EAGAIN`、`MR_ENOMEM`、
  `MR_EBUSY`、`MR_EEXIST`、`MR_EINVAL`、`MR_ENOSYS`、`MR_ETIMEDOUT`、`MR_ERANGE`
  等）。mrX API 统一以 `0` 或非负值表示成功，以 **负值**（`-MR_E*`）表示失败。
- **断言与停机（`mr_assert.h`）**：`MR_ASSERT(_expr)` 在条件不成立时触发断言处理（
  `MR_USE_ASSERT` 下调用 `mr_port_assert(__FILE__, __LINE__, #_expr)` 并进入死循环；
  `MR_USE_ASSERT_NONE` 下为空操作）；`MR_PANIC()` 无条件触发停机；
  `MR_STATIC_ASSERT(_expr)` 提供编译期静态断言。
- **原子操作（`mr_atomic.h`）**：定义 `volatile mr_atomic_t`（`mr_intptr_t`）。内置实现通过
  `mr_port_irq_disable()` / `mr_port_irq_enable()` 保证单核（含中断上下文）下的原子性；多核平台或宿主环境（如
  Windows）应启用 `MR_USE_ATOMIC_3RD` 并提供硬件/编译器原子指令实现。
- **编译器属性（`mr_compiler.h`）**：仅支持 GCC（`__GNUC__`）、Clang（`__clang__`）和
  Arm Compiler（`__ARMCC_VERSION`），不兼容 MSVC。定义 `-D__COFF_DOLLAR_SECTIONS__`
  时，`MR_SECTION_SORT(_name, _level)` 将段名分隔符从 `.` 切换为 `$`，以适配
  LLD/COFF 子段排序。

## API 速查

### 原子操作（`mr_atomic.h`）

| API / 宏                                                             | 说明                                                                               |
|----------------------------------------------------------------------|------------------------------------------------------------------------------------|
| `MR_ATOMIC_INIT(_val)` / `mr_atomic_init(atomic, val)`               | 静态 / 运行期初始化原子变量                                                        |
| `mr_atomic_load(atomic)` / `mr_atomic_store(atomic, val)`            | 原子读取 / 原子写入                                                                |
| `mr_atomic_exchange(atomic, val)`                                    | 原子交换并返回旧值                                                                 |
| `mr_atomic_compare_exchange(atomic, val, des)`                       | CAS 操作：相等则写入 `des` 返回 `MR_TRUE`，否则将当前值写回 `*val` 返回 `MR_FALSE` |
| `mr_atomic_fetch_add` / `mr_atomic_fetch_sub`                        | 原子加 / 减，返回修改前的值                                                        |
| `mr_atomic_fetch_and` / `mr_atomic_fetch_or` / `mr_atomic_fetch_xor` | 原子按位与 / 或 / 异或，返回修改前的值                                             |

### 编译器属性与段宏（`mr_compiler.h`）

| 宏                                                                           | 说明                                                 |
|------------------------------------------------------------------------------|------------------------------------------------------|
| `MR_ALIGN(_x)` / `MR_PACKED` / `MR_MAY_ALIAS`                                | 对齐、紧凑布局与别名属性封装                         |
| `MR_SECTION(_x)` / `MR_SECTION_ALIGN(_x)` / `MR_SECTION_SORT(_name, _level)` | 链接段声明、按指针宽度对齐与可排序注册段声明         |
| `MR_USED` / `MR_UNUSED` / `MR_WEAK` / `MR_INLINE`                            | 保留未显式引用符号、抑制未使用警告、弱符号与静态内联 |
| `MR_IGNORE(_x)`                                                              | 显式忽略表达式或参数返回值，消除编译器未使用警告     |
