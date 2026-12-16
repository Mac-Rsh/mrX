# Kconfig 配置脚本

## 用途

`kconfig`（`scripts/plugins/kconfig/kconfig.py`）基于 `kconfiglib` 读取 `Kconfig`
树与 `.config` 文件，可选地启动 `menuconfig` 交互界面，并将规范化后的配置导出为 C
头文件（默认 `include/mrX/mr_config.h`）。通常在安装好平台文件后、编译固件前执行；每当修改
`Kconfig` 或 `.config` 后都需要重新运行以更新头文件。

## 常用命令

启动 `menuconfig` 交互配置并生成头文件：

```bash
python ./scripts kconfig
```

跳过交互界面，直接根据现有 `.config` 生成头文件（适用于 CI 或无终端环境）：

```bash
python ./scripts kconfig --no-ui
```

使用默认配置创建全新的 `.config` 并生成头文件（不会覆盖已有 `.config`）：

```bash
python ./scripts kconfig --defaults -c config/board.config -o build/include/mrX/mr_config.h
```

叠加外部模块依赖声明文件（可重复传入多个 `-r`）：

```bash
python ./scripts kconfig \
    -c config/board.config \
    -r deps/ext_trace/mrx_requires.toml \
    -r deps/ext_sensor/mrx_requires.toml \
    -o build/include/mrX/mr_config.h --no-ui
```

## 参数说明

| 选项               | 默认值                      | 说明                                                           |
|--------------------|-----------------------------|----------------------------------------------------------------|
| `-k`, `--kconfig`  | `Kconfig`                   | 入口 `Kconfig` 文件路径                                        |
| `-c`, `--config`   | `.config`                   | 配置文件路径；`--no-ui` 模式下必须已存在                       |
| `-o`, `--output`   | `./include/mrX/mr_config.h` | 输出头文件路径，父目录不存在时自动创建                         |
| `-r`, `--requires` | 无                          | 外部模块依赖声明 TOML 文件路径，可重复传入                     |
| `--no-ui`          | 关闭                        | 跳过 `menuconfig` 界面，直接读取 `.config` 应用约束并导出      |
| `--defaults`       | 关闭                        | 基于 Kconfig 默认值新建 `.config` 与头文件（已存在时报错拒绝） |

未显式指定选项时，默认路径相对于仓库根目录 `mrX/` 解析；显式传入的相对路径相对于当前会话目录解析。直接修改
`.config` 时，脚本仍会按 `Kconfig` 的依赖规则重新规范化并写回 `.config`
，手工写入的冲突项不会保留。

## 外部模块依赖声明（`--requires`）

外部组件无需侵入 `mrX` 的 `Kconfig`，只需在组件目录提供一份 TOML 依赖文件即可声明对
`mrX` 版本与配置项的最低要求：

```toml
module = "ext_trace"             # 可选，默认使用文件名
mrx_min_version = "1.0.0"        # 可选，校验 mr_version.h >= 指定版本

[enable]                         # 可选，布尔配置项要求（true = y, false = n）
MR_USE_TRACE = true
MR_USE_CLOCK_HIRES = true

[min]                            # 可选，整数/十六进制配置项的最小值要求
MR_CFG_TRACE_ARGS_MAX = 6
```

处理行为如下：

- **多文件合并**：多个 `-r` 文件的 `[enable]` 若相互冲突直接报错；`[min]`
  自动取最大值，且不会拉低用户已配置的更高值。
- **非交互模式（`--no-ui` / `--defaults`）**：自动开启 `[enable]` 并抬升 `[min]`
  ，随后校验最终生效值是否满足全部要求（若因 `depends on` 或 `range` 无法满足则报错中止）。
- **交互模式（`menuconfig`）**：打开界面前预填依赖项；退出 `menuconfig`
  后仅做严格校验而不静默覆盖，若用户在界面中误关了模块必需项会直接报错提示。

## 输出与排错

命令执行成功后输出 `Build: <输出路径>`。导出头文件时脚本会执行三项处理：移除
`CONFIG_` 宏前缀（如 `CONFIG_MR_USE_TIMER` 导出为 `MR_USE_TIMER`）、根据输出文件名生成
include guard，以及补充 `extern "C"` 保护。若输出内容与现有头文件完全一致，脚本不会改写文件以保留时间戳、避免无效重编译。
`mr_config.h`
为自动生成文件，不应手工修改。

| 常见现象                    | 排查方式                                                             |
|-----------------------------|----------------------------------------------------------------------|
| `Kconfig file not found`    | 确认在 `mrX/` 目录下执行，或通过 `-k` 指定正确的 `Kconfig` 路径      |
| `menuconfig` 无法启动       | 安装 `menuconfig`（见 `scripts/requirements.txt`），或改用 `--no-ui` |
| `Config file not found`     | 先不带 `--no-ui` 运行一次并保存配置，或使用 `--defaults` / `-c`      |
| `Requirement conflict ...`  | 多个外部模块对同一配置项要求互斥，检查对应的 `--requires` TOML 文件  |
| `Module '...' requires ...` | 检查依赖项的父开关（`depends on`）、取值范围（`range`）或版本号      |
| 平台相关配置项缺失          | 先执行 `platform install` 安装平台 Kconfig，再重新运行 `kconfig`     |
| 生成结果未体现新修改        | 确认在 `menuconfig` 中已保存退出，且 `-k`/`-c`/`-o` 指向同一套文件   |
