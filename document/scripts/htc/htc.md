# HTC 硬件描述编译脚本

## 用途

HTC（Hardware Tree Compiler，入口 `scripts/plugins/htc/htc.py`）将 DTS 风格的
`.hts` / `.htsi` / `.dts` / `.dtsi` 硬件描述文件编译为 C 头文件（默认
`include/mrX/mr_hardgen.h`），供
mrX 驱动按节点路径、标签（label）、别名（alias）和 `compatible` 索引板级硬件。

## 常用命令

在 `mrX/` 目录下编译板级描述文件：

```bash
python ./scripts htc -i board.hts
```

指定附加包含目录、输出路径并强制使用内置预处理器：

```bash
python ./scripts htc -i boards/demo.hts -I boards/include -o build/include/mr_hardgen.h --no-cpp
```

开启严格绑定校验，并追加外部驱动/组件目录的 `*.binding.toml`：

```bash
python ./scripts htc -i boards/demo.hts -B drivers_ext --require-binding --strict-bindings
```

## 参数说明

| 选项                    | 默认值                       | 说明                                                       |
|-------------------------|------------------------------|------------------------------------------------------------|
| `-i`, `--input`         | 必填                         | 输入 `.hts`、`.htsi`、`.dts` 或 `.dtsi` 文件路径           |
| `-o`, `--output`        | `./include/mrX/mr_hardgen.h` | 输出头文件路径，父目录不存在时自动创建                     |
| `-I <目录>`             | 无                           | 附加包含搜索目录，可重复指定                               |
| `-B`, `--bindings`      | 无                           | 附加绑定目录或 `*.binding.toml` 文件，可重复指定           |
| `--no-default-bindings` | 关闭                         | 跳过自动加载内置 `drivers/` 与 `arch/` 下的绑定文件        |
| `--require-binding`     | 关闭                         | 启用节点存在 `compatible` 但缺少对应绑定文件时报错         |
| `--strict-bindings`     | 关闭                         | 命中绑定的节点出现未声明属性时报错（默认放行，仅提示拼写） |
| `--no-cpp`              | 关闭                         | 跳过外部 C 预处理器，强制使用内置有限预处理器              |
| `--strict`              | 关闭                         | 对不属于标准 Linux DTS 的 HTC 扩展语法给出告警             |
| `--emit-disabled-nodes` | 关闭                         | 为禁用节点生成查询宏，但不注册驱动实例                     |

默认模式下，HTC 按顺序查找系统中的 `gcc`、`clang`、`cpp`
作为预处理器，均未找到时自动回退到内置预处理器；若需固定使用内置预处理器，可传入
`--no-cpp`。

### `.hts` 语法与扩展约定

```dts
/dts-v1/;

/ {
    compatible = "demo,board";

    soc {
        uart0: serial@40000000 {
            compatible = "demo,uart";
            reg = <0x40000000 0x1000>;
            status = "okay";
        };
    };

    aliases {
        serial0 = &uart0;
    };
};
```

常用语法如下：

| 写法                                     | 含义                                                                   |
|------------------------------------------|------------------------------------------------------------------------|
| `/dts-v1/;`                              | 入口文件版本声明（被包含文件中的重复声明会被忽略）                     |
| `label: name@4000 { ... };`              | 节点标签与十六进制 unit address（不带 `0x`）                           |
| `property;`                              | 标志属性，生成值为 `1` 的宏                                            |
| `property = "text";`                     | 字符串属性                                                             |
| `property = <1 2 3>;`                    | 展开数组，元素支持数字、字符串和节点引用                               |
| `property = /bits/ 16 <0x1234>;`         | 指定单元位宽（8、16、32、64 位；引用只支持 32 位）                     |
| `property = /incbin/("data.bin", 0, 4);` | 读取二进制文件为字节串，可省略偏移和长度                               |
| `property = [00 11 ff];`                 | DTS 字节串（两位十六进制字节），旧写法 `[1, 2, 3]` 亦兼容              |
| `property = &uart0;`                     | 节点引用（支持 `&label` 或 `&{/abs/path}`）                            |
| `&uart0 { ... };`                        | 按标签或 `&{/abs/path}` 覆写已有节点                                   |
| `/delete-node/ target;`                  | 删除节点及其子树                                                       |
| `/delete-property/ name;`                | 删除当前节点中的属性                                                   |
| `/omit-if-no-ref/ label: node {};`       | 合并完成后移除未被引用的可选节点                                       |
| `/omit-if-no-ref/ &label;`               | 将已有节点标记为未引用时可省略                                         |
| `#include "..."` / `/include/ "..."`     | 包含其他硬件描述文件（`/include/` 路径必须为相对路径，禁止 `..` 穿越） |

