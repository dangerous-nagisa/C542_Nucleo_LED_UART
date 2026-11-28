#include "mx_gpio_default.h"

system_status_t mx_gpio_default_init(void)
{
  hal_gpio_config_t cfg;
  HAL_RCC_GPIOA_EnableClock();
  HAL_RCC_GPIOC_EnableClock();
  cfg.mode = HAL_GPIO_MODE_OUTPUT;
  cfg.output_type = HAL_GPIO_OUTPUT_PUSHPULL;
  cfg.pull = HAL_GPIO_PULL_NO;
  cfg.speed = HAL_GPIO_SPEED_FREQ_LOW;
  cfg.init_state = HAL_GPIO_PIN_RESET;
  if (HAL_GPIO_Init(HAL_GPIOA, HAL_GPIO_PIN_5, &cfg) != HAL_OK) return SYSTEM_PERIPHERAL_ERROR;
  cfg.mode = HAL_GPIO_MODE_INPUT;
  cfg.pull = HAL_GPIO_PULL_DOWN;
  if (HAL_GPIO_Init(HAL_GPIOC, HAL_GPIO_PIN_13, &cfg) != HAL_OK) return SYSTEM_PERIPHERAL_ERROR;
  return SYSTEM_OK;
}

system_status_t mx_gpio_default_deinit(void)
{
  HAL_GPIO_DeInit(HAL_GPIOA, HAL_GPIO_PIN_5);
  HAL_GPIO_DeInit(HAL_GPIOC, HAL_GPIO_PIN_13);
  return SYSTEM_OK;
}
