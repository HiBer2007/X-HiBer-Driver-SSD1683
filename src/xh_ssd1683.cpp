/**
 * @file    xh_ssd1683.cpp
 * @brief   X-HiBer-Driver-SSD1683 控制器驱动实现。
 */
#include "xh_ssd1683.hpp"

#include "xh_os.h"

namespace XH {
namespace EPD {
inline namespace v1 {

namespace {

bool IsOk(XH_Status status) { return status == XH_STATUS_OK; }

}  // namespace

Driver_SSD1683::Driver_SSD1683(const Config &cfg) : cfg_(cfg) {}

Driver_SSD1683::~Driver_SSD1683()
{
  if (cfg_.gpio.write == nullptr) {
    return;
  }
  if (PinUsable(cfg_.cs)) {
    cfg_.gpio.write(cfg_.gpio.ctx, cfg_.cs, true);
  }
  if (cfg_.has_cs2 && PinUsable(cfg_.cs2)) {
    cfg_.gpio.write(cfg_.gpio.ctx, cfg_.cs2, true);
  }
  if (PinUsable(cfg_.dc)) {
    cfg_.gpio.write(cfg_.gpio.ctx, cfg_.dc, true);
  }
}

bool Driver_SSD1683::PinUsable(const GpioPin &pin) const
{
  return (pin.port != nullptr) && (pin.pin != 0u);
}

XH_Status Driver_SSD1683::ChipPin(uint8_t chip, const GpioPin **out) const
{
  if (out == nullptr) {
    return XH_STATUS_PTR_NULL;
  }
  if (chip == 0u) {
    *out = &cfg_.cs;
    return XH_STATUS_OK;
  }
  if ((chip == 1u) && cfg_.has_cs2) {
    *out = &cfg_.cs2;
    return XH_STATUS_OK;
  }
  *out = nullptr;
  return XH_STATUS_ARG_ERR;
}

void Driver_SSD1683::Delay(uint32_t ms) const
{
  if (ms == 0u) {
    return;
  }
  if (cfg_.delay_ms != nullptr) {
    cfg_.delay_ms(cfg_.delay_ctx, ms);
    return;
  }
  XH_OS_v1_Delay(ms);
}

XH_Status Driver_SSD1683::Init()
{
  if (inited_) {
    return XH_STATUS_OK;
  }
  if ((cfg_.spi.write == nullptr) || (cfg_.gpio.write == nullptr) ||
      (cfg_.gpio.read == nullptr) ||
      (cfg_.configure_pins && (cfg_.gpio.configure == nullptr))) {
    return XH_STATUS_ARG_ERR;
  }
  if (!PinUsable(cfg_.cs) || !PinUsable(cfg_.dc) || !PinUsable(cfg_.rst) ||
      !PinUsable(cfg_.busy)) {
    return XH_STATUS_ARG_ERR;
  }
  if (cfg_.has_cs2 && !PinUsable(cfg_.cs2)) {
    return XH_STATUS_ARG_ERR;
  }
  if ((cfg_.write_mode != SpiWriteMode::Auto) &&
      (cfg_.write_mode != SpiWriteMode::Blocking) &&
      (cfg_.write_mode != SpiWriteMode::Dma)) {
    return XH_STATUS_ARG_ERR;
  }
  if (cfg_.busy_poll_ms == 0u) {
    /* poll=0 会让等待退化为忙自旋；拒绝 0，其余由 WaitBusy 截断到超时。 */
    return XH_STATUS_ARG_ERR;
  }

  if (cfg_.configure_pins) {
    const GpioPin *outputs[4] = {&cfg_.cs, &cfg_.dc, &cfg_.rst, &cfg_.cs2};
    const uint32_t output_count = cfg_.has_cs2 ? 4u : 3u;
    for (uint32_t i = 0; i < output_count; ++i) {
      const XH_Status status = cfg_.gpio.configure(cfg_.gpio.ctx, *outputs[i]);
      if (!IsOk(status)) {
        stats_.io_errors++;
        return status;
      }
    }
    const XH_Status status = cfg_.gpio.configure(cfg_.gpio.ctx, cfg_.busy);
    if (!IsOk(status)) {
      stats_.io_errors++;
      return status;
    }
  }

  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.cs, true);
  if (cfg_.has_cs2) {
    cfg_.gpio.write(cfg_.gpio.ctx, cfg_.cs2, true);
  }
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.dc, true);
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.rst, true);
  streaming_ = false;
  inited_ = true;
  return XH_STATUS_OK;
}

