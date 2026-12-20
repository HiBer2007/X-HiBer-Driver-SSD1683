/**
 * @file    test_ssd1683.cpp
 * @brief   X-HiBer-Driver-SSD1683 主机单元测试（假 GPIO/SPI 后端，无硬件依赖）。
 */
#include "xh_ssd1683.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

extern "C" void XH_OS_v1_Delay(uint32_t ms)
{
  (void)ms;
}

using XH::EPD::v1::Driver_SSD1683;
using XH::EPD::v1::GpioOps;
using XH::EPD::v1::GpioPin;
using XH::EPD::v1::SpiOps;
using XH::EPD::v1::SpiWriteMode;

namespace {

constexpr uint32_t kPinCs = 0x0001u;
constexpr uint32_t kPinCs2 = 0x0002u;
constexpr uint32_t kPinDc = 0x0004u;
constexpr uint32_t kPinRst = 0x0008u;
constexpr uint32_t kPinBusy = 0x0010u;
constexpr uint32_t kPort = 0x00001000u;
constexpr uint32_t kModeOut = 0x11u;
constexpr uint32_t kModeIn = 0x22u;
constexpr uint32_t kPullNone = 0x01u;
constexpr uint32_t kPullUp = 0x02u;
constexpr uint32_t kPullDown = 0x03u;
constexpr uint32_t kSpeedLow = 0x10u;
constexpr uint32_t kSpeedHigh = 0x20u;

struct Transfer {
  std::vector<uint8_t> bytes;
  bool dc_high = false;
  bool cs_low = false;
  bool cs2_low = false;
  bool dma = false;
};

struct Fake {
  bool level_cs = true;
  bool level_cs2 = true;
  bool level_dc = true;
  bool level_rst = true;
  bool busy_active_high = true;
  uint32_t now_ms = 0;
  uint32_t busy_until_ms = 0;
  bool dma_available = true;
  bool fail_next = false;
  XH_Status dma_result = XH_STATUS_OK;
  uint32_t transfer_count = 0;
  std::vector<GpioPin> configured;
  std::vector<Transfer> xfers;
  struct DelayEvent {
    uint32_t ms;
    bool rst_high;
  };
  std::vector<DelayEvent> delays;
};

bool FakeBusyLevel(Fake &f)
{
  const bool busy = f.now_ms < f.busy_until_ms;
  return f.busy_active_high ? busy : !busy;
}

XH_Status FakeConfigure(void *ctx, const GpioPin &pin)
{
  static_cast<Fake *>(ctx)->configured.push_back(pin);
  return XH_STATUS_OK;
}

void FakeWrite(void *ctx, const GpioPin &pin, bool high)
{
  Fake *f = static_cast<Fake *>(ctx);
  switch (pin.pin) {
    case kPinCs:
      f->level_cs = high;
      break;
    case kPinCs2:
      f->level_cs2 = high;
      break;
    case kPinDc:
      f->level_dc = high;
      break;
    case kPinRst:
      f->level_rst = high;
      break;
    default:
      break;
  }
}

bool FakeRead(void *ctx, const GpioPin &pin)
{
  Fake *f = static_cast<Fake *>(ctx);
  if (pin.pin == kPinBusy) {
    return FakeBusyLevel(*f);
  }
  return false;
}

XH_Status FakeSpiWrite(void *ctx, const uint8_t *data, uint32_t len,
                       uint32_t timeout_ms)
{
  (void)timeout_ms;
  Fake *f = static_cast<Fake *>(ctx);
  Transfer t;
  if (f->fail_next) {
    f->fail_next = false;
    return XH_STATUS_FAILED;
  }
  t.bytes.assign(data, data + len);
  t.dc_high = f->level_dc;
  t.cs_low = !f->level_cs;
  t.cs2_low = !f->level_cs2;
  t.dma = false;
  f->xfers.push_back(t);
  f->transfer_count++;
  return XH_STATUS_OK;
}

XH_Status FakeSpiWriteDma(void *ctx, const uint8_t *data, uint32_t len,
                          uint32_t timeout_ms)
{
  (void)timeout_ms;
  Fake *f = static_cast<Fake *>(ctx);
  if (!f->dma_available) {
    return XH_STATUS_NOT_SUPPORT;
  }
  if (f->dma_result != XH_STATUS_OK) {
    return f->dma_result;
  }
  Transfer t;
  t.bytes.assign(data, data + len);
  t.dc_high = f->level_dc;
  t.cs_low = !f->level_cs;
  t.cs2_low = !f->level_cs2;
  t.dma = true;
  f->xfers.push_back(t);
  f->transfer_count++;
  return XH_STATUS_OK;
}

void FakeDelay(void *ctx, uint32_t ms)
{
  Fake *f = static_cast<Fake *>(ctx);
  f->delays.push_back({ms, f->level_rst});
  f->now_ms += ms;
}

struct Rig {
  Fake fake;
  Driver_SSD1683::Config cfg;