内置预处理器仅支持对象式 `#define`、`#undef`、`#if`、`#ifdef`、`#ifndef`、`#elif`、
`#else` 与 `#endif`。条件表达式和 DTS 整数单元表达式均支持 `&&`、`||`、`?:` 的短路求值。

`status` 属性缺省为 `"okay"`，除标准状态外还支持 mrX 的初始化顺序扩展：

| `status` 值                                         | 语义                                                           |
|-----------------------------------------------------|----------------------------------------------------------------|
| `"early"` / `"okay"` / `"last"` / `"defer"`         | 分别对应早期、普通、最后、延后初始化级别                       |
| `"prio(0)"` ~ `"prio(9)"`                           | 指定数字优先级的初始化级别                                     |
| `"disabled"` / `"reserved"` / `"fail"` / `"fail-*"` | 禁用该节点及其所有子节点，默认不生成节点宏，始终不注册驱动实例 |

`--strict` 仅对 `early`/`last`/`defer`/`prio(n)`、裸数字、浮点数和裸标识符等 HTC
扩展语法输出兼容性告警，不加 `--strict` 时均视为合法语法。

### 硬件绑定校验（`*.binding.toml`）

HTC 支持参考 Zephyr DTS Bindings 设计的纯校验模式：驱动源码旁就近放置
`*.binding.toml`
文件声明该 `compatible` 所需的属性、类型、取值范围与引用目标约束。校验仅运行在语义检查阶段，
不会修改 `mr_hardgen.h` 的生成内容（可选属性的默认值仍保留在 C 驱动代码中）。

- **自动发现**：默认递归扫描项目下的 `drivers/` 与 `arch/` 目录；外部驱动/组件可通过可重复参数
  `-B <目录或文件>` 追加绑定路径，使用 `--no-default-bindings` 可关闭内置扫描。
- **渐进兼容**：未编写绑定文件的 `compatible` 默认跳过（`--require-binding`
  要求启用的非根节点
  若声明 `compatible`，则必须匹配设备绑定，父节点的 `child-binding` 不可替代该绑定）；
  已命中绑定的节点中，用户自定义扩展属性默认静默放行，仅对疑似拼写错误输出提示告警
  （`--strict-bindings` 严查未声明属性，绑定中可通过
  `allow-extra-properties = true` 例外）；
  `status = "disabled"` 的节点自动跳过绑定检查。
- **DTS 通用属性与控制器属性**：通用属性（如 `model`、`reg`、`dma-ranges`、
  `interrupts`）
  无需在每个绑定中重复声明；控制器专属属性通过 `mrx,gpio-controller`、
  `mrx,pwm-controller`、
  `mrx,dma-controller` 或 `mrx,interrupt-controller` 公共绑定声明并执行类型校验。
- **命名等价**：属性名中的 `-` 与 `_` 与 C 宏归一化一致（如绑定声明 `cascade-num`
  时，
  `.hts` 中写 `cascade-num` 或 `cascade_num` 均可匹配）。

示例（`drivers/adc/adc_ads1x15.binding.toml`）：

```toml
compatible = ["adc_ads1x15", "adc,ads1x15"]
description = "TI ADS1015/ADS1115 I2C 4-channel ADC"

[properties.i2c]
type = "ref"
required = true
target-bus = "i2c"

[properties.addr]
type = "int"
required = true
enum = [0x48, 0x49, 0x4a, 0x4b]

[properties.resolution]
type = "int"
required = true
enum = [12, 16]

[properties.data-rate]
type = "int"
min = 0
max = 7
```

支持的核心字段：

