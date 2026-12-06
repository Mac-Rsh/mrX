# SPI NOR Flash（FLASH-SPI-NOR）

通过标准 [SPI 总线](../spi/spi.md) 驱动通用 SPI NOR Flash（支持 JEDEC SFDP 参数自动探测与
4-Byte 地址模式），呈现为标准 [FLASH 驱动](flash.md)。

| 项目     | 说明                                                                                                      |
|----------|-----------------------------------------------------------------------------------------------------------|
| 启用方式 | 随 `MR_USE_DRIVER_FLASH` 与 `MR_USE_DRIVER_SPI` 编译，由 HardTree `compatible = "flash_spi_nor"` 节点触发 |
| 头文件   | 复用 `<mrX/drivers/flash/mr_flash.h>`                                                                     |

## HardTree 属性

| 属性                 | 必需 | 默认值   | 说明                                              |
|----------------------|------|----------|---------------------------------------------------|
| `spi`                | 是   | —        | 绑定的 SPI 总线与片选节点引用（`MR_HT_SPI_SPEC`） |
| `clock_rate`         | 否   | `100000` | SPI 通信时钟频率（Hz）                            |
| `mode`               | 否   | `0`      | SPI 工作模式（`MR_SPI_MODE_0`~`3`）               |
| `program_timeout_ms` | 否   | `100`    | 页编程等待就绪超时（ms）                          |
| `erase_timeout_ms`   | 否   | `10000`  | 扇区/块擦除等待就绪超时（ms）                     |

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

- 仅支持 8-bit MSB、主模式（`MR_SPI_ROLE_MASTER`）SPI 通信；`probe` 时优先解析 SFDP
  表获取容量与擦除粒度。
- 每次编程与擦除后会自动回读校验并等待状态寄存器就绪，超时按
  `program_timeout_ms` / `erase_timeout_ms` 判定。