  Rig()
  {
    cfg.spi.ctx = &fake;
    cfg.spi.write = &FakeSpiWrite;
    cfg.spi.write_dma = &FakeSpiWriteDma;
    cfg.gpio.ctx = &fake;
    cfg.gpio.configure = &FakeConfigure;
    cfg.gpio.write = &FakeWrite;
    cfg.gpio.read = &FakeRead;
    cfg.cs = MakePin(kPinCs, kModeOut, kPullNone, kSpeedHigh);
    cfg.cs2 = MakePin(kPinCs2, kModeOut, kPullNone, kSpeedHigh);
    cfg.dc = MakePin(kPinDc, kModeOut, kPullNone, kSpeedHigh);
    cfg.rst = MakePin(kPinRst, kModeOut, kPullNone, kSpeedHigh);
    cfg.busy = MakePin(kPinBusy, kModeIn, kPullDown, kSpeedLow);
    cfg.delay_ctx = &fake;
    cfg.delay_ms = &FakeDelay;
  }

  static GpioPin MakePin(uint32_t pin, uint32_t mode, uint32_t pull, uint32_t speed)
  {
    GpioPin p{};
    p.port = reinterpret_cast<void *>(static_cast<uintptr_t>(kPort));
    p.pin = pin;
    p.mode = mode;
    p.pull = pull;
    p.speed = speed;
    return p;
  }
};

int g_failures = 0;

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
      ++g_failures;                                                            \
    }                                                                          \
  } while (0)

bool HasBytes(const Transfer &t, const std::vector<uint8_t> &expected)
{
  return t.bytes == expected;
}

void TestInitAndPins()
{
  Rig r;
  r.cfg.has_cs2 = true;
  Driver_SSD1683 d(r.cfg);
  CHECK(!d.Inited());
  CHECK(d.Init() == XH_STATUS_OK);
  CHECK(d.Inited());
  CHECK(r.fake.configured.size() == 5u);
  CHECK(r.fake.configured[0].pin == kPinCs && r.fake.configured[0].mode == kModeOut);
  CHECK(r.fake.configured[1].pin == kPinDc && r.fake.configured[1].mode == kModeOut);
  CHECK(r.fake.configured[2].pin == kPinRst && r.fake.configured[2].mode == kModeOut);
  CHECK(r.fake.configured[3].pin == kPinCs2 && r.fake.configured[3].mode == kModeOut);
  CHECK(r.fake.configured[4].pin == kPinBusy && r.fake.configured[4].mode == kModeIn);
  CHECK(r.fake.configured[4].pull == kPullDown);
  CHECK(r.fake.configured[4].speed == kSpeedLow);
  CHECK(r.fake.level_cs && r.fake.level_cs2 && r.fake.level_dc && r.fake.level_rst);
  CHECK(d.Init() == XH_STATUS_OK);
  CHECK(r.fake.configured.size() == 5u);

  Rig bad;
  bad.cfg.spi.write = nullptr;
  Driver_SSD1683 d_bad(bad.cfg);
  CHECK(d_bad.Init() == XH_STATUS_ARG_ERR);

  Rig no_configure;
  no_configure.cfg.gpio.configure = nullptr;
  Driver_SSD1683 d_nc(no_configure.cfg);
  CHECK(d_nc.Init() == XH_STATUS_ARG_ERR);
  no_configure.cfg.configure_pins = false;
  Driver_SSD1683 d_nc2(no_configure.cfg);
  CHECK(d_nc2.Init() == XH_STATUS_OK);
  CHECK(no_configure.fake.configured.empty());

  Rig missing;
  missing.cfg.dc.port = nullptr;
  Driver_SSD1683 d_missing(missing.cfg);
  CHECK(d_missing.Init() == XH_STATUS_ARG_ERR);

  CHECK(std::strlen(Driver_SSD1683::Version()) > 0u);
}

