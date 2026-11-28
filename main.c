#include "main.h"
#include "mx_usart2.h"
#include "mx_gpio_default.h"
#include "stm32c5xx_hal_uart.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RX_BUFFER_SIZE        256U
#define CMD_BUFFER_SIZE       128U
#define TX_MSG_BUFFER_SIZE    256U
#define CLI_PROMPT            "c542> "
#define LED_BLINK_DEFAULT_MS  500U
#define LED_BLINK_MIN_MS      50U
#define LED_BLINK_MAX_MS      10000U
#define BUTTON_DEBOUNCE_MS    30U

typedef enum
{
  LED_MODE_OFF = 0U,
  LED_MODE_ON,
  LED_MODE_BLINK
} led_mode_t;

static hal_uart_handle_t *huart2;
static uint8_t uart_rx_dma[RX_BUFFER_SIZE];
static uint8_t uart_rx_frame[RX_BUFFER_SIZE];
static uint8_t uart_tx_frame[RX_BUFFER_SIZE];
static char cmd_line[CMD_BUFFER_SIZE];
static char cmd_lower[CMD_BUFFER_SIZE];
static char uart_msg_buf[TX_MSG_BUFFER_SIZE];
static uint16_t cmd_line_len;
static uint8_t last_rx_cr;
static volatile uint16_t uart_rx_frame_len;
static volatile uint8_t uart_frame_ready;
static uint16_t uart_rx_read_pos;

static led_mode_t led_mode = LED_MODE_OFF;
static uint32_t led_blink_period_ms = LED_BLINK_DEFAULT_MS;
static uint8_t button_last_raw;
static uint8_t button_stable;
static uint32_t button_change_tick;
static uint32_t led_tick;

static void Error_Handler(void)
{
  __disable_irq();
  for (;;) { }
}

static void uart_send_str(const char *str)
{
  size_t len = strlen(str);
  if (len != 0U)
  {
    (void)HAL_UART_Transmit(huart2, (const uint8_t *)str, (uint32_t)len, 1000U);
  }
}

static void uart_send_char(uint8_t ch)
{
  (void)HAL_UART_Transmit(huart2, &ch, 1U, 100U);
}

static void cli_print_prompt(void)
{
  uart_send_str(CLI_PROMPT);
}

static void led_set_mode(led_mode_t mode, uint32_t now)
{
  led_mode = mode;
  led_tick = now;
  if (mode == LED_MODE_OFF)
  {
    HAL_GPIO_WritePin(HAL_GPIOA, HAL_GPIO_PIN_5, HAL_GPIO_PIN_RESET);
  }
  else if (mode == LED_MODE_ON)
  {
    HAL_GPIO_WritePin(HAL_GPIOA, HAL_GPIO_PIN_5, HAL_GPIO_PIN_SET);
  }
}

static const char *led_mode_name(led_mode_t mode)
{
  switch (mode)
  {
    case LED_MODE_ON:    return "ON";
    case LED_MODE_BLINK: return "BLINK";
    case LED_MODE_OFF:
    default:             return "OFF";
  }
}

static void cmd_print_help(void)
{
  uart_send_str(
    "Commands:\r\n"
    "  led on | on                 - Turn LD2 ON\r\n"
    "  led off | off               - Turn LD2 OFF\r\n"
    "  led toggle | toggle         - Toggle LD2\r\n"
    "  led blink [ms] | blink [ms] - Blink LD2 (50..10000 ms)\r\n"
    "  status                      - Show LED, button & uptime status\r\n"
    "  help | ?                    - Show this help\r\n");
}

static void cmd_print_status(uint32_t now)
{
  uint8_t led_pin = (HAL_GPIO_ReadPin(HAL_GPIOA, HAL_GPIO_PIN_5) == HAL_GPIO_PIN_SET) ? 1U : 0U;
  int n = snprintf(uart_msg_buf, sizeof(uart_msg_buf),
                   "LED: %s (PA5=%s, period=%lu ms) | B1: %s | Uptime: %lu ms\r\n",
                   led_mode_name(led_mode),
                   led_pin ? "HIGH" : "LOW",
                   (unsigned long)led_blink_period_ms,
                   button_stable ? "PRESSED" : "RELEASED",
                   (unsigned long)now);
  if (n > 0)
  {
    uart_send_str(uart_msg_buf);
  }
}

