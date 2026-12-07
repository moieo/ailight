# AI 红绿灯指示器（CH572Q）

<p align="center">
  <img src="images/cover.png" width="720" alt="AI 红绿灯指示器">
</p>

基于 CH572Q 的低成本 AI 状态指示灯方案。通过红、黄、绿等灯光颜色显示 AI 当前是否正在工作、等待确认或需要人工介入，支持 BLE、可编程 RGB 灯和蜂鸣器，并提供上位机、手机端及 MCP 接入。

前段时间，我在网上看到了一些 AI 状态提示器：通过红、黄、绿等灯光颜色显示 AI 当前是否正在工作、等待确认或需要人工介入。随后又看到了成品 USB 式红绿灯，但价格相对较高，因此萌生了自己复刻一个低成本版本的想法。

此前，我曾在立创看到过一个基于 CH570Q 的无线串口项目。CH570Q 支持 2.4G 无线通信，性价比很高，而同系列的 CH572Q 增加了 BLE 5.0 支持，而且封装与 CH570Q 完全一致。综合通信能力、体积和成本后，我选择了 CH572Q。

按立创商城的元件单价估算，元器件成本约为 **8 元**；如果从其他元器件平台采购，成本还能进一步降低。

## 主要用途

- 使用红、黄、绿等颜色表示不同状态；
- 配合蜂鸣器提醒需要人工介入；
- 通过 BLE、上位机或手机端控制灯光；
- 在支持 MCP 的 AI 工具中直接调用指示灯。

## BOM 表

| 制造商料号 | 名称 | 封装 | 采购数量 | 制造商 |
|---|---|---|---|---|
| CH572Q | CH572Q | DFN-10 | 1 | WCH（南京沁恒） |
| XL7EL89CKI-111YLC-32M | 32MHz 晶振 | SMD-4P 2.0×1.6 | 1 | YXC（扬兴晶振） |
| USB-212-BCW | USB-A 插头 | SMD | 1 | XUNPU（讯普） |
| S8050 | NPN 三极管 | SOT-23 | 1 | R+O（宏嘉诚） |
| WS2812B-V6 | 可编程 RGB LED | SMD 5.0×5.0 | 3 | worldsemi |
| MLT-5020 | 4 kHz 蜂鸣器 | SMD 5.0×5.5 | 1 | 华能 |
| 0402WGF1501TCE | 1.5 kΩ 电阻 | 0402 | 1 | UNI-ROYAL（厚声） |
| 0402WGF1001TCE | 1 kΩ 电阻 | 0402 | 1 | UNI-ROYAL（厚声） |
| RC0402FR-0747RL | 47 Ω 电阻 | 0402 | 1 | YAGEO（国巨） |
| CL05A225KO5NQNC | 2.2 μF 电容 | 0402 | 3 | SAMSUNG（三星） |

## 硬件设计

### 原理图

![CH572Q 状态指示器原理图](images/schematic.png)

### 硬件效果

<p align="center">
  <img src="images/hardware.png" width="420" alt="CH572Q 状态指示器硬件成品">
</p>

## BLE 控制

设备通过 BLE 提供灯控服务，可使用手机 App 或电脑程序直接连接控制。

- 设备名称：`AILIGHT` + MAC 地址末两字节，例如 `AILIGHT12AB`
- 服务 UUID：`0xFFE0`
- `0xFFE1`：整条灯带颜色，写入 3 字节 `R G B`
- `0xFFE2`：单颗灯珠颜色，写入 4 字节 `index R G B`
- `0xFFE3`：蜂鸣器开关，`0` 关闭，`1` 开启
- `0xFFE4`：蜂鸣器音量，`0–100`

完整的 GATT 协议、写入规则和 Python 示例见 [BLE_CONTROL.md](BLE_CONTROL.md)。

## 上位机

上位机用于连接和控制状态指示灯，可以直观地切换灯光状态：

![状态指示器上位机界面](images/pc-ui.png)

![状态指示器上位机控制界面](images/pc-control.png)

此外，还为该设备实现了 MCP，支持在兼容的 AI 工具中直接调用状态灯。例如，在 WorkBuddy 中可以通过 MCP 切换指示灯状态：

![通过 WorkBuddy 调用状态指示灯](images/workbuddy-mcp.png)

## 手机端

为了方便日常使用，我也制作了手机端页面。除了控制状态灯，它还可以直接使用设备上的 RGB 灯充当手电筒。

<p align="center">
  <img src="images/mobile-ui.png" width="360" alt="手机端控制界面">
</p>

## 固件烧录工具

为了简化烧录流程，我制作了一个 USB 公头到母头的短接工具：在烧录时需要短接 5V 和 D+ 引脚。

工具中间焊接了一个两脚按键。连接设备后，点击烧录并按住按键插入 USB，再松开按键，即可进入烧录流程。

<p align="center">
  <img src="images/flash-tool.png" width="400" alt="USB 固件烧录工具">
</p>

![固件烧录过程](images/flashing.png)

## 项目链接

- [立创开源平台复刻工程](https://oshwhub.com/moieo/project_iqlenqzo)
- [BLE 控制接入手册](BLE_CONTROL.md)

## 开源协议

本项目基于 [GPL-3.0](LICENSE) 许可证开源。
