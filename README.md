# UU远程增强

用于为 [UU远程](https://uuyc.163.com/)（GameViewer）Windows 客户端添加本地增强功能的 `version.dll` 代理补丁。将补丁放入安装目录即可生效，删除即可恢复。

> **仅供学习与研究用途**：本项目为个人逆向研究项目，与网易无任何关联，未获官方授权。请勿用于商业用途、二次分发牟利或违反服务条款的场景。

> **本 fork 的改动**：基于上游 [lastcyh/uu-enhance](https://github.com/lastcyh/uu-enhance)（原上游 [MiaM1ku/uu-enhance](https://github.com/MiaM1ku/uu-enhance)），适配 GameViewer 4.53.0.8416 / 4.52.0.7792 / 4.51.0.7252，修复特征码多命中回退、HKCU 注册表定位与高 DPI 缩放，并将版本号与安装器的更新检查指向本仓库（`1754164240/uu-enhance`）。

[![Release](https://img.shields.io/github/v/release/1754164240/uu-enhance?style=flat-square&labelColor=24292F&color=3B434E)](https://github.com/1754164240/uu-enhance/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/1754164240/uu-enhance/total?style=flat-square&labelColor=24292F&color=3B434E)](https://github.com/1754164240/uu-enhance/releases)
[![Build](https://img.shields.io/github/actions/workflow/status/1754164240/uu-enhance/release.yml?style=flat-square&labelColor=24292F&color=3B434E)](https://github.com/1754164240/uu-enhance/actions/workflows/release.yml)
[![LINUX DO](https://img.shields.io/badge/LINUX%20DO-%E7%A4%BE%E5%8C%BA-3B434E?style=flat-square&labelColor=24292F)](https://linux.do)

## 功能说明

### 1. 被控期间仍可远控其他主机

当本机正在被其他设备控制时，设备列表仍可点击「进入桌面」并发起对其他主机的远控，被控页面的收起与展开保持正常。

从 `4.42.1` 起，底部工具栏中的观看模式、文件传输、端口映射与终端按钮不再置灰，按钮位置与出栏集合与官方一致。

实现约束：仅对「提交连接 / 发起远控保护」两处判定返回未受控状态，其余调用点保持真实状态；界面渲染钩子仅在 `render` 执行期间临时修改标志，返回后立即恢复。

## 作用边界与已知限制

- **仅作用于客户端本地**：补丁不拦截、伪造或修改网络协议；服务端或对端返回的结果仍按原样生效。
- **依赖服务端策略的能力以服务端为准**：不同账号、网络环境或对端版本下，部分能力可能由服务端限制，本地适配不会改变服务端决策。
- **按版本适配**：仅对已列入支持表且通过布局守卫、特征码校验的客户端版本安装钩子；未知版本会尝试特征码定位，定位不全时自动放弃。

## 支持版本

| GameViewer 版本 | 支持状态 |
| --- | --- |
| **4.53.0.8416** | 当前适配 |
| 4.52.0.7792 | 适配 |
| 4.51.0.7252 | 适配 |
| 4.50.0.6652 | 适配 |
| 4.49.0.6162 | 适配 |
| 4.42.1.2835 | 兼容（仅支持「被控期间仍可远控」） |
| 4.40.1.2090 / 4.40.0.1780 | 兼容（仅支持「被控期间仍可远控」） |

**小版本更新兼容机制**：装载时，程序先使用 `signatures.h` 中的特征码校验预设 RVA（包含函数入口与至少 32 字节定值指令，相对跳转与绝对地址已通配）。若仅发生重链接而函数体未变，程序会在 `.text` 段现场重新定位 RVA（例如 `4.49.0` 到 `4.50.0` 的 16 个钩子函数代码完全一致，无需更新补丁）。若定位失败或布局守卫校验未通过，程序会中止安装所有钩子，避免破坏目标进程。

## 安装与卸载

### 方式一：一键安装器（推荐）

1. 前往 [Releases](https://github.com/1754164240/uu-enhance/releases) 下载最新版本的 `uu-enhance-installer-<版本>.exe`。
2. 双击运行安装器，程序会自动定位 GameViewer 安装目录并执行安装或卸载。
3. 若 `version.dll` 正在被进程占用，安装器会列出占用进程并提供一键关闭与重启选项。

### 方式二：手动安装

1. 从 [Releases](https://github.com/1754164240/uu-enhance/releases) 下载 `version.dll`。
2. 将 `version.dll` 放入 GameViewer 安装目录下的 `bin\` 文件夹（与 `GameViewer.exe` 同级）。
3. 卸载时退出 GameViewer 并删除该 `version.dll` 即可。

## 配置说明

补丁无图形设置界面。首次运行 GameViewer 时，程序会在 `%ProgramData%\uu-enhance\uu-enhance.ini` 生成默认配置文件，并将实际路径写入运行日志。修改配置后需重启 GameViewer 生效。

## 日志与排查

运行日志同时输出到以下两处，内容完全一致：

- **日志文件**：`C:\ProgramData\uu-enhance\uu-enhance.log`（每次启动追加；文件超过 4 MB 时将在下次启动自动清空）
- **实时调试输出**：以管理员身份运行 [DebugView](https://learn.microsoft.com/sysinternals/downloads/debugview)，勾选 `Capture → Capture Global Win32`，并设置过滤关键字 `uu-enhance`

日志行首的 `[+1234ms]` 表示自进程启动以来的毫秒数，`config ...` 行会打印实际读取的 `.ini` 配置文件路径。

## 项目结构

```text
uu-enhance/
├── .github/workflows/       # GitHub Actions 自动构建与发布配置
├── installer/               # 一键安装器源码与资源（内嵌 version.dll）
├── scripts/                 # 特征码生成校验脚本与本地研究工具
│   ├── gen_sigs.py          # 特征码生成与校验工具
│   └── gv-token-dump.cpp    # 本地 user_info.ini DPAPI 解密工具
├── src/                     # version.dll 补丁源码
│   ├── app.h                # 版本号与仓库地址定义（ASCII）
│   ├── app.rc               # DLL VERSIONINFO 资源
│   ├── core/                # DLL 入口、version.dll 代理、配置与日志
│   ├── hook/                # MinHook 封装、PE 解析与特征码定位
│   └── features/            # 远控与本地接口适配实现、版本偏移与特征码数据
├── vendor/minhook/          # MinHook 第三方库源码
├── CLAUDE.md                # 开发与逆向维护指南
├── CMakeLists.txt           # CMake 构建配置
└── LICENSE                  # MIT 许可证
```

## 本地构建

环境要求：Visual Studio 2022（包含 C++ 桌面开发组件）与 CMake 3.20+。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

构建产物输出至 `build/Release/`：
- `version.dll`：补丁本体
- `uu-enhance-installer-<版本>.exe`：内嵌 `version.dll` 的一键安装器

## 风险提示

- 本项目依赖客户端内存结构与函数特征，效果可能随 GameViewer 版本更新而失效。
- 修改客户端行为可能与官方用户协议冲突，使用本项目所产生的账号及使用风险由使用者自行承担。

## 反馈与交流

- 提交新版本适配需求或问题排查，请在 [Issues](https://github.com/1754164240/uu-enhance/issues) 中附上 GameViewer 版本号（可在 `GameViewer.exe` 的「文件属性 → 详细信息」查看）以及 `C:\ProgramData\uu-enhance\uu-enhance.log` 中的相关日志片段。
- 欢迎在 [LINUX DO](https://linux.do) 社区交流使用体验与技术细节。

## License

[MIT](LICENSE) · 依赖 [MinHook](https://github.com/TsudaKageyu/minhook)