static void cmd_handle_blink(const char *arg, uint32_t now)
{
  while ((*arg != '\0') && isspace((unsigned char)*arg))
  {
    arg++;
  }

  if (*arg != '\0')
  {
    char *endptr = NULL;
    unsigned long val = strtoul(arg, &endptr, 10);
    while ((endptr != NULL) && (*endptr != '\0') && isspace((unsigned char)*endptr))
    {
      endptr++;
    }
    if ((endptr == arg) || (*endptr != '\0') ||
        (val < LED_BLINK_MIN_MS) || (val > LED_BLINK_MAX_MS))
    {
      uart_send_str("ERR: Blink period must be 50..10000 ms\r\n");
      return;
    }
    led_blink_period_ms = (uint32_t)val;
  }

  led_set_mode(LED_MODE_BLINK, now);
  (void)snprintf(uart_msg_buf, sizeof(uart_msg_buf), "OK: LED BLINK (%lu ms)\r\n",
                 (unsigned long)led_blink_period_ms);
  uart_send_str(uart_msg_buf);
}

static void cmd_execute(char *line, uint32_t now)
{
  char *start = line;
  while ((*start != '\0') && isspace((unsigned char)*start))
  {
    start++;
  }

  size_t len = strlen(start);
  while ((len > 0U) && isspace((unsigned char)start[len - 1U]))
  {
    start[--len] = '\0';
  }

  if (len == 0U)
  {
    return;
  }

  /* Lowercase copy for case-insensitive matching */
  size_t copy_len = (len < (sizeof(cmd_lower) - 1U)) ? len : (sizeof(cmd_lower) - 1U);
  for (size_t i = 0U; i < copy_len; i++)
  {
    cmd_lower[i] = (char)tolower((unsigned char)start[i]);
  }
  cmd_lower[copy_len] = '\0';

  if ((strcmp(cmd_lower, "help") == 0) || (strcmp(cmd_lower, "?") == 0))
  {
    cmd_print_help();
  }
  else if (strcmp(cmd_lower, "status") == 0)
  {
    cmd_print_status(now);
  }
  else if ((strcmp(cmd_lower, "led on") == 0) || (strcmp(cmd_lower, "on") == 0))
  {
    led_set_mode(LED_MODE_ON, now);
    uart_send_str("OK: LED ON\r\n");
  }
  else if ((strcmp(cmd_lower, "led off") == 0) || (strcmp(cmd_lower, "off") == 0))
  {
    led_set_mode(LED_MODE_OFF, now);
    uart_send_str("OK: LED OFF\r\n");
  }
  else if ((strcmp(cmd_lower, "led toggle") == 0) || (strcmp(cmd_lower, "toggle") == 0))
  {
    if (led_mode == LED_MODE_OFF)
    {
      led_set_mode(LED_MODE_ON, now);
      uart_send_str("OK: LED ON\r\n");
    }
    else
    {
      led_set_mode(LED_MODE_OFF, now);
      uart_send_str("OK: LED OFF\r\n");
    }
  }
  else if ((strcmp(cmd_lower, "led blink") == 0) || (strncmp(cmd_lower, "led blink ", 10U) == 0))
  {
    cmd_handle_blink(&cmd_lower[9], now);
  }
  else if ((strcmp(cmd_lower, "blink") == 0) || (strncmp(cmd_lower, "blink ", 6U) == 0))
  {
    cmd_handle_blink(&cmd_lower[5], now);
  }
  else
  {
    (void)snprintf(uart_msg_buf, sizeof(uart_msg_buf), "ERR: Unknown command '%s'. Type 'help'.\r\n", start);
    uart_send_str(uart_msg_buf);
  }
}

static void uart_process_rx(const uint8_t *data, uint16_t len, uint32_t now)
{
  for (uint16_t i = 0U; i < len; i++)
  {
    uint8_t ch = data[i];

    if (ch == '\r')
    {
      last_rx_cr = 1U;
      uart_send_str("\r\n");
      if (cmd_line_len > 0U)
      {
        cmd_line[cmd_line_len] = '\0';
        cmd_execute(cmd_line, now);
        cmd_line_len = 0U;
      }
      cli_print_prompt();
    }
    else if (ch == '\n')
    {
      if (last_rx_cr != 0U)
      {
        last_rx_cr = 0U;
        continue;
      }
      uart_send_str("\r\n");
      if (cmd_line_len > 0U)
      {
        cmd_line[cmd_line_len] = '\0';
        cmd_execute(cmd_line, now);
        cmd_line_len = 0U;
      }
      cli_print_prompt();
    }
    else
    {
      last_rx_cr = 0U;

      if ((ch == '\b') || (ch == 0x7FU))
      {
        if (cmd_line_len > 0U)
        {
          cmd_line_len--;
          uart_send_str("\b \b");
        }
      }
      else if (ch == 0x03U) /* Ctrl+C */
      {
        cmd_line_len = 0U;
        uart_send_str("^C\r\n");
        cli_print_prompt();
      }
      else if (ch == 0x15U) /* Ctrl+U: clear line */
      {
        while (cmd_line_len > 0U)
        {
          cmd_line_len--;
          uart_send_str("\b \b");
        }
      }
      else if ((ch >= 0x20U) && (ch < 0x7FU))
      {
        if (cmd_line_len < (CMD_BUFFER_SIZE - 1U))
        {
          cmd_line[cmd_line_len++] = (char)ch;
          uart_send_char(ch);
        }
      }
    }
  }
}