void Driver_SSD1683::CsHigh(uint8_t chip)
{
  const GpioPin *pin = nullptr;
  if (ChipPin(chip, &pin) == XH_STATUS_OK) {
    cfg_.gpio.write(cfg_.gpio.ctx, *pin, true);
  } else if (PinUsable(cfg_.cs)) {
    cfg_.gpio.write(cfg_.gpio.ctx, cfg_.cs, true);
  }
}

void Driver_SSD1683::CsLow(uint8_t chip)
{
  const GpioPin *pin = nullptr;
  if (ChipPin(chip, &pin) == XH_STATUS_OK) {
    cfg_.gpio.write(cfg_.gpio.ctx, *pin, false);
  }
}

XH_Status Driver_SSD1683::SelectChip(uint8_t chip)
{
  if (!inited_) {
    return XH_STATUS_STATE_ERR;
  }
  if (streaming_) {
    return XH_STATUS_BUSY;
  }
  const GpioPin *pin = nullptr;
  const XH_Status status = ChipPin(chip, &pin);
  if (!IsOk(status)) {
    return status;
  }
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.cs, true);
  if (cfg_.has_cs2) {
    cfg_.gpio.write(cfg_.gpio.ctx, cfg_.cs2, true);
  }
  cfg_.gpio.write(cfg_.gpio.ctx, *pin, false);
  return XH_STATUS_OK;
}

XH_Status Driver_SSD1683::DeselectAll()
{
  if (cfg_.gpio.write == nullptr) {
    return XH_STATUS_ARG_ERR;
  }
  if (PinUsable(cfg_.cs)) {
    cfg_.gpio.write(cfg_.gpio.ctx, cfg_.cs, true);
  }
  if (cfg_.has_cs2 && PinUsable(cfg_.cs2)) {
    cfg_.gpio.write(cfg_.gpio.ctx, cfg_.cs2, true);
  }
  return XH_STATUS_OK;
}

XH_Status Driver_SSD1683::Transfer(const uint8_t *data, uint32_t len)
{
  if (len == 0u) {
    return XH_STATUS_OK;
  }
  if (data == nullptr) {
    return XH_STATUS_PTR_NULL;
  }
  const bool want_dma = (cfg_.write_mode == SpiWriteMode::Dma) ||
                        ((cfg_.write_mode == SpiWriteMode::Auto) &&
                         (cfg_.spi.write_dma != nullptr) &&
                         (len >= cfg_.dma_threshold));
  if (want_dma) {
    if (cfg_.spi.write_dma == nullptr) {
      return XH_STATUS_NOT_SUPPORT;
    }
    const XH_Status status =
        cfg_.spi.write_dma(cfg_.spi.ctx, data, len, cfg_.spi_timeout_ms);
    if (status == XH_STATUS_NOT_SUPPORT) {
      if (cfg_.write_mode == SpiWriteMode::Auto) {
        return cfg_.spi.write(cfg_.spi.ctx, data, len, cfg_.spi_timeout_ms);
      }
      return status;
    }
    if (IsOk(status)) {
      stats_.dma_transfers++;
    }
    return status;
  }
  return cfg_.spi.write(cfg_.spi.ctx, data, len, cfg_.spi_timeout_ms);
}

