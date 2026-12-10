# opt-manager

一个交互式的 **/opt 软件链接管理器**：把 `/opt/<软件>/bin` 下的可执行文件以软链接的形式暴露到 `/opt/bin`，并用 JSON 配置持久化这份映射。

- 零外部依赖，纯 C++23（`std::filesystem` + 自带极简 JSON），编译为单个二进制。
- 支持交互式 REPL 与命令行子命令两种用法。
- 添加时明确区分三种结果：**不存在 / 重复 / 冲突**，冲突时可交互确认覆盖。

## 为什么

把软件解压到 `/opt/<软件>` 后，通常希望 `PATH` 里多一个统一入口目录 `/opt/bin`。手工 `ln -s` 容易记不住、重复或撞名。`opt-manager` 负责发现、创建、校验、持久化这些链接，并在配置损坏或链接被误删后一键重建。

## 构建

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# 产物: build/opt-manager
```

可选安装：

```bash
cmake --install build --prefix "$HOME/.local"   # 安装到 ~/.local/bin
```

## 用法

```bash
# 交互模式（无参数）
opt-manager

# 列出 /opt 下的软件及其可执行文件
opt-manager list

# 显示已管理链接及健康状态
opt-manager status

# 添加软件的全部可执行文件到 /opt/bin
opt-manager add jadx
opt-manager add jadx jadx-gui        # 只加指定可执行文件

# 冲突时覆盖（非交互）
opt-manager add bar -y

# 把 /opt/bin 里已存在的软链接纳入管理（保留自定义链接名）
opt-manager adopt

# 修复缺失/指向错误的链接，报告孤儿链接
opt-manager sync

# 清空 /opt/bin 并从配置重建
opt-manager rebuild -y

# 移除某软件的全部链接，或指定链接
opt-manager remove jadx
opt-manager remove jadx jadx-gui
```

### 选项

| 选项 | 说明 |
| --- | --- |
| `--config <文件>` | 配置文件路径（默认 `~/.config/opt-manager/config.json`，遵循 `XDG_CONFIG_HOME`） |
| `--opt <目录>` | 软件根目录（默认 `/opt`） |
| `--bin <目录>` | 链接目录（默认 `/opt/bin`） |
| `-y, --yes` | 非交互，冲突时覆盖 |
| `-h, --help` | 帮助 |

### 交互模式命令

```
list, ls            列出软件与可执行文件
status              显示已管理链接及状态
add <软件> [exe...]  添加软件的可执行文件
remove <软件> [链接...] 移除链接
adopt               纳入 /opt/bin 中已存在的软链接
sync                修复链接、报告孤儿/失效
rebuild             清空 /opt/bin 并从配置重建
help, ?             帮助
quit, exit, q       退出
```

## 三种判定

添加一个可执行文件时，管理器依次判定：

1. **不存在**：软件目录不在 `/opt` 下，或指定的可执行文件/目标不存在。
2. **重复**：链接已存在且指向同一目标（幂等，不会重复创建）。
3. **冲突**：链接名已被其它软件占用、或已存在同名的其它文件/链接。交互模式下会询问是否覆盖；`-y` 直接覆盖。

## 发现规则

对 `/opt` 下每个子目录：

- 若有 `bin/` 子目录，扫描其中的**可执行文件**与**软链接**（忽略 `.bat`/`.cmd`/`.exe` 及隐藏文件）。
- 若无 `bin/`，直接扫描目录本身的可执行文件。
- 若目录里只有一个 `.jar`（如 apktool），`add` 会自动生成一个
  `exec java -jar "<jar>" "$@"` 的包装脚本。

## 配置文件格式

`~/.config/opt-manager/config.json`：

```json
{
  "version": 1,
  "opt_dir": "/opt",
  "bin_dir": "/opt/bin",
  "entries": [
    { "link": "jadx", "target": "/opt/jadx/bin/jadx", "software": "jadx", "kind": "symlink" },
    { "link": "apktool", "target": "/opt/apktool/apktool_3.0.3.jar", "software": "apktool", "kind": "wrapper" }
  ]
}
```

`kind` 为 `symlink` 表示软链接，`wrapper` 表示 `java -jar` 包装脚本。

## 目录结构

```
.
├── CMakeLists.txt
├── LICENSE
├── README.md
└── src
    ├── json.hpp        # 极简 JSON 解析/序列化（零依赖）
    ├── manager.hpp     # 核心管理器接口
    ├── manager.cpp     # 发现/添加/移除/同步/重建实现
    └── main.cpp        # CLI 子命令 + 交互式 REPL
```

## 许可证

[MIT](LICENSE)