void TestCommandData()
{
  Rig r;
  r.fake.busy_until_ms = 0u;
  Driver_SSD1683 d(r.cfg);
  CHECK(d.WriteCommand(0x3C) == XH_STATUS_STATE_ERR); /* 未 Init */
  CHECK(d.Init() == XH_STATUS_OK);

  CHECK(d.WriteCommand(0x3C) == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == 1u);
  CHECK(HasBytes(r.fake.xfers[0], {0x3C}));
  CHECK(!r.fake.xfers[0].dc_high && r.fake.xfers[0].cs_low);
  CHECK(r.fake.level_cs && r.fake.level_dc);

  const uint8_t payload[] = {0x05, 0x06};
  CHECK(d.WriteData(payload, 2u) == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == 2u);
  CHECK(HasBytes(r.fake.xfers[1], {0x05, 0x06}));
  CHECK(r.fake.xfers[1].dc_high && r.fake.xfers[1].cs_low);
  CHECK(r.fake.level_cs);

  CHECK(d.WriteDataByte(0x80) == XH_STATUS_OK);
  CHECK(HasBytes(r.fake.xfers.back(), {0x80}));
  CHECK(r.fake.xfers.back().dc_high);

  CHECK(d.WriteCommandData(0x11, payload, 1u) == XH_STATUS_OK);
  CHECK(HasBytes(r.fake.xfers[r.fake.xfers.size() - 2u], {0x11}));
  CHECK(HasBytes(r.fake.xfers.back(), {0x05}));
  CHECK(!r.fake.xfers[r.fake.xfers.size() - 2u].dc_high);
  CHECK(r.fake.xfers.back().dc_high);

  CHECK(d.WriteData(nullptr, 0u) == XH_STATUS_OK);
  CHECK(d.WriteData(nullptr, 1u) == XH_STATUS_PTR_NULL);
  CHECK(d.WriteDataByte(0xAA) == XH_STATUS_OK);
  CHECK(d.GetStats().commands == 2u);
}

void TestDmaSelection()
{
  Rig r;
  r.cfg.dma_threshold = 4u;
  Driver_SSD1683 d(r.cfg);
  CHECK(d.Init() == XH_STATUS_OK);
  const uint8_t data[8] = {0, 1, 2, 3, 4, 5, 6, 7};
  CHECK(d.WriteData(data, 2u) == XH_STATUS_OK);
  CHECK(!r.fake.xfers.back().dma);
  CHECK(d.WriteData(data, 4u) == XH_STATUS_OK);
  CHECK(r.fake.xfers.back().dma);
  CHECK(d.WriteData(data, 3u) == XH_STATUS_OK);
  CHECK(!r.fake.xfers.back().dma);
  CHECK(d.GetStats().dma_transfers == 1u);

  Rig explicit_dma;
  explicit_dma.cfg.write_mode = SpiWriteMode::Dma;
  explicit_dma.cfg.dma_threshold = 1000u;
  Driver_SSD1683 dd(explicit_dma.cfg);
  CHECK(dd.Init() == XH_STATUS_OK);
  CHECK(dd.WriteData(data, 1u) == XH_STATUS_OK);
  CHECK(explicit_dma.fake.xfers.back().dma);

  Rig no_dma;
  no_dma.cfg.spi.write_dma = nullptr;
  no_dma.cfg.write_mode = SpiWriteMode::Dma;
  Driver_SSD1683 dn(no_dma.cfg);
  CHECK(dn.Init() == XH_STATUS_OK);
  CHECK(dn.WriteData(data, 1u) == XH_STATUS_NOT_SUPPORT);
  CHECK(no_dma.fake.xfers.empty());
  no_dma.cfg.write_mode = SpiWriteMode::Auto;
  Driver_SSD1683 da(no_dma.cfg);
  CHECK(da.Init() == XH_STATUS_OK);
  CHECK(da.WriteData(data, 8u) == XH_STATUS_OK);
  CHECK(!no_dma.fake.xfers.back().dma);

  Rig unavailable;
  unavailable.cfg.write_mode = SpiWriteMode::Auto;
  unavailable.cfg.dma_threshold = 1u;
  unavailable.fake.dma_available = false;
  Driver_SSD1683 du(unavailable.cfg);
  CHECK(du.Init() == XH_STATUS_OK);
  CHECK(du.WriteData(data, 8u) == XH_STATUS_OK);
  CHECK(!unavailable.fake.xfers.back().dma);
  CHECK(unavailable.fake.xfers.back().bytes.size() == 8u);
  CHECK(du.GetStats().dma_transfers == 0u);

  Rig dma_fail;
  dma_fail.cfg.dma_threshold = 1u;
  dma_fail.fake.dma_result = XH_STATUS_FAILED;
  Driver_SSD1683 df(dma_fail.cfg);
  CHECK(df.Init() == XH_STATUS_OK);
  CHECK(df.WriteData(data, 8u) == XH_STATUS_FAILED);
  CHECK(dma_fail.fake.xfers.empty());
}

