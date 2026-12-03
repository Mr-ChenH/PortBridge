<div align="center">

<img src="assets/app-icon/portbridge.png" alt="PortBridge Logo" width="96" height="96" />

# PortBridge

**面向嵌入式、物联网与全栈联调的工程化跨协议桌面调试与自动化平台**

串口（UART） · TCP · UDP · 端口透明桥接 · Modbus · MQTT · 波形绘图与协议解析 · HTTP/HTTPS · WebSocket · 可视化工作流 2.0 · 本地 MCP 桥接

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)
![Qt 6.8](https://img.shields.io/badge/Qt-6.8%20Widgets-41CD52?logo=qt&logoColor=white)
![Platform](https://img.shields.io/badge/Platform-Windows%20x64-0078D6?logo=windows&logoColor=white)
![Architecture](https://img.shields.io/badge/Transport-Asio%20%2B%20QtSerialPort%20%2B%20cpr%20%2B%20Beast-6E40C9)
![Tests](https://img.shields.io/badge/CTest-14%20Suites%20Passing-2EA043)

[核心亮点](#-核心亮点) · [界面预览](#-界面预览) · [快速开始](#-快速开始) · [功能详解](#-功能详解) · [构建与打包](#-源码构建测试与打包) · [目录结构](#-目录结构)

</div>

---

## ✨ 为什么选择 PortBridge？

传统调试工具往往是割裂的：串口助手只管串口、网络助手只管 TCP/UDP、API 工具只管 HTTP，不同项目的波特率、IP 端口、校验方式、快捷指令和联调脚本全混在默认配置里，切换项目就要重新填一遍参数。

**PortBridge** 以 **「联调工程（Workspace Project）」** 为核心组织单元，将多通道硬件/网络调试、透明端口桥接、HTTP/WebSocket 接口联调与可视化自动化工作流融为一体，真正做到 **一个工程一套现场，一键切换零重配**。

---

## 🚀 核心亮点

| 模块 | 核心能力 |
| :--- | :--- |
| **🗂️ 全局联调工程** | 三模式新建工程向导（自定义通道组装 / 6 大行业场景预设 / 沉淀当前工作台现场）；各工程独立隔离连接方案、多会话标签、编码/校验、分组快捷指令、自动应答、协议解析规则、公共变量与工作流；支持 `.pbproj.json` 单文件导入导出与保存失败安全回退。 |
| **🔌 多通道串口与网络调试** | 支持串口（友好设备名展示、Windows 热插拔自动刷新、DTR/RTS 与 CTS/DSR 监测）、TCP Client/Server、UDP（单播/广播/组播）；单窗口最多 **8 路并发会话标签页**；支持 ANSI SGR 彩色日志、关键词高亮与可选交互终端直输；多条勾选顺序连发 / 多行批处理脚本；独占发送租约的原始分包、**XMODEM-128/1K**（严格对端过滤）与 **YMODEM-1K (CRC16)** 文件传输。 |
| **📈 实时协议解析、波形绘图与回放** | 独立于 UI 显示抽样的有界分析管线（带 `sessionId` 标识）；支持二进制 HEX / 正则 / JSON 多规则实时解码看板与 VOFA+ `FireWater` / `JustFloat` 多通道波形实时绘图（纯 Qt 60fps 级绘制、CSV 导出、显式缺口提示）；支持对历史 `.pbc` 原始采集文件进行后台流式离线回放。 |
| **🏭 Modbus & MQTT 专项工作台** | 独立会话 **Modbus RTU/TCP** 寄存器工作台（`01/02/03/04` 读表含 HEX/u16/i16/f32 ABCD & CDAB/倍率、请求超时自动恢复轮询、双击显式确认写入 `05/06` 并核对回显地址与值、一键存入快捷指令）；独立会话 **MQTT 3.1.1 (QoS 0/1)** 客户端（凭据仅存内存，绝不写入 `.pbproj.json`）。 |
| **🌉 端口透明桥接** | 支持 串口 ↔ 网口 / 串口 ↔ 串口 / 网口 ↔ 网口 的双向或单向透明转发；支持独立通道方案与附着活动会话双模式，实时监控桥接流量与统计。 |
| **🌐 HTTP / WS & OpenAPI** | 原生 C++ HTTP/HTTPS（libcurl + OpenSSL）与 WebSocket（Boost.Beast）联调；支持项目/环境/变量层级、Swagger 2.0 / OpenAPI 3.0 & 3.1 导入与三方合并、OAuth2/PKCE/OIDC、响应提取与顺序联调。 |
| **🧩 可视化工作流 2.0** | 基于 QtNodes 的节点式自动化引擎（20+ 协议与逻辑节点）；工程多流程目录树与套件一键连跑；支持 **F9 断点 / F10 单步 / 变量热修改 / 单节点试跑**；内置 12 款工业实战模板与 HTML/Markdown 联调报告导出。 |
| **🤖 本地受控 MCP 桥接** | 内置默认关闭的 `127.0.0.1` 本地 JSON-RPC / MCP HTTP 桥接（强制随机 Bearer Token 鉴权、显式 `sessionId` / 会话锁定隔离、默认对敏感 UTF-8 与 HEX 载荷脱敏、默认只读模式暴露 `list_sessions` / `read_recent_records` / `get_parsed_fields`，写操作 `send_payload` 需显式授权并记录审计日志）。 |
| **📊 导出与高速采集** | 显示样本导出默认贴合当前显示编码，支持 `.txt`（带时间戳文本）、`.log`（纯解码流）、`.csv`（UTF-8 BOM 文本+HEX 双列，Excel 直开不乱码）和 `.json`；另有 `.pbc` 原始二进制高速采集模式应对大流量场景。 |

---

## 🖼️ 界面预览

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/screenshots/workbench-dark.png" alt="多会话调试工作台" />
      <br />
      <sub><b>多会话调试工作台</b>：顶栏工程切换、多路并发标签、编码校验与右侧详情检视</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/screenshots/workflow-dark.png" alt="可视化工作流 2.0" />
      <br />
      <sub><b>可视化工作流 2.0</b>：工程目录树、节点库、自动排版、小地图与断点单步调试</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/screenshots/new-project-wizard.png" alt="三模式新建联调工程向导" />
      <br />
      <sub><b>三模式新建工程向导</b>：按需组装多路串口/TCP/UDP/HTTP 通道与初始工作流</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/screenshots/bridge-dark.png" alt="端口透明桥接工作台" />
      <br />
      <sub><b>端口透明桥接工作台</b>：串口与网络通道双向/单向透明转发与实时统计</sub>
    </td>
  </tr>
</table>

---

## ⚡ 快速开始

### 方式一：直接运行便携版（推荐）

无需安装，解压即用（不污染系统注册表）：

1. 获取便携包 `dist/PortBridge-Portable.zip` 或本地打包后的 `dist/PortBridge-Portable/` 目录。
2. 双击运行 `PortBridge.exe`。
3. 所有工程、连接方案、工作流与配置默认保存在本地配置目录中，并可随时通过 `.pbproj.json` 打包迁移或分享给团队成员。

### 方式二：3 步开启联调

1. **新建或切换联调工程**：点击顶栏工程下拉框 → **新建工程**，可选择：
   - **自定义通道与流程**：勾选你需要的串口 / TCP / UDP / HTTP / WS 通道并填入参数，一键生成工作台会话与基础工作流；
   - **行业场景预设**：从 Modbus RTU 传感器、AT 模组联调、TCP/UDP 协议自测、物联网网关全链路、产线烧录自检、后端 API 联调等 6 大预设起步；
   - **沉淀当前工作台现场**：将当前已配好的多会话参数、快捷指令与自动应答保存为一个独立工程。
2. **多通道收发与数据导出**：在调试工作台顶部点击 `+` 新增最多 8 路并发会话；开启自动校验、快捷指令或自动应答；点击 **导出显示样本** 即可按当前 UTF-8/GBK 编码直接导出 `.txt` / `.log` / `.csv` / `.json`。
3. **编排自动化流程**：点击顶栏 **工作流** 按钮进入 Workflow Studio 2.0，拖入节点或一键套用 12 款工业模板，按 `F9` 设断点、`F10` 单步排查，运行结束后一键导出 HTML/Markdown 联调报告。

---

## 📖 功能详解

### 1. 联调工程与多项目隔离

- **顶栏一键切换**：切换工程时自动保存当前工程的工作台现场（多会话配置、编码、收发模式、校验、合包断帧、快捷指令、自动应答规则），并恢复目标工程的完整上下文。
- **工程管理中心**：集中查看所有联调工程的通道数量、工作流数量、变量数量与更新时间，支持快速切换、复制、归档、导入/导出 `.pbproj.json` 工程包。
- **公共变量与多流程共享**：工程级环境变量（如 `host`、`port`、`token`、`slaveId`）可在工作台与同一工程下的多个工作流间复用。

### 2. 多通道串口与网络调试工作台

- **协议全覆盖**：
  - **串口（UART）**：串口扫描、波特率/数据位/停止位/校验位/流控配置、DTR/RTS 电平手动控制与 CTS/DSR/DCD/RI 引脚状态监测。
  - **TCP Client**：默认使用系统自动分配临时端口（`localPort = 0`），彻底避免本机多实例联调时的 `WSAEADDRINUSE (10048)` 本地端口冲突；若手动指定本地端口发生冲突或跨网段绑定受阻，提供安全回退与中文排障指引。
  - **TCP Server**：监听本地端口，支持多客户端同时接入，支持定向发送或全体广播。
  - **UDP**：支持单播、广播、组播及独立目标地址/端口发送。
- **高效联调工具箱**：
  - **收发编解码**：支持文本 / HEX / 混合视图，UTF-8 / GBK / ASCII / Latin-1 解码，支持换行符自动追加（`\r\n` / `\n` / `\r`）。
  - **自动校验**：发送前自动追加 Modbus CRC16、CRC16-CCITT、CRC32、XOR8、Sum8 校验字节。
  - **断帧合包**：支持超时合包（ms）与自定义分隔符断帧，解决串口粘包与拆包问题。
  - **快捷指令抽屉**：为不同工程保存常用报文分组，支持一键直发与定时循环发送。
  - **自动应答规则**：按特征帧（文本/HEX/包含/完全匹配）设置延迟回复，快速模拟下位机或服务端。
- **灵活的数据导出与原始采集**：
  - **导出显示样本**：文本/流视图下默认导出为解码后的 `.txt` 文本文件，同时支持 `.log`（纯解码文本流）、`.csv`（带 UTF-8 BOM，含序号/时间戳/方向/端点/解码文本/原始 HEX）与 `.json`（同时包含 `encoding`、`text` 与 `hex` 字段）。
  - **高速原始采集（`.pbc`）**：面向高吞吐数据流直接落盘二进制原始帧，避免高频 UI 渲染造成丢帧。

### 3. 端口透明桥接工作台

- 支持将任意两路通道（串口、TCP Client/Server、UDP）绑定为透明转发桥接，支持 **双向透传** 与 **单向转发**。
- 支持 **独立配置方案** 与 **附着当前工作台活动会话** 两种运行方式，实时展示双向字节数、帧数与转发流水。

### 4. HTTP / WebSocket 与 OpenAPI 联调

- 支持 HTTP/1.1 & HTTPS（libcurl + OpenSSL 3.5.4）、表单/JSON/Raw Body、Query/Header/Auth（Basic / Bearer / API Key / OAuth2 / PKCE / OIDC）、TLS 证书与代理配置。
- 支持 **Swagger 2.0 / OpenAPI 3.0 & 3.1**（JSON/YAML）导入与三方增量合并，保留本地调试改动的同时同步接口文档变更。
- 支持响应 JSONPath/Header/Regex 变量提取与顺序接口链执行，敏感凭据默认脱敏显示且可按需显式查看。
- 支持 WebSocket（`ws://` / `wss://`）连接、文本/二进制帧收发与连接事件追踪。

### 5. 可视化自动化工作流 2.0

- **20+ 工业级节点**：
  - 通信类：`Serial`、`TCP`、`UDP`、`HTTP`、`WebSocket`、`Serial Control（DTR/RTS 脉冲）`
  - 解析与变换：`Binary Unpack（多字段大小端二进制解包）`、`Regex Extract`、`JSON Extract`、`Transform（表达式变换）`、`Script`
  - 流程控制：`Condition`、`Switch`、`Loop / ForEach`、`Delay`、`Assert`、`Parallel`、`SubWorkflow`
- **交互式调试器**：支持 `F9` 切换断点、`F10` 单步执行、暂停态实时检视与热修改上下文变量、单节点快速试跑、执行历史时间轴与耗时统计。
- **画布与模板体验**：支持一键自动排版、小地图鸟瞰、节点分组注释框；内置 **12 款工业实战模板**（双栏结构预览，一键套用）；支持 **工程套件一键连跑** 并导出结构化 **HTML / Markdown 联调报告**。

---

## 🛠️ 源码构建、测试与打包

### 开发环境要求（Windows x64）

- **Qt**：Qt 6.8.3 (`mingw_64`，需包含 `QtWidgets`、`QtNetwork`、`QtSerialPort`、`QtTest`)
- **编译器**：MinGW-w64 GCC 13.1.0 (64-bit) + CMake 3.24+ + Ninja
- **三方依赖**：Asio、QtNodes 3.0.16、cpr/libcurl、OpenSSL 3.5.4、Boost.Beast、yaml-cpp（位于 `.deps/`，可由 `scripts/setup-*.ps1` 准备）

### 常用 PowerShell 命令

```powershell
# 1. 编译构建（Release / MinGW）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -BuildDirectory build/workflow-product -Parallel 8

# 2. 运行全部 13 个 CTest 自动化测试套件
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/test.ps1 -BuildDirectory build/workflow-product

# 3. 打包独立便携版（生成目录与 ZIP 压缩包）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/deploy.ps1 -BuildDirectory build/workflow-product -OutputDirectory dist/PortBridge-Portable -CreateZip
```

打包完成后，产物位于：
- 便携目录：`dist/PortBridge-Portable/PortBridge.exe`
- 便携压缩包：`dist/PortBridge-Portable.zip`

### 性能压测工具（可选）

编译产物包含独立的协议吞吐基准工具 `portbridge_bench.exe`，可在命令行评估大流量收发与 `.pbc` 采集链路性能：

```powershell
.\build\workflow-product\portbridge_bench.exe --help
```

---

## 📁 目录结构

```text
PortBridge/
├── assets/                 # 应用图标 (SVG/PNG/ICO) 与 Qt 资源文件
├── cmake/                  # CMake 工具链与构建辅助模块
├── docs/                   # 功能指南、示例文件与界面截图
│   ├── examples/           # HTTP / WebSocket / OpenAPI 3.1 示例工程与规范
│   └── screenshots/        # README 界面预览截图
├── include/portbridge/     # 核心模块公共头文件
├── patches/                # 第三方依赖补丁（如 QtNodes）
├── scripts/                # 构建 (build.ps1)、测试 (test.ps1)、打包 (deploy.ps1) 与依赖脚本
├── src/
│   ├── network/            # 串口、TCP Client/Server、UDP、透明桥接与异步 IO 引擎
│   ├── protocol/           # 编解码、CRC 校验、断帧合包、二进制解包与 .pbc 采集格式
│   ├── session/            # 多会话管理、快捷指令、自动应答、工程状态快照与持久化
│   ├── ui/                 # Qt Widgets 主窗口、多标签工作台、工程向导、HTTP/WS 与工作流 UI
│   └── workflow/           # 工作流图引擎、20+ 节点执行器、断点调试器、模板库与报告生成器
├── tests/                  # 13 个覆盖网络、协议、会话、工作流与 UI 的 CTest 自动化测试套件
├── tools/                  # 性能压测 CLI (portbridge_bench) 等辅助工具
├── CMakeLists.txt          # 顶层 CMake 构建配置
└── THIRD_PARTY_NOTICES.md  # 第三方开源组件许可与声明
```

---

## 🔒 安全设计原则与说明

- **绝不静默发包**：新建工程、切换工程、打开历史工作流或打开端口桥接时，仅恢复参数配置，**不会**在未经用户确认的情况下自动建立网络连接、打开物理串口或发送任何报文。
- **凭据最小暴露**：HTTP/OpenAPI 中的 Token、密码、Client Secret 等敏感凭据默认脱敏显示，仅在用户显式操作时展示。
- **真实验证边界**：本仓库的 13 个 CTest 套件在本地回环（Loopback）与模拟环境下覆盖了串口/TCP/UDP/桥接/HTTP/WS/工作流/UI 核心逻辑；真实物理串口硬件与外部公网服务仍建议结合现场设备完成最终联调确认。

---

## 📚 更多文档与声明

- [HTTP / WebSocket 联调与项目指南](docs/http-project-guide.md)
- [Backend API 与 OpenAPI 3.1 联调指南](docs/backend-api-workbench-guide.md)
- [手动协议联调指南](docs/manual-protocol-guide.md)
- [第三方开源组件与许可声明](THIRD_PARTY_NOTICES.md)
