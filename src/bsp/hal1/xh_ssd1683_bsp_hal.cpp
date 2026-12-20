/**
 * @file    xh_ssd1683_bsp_hal.cpp
 * @brief   SSD1683 的 STM32 HAL1 BSP 实现（F1/F4 共用 HAL 接口）。
 */
#include "xh_ssd1683_bsp_hal.h"

#ifdef XH_SSD1683_BSP_HAL

namespace XH {
namespace EPD {
inline namespace v1 {

namespace {

XH_Status HalGpioConfigure(void *ctx, const GpioPin &pin)
{
  (void)ctx;
  if ((pin.port == nullptr) || (pin.pin == 0u)) {
    return XH_STATUS_ARG_ERR;
  }
  GPIO_TypeDef *port = static_cast<GPIO_TypeDef *>(pin.port);
  if (port == GPIOA) {
    __HAL_RCC_GPIOA_CLK_ENABLE();
#ifdef GPIOB
  } else if (port == GPIOB) {
    __HAL_RCC_GPIOB_CLK_ENABLE();
#endif
#ifdef GPIOC
  } else if (port == GPIOC) {
    __HAL_RCC_GPIOC_CLK_ENABLE();
#endif
#ifdef GPIOD
  } else if (port == GPIOD) {
    __HAL_RCC_GPIOD_CLK_ENABLE();
#endif
#ifdef GPIOE
  } else if (port == GPIOE) {
    __HAL_RCC_GPIOE_CLK_ENABLE();
#endif
#ifdef GPIOF
  } else if (port == GPIOF) {
    __HAL_RCC_GPIOF_CLK_ENABLE();
#endif
#ifdef GPIOG
  } else if (port == GPIOG) {
    __HAL_RCC_GPIOG_CLK_ENABLE();
#endif
  } else {
    return XH_STATUS_NOT_SUPPORT;
  }

  const bool is_output = (pin.mode == GPIO_MODE_OUTPUT_PP) ||
                         (pin.mode == GPIO_MODE_OUTPUT_OD);
  if (is_output) {
    /* 先写 ODR 再切输出模式，避免复位/片选在上电配置瞬间出现低脉冲。 */
    HAL_GPIO_WritePin(port, static_cast<uint16_t>(pin.pin), GPIO_PIN_SET);
  }
  GPIO_InitTypeDef init{};
  init.Pin = pin.pin;
  init.Mode = pin.mode;
  init.Pull = pin.pull;
  init.Speed = pin.speed;
  HAL_GPIO_Init(port, &init);
  return XH_STATUS_OK;
}

void HalGpioWrite(void *ctx, const GpioPin &pin, bool high)
{
  (void)ctx;
  HAL_GPIO_WritePin(static_cast<GPIO_TypeDef *>(pin.port),
                    static_cast<uint16_t>(pin.pin),
                    high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

bool HalGpioRead(void *ctx, const GpioPin &pin)
{
  (void)ctx;
  return HAL_GPIO_ReadPin(static_cast<GPIO_TypeDef *>(pin.port),
                          static_cast<uint16_t>(pin.pin)) == GPIO_PIN_SET;
}

XH_Status MapHalStatus(HAL_StatusTypeDef status)
{
  switch (status) {
    case HAL_OK:
      return XH_STATUS_OK;
    case HAL_BUSY:
      return XH_STATUS_BUSY;
    case HAL_TIMEOUT:
      return XH_STATUS_TIMEOUT;
    default:
      return XH_STATUS_FAILED;
  }
}

XH_Status HalSpiWrite(void *ctx, const uint8_t *data, uint32_t len,
                      uint32_t timeout_ms)
{
  if (ctx == nullptr) {
    return XH_STATUS_PTR_NULL;
  }
  if ((data == nullptr) && (len != 0u)) {
    return XH_STATUS_PTR_NULL;
  }
  if (len > 0xFFFFu) {
    return XH_STATUS_SIZE_ERR;
  }
  SPI_HandleTypeDef *hspi = static_cast<SPI_HandleTypeDef *>(ctx);
  return MapHalStatus(HAL_SPI_Transmit(hspi, const_cast<uint8_t *>(data),
                                       static_cast<uint16_t>(len), timeout_ms));
}

XH_Status HalSpiWriteDma(void *ctx, const uint8_t *data, uint32_t len,
                         uint32_t timeout_ms)
{
  if (ctx == nullptr) {
    return XH_STATUS_PTR_NULL;
  }
  if ((data == nullptr) && (len != 0u)) {
    return XH_STATUS_PTR_NULL;
  }
  if (len > 0xFFFFu) {
    return XH_STATUS_SIZE_ERR;
  }
  SPI_HandleTypeDef *hspi = static_cast<SPI_HandleTypeDef *>(ctx);
  if (hspi->hdmatx == nullptr) {
    return XH_STATUS_NOT_SUPPORT;
  }
  const uint16_t count = static_cast<uint16_t>(len);
  XH_Status status = MapHalStatus(
      HAL_SPI_Transmit_DMA(hspi, const_cast<uint8_t *>(data), count));
  if (status != XH_STATUS_OK) {
    return status;
  }
  /* HAL 的 DMA 完成回调在中断里把 State 恢复为 READY；这里只等待，不接管调度。 */
  const uint32_t start = HAL_GetTick();
  while (hspi->State != HAL_SPI_STATE_READY) {
    if ((HAL_GetTick() - start) >= timeout_ms) {
      (void)HAL_SPI_Abort(hspi);
      return XH_STATUS_TIMEOUT;
    }
  }
  return (hspi->ErrorCode == HAL_SPI_ERROR_NONE) ? XH_STATUS_OK
                                                 : XH_STATUS_FAILED;
}

}  // namespace

SpiOps XH_SSD1683_HAL_v1_MakeSpi(SPI_HandleTypeDef *hspi)
{
  SpiOps ops{};
  ops.ctx = hspi;
  ops.write = &HalSpiWrite;
  ops.write_dma = &HalSpiWriteDma;
  return ops;
}

GpioOps XH_SSD1683_HAL_v1_MakeGpio()
{
  GpioOps ops{};
  ops.ctx = nullptr;
  ops.configure = &HalGpioConfigure;
  ops.write = &HalGpioWrite;
  ops.read = &HalGpioRead;
  return ops;
}

GpioPin XH_SSD1683_HAL_v1_OutputPin(GPIO_TypeDef *port, uint16_t pin,
                                    uint32_t speed, uint32_t pull)
{
  GpioPin out{};
  out.port = port;
  out.pin = pin;
  out.mode = GPIO_MODE_OUTPUT_PP;
  out.pull = pull;
  out.speed = speed;
  return out;
}

GpioPin XH_SSD1683_HAL_v1_InputPin(GPIO_TypeDef *port, uint16_t pin,
                                   uint32_t pull)
{
  GpioPin out{};
  out.port = port;
  out.pin = pin;
  out.mode = GPIO_MODE_INPUT;
  out.pull = pull;
  out.speed = GPIO_SPEED_FREQ_LOW;
  return out;
}

}  // namespace v1
}  // namespace EPD
}  // namespace XH

#endif /* XH_SSD1683_BSP_HAL */
