# X-HiBer-Driver-SSD1683

Solomon Systech **SSD1683** 电子纸控制器驱动（C++17）。仅负责控制器通用能力：
4 线 SPI 命令/数据、片选（含第二片选）、硬件/软件复位、BUSY 轮询、RAM 窗口/游标、
RAM 写入、刷新序列、深睡。

具体玻璃面板的初始化、LUT/OTP 选择、颜色极性和刷新时间放在
`X-HiBer-Driver-<面板型号>`（例如 `X-HiBer-Driver-YMC400300_042EABMFGN_R`）。

## 特点

- **对象化**：`Driver_SSD1683` 一个对象对应一颗控制器；构造时传入配置，`Init()` 按配置设置 GPIO 模式和空闲电平。
- **可移植核心**：核心不包含 HAL 头文件，通过 `SpiOps`/`GpioOps` 注入后端；主机可用假后端测试。
- **可选 DMA**：`SpiWriteMode::Auto / Blocking / Dma`，`Auto` 仅在大块数据达到 `dma_threshold` 且 DMA 可用时启动 DMA，否则阻塞发送。
- **依赖 X-HiBer-OS**：默认延时走 `XH_OS_v1_Delay`，总线等待只做有限时间轮询，不自建调度器；测试可注入 `delay_ms`。
- **无异常、无 RTTI、无动态分配**；C++17，默认产出 CMake `OBJECT` 对象库（可切 `STATIC`）。
- **HAL1 BSP**：存在 `stm32cubemx` 目标时自动编入 `src/bsp/hal1/xh_ssd1683_bsp_hal.cpp`，当前覆盖 STM32F1/F4 HAL。

## 仓库结构

```text
include/xh_ssd1683.hpp          核心对象接口（无 HAL 依赖）
include/xh_ssd1683_bsp_hal.h    HAL1 便捷构造（SPI/GPIO/引脚）
src/xh_ssd1683.cpp              核心实现
src/bsp/hal1/xh_ssd1683_bsp_hal.cpp
tests/test_ssd1683.cpp          主机假后端单元测试
```

## 集成

依赖 `X-HiBer-OS`（`XH_Status`、`XH_OS_v1_Delay`）。先加入 OS，再加入本库：

```cmake
set(XH_OS_BACKEND "none" CACHE STRING "" FORCE) # 裸机工程用 HAL_GetTick 喂 OS
add_subdirectory(submodules/X-HiBer-OS)
add_subdirectory(submodules/X-HiBer-Driver-SSD1683)
target_link_libraries(app PRIVATE xhiber_ssd1683)
```

| 变量 | 默认 | 说明 |
| --- | --- | --- |
| `XH_SSD1683_LIB_TYPE` | `OBJECT` | `OBJECT` 或 `STATIC` |
| `XH_SSD1683_ENABLE_HAL1` | `ON` | 存在 `stm32cubemx` 目标时编入 HAL1 BSP |
| `XH_SSD1683_BUILD_TESTS` | `OFF` | 主机编译时编入并注册单元测试 |

> 多个 `OBJECT` 库互相依赖时，CMake 不保证把被依赖对象库的 `.obj` 自动带入最终可执行文件；
> 应用最终请把用到的对象库目标一起写进 `target_link_libraries`（本工程中为
> `xhiber_ymc400300 xhiber_ssd1683 xhiber_textlib`）。

## 对象初始化

