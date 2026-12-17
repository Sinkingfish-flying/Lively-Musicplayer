# 灵动音乐播放器 (Lively-Musicplayer)

基于 **STM32F103C8T6** 与 **FreeRTOS** 的桌面级多模态交互音乐播放器，集成纯裸机 Bootloader、串口 IAP 在线升级、双屏开机动画、64 点 Q15 FFT + 自适应软件 AGC 音频频谱、VL53L0X 手势悬停调音以及 40FPS 零显存全中文 OLED 菜单引擎。

---

## ✨ 核心特性

- **双分区固件与串口 IAP 升级**
  - 片内 64KB Flash 划分为 `16KB Bootloader`（`0x08000000`）+ `48KB App`（`0x08004000`）。
  - 纯裸机 Bootloader 支持 `BKP_DR1` 跨复位魔数握手（`0x5AA5`）与 `USART1` 自定义 **CRC16-Modbus** 校验协议，无需拆壳即可通过板载 CH340 一键热升级。
  - 上电及升级过程配备 **32×16 点阵屏 + 0.96 寸 OLED** 双屏同步动画（莫比乌斯环、能量胶囊进度条、吃豆动画）。
- **多模态非接触式交互**
  - **NFC 实体切歌**：MFRC522 识别实体唱片 UID，配合 DFPlayer Mini `0x12` 文件夹数字前缀索引，实现零错位切歌与 OLED“飞入—吃碟回弹”联动过场。
  - **ToF 悬停调音**：VL53L0X 在 `50~350mm` 区间实时映射 `0~30` 级音量，内置 **IDLE / TRACKING / LOCKED** 三态有限状态机（±15mm 锚点驻留满 700ms 自动锁定），彻底解决抽手离开时的音量突变问题。
  - **物理备份操控**：EC11 正交旋转编码器支持短按启停、旋转微调与长按 500ms 呼出设置菜单。
- **全音量段高灵敏度频谱可视化**
  - `ADC1 + DMA1_CH1` 双缓冲乒乓采样 + `64 点 Q15 基 4 FFT`。
  - 动态去直流、有界自适应前置移位（`<<4 ~ <<7`）、联动动态噪声门限以及**软件 AGC**，有效解决低音量不灵敏与满屏白噪问题。
  - 支持**经典 32 列柱状**、**16 段中心对称声波**与**息屏**三种模式，并提取低频鼓点能量跨屏联动 OLED 小宠物。
- **40FPS 零显存全中文 UI 引擎**
  - 在 `20KB SRAM` 严苛约束下采用“按页逐列实时合成”，**0 Byte 全屏显存开销**。
  - 内置 **自定义 16×16 中文字库**，规避 Keil 编码冲突。
  - 基于 **Q12.4 定点一阶指数缓动**，实现六轴丝滑中文设置菜单、弹性圆角反色框与四行错落左滑入转场。
- **整机硬件与结构工艺**
  - 自主设计双层 PCB 核心载板，集成 Type-C 供电、PPTC 自恢复保险丝、TVS/ESD 静电过压保护、**P-MOS 管 + RC 缓启动电路**及板载 **CH340** USB 转串口芯片。
  - 全部外设采用标准化接插件互联，搭配 3D 打印 PLA 外壳。

---

## 🛠️ 硬件架构

| 模块类别 | 选型 / 规格 | 通信接口 | 核心作用 |
| :--- | :--- | :--- | :--- |
| **主控 MCU** | STM32F103C8T6 (LQFP48, 72MHz) | — | 64KB Flash / 20KB SRAM |
| **电源与防护** | Type-C + PPTC + TVS/ESD + P-MOS 缓启动 + AMS1117-3.3 | — | 5V/3.3V 分区供电，抑制上电浪涌 |
| **USB 转串口** | CH340 (3.3V 电平) | USART1 (`PA9/PA10`) | 串口日志、上位机控制与 IAP 在线升级 |
| **NFC 读卡** | MFRC522 (13.56MHz) | SPI | 读取实体唱片 UID，触发切歌 |
| **ToF 测距** | VL53L0X (940nm 激光) | 独立 I2C | `50~350mm` 隔空手势悬停调音 |
| **物理输入** | EC11 正交旋转编码器 | TIM 编码器 + `PB5` | 启停、调音、长按进出菜单 |
| **音频解码** | DFPlayer Mini + 4Ω 3W 喇叭 | USART2 (`PA2/PA3`) | TF 卡 MP3 解码、6 档 EQ 切换 |
| **音频采样** | 隔直电容 + 1.65V 偏置前端 | `ADC1 + DMA1_CH1` | 音频交流信号采集供 FFT 解算 |
| **点阵显示** | 32×16 LED 点阵 (8×MAX7219 级联) | 独立 SPI | 开机动画、升级进度条、实时频谱 |
| **主交互屏** | 0.96 寸 SSD1306 OLED (128×64) | 高速软件 I2C | 40FPS 音量条、小宠物与全中文菜单 |

---

## 💻 软件架构与任务调度

项目包含两个独立的 Keil MDK5 工程（基于 STM32 标准外设库 ）：
- **Bootloader 工程**：纯裸机运行，占用 `0x08000000 ~ 0x08003FFF`（16KB）。
- **App 工程**：基于 **FreeRTOS**，运行于 `0x08004000 ~ 0x0800FFFF`（48KB），入口重映射 `SCB->VTOR = FLASH_BASE | 0x4000UL`。

### FreeRTOS 任务划分

