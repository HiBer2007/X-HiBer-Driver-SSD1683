/**
 * @file    xh_ssd1683_bsp_hal.h
 * @brief   X-HiBer-Driver-SSD1683 的 STM32 HAL1 BSP（GPIO 按模式初始化、SPI 阻塞/DMA）。
 *
 * 仅当编译器能找到当前家族的 HAL 头文件（stm32f1xx_hal.h 或 stm32f4xx_hal.h）
 * 时暴露接口；核心驱动 xh_ssd1683.hpp 不依赖 HAL。
 *
 * 用法：
 * @code
 *   using namespace XH::EPD::v1;
 *   Driver_SSD1683::Config cfg;
 *   cfg.spi  = XH_SSD1683_HAL_v1_MakeSpi(&hspi1);
 *   cfg.gpio = XH_SSD1683_HAL_v1_MakeGpio();
 *   cfg.cs   = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_10);
 *   cfg.cs2  = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_12);
 *   cfg.dc   = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_1);
 *   cfg.rst  = XH_SSD1683_HAL_v1_OutputPin(GPIOB, GPIO_PIN_0);
 *   cfg.busy = XH_SSD1683_HAL_v1_InputPin(GPIOB, GPIO_PIN_11);
 * @endcode
 *
 * DMA 说明：只有 CubeMX 已为 SPI 打开 TX DMA 与对应中断、且 hspi->hdmatx 有效时，
 * write_dma 才可用；否则它返回 NOT_SUPPORT，Auto 模式自动回退阻塞发送。
 */
#ifndef XH_SSD1683_BSP_HAL_H
#define XH_SSD1683_BSP_HAL_H

#include "xh_ssd1683.hpp"

#if defined(__has_include)
#  if __has_include("stm32f1xx_hal.h")
#    include "stm32f1xx_hal.h"
#    define XH_SSD1683_BSP_HAL 1
#  elif __has_include("stm32f4xx_hal.h")
#    include "stm32f4xx_hal.h"
#    define XH_SSD1683_BSP_HAL 1
#  endif
#endif

namespace XH {
namespace EPD {
inline namespace v1 {

#ifdef XH_SSD1683_BSP_HAL

/** @brief HAL SPI 后端：阻塞 HAL_SPI_Transmit + 可选 HAL_SPI_Transmit_DMA。 */
SpiOps XH_SSD1683_HAL_v1_MakeSpi(SPI_HandleTypeDef *hspi);

/** @brief HAL GPIO 后端：HAL_GPIO_Init / WritePin / ReadPin。 */
GpioOps XH_SSD1683_HAL_v1_MakeGpio();

/** @brief 构造推挽输出引脚描述；默认高速、无上下拉、初始电平由驱动置 High。 */
GpioPin XH_SSD1683_HAL_v1_OutputPin(GPIO_TypeDef *port, uint16_t pin,
                                    uint32_t speed = GPIO_SPEED_FREQ_HIGH,
                                    uint32_t pull = GPIO_NOPULL);

/** @brief 构造输入引脚描述（BUSY）；pull 可按驱动板选择 GPIO_NOPULL/PULLDOWN/PULLUP。 */
GpioPin XH_SSD1683_HAL_v1_InputPin(GPIO_TypeDef *port, uint16_t pin,
                                   uint32_t pull = GPIO_NOPULL);

#endif /* XH_SSD1683_BSP_HAL */

}  // namespace v1
}  // namespace EPD
}  // namespace XH

#endif /* XH_SSD1683_BSP_HAL_H */