int main(void)
{
  if (mx_system_init() != SYSTEM_OK) Error_Handler();
  huart2 = mx_usart2_uart_init();
  if (huart2 == NULL) Error_Handler();

  if (HAL_UART_ReceiveToIdle_DMA(huart2, uart_rx_dma, RX_BUFFER_SIZE) != HAL_OK)
    Error_Handler();

  uart_send_str("\r\nC542 ready. Press B1 to toggle blink, or type 'help'.\r\n");
  cli_print_prompt();
  button_last_raw = (uint8_t)(HAL_GPIO_ReadPin(HAL_GPIOC, HAL_GPIO_PIN_13) == HAL_GPIO_PIN_SET);
  button_stable = button_last_raw;
  button_change_tick = HAL_GetTick();
  led_tick = HAL_GetTick();

  while (1)
  {
    uint32_t now = HAL_GetTick();
    uint8_t raw = (uint8_t)(HAL_GPIO_ReadPin(HAL_GPIOC, HAL_GPIO_PIN_13) == HAL_GPIO_PIN_SET);

    if (raw != button_last_raw)
    {
      button_last_raw = raw;
      button_change_tick = now;
    }
    if ((raw != button_stable) && ((now - button_change_tick) >= BUTTON_DEBOUNCE_MS))
    {
      button_stable = raw;
      if (button_stable != 0U)
      {
        if (led_mode == LED_MODE_BLINK)
        {
          led_set_mode(LED_MODE_OFF, now);
        }
        else
        {
          led_set_mode(LED_MODE_BLINK, now);
        }
      }
    }

    if ((led_mode == LED_MODE_BLINK) && ((now - led_tick) >= led_blink_period_ms))
    {
      led_tick = now;
      HAL_GPIO_TogglePin(HAL_GPIOA, HAL_GPIO_PIN_5);
    }

    if (uart_frame_ready != 0U)
    {
      uint16_t n = uart_rx_frame_len;
      if (n != 0U)
      {
        memcpy(uart_tx_frame, uart_rx_frame, n);
      }
      __DMB();
      uart_frame_ready = 0U;
      if (n != 0U)
      {
        uart_process_rx(uart_tx_frame, n, now);
      }
    }
  }
}

/* CubeC5 HAL2 reports the receive count and event type through this callback. */
void HAL_UART_RxCpltCallback(hal_uart_handle_t *huart, uint32_t size_byte,
                             hal_uart_rx_event_types_t rx_event)
{
  if ((huart != huart2) || ((rx_event != HAL_UART_RX_EVENT_IDLE) &&
                           (rx_event != HAL_UART_RX_EVENT_TC))) return;

  uint16_t end;
  uint16_t count;
  if (rx_event == HAL_UART_RX_EVENT_TC)
  {
    end = 0U;
    count = (uint16_t)(RX_BUFFER_SIZE - uart_rx_read_pos);
  }
  else
  {
    end = (uint16_t)(size_byte % RX_BUFFER_SIZE);
    count = (end >= uart_rx_read_pos)
          ? (uint16_t)(end - uart_rx_read_pos)
          : (uint16_t)(RX_BUFFER_SIZE - uart_rx_read_pos + end);
  }

  if ((count != 0U) && (uart_frame_ready == 0U))
  {
    uint16_t first = (count <= (RX_BUFFER_SIZE - uart_rx_read_pos))
                   ? count : (uint16_t)(RX_BUFFER_SIZE - uart_rx_read_pos);
    memcpy(uart_rx_frame, &uart_rx_dma[uart_rx_read_pos], first);
    if (count > first) memcpy(&uart_rx_frame[first], uart_rx_dma, count - first);
    uart_rx_frame_len = count;
    __DMB();
    uart_frame_ready = 1U;
  }
  uart_rx_read_pos = end;
}

void HAL_UART_ErrorCallback(hal_uart_handle_t *huart)
{
  if (huart == huart2)
  {
    /* HAL2 aborts DMA reception on UART errors; reset read cursor and restart. */
    uart_rx_read_pos = 0U;
    (void)HAL_UART_ReceiveToIdle_DMA(huart2, uart_rx_dma, RX_BUFFER_SIZE);
  }
}