XH_Status Driver_SSD1683::WriteRawCommand(uint8_t command, uint8_t chip)
{
  if (!inited_) {
    return XH_STATUS_STATE_ERR;
  }
  if (streaming_) {
    return XH_STATUS_BUSY;
  }
  const GpioPin *pin = nullptr;
  XH_Status status = ChipPin(chip, &pin);
  if (!IsOk(status)) {
    return status;
  }
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.dc, false);
  cfg_.gpio.write(cfg_.gpio.ctx, *pin, false);
  status = Transfer(&command, 1u);
  cfg_.gpio.write(cfg_.gpio.ctx, *pin, true);
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.dc, true);
  stats_.commands++;
  if (!IsOk(status)) {
    stats_.io_errors++;
  }
  return status;
}

XH_Status Driver_SSD1683::WriteRawData(const uint8_t *data, uint32_t len,
                                       uint8_t chip)
{
  if (!inited_) {
    return XH_STATUS_STATE_ERR;
  }
  if (streaming_) {
    return XH_STATUS_BUSY;
  }
  if ((data == nullptr) && (len != 0u)) {
    return XH_STATUS_PTR_NULL;
  }
  const GpioPin *pin = nullptr;
  XH_Status status = ChipPin(chip, &pin);
  if (!IsOk(status)) {
    return status;
  }
  if (len == 0u) {
    return XH_STATUS_OK;
  }
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.dc, true);
  cfg_.gpio.write(cfg_.gpio.ctx, *pin, false);
  status = Transfer(data, len);
  cfg_.gpio.write(cfg_.gpio.ctx, *pin, true);
  stats_.data_transfers++;
  if (!IsOk(status)) {
    stats_.io_errors++;
  }
  return status;
}

XH_Status Driver_SSD1683::WriteCommand(uint8_t command, uint8_t chip)
{
  return WriteRawCommand(command, chip);
}

XH_Status Driver_SSD1683::WriteData(const uint8_t *data, uint32_t len,
                                    uint8_t chip)
{
  return WriteRawData(data, len, chip);
}

XH_Status Driver_SSD1683::WriteDataByte(uint8_t data, uint8_t chip)
{
  return WriteRawData(&data, 1u, chip);
}

XH_Status Driver_SSD1683::WriteCommandData(uint8_t command, const uint8_t *data,
                                           uint32_t len, uint8_t chip)
{
  XH_Status status = WriteRawCommand(command, chip);
  if (!IsOk(status) || (len == 0u)) {
    return status;
  }
  return WriteRawData(data, len, chip);
}

XH_Status Driver_SSD1683::BeginStream(uint8_t command, uint8_t chip)
{
  if (!inited_) {
    return XH_STATUS_STATE_ERR;
  }
  if (streaming_) {
    return XH_STATUS_BUSY;
  }
  const GpioPin *pin = nullptr;
  XH_Status status = ChipPin(chip, &pin);
  if (!IsOk(status)) {
    return status;
  }
  status = WriteRawCommand(command, chip);
  if (!IsOk(status)) {
    return status;
  }
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.dc, true);
  cfg_.gpio.write(cfg_.gpio.ctx, *pin, false);
  streaming_ = true;
  stream_chip_ = chip;
  stream_cmd_ = command;
  return XH_STATUS_OK;
}

XH_Status Driver_SSD1683::StreamData(const uint8_t *data, uint32_t len)
{
  if (!streaming_) {
    return XH_STATUS_STATE_ERR;
  }
  if (len == 0u) {
    return XH_STATUS_OK;
  }
  if (data == nullptr) {
    return XH_STATUS_PTR_NULL;
  }
  const XH_Status status = Transfer(data, len);
  stats_.data_transfers++;
  if (!IsOk(status)) {
    stats_.io_errors++;
    CsHigh(stream_chip_);
    streaming_ = false;
  }
  return status;
}

XH_Status Driver_SSD1683::EndStream()
{
  if (!streaming_) {
    return XH_STATUS_STATE_ERR;
  }
  CsHigh(stream_chip_);
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.dc, true);
  streaming_ = false;
  return XH_STATUS_OK;
}

