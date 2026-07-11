# l4-board-io-24: minimal bring-up firmware

This first firmware revision is a polling-only STM32Cube HAL application for the STM32G071K8U6. It does not use FreeRTOS, RS-485/Modbus, TIC SPI, ADC diagnostics, or event logging.

## Behaviour

1. GPIO output latches are initialized to a safe state before their output mode is enabled: both decoder enables inactive, `MASTER_SW_EN=0`, `DIAG_EN=0`, and address `0`.
2. `LED_STATUS` and `LED_ERROR` turn on together for 150 ms, turn off, then wait 100 ms.
3. After a debounced `TEST_N` press, physical channel 2 receives one 300 ms pulse.
4. A further pulse is inhibited until `TEST_N` has been debounced as released.

## Channel numbering and safety

The public interface accepts physical channel numbers 1 through 24. For channel 2, `decoder_address = 2 - 1 = 1`, so `A0=1`, `A1=A2=A3=0`; only `EN_LO` is asserted low and `EN_HI` remains high.

`Channel_Select()` first disables both decoders, writes the address, and enables exactly one decoder. `Channel_DisableAll()` only writes decoder enables high. There is no path that writes both enables low.

Pulse shutdown order is channel disable, 5 ms flyback blanking, then master-switch disable. `Outputs_ForceSafeState()` always leaves both decoders disabled, `MASTER_SW_EN=0`, and `DIAG_EN=0`. Requested durations are limited to 700 ms.

## LED polarity

`LED_STATUS_ACTIVE_LEVEL` and `LED_ERROR_ACTIVE_LEVEL` are `GPIO_PIN_SET` (active-high). This is based on the local `.ioc` / generated GPIO setup, which configures PB8/PB9 as push-pull outputs with reset (low) initial levels. Change the two macros in `Core/Inc/board_led.h` if hardware validation shows a different polarity.

## Hardware validation

No physical board or measurement equipment was available while preparing this firmware. Validate startup LEDs, the channel-2 address lines, the 300 ms `MASTER_SW_EN` pulse, the 5 ms flyback interval, and long button-hold behaviour with a safe load before connecting a lock.