void TestStreaming()
{
  Rig r;
  Driver_SSD1683 d(r.cfg);
  CHECK(d.Init() == XH_STATUS_OK);
  CHECK(d.BeginStream(0x24) == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == 1u);
  CHECK(HasBytes(r.fake.xfers[0], {0x24}));
  CHECK(!r.fake.level_cs && r.fake.level_dc);
  CHECK(d.WriteCommand(0x20) == XH_STATUS_BUSY);
  CHECK(d.WriteDataByte(0x00) == XH_STATUS_BUSY);
  CHECK(d.BeginStream(0x26) == XH_STATUS_BUSY);
  const uint8_t row1[] = {0xAA, 0x55};
  const uint8_t row2[] = {0x01};
  CHECK(d.StreamData(row1, 2u) == XH_STATUS_OK);
  CHECK(d.StreamData(row2, 1u) == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == 3u);
  CHECK(!r.fake.level_cs && r.fake.level_dc);
  CHECK(HasBytes(r.fake.xfers[1], {0xAA, 0x55}));
  CHECK(HasBytes(r.fake.xfers[2], {0x01}));
  CHECK(r.fake.xfers[1].dc_high && r.fake.xfers[1].cs_low);
  CHECK(d.EndStream() == XH_STATUS_OK);
  CHECK(r.fake.level_cs);
  CHECK(d.EndStream() == XH_STATUS_STATE_ERR);
  CHECK(d.StreamData(row1, 2u) == XH_STATUS_STATE_ERR);

  CHECK(d.BeginStream(0x24) == XH_STATUS_OK);
  r.fake.fail_next = true;
  CHECK(d.StreamData(row1, 2u) == XH_STATUS_FAILED);
  CHECK(r.fake.level_cs);
  CHECK(d.EndStream() == XH_STATUS_STATE_ERR);
  CHECK(d.BeginStream(0x24) == XH_STATUS_OK);
  CHECK(d.EndStream() == XH_STATUS_OK);
}