```cpp
#include "xh_ssd1683.hpp"
#include "xh_ssd1683_bsp_hal.h"

using namespace XH::EPD::v1;

Driver_SSD1683::Config cfg;
cfg.spi  = XH_SSD1683_HAL_v1_MakeSpi(&hspi1);
cfg.gpio = XH_SSD1683_HAL_v1_MakeGpio();
cfg.cs   = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_10);
cfg.cs2  = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_12);
cfg.has_cs2 = false; /* 单颗 IC：CS2 不参与；如需保持高电平可置 true 且只使用 chip=0 */
cfg.dc   = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_1);
cfg.rst  = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_0);
cfg.busy = XH_SSD1683_HAL_v1_InputPin(GPIOB, GPIO_PIN_11, GPIO_PULLDOWN);

Driver_SSD1683 ic(cfg);
ic.Init();                 // 配置 GPIO 模式；CS/CS2/DC/RST 置高，等待释放
ic.HardwareReset();        // 高 resetsettle → 低 → 高
ic.WriteCommand(0x12);     // 软复位
ic.WaitBusy();
```

### 配置参考（`Driver_SSD1683::Config`）

| 字段 | 默认 | 说明 |
| --- | --- | --- |
| `spi.write` | 必填 | 阻塞写 `len` 字节；对应 `HAL_SPI_Transmit` |
| `spi.write_dma` | 可空 | DMA 写并在返回前完成；为空时 `Dma` 模式返回 `NOT_SUPPORT` |
| `gpio.configure/write/read` | 必填 | 引脚模式配置/输出/输入；`configure_pins=false` 时 `configure` 可省 |
| `cs/dc/rst/busy` | 必填 | GPIO 端口、位掩码及 `mode/pull/speed` |
| `cs2` / `has_cs2` | 无 / `false` | 第二控制器片选；`chip=1` 时选中 CS2 |
| `busy_active_high` | `true` | SSD1683 原生高=忙；若驱动板反相可置 `false` |
| `write_mode` | `Auto` | `Auto`/`Blocking`/`Dma` |
| `dma_threshold` | `64` | `Auto` 使用 DMA 的最小单次长度（字节） |
| `spi_timeout_ms` | `1000` | 单次 HAL SPI 超时 |
| `busy_timeout_ms` | `30000` | 默认 BUSY 等待上限；三色全刷可达 10~25 s |
| `busy_poll_ms` | `5` | BUSY 轮询间隔；必须非 0 |
| `busy_settle_ms` | `1` | 发命令/复位后首次采样 BUSY 前的稳定时间 |
| `busy_assert_timeout_ms` | `50` | 刷新/完整忙周期必须观察到 BUSY 变忙的最长等待 |
| `reset_pre_ms/low_ms/post_ms` | `10/2/10` | 硬件复位三段时间；面板驱动可覆盖 |
| `delay_ctx/delay_ms` | 空 | 自定义延时回调；为空时使用 `XH_OS_v1_Delay` |
| `configure_pins` | `true` | `Init()` 是否调用 `gpio.configure` |

`GpioPin.mode/pull/speed` 是不透明数值，核心不解释；由 BSP 或测试桩决定语义。
`XH_SSD1683_HAL_v1_OutputPin()` 默认推挽输出、无上下拉、高速；`InputPin()` 默认浮空输入、低速。
控制脚极性与初始电平：

| 脚 | 模式建议 | 初始 |
| --- | --- | --- |
| CS / CS2 | 推挽输出，No pull 或 Pull-Up | High |
| DC | 推挽输出，No pull | High（数据）；发命令前拉低 |
| RST | 推挽输出，No pull 或 Pull-Up | High |
| BUSY | 输入；原生高有效可弱下拉 | 由屏决定 |

## DMA 选择性启动

```cpp
cfg.write_mode = SpiWriteMode::Auto; // 默认
cfg.dma_threshold = 32;              // 行缓冲 50B / 清屏 128B 走 DMA，命令走阻塞
```

- `Auto`：`spi.write_dma` 非空且本次 `len >= dma_threshold` 时尝试 DMA；若 DMA 返回
  `XH_STATUS_NOT_SUPPORT` 自动回退阻塞发送。其它错误原样返回，不重复发送。
