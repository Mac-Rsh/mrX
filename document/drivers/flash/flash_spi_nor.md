# SPI NOR Flash（FLASH-SPI-NOR）

通过标准 [SPI 总线](../spi/spi.md) 驱动通用 SPI NOR Flash（支持 JEDEC SFDP 参数自动探测与 4-Byte 地址模式），呈现为标准 [FLASH 驱动](flash.md)。

| 项目     | 说明                                                                                                                        |
|----------|-----------------------------------------------------------------------------------------------------------------------------|
| 启用方式 | 随 `MR_USE_DRIVER_FLASH` 与 `MR_USE_DRIVER_SPI` 编译，由 HardTree `compatible = "flash_spi_nor"` 或 `"flash,spi-nor"` 节点触发 |
| 头文件   | 复用 `<mrX/drivers/flash/mr_flash.h>`                                                                                       |

## HardTree 属性

| 属性                 | 必需 | 默认值   | 说明                                                            |
|----------------------|------|----------|-----------------------------------------------------------------|
| `spi`                | 是   | —        | 绑定的 SPI 总线与片选节点引用（`MR_HT_SPI_SPEC`）               |
| `clock-rate`         | 否   | `100000` | SPI 通信时钟频率（Hz，`min = 1`，为 `0` 返回 `-MR_EINVAL`）     |
| `mode`               | 否   | `0`      | SPI 工作模式（仅支持 `MR_SPI_MODE_0` 或 `MR_SPI_MODE_3`，其余返回 `-MR_EINVAL`） |
| `program-timeout-ms` | 否   | `100`    | 页编程等待就绪超时（ms，`min = 1`，为 `0` 返回 `-MR_EINVAL`）   |
| `erase-timeout-ms`   | 否   | `10000`  | 扇区/块擦除等待就绪超时（ms，`min = 1`，为 `0` 返回 `-MR_EINVAL`） |

## 快速上手

```c
#include <mrX/drivers/flash/mr_flash.h>

mr_err_t spi_nor_demo(void) {
    mr_driver_t *flash = mr_driver_find("nor0");
    mr_flash_info_t info;
    mr_uint8_t buf[16];

    if ((flash == MR_NULL) || (mr_driver_setup(flash) != 0)) {
        return -MR_ENODEV;
    }
    mr_flash_info(flash, &info);
    mr_flash_read(flash, 0ULL, buf, sizeof(buf));
    return 0;
}
```

## 运行语义与限制

- **总线与探测**：仅支持 8-bit MSB、主模式（`MR_SPI_ROLE_MASTER`）以及 `MR_SPI_MODE_0` / `MR_SPI_MODE_3` SPI 通信；`probe` 时优先解析 SFDP 表获取容量与擦除粒度，若芯片不支持 SFDP（如 ST M25P128）则回退到内置 JEDEC ID 兼容表。容量大于 16 MiB 的器件必须通过 SFDP 4BAIT 或兼容表提供显式 4-Byte 地址指令，否则返回 `-MR_ENOSYS`。
- **编程与擦除语义**：`mr_flash_program` 写入前会预检目标区间可编程位（若存在 `0 -> 1` 翻转直接返回 `-MR_EIO`），并自动按 `page_size` 边界拆分跨页写入；`mr_flash_erase` 要求 `offset` 与 `size` 按 `erase_size` 对齐（否则返回 `-MR_EINVAL`），并自动选择满足对齐的最大擦除指令。每次编程与擦除后都会等待状态寄存器就绪，超时按 `program-timeout-ms` / `erase-timeout-ms` 判定。
- **并发与上下文**：`read` / `program` / `erase` 使用非阻塞自旋锁（`mr_spinlock_try_lock`）保护实例状态，并发访问立即返回 `-MR_EBUSY`；总线传输为同步阻塞操作，不可在中断上下文中调用。