void TestBusyAndReset()
{
  Rig r;
  r.cfg.busy_timeout_ms = 100u;
  r.cfg.busy_poll_ms = 5u;
  r.cfg.busy_settle_ms = 1u;
  r.fake.busy_until_ms = 25u;
  Driver_SSD1683 d(r.cfg);
  CHECK(d.Init() == XH_STATUS_OK);
  bool busy = false;
  CHECK(d.IsBusy(&busy) == XH_STATUS_OK && busy);
  CHECK(d.WaitBusy() == XH_STATUS_OK);
  CHECK(r.fake.now_ms >= 25u);
  CHECK(d.GetStats().busy_polls >= 5u);
  CHECK(d.WaitBusy() == XH_STATUS_OK);

  Rig timeout;
  timeout.cfg.busy_timeout_ms = 20u;
  timeout.cfg.busy_poll_ms = 5u;
  timeout.cfg.busy_settle_ms = 1u;
  timeout.fake.busy_until_ms = 1000u;
  Driver_SSD1683 dt(timeout.cfg);
  CHECK(dt.Init() == XH_STATUS_OK);
  CHECK(dt.WaitBusy() == XH_STATUS_TIMEOUT);
  CHECK(dt.GetStats().busy_timeouts == 1u);
  CHECK(timeout.fake.now_ms == 21u);

  Rig active_low;
  active_low.fake.busy_active_high = false;
  active_low.cfg.busy_active_high = false;
  active_low.cfg.busy_settle_ms = 1u;
  active_low.cfg.busy_poll_ms = 5u;
  active_low.fake.busy_until_ms = 10u;
  Driver_SSD1683 dl(active_low.cfg);
  CHECK(dl.Init() == XH_STATUS_OK);
  CHECK(dl.IsBusy(&busy) == XH_STATUS_OK && busy);
  CHECK(dl.WaitBusy(100u) == XH_STATUS_OK);
  CHECK(dl.IsBusy(&busy) == XH_STATUS_OK && !busy);

  Rig reset;
  Driver_SSD1683 dr(reset.cfg);
  CHECK(dr.HardwareReset() == XH_STATUS_STATE_ERR);
  CHECK(dr.Init() == XH_STATUS_OK);
  CHECK(dr.HardwareReset() == XH_STATUS_OK);
  CHECK(reset.fake.delays.size() == 3u);
  CHECK(reset.fake.delays[0].ms == 10u && reset.fake.delays[0].rst_high);
  CHECK(reset.fake.delays[1].ms == 2u && !reset.fake.delays[1].rst_high);
  CHECK(reset.fake.delays[2].ms == 10u && reset.fake.delays[2].rst_high);
  CHECK(reset.fake.level_rst);
  CHECK(reset.fake.now_ms == 22u);

  reset.cfg.reset_pre_ms = 200u;
  reset.cfg.reset_low_ms = 2u;
  reset.cfg.reset_post_ms = 200u;
  Driver_SSD1683 dr2(reset.cfg);
  CHECK(dr2.Init() == XH_STATUS_OK);
  reset.fake.delays.clear();
  CHECK(dr2.HardwareReset() == XH_STATUS_OK);
  CHECK(reset.fake.delays.size() == 3u);
  CHECK(reset.fake.delays[0].ms == 200u && reset.fake.delays[2].ms == 200u);
}