| 级别 | 字段                                                                   | 说明                                                                                                                                     |
|------|------------------------------------------------------------------------|------------------------------------------------------------------------------------------------------------------------------------------|
| 顶层 | `compatible` / `name`                                                  | 匹配的 `compatible`（字符串或数组）；公共基类模板可仅写 `name`                                                                           |
| 顶层 | `include`                                                              | 继承并合并公共绑定模板（子绑定可局部覆盖如仅补充 `required = true`）                                                                     |
| 顶层 | `bus` / `on-bus`                                                       | 控制器声明自身总线类型，子设备可按父总线匹配并校验总线归属                                                                               |
| 顶层 | `one-of` / `any-of`                                                    | 互斥必选其一 / 至少配置其一的属性组约束                                                                                                  |
| 顶层 | `child-binding`                                                        | 内联表或引用其他绑定名，约束直接子节点                                                                                                   |
| 顶层 | `properties` / `pattern-properties`                                    | 精确属性与正则规律属性（如 `^st,irqn-([0-9]\|1[0-5])$`）                                                                                 |
| 属性 | `type`                                                                 | `bool`、`int`、`float`、`string`、`ident`、`ref`、`bytes`、`*-array`、`tuple`、`tuple-array`、`any`，或联合类型数组如 `["int", "ident"]` |
| 属性 | `required`、`enum`、`min`、`max`、`length`、`min-items`、`max-items`   | 必填、枚举、数值范围与数组/字节串长度约束                                                                                                |
| 属性 | `elements`、`target-compatible`、`target-bus`、`requires`、`conflicts` | `tuple`/`tuple-array` 槽位定义（支持末尾 `optional = true`）、引用目标校验及属性联动/互斥                                                |
| 属性 | `range-when`                                                           | 当同一节点包含指定属性时，追加数值标量范围约束（`min` / `max`）                                                                          |

例如 MCP23x17 的 `i2c` 与 `spi` 属性已通过 `one-of` 互斥选择，`addr` 可按总线限定不同范围：

```toml
[properties.addr]
type = "int"
required = true
range-when = { i2c = { min = 0x20, max = 0x27 }, spi = { min = 0, max = 7 } }
```

`range-when` 只适用于 `int` / `float` 数值标量；每个触发属性须在同一解析后的绑定的
`properties` 中声明，匹配时按属性命名等价规则处理。规则由属性是否存在触发，
不依赖属性值；所有命中的范围与普通 `min`、`max`、`enum` 同时生效，
不替代 `required`、`one-of` 等约束。继承时，若子绑定显式声明 `range-when`，
则替换继承的整个该字段，否则保留原规则。

## 输出与排错

编译成功后输出 `Build: <输出路径>`，头文件中包含三类宏定义：启用节点的属性宏（
`EXIST`、`NAME`、`PATH`、`INIT_LEVEL`、`PARENT`、`ADDR` 等）、`label`/`aliases` 映射，以及按
`compatible` 分组的实例数量和路径索引（同一节点在归一化后的同一组中只计一次）。驱动通过
`<mrX/drivers/mr_driver.h>`
间接引入该文件并使用 `MR_HT_*` 宏。修改 `.hts` 后必须重新运行 `htc`，不要手工编辑
`mr_hardgen.h`。

当输入文件不存在、预处理报错或语义校验失败时，命令退出码为 `1`
并打印带文件与行号的诊断信息，此时不会覆盖目标路径上原有的旧头文件。

| 常见现象                        | 排查方式                                                                                                                                                               |
|---------------------------------|------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `Input file not found`          | 检查 `-i` 路径；显式相对路径相对当前会话目录解析                                                                                                                       |
| 包含文件找不到                  | 确认路径为相对路径且不含 `..`，并通过 `-I` 添加搜索目录                                                                                                                |
| 节点未进入驱动实例              | 检查节点是否包含字符串类型的 `compatible`，且自身与所有父节点均非 `disabled`                                                                                           |
| 引用解析失败                    | 确认目标节点存在于最终合并树中，或改用正确的 `&{/absolute/path}`；节点覆写需先声明目标                                                                                 |
| 绑定校验报错（`E0400`~`E0410`） | `E0400`~`E0403` 检查绑定文件加载、Schema、`compatible` 冲突与 `include`；`E0404`~`E0410` 核对节点属性名、类型、范围及目标节点 `bus`/`compatible`，外部绑定用 `-B` 传入 |
| 无 `gcc`/`clang` 环境           | 添加 `--no-cpp` 选项，并确保只使用内置预处理器支持的宏指令                                                                                                             |
