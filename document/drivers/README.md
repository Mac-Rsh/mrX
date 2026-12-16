# 设备驱动（Drivers）

设备驱动层基于统一的设备模型与生命周期契约，屏蔽芯片厂商 SDK 与外设硬件差异，提供面向应用的标准外设接口、面向移植者的 Backend 移植规范以及常见串行外设扩展芯片驱动。

## 框架与通用指南

| 文档                                             | 说明                                              |
|--------------------------------------------------|---------------------------------------------------|
| [驱动框架 Driver](driver.md)                     | 统一设备模型、注册、查找、打开/关闭与控制生命周期 |
| [驱动组合示例](examples.md)                      | 跨外设联动与典型业务组合用法示例                  |
| [串行总线外扩驱动共同行为](serial_peripheral.md) | I2C/SPI 外扩芯片驱动的公共配置、锁与传输约定      |

## 外设驱动列表

| 外设  | 使用文档                   | 移植文档（Backend）            | 扩展芯片                                                                                                                                                      |
|-------|----------------------------|--------------------------------|---------------------------------------------------------------------------------------------------------------------------------------------------------------|
| GPIO  | [gpio.md](gpio/gpio.md)    | [porting.md](gpio/porting.md)  | [HC165](gpio/gpio_hc165.md)、[HC595](gpio/gpio_hc595.md)、[MCP23x17](gpio/gpio_mcp23x17.md)、[PCA9555](gpio/gpio_pca9555.md)、[PCF8574](gpio/gpio_pcf8574.md) |
| UART  | [uart.md](uart/uart.md)    | [porting.md](uart/porting.md)  | —                                                                                                                                                             |
| I2C   | [i2c.md](i2c/i2c.md)       | [porting.md](i2c/porting.md)   | —                                                                                                                                                             |
| SPI   | [spi.md](spi/spi.md)       | [porting.md](spi/porting.md)   | —                                                                                                                                                             |
| ADC   | [adc.md](adc/adc.md)       | [porting.md](adc/porting.md)   | [ADS1x15](adc/adc_ads1x15.md)、[MCP3008](adc/adc_mcp3008.md)                                                                                                  |
| DAC   | [dac.md](dac/dac.md)       | [porting.md](dac/porting.md)   | [MCP4725](dac/dac_mcp4725.md)、[MCP4922](dac/dac_mcp4922.md)                                                                                                  |
| DMA   | [dma.md](dma/dma.md)       | [porting.md](dma/porting.md)   | —                                                                                                                                                             |
| TMR   | [tmr.md](tmr/tmr.md)       | [porting.md](tmr/porting.md)   | —                                                                                                                                                             |
| PWM   | [pwm.md](pwm/pwm.md)       | [porting.md](pwm/porting.md)   | [PCA9685](pwm/pwm_pca9685.md)                                                                                                                                 |
| WDT   | [wdt.md](wdt/wdt.md)       | [porting.md](wdt/porting.md)   | —                                                                                                                                                             |
| RAM   | [ram.md](ram/ram.md)       | [porting.md](ram/porting.md)   | —                                                                                                                                                             |
| FLASH | [flash.md](flash/flash.md) | [porting.md](flash/porting.md) | [SPI NOR](flash/flash_spi_nor.md)                                                                                                                             |
| ETH   | [eth.md](eth/eth.md)       | [porting.md](eth/porting.md)   | —                                                                                                                                                             |
| CAN   | [can.md](can/can.md)       | [porting.md](can/porting.md)   | —                                                                                                                                                             |

## 相关文档

- 平台端口契约与 HardTree 安装规范见 [平台移植层](../platform/README.md)。
- 硬件描述文件（HTC）编译工具见 [htc 文档](../scripts/htc/htc.md)。
- 框架接入与编译配置见 [框架使用指南](../usage.md)。
