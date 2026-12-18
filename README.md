# DJI-Remote-C3

**面向双机 DJI Osmo Action 的无屏幕 ESP32-C3 遥控器、手机端 Web Bluetooth 场记工作台与电脑端双机归档套件**

![Platform](https://img.shields.io/badge/platform-CORE--ESP32--C3-orange)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.5.2-blue)
![Phone UI](https://img.shields.io/badge/phone_UI-Web_Bluetooth_ESM_PWA-0ea5e9)
![Tools](https://img.shields.io/badge/tools-Python_3_stdlib-3776ab)
![License](https://img.shields.io/badge/license-MIT-green)

本项目源自 [`rhoenschrat/DJI-Remote`](https://github.com/rhoenschrat/DJI-Remote)，并已深度演进为专注**双机无屏幕遥控、现场防呆记账与原片只读归档**的独立工程（适配洁净室层流气流流型验证等强规范多机拍摄场景，也支持任意自定义拍摄清单）。

> **与上游分支的架构差异**：上游的 M5Stack Basic V2.7、Waveshare ESP32-S3-LCD-1.9 屏幕驱动、LVGL UI、GPS 转发及三机屏幕界面代码均已移除；当前固件仅面向 **合宙 CORE-ESP32-C3 经典款** 无屏幕双机控制目标构建。

---

## 系统总览

整个工作流由三部分协同构成，以 **ESP32-C3 片内 LittleFS 日志** 作为现场唯一事实主账：

```mermaid
flowchart LR
    Phone["手机端 V4 场记工作台 (phone/)"]
    C3["CORE-ESP32-C3 遥控器 (NimBLE 三路并发 + LittleFS 主账)"]
    CamA["相机 A (槽 1)"]
    CamB["相机 B (槽 2)"]
    PC["电脑端 Python 工具链 (tools/)"]
    Archive["正式归档目录 + 三工作表 XLSX 台账"]

    Phone <-->|"Web Bluetooth GATT 分片协议"| C3
    C3 <-->|"BLE 独立控制与 1D02 状态推送"| CamA
    C3 <-->|"BLE 独立控制与 1D02 状态推送"| CamB
    C3 -->|"USB CH343P 串口 (JSONL 导出)"| PC
    PC -->|"原片只读复制 + 独立时钟校准匹配"| Archive
```

1. **ESP32-C3 无屏幕双机固件（`main/headless/`、`ble/`、`protocol/`、`logic/`）**：并发维持双机 DJI 相机与 1 路手机 BLE GATT 服务，提供诚实状态机、严格机位准入、LittleFS 五类事件追加主账与 USB 校验重置。
2. **V4 手机端 Web Bluetooth 场记工作台（`phone/`）**：零构建原生 ESM 模块化静态 PWA，支持离线预缓存、`[看板] · [现场] · [记录]` 三视图现场操控、增量账本同步、多选标废/改归属与 `?mock=1` 免硬件演示。
3. **电脑端清单转换、USB 主账管理与双机归档工具（`tools/`）**：纯 Python 3 标准库实现（仅真实串口另需 `pyserial`），覆盖 CSV/XLSX/DOCX 清单转换、字节级 USB 备份与安全重置、A/B 独立时钟校准匹配及只读原片归档。

---

## 核心模块

### 1. ESP32-C3 无屏幕双机固件

#### 硬件目标与引脚

- **开发板**：合宙 **CORE-ESP32-C3 经典款**（外置 4 MB Flash、DIO 模式、160 MHz、CH343P 转 UART0，串口 `115200 8N1`）。
- **板卡限制**：`GPIO12` / `GPIO13` 用作状态灯依赖本板外置 Flash 的 **DIO** 模式；**请勿**将该配置直接烧录到其他引脚或 Flash 模式不同的 ESP32-C3 开发板。
- **分区表**：使用独立 [`partitions.c3.csv`](partitions.c3.csv)，保留 `0x9000` NVS 与 `0x10000`（2 MiB）factory 分区，新增 `0x210000` 起约 **1.94 MiB** 的 LittleFS 日志分区。

| 硬件接口 | GPIO | 行为说明 |
| --- | --- | --- |
| `BOOT` 按键 | `GPIO9`（低有效） | 30 ms 消抖、松开触发一键开始/停止当前所选机位拍摄；上电按住进入下载模式且不触发录像 |
| `D4` 指示灯 | `GPIO12`（高有效） | 相机 A（槽 1）状态指示 |
| `D5` 指示灯 | `GPIO13`（高有效） | 相机 B（槽 2）状态指示 |

LED 反映相机真实状态（而非命令是否发送）：**熄灭** = 未连接；**常亮** = 已连接、状态新鲜、正常视频空闲就绪；**慢闪（1 Hz）** = 观察到录像；**快闪（~6.25 Hz）** = 等待开始/停止确认、未知、异常或未就绪；**双灯快闪 3 秒** = BOOT 启动被拒绝。

#### 固件关键机制

- **三路 NimBLE 并发与链路加固**：同时连接 2 台相机（Central）+ 1 台手机（Peripheral GATT）；加固相机与手机端 BLE 连接监督超时、空闲 `1D02` 活性看门狗与独立任务自动重连（复连后绝不自动开录）。
- **持久化选机与严格准入**：`target_cameras`（`1`=仅 A、`2`=仅 B、`3`=双机）在手机、USB 与 BOOT 间持久共享。双机模式缺任一台直接拒绝，不静默降级；单机模式下未选机离线不阻塞，但任何已连接相机报告录像仍否决新拍摄。
- **诚实状态与安全停录**：先提交 `TAKE_BEGIN` 落盘再下发 START；区分“已派发”与“已确认录/停”；支持启动确认期打断、异常结案后继续安全补停而不篡改既有证据。
- **LittleFS 追加主账**：记录 `SELECT_ACTION`、`TAKE_BEGIN`、`TAKE_END`、`MARK_DISCARD`、`REASSIGN` 五类 JSONL 事件（详见 [`schema/events.md`](schema/events.md)）；开拍前预留 8 KiB 余量；掉电重启自动截断残缺尾行并补写 `power_loss` 异常 `TAKE_END`。
- **安全边界**：相机配对存于 NVS；损坏或非空分区挂载失败不会自动格式化；`EXPORT_LOG` 与强校验备份 tuple 的 `RESET_PROJECT` 仅经 USB 串口开放。

#### 支持相机

| 相机型号 | 说明 |
| --- | --- |
| **DJI Osmo Action 6** | 主力开发与双机实测机型 |
| DJI Osmo Action 4 / Action 5 Pro | 沿用上游 DJI BLE 协议层支持 |
| DJI Osmo 360 | 协议层支持（无 Highlight 标记） |

> 一键录停经由两条独立 BLE 连接分别下发，不保证双机视频首帧对齐或帧级同步。

---

### 2. V4 手机端 Web Bluetooth 场记工作台（`phone/`）

- **零构建原生 ESM + 离线 PWA**：由 [`phone/app.mjs`](phone/app.mjs)、[`phone/ble-client.mjs`](phone/ble-client.mjs) 以及 `core/`、`controllers/`、`modals/`、`views/`、`presets/` 模块构成，无需打包工具或外部 CDN；[`phone/sw.js`](phone/sw.js) 预缓存全部静态壳与预设资源，首次在线加载后可离线运行。
- **三视图现场工作台**：`[看板] · [现场] · [记录]`，面向非技术操作员的纯中文业务界面；主按钮内嵌基于同次开机单调时钟的录像计时，集成 A/B 状态与选机合一控制、信号闪断提示、记录页多选批量标废/改归属、声效提示与屏幕常亮保活（含 iOS 视频保活兜底）。
- **高可靠 BLE 客户端**：实现 8 字节头分片协议（默认 20 字节包兼容最小 ATT MTU）、紧急 STOP 优先安全通道（含 `AbortSignal` 队列撤回）、空闲 BLE 活性探测看门狗、按 `project_id` 隔离的增量账本同步与导出备份。详见 [`schema/phone-ble.md`](schema/phone-ble.md)。
- **内置预设与免硬件演示**：内置 7 套 2026 GMP 洁净室层流气流流型验证预设清单（见 [`phone/presets/index.mjs`](phone/presets/index.mjs)），支持导入自定义动作清单；访问 `?mock=1` 即可免硬件离线演示。
- **移动端浏览器要求**：Web Bluetooth 依赖安全上下文（HTTPS / `localhost`）。Android 推荐使用 **Chrome**；iPhone 需通过受信任的局域网 HTTPS（[`tools/serve_https.py`](tools/serve_https.py)）在 **Bluefy** 浏览器中打开。

---

### 3. 电脑端工具链（`tools/`）

全部 Python 脚本仅依赖 **Python 3 标准库**（仅 `usb_manage.py` 操作真实串口时另需 `pyserial`）：

| 工具 | 用途 |
| --- | --- |
| [`tools/convert_actions.py`](tools/convert_actions.py) | 将 CSV（UTF-8 BOM / GB18030）、XLSX 首工作表或 DOCX 表格（含 2026 GMP 记录表四与 [`tools/presets_corrections_2026.json`](tools/presets_corrections_2026.json) 勘误）转换为 `.json` / `.mjs` 动作清单 |
| [`tools/usb_manage.py`](tools/usb_manage.py) | 通过 USB 串口查询设备状态/账本信息、字节级导出完整 JSONL，以及在核对备份 tuple 后执行安全 `reset` |
| [`tools/match_media.py`](tools/match_media.py) | 对 A/B 相机分别做独立时钟校准与单调匹配；支持默认 `±12h` 时间窗过滤（可用 `--all-media` 关闭）、自动加载 `phone/presets/` 内置预设、分文件归组，歧义留待 `pending_confirm` |
| [`tools/archive_project.py`](tools/archive_project.py) | **原片严格只读**：以 `copy2` 复制生成按拍摄内容分目录的正式归档、`_废片备查/`、`_待确认/` 与 `_台账/`（含无第三方库生成的三工作表 `拍摄归档与核对总表.xlsx` 及版本化映射历史） |
| [`tools/inspect_mp4.py`](tools/inspect_mp4.py) | 只读、有界的 MP4 / ISO BMFF 元数据探针（规范见 [`schema/inspect-mp4.md`](schema/inspect-mp4.md)） |
| [`tools/serve_https.py`](tools/serve_https.py) | 启动局域网 HTTPS 静态服务（支持 `mkcert` 可信证书或临时 `--self-signed` 证书），供手机 Bluefy / Chrome 访问 `phone/` |
| [`tools/dji_status_parser.html`](tools/dji_status_parser.html) | 浏览器端 DJI R SDK 状态报文解析辅助页 |

---

## 快速上手

### 1. 免硬件体验手机端工作台

在仓库根目录启动本地静态服务器，浏览器打开 `http://localhost:8080/phone/?mock=1`：

```sh
python3 -m http.server 8080
```

如需在局域网真机（如 iPhone **Bluefy**）访问，使用 [`tools/serve_https.py`](tools/serve_https.py) 启动 HTTPS（推荐使用 `mkcert` 签发并信任本地证书以完整支持 Service Worker；临时联调可使用 `--self-signed`）：

```sh
# 推荐：使用 mkcert 证书
python3 tools/serve_https.py --cert /path/to/cert.pem --key /path/to/key.pem --port 8443

# 快速试用：临时自签名证书
python3 tools/serve_https.py --self-signed --port 8443
```

### 2. 构建、烧录与首次配对（ESP32-C3）

需安装 **ESP-IDF 5.5.x**（CI 使用 `v5.5.2`）及 ESP32-C3 工具链并加载 `export.sh`：

```sh
# 1. 构建固件（输出至独立的 build-c3/，使用 sdkconfig.c3 与 sdkconfig.defaults.esp32c3_headless）
tools/headless/build.sh

# 2. 烧录并打开串口监视器（将端口替换为实际设备，如 /dev/cu.wchusbserialXXXX 或 COM5）
#    请勿执行 erase-flash，以保留 NVS 中已配对相机信息
idf.py -B build-c3 -D SDKCONFIG=sdkconfig.c3 -p /dev/cu.wchusbserialXXXX flash monitor
```

首次配对时，在 `115200 8N1` 串口终端依次扫描并绑定槽 1（A 机）与槽 2（B 机），并在相机屏幕确认连接：

```text
scan
list
pair 1 1
scan
list
pair 2 2
{"cmd":"GET_STATUS"}
```

完整 JSON 串口管理命令与操作约束见 [`docs/headless-c3.md`](docs/headless-c3.md)。

### 3. 电脑端清单转换、USB 备份与正式归档

```sh
# 1. 将表格清单转为动作模板（.json 或 .mjs）
python3 tools/convert_actions.py 输入.xlsx --template-id CLEANROOM_SMOKE_V1 --template-name 洁净室验证 -o actions.json

# 2. 通过 USB 导出设备主账（需安装 pyserial；将 COM5 替换为实际串口）
python3 tools/usb_manage.py --port COM5 status
python3 tools/usb_manage.py --port COM5 export -o project.jsonl

# 3. 匹配双机原片（可选 --actions；省略时自动查找 phone/presets/<template_id>.mjs）
python3 tools/match_media.py --log project.jsonl --cam-a 原片A --cam-b 原片B -o match_report.json

# 4. 只读复制归档并生成三工作表核对总表
python3 tools/archive_project.py --log project.jsonl --cam-a 原片A --cam-b 原片B -o 归档输出 --project-name 车间验证

# 5. 确认备份完整归档后再显式重置设备项目（保留相机配对）
python3 tools/usb_manage.py --port COM5 reset --backup project.jsonl --confirm
```

> 归档工具永不删除、移动或修改原片；默认按 `±12h` 时间窗过滤历史无关素材（可加 `--all-media` 关闭），子目录原片需显式加 `--recursive`。详细说明见 [`docs/headless-c3.md`](docs/headless-c3.md#电脑端模板usb-备份与视频匹配)。

---

## 主机回归测试

仓库提供完整主机测试入口 [`tests/run_host_tests.sh`](tests/run_host_tests.sh)（与 [`.github/workflows/headless-c3.yml`](.github/workflows/headless-c3.yml) CI 保持一致），覆盖：

- **C11 + ASan / UBSan**：BOOT 消抖、双机/单机准入状态机、安全停录、LittleFS 日志恢复与损坏回滚、手机分片协议、会话隔离与 DJI 配对握手回归；
- **Node.js（Node 24 + `jsdom`）**：`phone/ble-client.mjs` BLE 客户端协议测试与 `phone/` 场记工作台 DOM / 账本 / 看门狗行为测试；
- **Python 3**：MP4 元数据探针测试与清单转换 / USB 模拟 / 匹配 / 归档 / XLSX 生成流水线测试。

Linux（需 `clang`、`libcjson-dev`、`python3`、Node 24）：

```sh
npm ci
tests/run_host_tests.sh
```

macOS（需 Homebrew `cjson`、`python3`、Node 24）：

```sh
brew install cjson
npm ci
CC=clang \
CJSON_CFLAGS="-I$(brew --prefix cjson)/include/cjson" \
CJSON_LIBS="-L$(brew --prefix cjson)/lib -lcjson" \
sh tests/run_host_tests.sh
```

> 主机回归使用模拟串口、模拟 BLE 与合成 MP4，不替代真实硬件长时无线稳定性、异常掉电与真实 Action 6 原片时间戳的现场验收。

---

## 仓库目录结构

```text
.
├── main/headless/        # ESP32-C3 无屏幕主控、状态机、LittleFS 主账、USB 命令与手机 GATT 服务
├── ble/                  # NimBLE 双机 Central 连接管理与连接监督加固
├── logic/                # 相机连接、控制指令与状态解析逻辑
├── protocol/             # DJI BLE 协议帧解析与数据结构
├── data/                 # 协议收发数据封装
├── utils/crc/            # CRC16 / CRC32 校验
├── phone/                # V4 零构建原生 ESM 手机场记工作台（core / controllers / modals / views / presets / PWA）
├── tools/                # 清单转换、USB 管理、MP4 探针、双机匹配、只读归档、局域网 HTTPS 与构建脚本
├── schema/               # 事件主账契约、手机 BLE 协议、MP4 探针规范与动作清单样例
├── tests/                # C11 (ASan/UBSan)、Node.js (jsdom) 与 Python 主机回归套件
├── docs/                 # 硬件使用说明、开发检查点与历史参考文档
├── partitions.c3.csv     # CORE-ESP32-C3 4 MB 自定义分区表（含 1.94 MiB LittleFS）
└── sdkconfig.defaults.esp32c3_headless
```

---

## 文档索引

| 文档 | 内容 |
| --- | --- |
| [`docs/headless-c3.md`](docs/headless-c3.md) | CORE-ESP32-C3 硬件说明、首次配对、JSON 串口命令、构建烧录与电脑端归档详解 |
| [`schema/events.md`](schema/events.md) | V1 拍摄主账契约（五类事件、逐机证据字段、防重与掉电恢复规则） |
| [`schema/phone-ble.md`](schema/phone-ble.md) | 手机 BLE GATT 协议、8 字节分片封装、`DjiBleClient` API 与存储接入规范 |
| [`schema/inspect-mp4.md`](schema/inspect-mp4.md) | MP4 只读元数据探针输出结构与时间戳语义边界 |
| [`docs/development-handoff.md`](docs/development-handoff.md) | 开发检查点、手机 UI 验收标准与跨机开发交接说明 |
| [`CHANGELOG.md`](CHANGELOG.md) | 详细版本变更记录 |
| [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) | 第三方组件与协议许可声明 |
| [`LICENSE`](LICENSE) | MIT 许可证 |

> 注：`docs/` 目录中少量保留的历史文档（如 `manual.md`、`implementation.md`、`hardware-waveshare-s3-lcd19.md`）来自上游带屏版本基线，已不适用于当前无屏幕 ESP32-C3 固件。

---

## 渊源、致谢与许可证

本项目代码基于以下开源项目与官方协议演化而来，谨致谢意：

- [`rhoenschrat/DJI-Remote`](https://github.com/rhoenschrat/DJI-Remote) — 上游多机控制与协议封装基础
- [`M5StickCPlus2_Remote_For_DJI_Osmo`](https://github.com/theserialhobbyist/M5StickCPlus2_Remote_For_DJI_Osmo) — 早期社区开源实现
- [`dji-sdk/Osmo-GPS-Controller-Demo`](https://github.com/dji-sdk/Osmo-GPS-Controller-Demo) — DJI 官方蓝牙控制协议参考
- **Espressif ESP-IDF**、**Apache NimBLE** 与 **`joltwallet/littlefs`**

本项目原创代码采用 **MIT License** 开源（详见 [`LICENSE`](LICENSE)）。第三方组件及受 **DJI EULA** 约束的协议文档条款详见 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)。