| 任务名 | 优先级 | 触发方式 / 周期 | 核心职责 |
| :--- | :---: | :--- | :--- |
| `vTask_AudioVis` | 3 (高) | DMA HT/TC 中断通知 | 64 点 Q15 FFT、软件 AGC、独占刷新 MAX7219 并更新低频能量 |
| `vTask_HostCmd` | 2 (中) | USART1 收帧通知 | CRC16-Modbus 协议解析、远程控制及写入 BKP 触发软复位升级 |
| `vTask_OLED_UI` | 2 (中) | 25ms (40FPS) | EC11 采样、六轴定点缓动、零显存中文菜单与三态小宠物渲染 |
| `vTask_AudioCtrl` | 2 (中) | 50ms 队列阻塞 | 管理 `xAudioCmdQueue` 离散指令（切歌/启停/EQ），差异同步音量 |
| `vTask_Hover` | 1 (低) | 测距 + 10ms 延时 | VL53L0X 三态锁定防抽手突变，直写 `g_SysState.volume` |
| `vTask_NFC` | 1 (低) | 100ms 轮询 | MFRC522 寻卡防冲突与在位防重入，投递 `CMD_PLAY_SONG` |

---

## 📂 仓库目录结构

```text
NFC-Floating-Jukebox/
├── fw/
│   ├── Bootloader/        # 16KB 纯裸机引导与串口 IAP 升级工程 (Keil MDK5)
│   ├── App_FreeRTOS/      # 48KB FreeRTOS 整机应用工程 (Keil MDK5)
│   ├── 上位机/             # 上位机串口升级 python 脚本              
│   └── 通讯协议/           # 上位机和下位机通讯协议 
├── hw/                     
│   ├── 电路板/             # 嘉立创EDA 原理图 PDF             
│   └── BOM/               # BOM 表
├── mech/                  # 3D 打印 PLA 外壳catia模型文件
├── doc/                   # 设计调试报告（不公开）                 
└── README.md
```

---

## 🚀 快速开始

### 1. 环境准备
- **IDE**：Keil MDK5
- **调试器**：ST-Link V2（仅首次烧录 Bootloader 使用）
- **串口驱动**：CH340 驱动

### 2. TF 卡曲库准备
在 FAT32 格式的 TF 卡根目录下创建 `/MP3/` 文件夹，音频文件必须采用 **4 位数字前缀**命名：
```text
/MP3/
├── 0001_Track01.mp3
├── 0002_Track02.mp3
└── 0003_Track03.mp3
```

### 3. 编译与烧录
1. 打开 `Firmware/Bootloader/` 工程，确认 IROM1 起始地址为 `0x08000000`、大小为 `0x4000`（16KB），编译并通过 SWD 烧录。
2. 打开 `Firmware/App_FreeRTOS/` 工程，确认 IROM1 起始地址为 `0x08004000`、大小为 `0xC000`（48KB），编译生成 `.bin` 固件。
3. 使用 Type-C 数据线连接电脑与点唱机，通过串口升级工具（`115200bps, 8N1`）下发 `.bin` 文件完成升级并自动跳转运行。

### 4. NFC 切歌准备
1. 将typec接口与电脑连接，打开播放器电源，将 NFC 小唱片放置在机身顶部感应区，确保 MFRC522 模块正常供电。
2. 打开串口助手，设置波特率为 `115200 bps`，`8 数据位`，`1 停止位`，`无校验`。
3. 将 NFC 小唱片放置在机身顶部感应区，记住串口助手显示的 NFC UID, 修改fw/App/User/APP.c 中的 vTask_NFC 函数内的 UID 判断条件。

---

## 🎮 交互操作指南

- **刷卡切歌**：将 NFC 小唱片轻放至机身顶部感应区，触发音效播放与 OLED 吃碟过场动画。
- **隔空手势调音**：手掌悬停在顶部激光窗口上方 `50~350mm` 区间上下移动调节音量；停顿 `700ms` 自动锁定，从容抽手不突变。
- **EC11 旋钮**：
  - **旋转**：主界面微调音量；菜单界面上下滚动或修改参数。
  - **短按**：主界面播放/暂停；菜单界面确认进入/保存参数。
  - **长按 500ms**：平滑呼出或退出全中文设置菜单（含点阵模式、亮度、手势开关、音效 EQ、律动灵敏度、固件升级等 7 项）。

---

## 协议简述 (USART1 IAP / HostCmd)

串口参数：`115200 bps`，`8 数据位`，`1 停止位`，`无校验`。

| 帧头 (SOF) | 设备地址 | 命令字 | 数据长度 (小端) | 有效载荷 | 校验码 | 帧尾 (EOF) |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `0xAA 0x55` | `0x01` | `1 Byte` | `2 Bytes` | `N Bytes` | `CRC16-Modbus` | `0x0D 0x0A` |

---

## License 许可说明
This project is dual licensed.
本项目采用双许可协议。

1. Non-commercial use (personal learning, research, student competition, hobby): MIT License. 
非商业用途（个人学习、科研、学生竞赛、爱好）：遵循 MIT 协议，欢迎学习、交流与二次开发。

2. Any commercial use (including selling PCBs, finished hardware, paid customization, commercial service): requires prior written permission from the author.
任何商业用途（包括售卖电路板、成品硬件、付费定制、商业技术服务）：须事先取得作者书面许可。

Contributions to this repository are licensed under the same dual-license terms.
向本仓库提交的贡献代码，同样遵守以上双许可条款。