void TestSemanticOps()
{
  Rig r;
  r.cfg.busy_poll_ms = 5u;
  r.cfg.busy_timeout_ms = 100u;
  Driver_SSD1683 d(r.cfg);
  CHECK(d.Init() == XH_STATUS_OK);

  r.fake.busy_until_ms = r.fake.now_ms + 15u;
  CHECK(d.Refresh(0xF7) == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == 3u);
  CHECK(HasBytes(r.fake.xfers[0], {0x22}) && !r.fake.xfers[0].dc_high);
  CHECK(HasBytes(r.fake.xfers[1], {0xF7}) && r.fake.xfers[1].dc_high);
  CHECK(HasBytes(r.fake.xfers[2], {0x20}) && !r.fake.xfers[2].dc_high);
  CHECK(r.fake.now_ms >= 15u);

  /* 刷新必须观察到 BUSY 拉高；恒空闲不能当作刷新成功。 */
  const uint32_t timeouts_before = d.GetStats().busy_timeouts;
  r.fake.busy_until_ms = 0u;
  r.fake.xfers.clear();
  CHECK(d.Refresh(0xF7) == XH_STATUS_TIMEOUT);
  CHECK(d.GetStats().busy_timeouts == timeouts_before + 1u);
  CHECK(r.fake.xfers.size() == 3u && HasBytes(r.fake.xfers[2], {0x20}));

  r.fake.xfers.clear();
  CHECK(d.SoftReset() == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == 1u && HasBytes(r.fake.xfers[0], {0x12}));

  r.fake.xfers.clear();
  CHECK(d.DeepSleep(0x03) == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == 2u);
  CHECK(HasBytes(r.fake.xfers[0], {0x10}));
  CHECK(HasBytes(r.fake.xfers[1], {0x03}) && r.fake.xfers[1].dc_high);

  r.fake.xfers.clear();
  CHECK(d.SetDataEntryMode(0x03) == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == 2u);
  CHECK(HasBytes(r.fake.xfers[0], {0x11}));
  CHECK(HasBytes(r.fake.xfers[1], {0x03}));

  r.fake.xfers.clear();
  CHECK(d.SetRamArea(0u, 49u, 0u, 299u) == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == 8u);
  CHECK(HasBytes(r.fake.xfers[0], {0x44}));
  CHECK(HasBytes(r.fake.xfers[1], {0x00, 0x31}));
  CHECK(HasBytes(r.fake.xfers[2], {0x45}));
  CHECK(HasBytes(r.fake.xfers[3], {0x00, 0x00, 0x2B, 0x01}));
  CHECK(HasBytes(r.fake.xfers[4], {0x4E}));
  CHECK(HasBytes(r.fake.xfers[5], {0x00}));
  CHECK(HasBytes(r.fake.xfers[6], {0x4F}));
  CHECK(HasBytes(r.fake.xfers[7], {0x00, 0x00}));
  CHECK(d.SetRamArea(5u, 4u, 0u, 10u) == XH_STATUS_ARG_ERR);

  r.fake.xfers.clear();
  CHECK(d.SetRamCursor(12u, 0x0123u) == XH_STATUS_OK);
  CHECK(r.fake.xfers.size() == 4u);
  CHECK(HasBytes(r.fake.xfers[0], {0x4E}));
  CHECK(HasBytes(r.fake.xfers[1], {0x0C}));
  CHECK(HasBytes(r.fake.xfers[2], {0x4F}));
  CHECK(HasBytes(r.fake.xfers[3], {0x23, 0x01}));
}

void TestCs2()
{
  Rig single;
  Driver_SSD1683 d1(single.cfg);
  CHECK(d1.Init() == XH_STATUS_OK);
  CHECK(d1.WriteCommand(0x12, 1u) == XH_STATUS_ARG_ERR);

  Rig dual;
  dual.cfg.has_cs2 = true;
  Driver_SSD1683 d2(dual.cfg);
  CHECK(d2.Init() == XH_STATUS_OK);
  CHECK(d2.WriteCommand(0x12, 1u) == XH_STATUS_OK);
  CHECK(dual.fake.xfers.size() == 1u);
  CHECK(HasBytes(dual.fake.xfers[0], {0x12}));
  CHECK(!dual.fake.xfers[0].cs_low && dual.fake.xfers[0].cs2_low);
  CHECK(dual.fake.level_cs && dual.fake.level_cs2);
  const uint8_t block[] = {1, 2};
  CHECK(d2.WriteData(block, 2u, 1u) == XH_STATUS_OK);
  CHECK(dual.fake.xfers.back().cs2_low && !dual.fake.xfers.back().cs_low);
  CHECK(dual.fake.xfers.back().dc_high);
  CHECK(d2.EndStream() == XH_STATUS_STATE_ERR);
  CHECK(d2.BeginStream(0x24, 1u) == XH_STATUS_OK);
  CHECK(dual.fake.xfers.back().cs2_low && !dual.fake.xfers.back().cs_low);
  CHECK(d2.StreamData(block, 2u) == XH_STATUS_OK);
  CHECK(dual.fake.xfers.back().cs2_low && dual.fake.xfers.back().dc_high);
  CHECK(d2.EndStream() == XH_STATUS_OK);
  CHECK(dual.fake.level_cs && dual.fake.level_cs2);
}

}  // namespace

int main()
{
  TestInitAndPins();
  TestCommandData();
  TestDmaSelection();
  TestStreaming();
  TestBusyAndReset();
  TestSemanticOps();
  TestCs2();
  if (g_failures == 0) {
    std::printf("test_ssd1683: ALL PASS\n");
    return 0;
  }
  std::printf("test_ssd1683: %d FAILURE(S)\n", g_failures);
  return 1;
}
