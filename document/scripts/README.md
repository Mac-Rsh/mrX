# 主机脚本（Scripts）

`scripts/` 存放构建前与工程维护用的 Python 工具，所有功能通过统一入口
`python ./scripts`（`scripts/__main__.py`）调用。

> 建议始终在 **mrX 根目录** 下执行命令。

## 安装依赖

```bash
python -m pip install -r ./scripts/requirements.txt
```

## 入口与命令列表

顶层入口为 `python scripts`（`scripts/__main__.py`
，详见 [CLI 入口与交互模式](cli/cli.md)），不带参数运行可进入交互式 Shell；`list`
列出以下内置子命令：

| 命令       | 对应脚本                               | 用途                                        | 文档                                |
|------------|----------------------------------------|---------------------------------------------|-------------------------------------|
| `kconfig`  | `scripts/plugins/kconfig/kconfig.py`   | 读取 Kconfig / `.config` 生成 `mr_config.h` | [kconfig.md](kconfig/kconfig.md)    |
| `htc`      | `scripts/plugins/htc/htc.py`           | 将 `.hts` / `.htsi` 编译为 `mr_hardgen.h`   | [htc.md](htc/htc.md)                |
| `platform` | `scripts/plugins/platform/platform.py` | 安装、查看和卸载平台适配文件                | [platform.md](platform/platform.md) |
| `sections` | `scripts/plugins/sections/sections.py` | 向 GNU ld 链接脚本注入注册段规则            | [sections.md](sections/sections.md) |
| `mdk`      | `scripts/plugins/mdk/mdk.py`           | 同步或重命名 Keil MDK 工程文件              | [mdk.md](mdk/mdk.md)                |
| `echo`     | `scripts/plugins/commands/echo.py`     | 参数回显（最小插件开发示例）                | [echo.md](echo/echo.md)             |

`scripts/framework/` 以及各插件内部的辅助子目录（如 `frontend/`、`backend/`
）均为内部库，不能直接作为命令运行。

## 常见使用顺序

1. **安装平台**：`python ./scripts platform install ...`
2. **生成配置**：`python ./scripts kconfig`
3. **编译硬件描述**（可选）：`python ./scripts htc -i board.hts`
4. **处理链接脚本**（GNU ld）：`python ./scripts sections -i link.lds`

生成的头文件和已安装的平台副本都是工具产物，修改输入文件后重新运行命令即可，不要直接手改生成文件。

## 常用命令行技巧

```bash
python ./scripts --version       # 查看版本（全局选项需放在子命令之前）
python ./scripts list            # 列出所有可用命令
python ./scripts help kconfig    # 查看指定命令的帮助
python ./scripts                 # 进入交互模式（支持 cd，仅影响当前会话）
```