XH_Status Driver_SSD1683::HardwareReset()
{
  if (!inited_) {
    return XH_STATUS_STATE_ERR;
  }
  if (streaming_) {
    (void)EndStream();
  }
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.rst, true);
  Delay(cfg_.reset_pre_ms);
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.rst, false);
  Delay(cfg_.reset_low_ms);
  cfg_.gpio.write(cfg_.gpio.ctx, cfg_.rst, true);
  Delay(cfg_.reset_post_ms);
  return XH_STATUS_OK;
}

XH_Status Driver_SSD1683::SoftReset(uint8_t chip)
{
  const XH_Status status = WriteRawCommand(0x12u, chip);
  if (!IsOk(status)) {
    return status;
  }
  /* SSD1683 Rev1.0 9.1 Step 2：SW Reset 0x12 后固定等待 10ms，再查 BUSY。 */
  Delay(10u);
  return WaitBusy();
}

XH_Status Driver_SSD1683::IsBusy(bool *out) const
{
  if (out == nullptr) {
    return XH_STATUS_PTR_NULL;
  }
  if (cfg_.gpio.read == nullptr) {
    return XH_STATUS_STATE_ERR;
  }
  const bool high = cfg_.gpio.read(cfg_.gpio.ctx, cfg_.busy);
  *out = cfg_.busy_active_high ? high : !high;
  return XH_STATUS_OK;
}

XH_Status Driver_SSD1683::WaitBusy(uint32_t timeout_ms)
{
  if (!inited_) {
    return XH_STATUS_STATE_ERR;
  }
  const uint32_t limit =
      (timeout_ms == 0u) ? cfg_.busy_timeout_ms : timeout_ms;
  const uint32_t step = (cfg_.busy_poll_ms == 0u) ? 1u : cfg_.busy_poll_ms;
  if (cfg_.busy_settle_ms != 0u) {
    Delay(cfg_.busy_settle_ms);
  }
  uint32_t elapsed = 0u;
  for (;;) {
    bool busy = false;
    const XH_Status read_status = IsBusy(&busy);
    if (!IsOk(read_status)) {
      return read_status;
    }
    stats_.busy_polls++;
    if (!busy) {
      return XH_STATUS_OK;
    }
    if (elapsed >= limit) {
      stats_.busy_timeouts++;
      return XH_STATUS_TIMEOUT;
    }
    uint32_t wait = step;
    if (wait > (limit - elapsed)) {
      wait = limit - elapsed;
    }
    Delay(wait);
    elapsed += wait;
  }
}

XH_Status Driver_SSD1683::WaitBusyCycle(uint32_t assert_timeout_ms,
                                        uint32_t release_timeout_ms,
                                        uint32_t poll_ms)
{
  if (!inited_) {
    return XH_STATUS_STATE_ERR;
  }
  const uint32_t step = (poll_ms == 0u)
                            ? ((cfg_.busy_poll_ms == 0u) ? 1u : cfg_.busy_poll_ms)
                            : poll_ms;
  const uint32_t assert_limit = (assert_timeout_ms == 0u)
                                    ? cfg_.busy_assert_timeout_ms
                                    : assert_timeout_ms;
  const uint32_t release_limit = (release_timeout_ms == 0u)
                                     ? cfg_.busy_timeout_ms
                                     : release_timeout_ms;
  uint32_t elapsed = 0u;
  bool asserted = false;
  for (;;) {
    bool busy = false;
    const XH_Status s = IsBusy(&busy);
    if (!IsOk(s)) {
      return s;
    }
    stats_.busy_polls++;
    if (busy) {
      asserted = true;
      break;
    }
    if (elapsed >= assert_limit) {
      break;
    }
    const uint32_t wait = (step > (assert_limit - elapsed)) ? (assert_limit - elapsed) : step;
    Delay(wait);
    elapsed += wait;
  }
  if (!asserted) {
    stats_.busy_timeouts++;
    return XH_STATUS_TIMEOUT;
  }
  elapsed = 0u;
  for (;;) {
    bool busy = false;
    const XH_Status s = IsBusy(&busy);
    if (!IsOk(s)) {
      return s;
    }
    stats_.busy_polls++;
    if (!busy) {
      return XH_STATUS_OK;
    }
    if (elapsed >= release_limit) {
      stats_.busy_timeouts++;
      return XH_STATUS_TIMEOUT;
    }
    const uint32_t wait = (step > (release_limit - elapsed)) ? (release_limit - elapsed) : step;
    Delay(wait);
    elapsed += wait;
  }
}

