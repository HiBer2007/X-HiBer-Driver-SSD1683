/**
 * @file    xh_ssd1683.hpp
 * @brief   X-HiBer-Driver-SSD1683：Solomon Systech SSD1683 电子纸控制器驱动。
 *
 * 分层：
 *   - 本库只负责 SSD1683 本身（SPI 命令/数据、复位、BUSY、RAM 写入、刷新原语）；
 *   - 具体玻璃面板的初始化表、色彩平面、时序放在 X-HiBer-Driver-<面板型号>；
 *   - 总线/GPIO 通过 SpiOps/GpioOps 注入：HAL 工程用 xh_ssd1683_bsp_hal.h 绑定，
 *     主机测试用假后端，不把 HAL 类型带进核心。
 *
 * 约定：C++17；无异常、无 RTTI、无动态分配；对象不可拷贝。
 */
#ifndef XH_SSD1683_HPP
#define XH_SSD1683_HPP

#include "xh_def.h"

#ifndef XH_SSD1683_VERSION_STRING
#define XH_SSD1683_VERSION_STRING "0.1.0"
#endif

namespace XH {
namespace EPD {
inline namespace v1 {

/** @brief SPI 写入方式：Auto 在大块数据时优先 DMA，Blocking/Dma 强制单一路径。 */
enum class SpiWriteMode : uint8_t {
  Auto = 0,
  Blocking = 1,
  Dma = 2
};

/** @brief SSD1683 命令码（仅列常用；其余可直接写原始字节）。 */
enum class SsCommand : uint8_t {
  DriverOutputControl = 0x01,
  GateDrivingVoltage = 0x03,
  SourceDrivingVoltage = 0x04,
  InitialCodeSetting = 0x08,
  DeepSleep = 0x10,
  DataEntryMode = 0x11,
  SwReset = 0x12,
  TemperatureSensorControl = 0x18,
  MasterActivation = 0x20,
  DisplayUpdateControl1 = 0x21,
  DisplayUpdateControl2 = 0x22,
  WriteRamBw = 0x24,
  WriteRamRed = 0x26,
  WriteVcomRegister = 0x2C,
  WriteLutRegister = 0x32,
  WriteDummyLinePeriod = 0x3A,
  WriteGateLineWidth = 0x3B,
  BorderWaveform = 0x3C,
  SetRamXStartEnd = 0x44,
  SetRamYStartEnd = 0x45,
  AutoWriteRedRam = 0x46,
  AutoWriteBwRam = 0x47,
  ReadRamOption = 0x27,
  SetRamXCounter = 0x4E,
  SetRamYCounter = 0x4F,
  ReadTemperature = 0x1B
};

/** @brief 控制器管脚（输出/输入）的通用描述；核心不解释 mode/pull/speed 数值。 */
struct GpioPin {
  void *port = nullptr;
  uint32_t pin = 0;
  uint32_t mode = 0;
  uint32_t pull = 0;
  uint32_t speed = 0;
};

/** @brief GPIO 后端；由 HAL BSP 或测试桩实现。 */
struct GpioOps {
  void *ctx = nullptr;
  XH_Status (*configure)(void *ctx, const GpioPin &pin) = nullptr;
  void (*write)(void *ctx, const GpioPin &pin, bool high) = nullptr;
  bool (*read)(void *ctx, const GpioPin &pin) = nullptr;
};

/**
 * @brief SPI 写入后端。
 *   write      必填：阻塞写入 len 字节；
 *   write_dma  可选：DMA 发送并在返回前完成（成功/失败/超时）；
 *              未实现时填 nullptr，Dma 模式会返回 NOT_SUPPORT。
 */
struct SpiOps {
  void *ctx = nullptr;
  XH_Status (*write)(void *ctx, const uint8_t *data, uint32_t len,
                     uint32_t timeout_ms) = nullptr;
  XH_Status (*write_dma)(void *ctx, const uint8_t *data, uint32_t len,
                         uint32_t timeout_ms) = nullptr;
};

/** @brief 驱动统计（诊断用，不清零；构造时初始化）。 */
struct Ssd1683Stats {
  uint32_t commands = 0;
  uint32_t data_transfers = 0;
  uint32_t dma_transfers = 0;
  uint32_t busy_polls = 0;
  uint32_t busy_timeouts = 0;
  uint32_t io_errors = 0;
};

/**
 * @brief SSD1683 控制器对象。
 *
 * 典型用法：
 * @code
 *   XH::EPD::v1::Driver_SSD1683::Config cfg;
 *   cfg.spi  = ...;  cfg.gpio = ...;
 *   cfg.cs   = ...;  cfg.dc   = ...;  cfg.rst = ...;  cfg.busy = ...;
 *   XH::EPD::v1::Driver_SSD1683 ic(cfg);
 *   ic.Init();                  // 配置引脚为指定模式并置空闲电平
 *   ic.HardwareReset();
 *   ic.SoftReset();
 *   ic.WriteCommand(0x3C); ic.WriteDataByte(0x05);
 * @endcode
 *
 * 双控制器玻璃：has_cs2=true 时 chip=1 选择 CS2，chip=0 选择 CS；单控制器保持
 * has_cs2=false，CS2 脚不参与。本对象不负责双屏同步，面板驱动按 chip 分别下发。
 */
class Driver_SSD1683 {
 public:
  struct Config {
    SpiOps spi;          /**< 必填：spi.write 非空 */
    GpioOps gpio;        /**< 必填：configure/write/read */
    GpioPin cs;          /**< 主片选，低有效 */
    GpioPin dc;          /**< 数据/命令：高=数据，低=命令 */
    GpioPin rst;         /**< 硬件复位，低有效 */
    GpioPin busy;        /**< 忙状态输入 */
    GpioPin cs2;         /**< 第二片选；仅 has_cs2=true 时使用 */
    bool has_cs2 = false;
    bool configure_pins = true;   /**< Init() 是否调用 gpio.configure 配置每个脚 */
    bool busy_active_high = true; /**< SSD1683 原生：高=忙，低=空闲 */
    SpiWriteMode write_mode = SpiWriteMode::Auto;
    uint32_t dma_threshold = 64;  /**< Auto 模式下至少多少字节才走 DMA */
    uint32_t spi_timeout_ms = 1000;
    uint32_t busy_timeout_ms = 30000;
    uint32_t busy_poll_ms = 5;
    uint32_t busy_settle_ms = 1;
    /** 刷新命令后必须观察到 BUSY 变忙的最长等待；0 表示读一次。 */
    uint32_t busy_assert_timeout_ms = 50;
    uint32_t reset_pre_ms = 10;   /**< 拉低前的准备时间 */
    uint32_t reset_low_ms = 2;    /**< 复位低脉冲宽度 */
    uint32_t reset_post_ms = 10;  /**< 释放后的等待 */
    /** 可选：自定义毫秒延时（测试/特殊平台）；为空则用 XH_OS_v1_Delay。 */
    void *delay_ctx = nullptr;
    void (*delay_ms)(void *ctx, uint32_t ms) = nullptr;
  };

  explicit Driver_SSD1683(const Config &cfg);
  ~Driver_SSD1683();

  Driver_SSD1683(const Driver_SSD1683 &) = delete;
  Driver_SSD1683 &operator=(const Driver_SSD1683 &) = delete;

  /** @brief 校验配置、按配置设置 GPIO 模式并把各控制脚置于空闲电平。 */
  XH_Status Init();
  bool Inited() const { return inited_; }

  /** @brief 硬件复位：RST 高(pre) → 低(low) → 高(post)。 */
  XH_Status HardwareReset();
  /** @brief 软复位 0x12 并等待 BUSY 释放。 */
  XH_Status SoftReset(uint8_t chip = 0);

  /** @brief 当前 BUSY 是否为“忙”。 */
  XH_Status IsBusy(bool *out) const;
  /** @brief 轮询直到空闲；timeout_ms=0 使用 Config::busy_timeout_ms。 */
  XH_Status WaitBusy(uint32_t timeout_ms = 0);
  /**
   * @brief 等完整忙周期：先等 BUSY 变忙，再等其释放。
   * 刷新/上电等必须真正执行波形的命令使用本接口，BUSY 始终未拉高时返回 TIMEOUT。
   */
  XH_Status WaitBusyCycle(uint32_t assert_timeout_ms = 0,
                          uint32_t release_timeout_ms = 0,
                          uint32_t poll_ms = 0);

  /** @brief 选择控制器（仅影响后续显式流操作；普通命令自带 chip 参数）。 */
  XH_Status SelectChip(uint8_t chip);
  /** @brief 取消选择全部片选。 */
  XH_Status DeselectAll();

  /** @brief 发送单个命令字节（DC=0，CS 脉冲）。 */
  XH_Status WriteCommand(uint8_t command, uint8_t chip = 0);
  /** @brief 发送数据块（DC=1，CS 脉冲）。 */
  XH_Status WriteData(const uint8_t *data, uint32_t len, uint8_t chip = 0);
  /** @brief 发送单字节数据。 */
  XH_Status WriteDataByte(uint8_t data, uint8_t chip = 0);
  /** @brief 命令 + 参数（参数可为空）。 */
  XH_Status WriteCommandData(uint8_t command, const uint8_t *data,
                             uint32_t len, uint8_t chip = 0);

  /**
   * @brief 开始一次长数据流：发命令 → DC=1 → 拉低片选；之后可多次 StreamData，
   *        最后 EndStream()。减少逐行拉片选的开销，适合整屏位平面。
   */
  XH_Status BeginStream(uint8_t command, uint8_t chip = 0);
  /** @brief 在 BeginStream/EndStream 之间发送数据块（片选保持低）。 */
  XH_Status StreamData(const uint8_t *data, uint32_t len);
  /** @brief 结束数据流并释放片选；出错时也保证片选回到高。 */
  XH_Status EndStream();

  /** @brief SSD1683 常用语义操作：0x22 写入更新序列，0x20 触发，然后等 BUSY。 */
  XH_Status Refresh(uint8_t update_sequence, uint32_t timeout_ms = 0,
                    uint8_t chip = 0);
  /** @brief 进入深睡（0x10 + mode）。 */
  XH_Status DeepSleep(uint8_t mode = 0x03, uint8_t chip = 0);
  /** @brief 设置数据入口模式（0x11）。 */
  XH_Status SetDataEntryMode(uint8_t mode, uint8_t chip = 0);
  /** @brief 设置 RAM 窗口（0x44/0x45）与游标（0x4E/0x4F）。 */
  XH_Status SetRamArea(uint8_t x_start_byte, uint8_t x_end_byte,
                       uint16_t y_start, uint16_t y_end, uint8_t chip = 0);
  XH_Status SetRamCursor(uint8_t x_byte, uint16_t y, uint8_t chip = 0);

  /** @brief 结束时序并置片选/DC 为空闲；用于 Abort/Deinit。 */
  XH_Status Deinit();

  const Config &GetConfig() const { return cfg_; }
  const Ssd1683Stats &GetStats() const { return stats_; }
  static const char *Version() { return XH_SSD1683_VERSION_STRING; }

 private:
  void Delay(uint32_t ms) const;
  XH_Status WriteRawCommand(uint8_t command, uint8_t chip);
  XH_Status WriteRawData(const uint8_t *data, uint32_t len, uint8_t chip);
  XH_Status Transfer(const uint8_t *data, uint32_t len);
  bool PinUsable(const GpioPin &pin) const;
  XH_Status ChipPin(uint8_t chip, const GpioPin **out) const;
  void CsHigh(uint8_t chip);
  void CsLow(uint8_t chip);

  Config cfg_;
  Ssd1683Stats stats_{};
  bool inited_ = false;
  bool streaming_ = false;
  uint8_t stream_chip_ = 0;
  uint8_t stream_cmd_ = 0;
};

}  // namespace v1
}  // namespace EPD
}  // namespace XH

#endif /* XH_SSD1683_HPP */