- `Blocking`：始终 `spi.write`。
- `Dma`：始终要求 `spi.write_dma`；为空返回 `NOT_SUPPORT`，不回退。
- HAL1 BSP：`HAL_SPI_Transmit_DMA` + 等待 `hspi->State` 回到 READY（HAL DMA 中断完成）。
  需要 CubeMX 为 SPIx 打开 TX DMA 和对应 DMA 中断；`hspi->hdmatx==nullptr` 时返回 `NOT_SUPPORT`。
  DMA 缓冲必须在传输完成前保持有效——本驱动的调用都是同步等待，因此可安全传入临时缓冲。
- 驱动不提供并发互斥；多个任务共享同一 `Driver_SSD1683` 时由应用串行化。

## API 摘要

| 方法 | 说明 |
| --- | --- |
| `Init()` | 校验配置、配置引脚、置空闲高电平；可重复调用 |
| `HardwareReset()` / `SoftReset(chip)` | 硬复位 / `0x12` + 固定等待 10ms + 等 BUSY（SSD1683 手册 9.1 Step2） |
| `IsBusy(&out)` / `WaitBusy(timeout_ms=0)` | 读忙 / 轮询到空闲（超时返回 `XH_STATUS_TIMEOUT` 并记统计） |
| `WaitBusyCycle(assert_ms,release_ms,poll_ms)` | 先观察到 BUSY 变忙，再等其空闲；BUSY 始终不拉高返回 `XH_STATUS_TIMEOUT` |
| `WriteCommand(cmd,chip)` / `WriteData(data,len,chip)` / `WriteDataByte` / `WriteCommandData` | 单条命令/数据事务，自动拉低再释放对应 CS |
| `BeginStream(cmd,chip)` / `StreamData(data,len)` / `EndStream()` | 长数据流：一次片选保持多行/多块写入 |
| `Refresh(update_sequence,timeout,chip)` | 发 `0x22 + sequence` → `0x20` → `WaitBusyCycle` 等完整 BUSY 周期（未观察到忙则超时） |
| `DeepSleep(mode,chip)` | `0x10 + mode` |
| `SetDataEntryMode` / `SetRamArea` / `SetRamCursor` | `0x11` / `0x44,0x45,0x4E,0x4F` / 只改游标 |
| `SelectChip(chip)` / `DeselectAll()` | 手动选中/释放（普通命令已自动脉冲 CS） |
| `Deinit()` / `GetStats()` / `Version()` | 释放引脚到空闲、诊断计数、版本 |

`WriteData` 在一次 CS 低脉冲内发送整块数据；`BeginStream` 适合整屏位平面，减少片选切换。
DMA `Auto` 对 `StreamData` 的每一块独立判断长度；不会跨两次 `StreamData` 合并。

## 验证

```bash
# 主机测试（MinGW g++ 示例）
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror ^
  -I../X-HiBer-OS/Interface/include -Iinclude ^
  -DXH_SSD1683_VERSION_STRING=\"0.1.0\" ^
  src/xh_ssd1683.cpp tests/test_ssd1683.cpp -o test_ssd1683.exe
./test_ssd1683.exe   # test_ssd1683: ALL PASS
```

使用假 GPIO/SPI 覆盖：对象配置与引脚模式、命令/数据 DC/CS 时序、片选 1/2、阻塞/DMA/回退、
流式写入及出错释放 CS、BUSY 高/低有效与超时、复位三段时间、刷新/深睡/窗口与游标命令。
真实屏幕的 BUSY 极性和波形仍需按面板规格书/实测确认。

## 许可证

本项目采用 **OH IT'S HiBer'S SHIT 有限开源许可证（OIHS）版本 1.3**（OIHS 仓库：https://github.com/HiBer2007/OIHS）。
非商业使用按 OIHS 授予的有限权利进行；商业使用、再分发及其他未明确授予的权利须取得书面 OIHS-UAL。
贡献受 OIHS-CLA 管辖。

- 英文正式文本：[LICENSE](LICENSE)
- 中文译本：[LICENSE.CN](LICENSE.CN)

SPDX-License-Identifier: LicenseRef-OIHS-1.3
