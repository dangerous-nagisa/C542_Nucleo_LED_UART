# NUCLEO-C542RC LED / button / UART DMA example

STM32C542RCT6, STM32Cube C5 HAL2 codebase. The `.ioc` file is the CubeMX configuration entry.

- LD2: PA5, supports `OFF`, `ON`, and `BLINK` (default 500 ms, configurable 50..10000 ms).
- B1: PC13 (active high with pull-down); each debounced press toggles blinking on/off.
- USART2: PA2 TX / PA3 RX, 115200 8-N-1 (ST-LINK VCP on the board).
- Receive: USART2 RX via LPDMA1 channel 0, circular linked-list DMA plus UART IDLE event.
- Serial terminal CLI (`c542> ` prompt, character echo, Backspace, `Ctrl+C`, `Ctrl+U`, case-insensitive, CR/LF):
  - `led on` / `on`
  - `led off` / `off`
  - `led toggle` / `toggle`
  - `led blink [ms]` / `blink [ms]`
  - `status`
  - `help` / `?`

Configure/build with `cube cmake --preset debug_GCC_NUCLEO-C542RC` and `cube cmake --build --preset debug_GCC_NUCLEO-C542RC` (or via the STM32CubeIDE for VS Code extension).