XH_Status Driver_SSD1683::Refresh(uint8_t update_sequence, uint32_t timeout_ms,
                                  uint8_t chip)
{
  XH_Status status = WriteRawCommand(0x22u, chip);
  if (!IsOk(status)) {
    return status;
  }
  status = WriteRawData(&update_sequence, 1u, chip);
  if (!IsOk(status)) {
    return status;
  }
  status = WriteRawCommand(0x20u, chip);
  if (!IsOk(status)) {
    return status;
  }
  return WaitBusyCycle(cfg_.busy_assert_timeout_ms, timeout_ms);
}

XH_Status Driver_SSD1683::DeepSleep(uint8_t mode, uint8_t chip)
{
  const uint8_t payload[1] = {mode};
  return WriteCommandData(0x10u, payload, 1u, chip);
}

XH_Status Driver_SSD1683::SetDataEntryMode(uint8_t mode, uint8_t chip)
{
  return WriteCommandData(0x11u, &mode, 1u, chip);
}

XH_Status Driver_SSD1683::SetRamArea(uint8_t x_start_byte, uint8_t x_end_byte,
                                     uint16_t y_start, uint16_t y_end,
                                     uint8_t chip)
{
  if ((x_start_byte > x_end_byte) || (y_start > y_end)) {
    return XH_STATUS_ARG_ERR;
  }
  const uint8_t x_range[2] = {x_start_byte, x_end_byte};
  const uint8_t y_range[4] = {
      static_cast<uint8_t>(y_start & 0xFFu),
      static_cast<uint8_t>((y_start >> 8) & 0xFFu),
      static_cast<uint8_t>(y_end & 0xFFu),
      static_cast<uint8_t>((y_end >> 8) & 0xFFu),
  };
  XH_Status status = WriteCommandData(0x44u, x_range, 2u, chip);
  if (!IsOk(status)) {
    return status;
  }
  status = WriteCommandData(0x45u, y_range, 4u, chip);
  if (!IsOk(status)) {
    return status;
  }
  status = WriteCommandData(0x4Eu, &x_start_byte, 1u, chip);
  if (!IsOk(status)) {
    return status;
  }
  const uint8_t y_start_le[2] = {
      static_cast<uint8_t>(y_start & 0xFFu),
      static_cast<uint8_t>((y_start >> 8) & 0xFFu),
  };
  return WriteCommandData(0x4Fu, y_start_le, 2u, chip);
}

XH_Status Driver_SSD1683::SetRamCursor(uint8_t x_byte, uint16_t y, uint8_t chip)
{
  XH_Status status = WriteCommandData(0x4Eu, &x_byte, 1u, chip);
  if (!IsOk(status)) {
    return status;
  }
  const uint8_t y_le[2] = {
      static_cast<uint8_t>(y & 0xFFu),
      static_cast<uint8_t>((y >> 8) & 0xFFu),
  };
  return WriteCommandData(0x4Fu, y_le, 2u, chip);
}

XH_Status Driver_SSD1683::Deinit()
{
  if (cfg_.gpio.write == nullptr) {
    return XH_STATUS_ARG_ERR;
  }
  if (streaming_) {
    CsHigh(stream_chip_);
    streaming_ = false;
  }
  (void)DeselectAll();
  if (PinUsable(cfg_.dc)) {
    cfg_.gpio.write(cfg_.gpio.ctx, cfg_.dc, true);
  }
  if (PinUsable(cfg_.rst)) {
    cfg_.gpio.write(cfg_.gpio.ctx, cfg_.rst, true);
  }
  inited_ = false;
  return XH_STATUS_OK;
}

}  // namespace v1
}  // namespace EPD
}  // namespace XH
