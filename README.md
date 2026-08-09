# l4-board-io-24 firmware

Firmware for an STM32G071K8U6 controller with 24 pulse outputs, 24 digital
inputs, current-sense protection, and RS-485/Modbus RTU. The controller always
starts with all power outputs disabled.

## Documentation

- [Руководство разработчика](docs/developer-guide-ru.md) — RS-485/Modbus RTU,
  адресация, реализованные регистры, открытие канала, polling DI и диагностика.
- [Руководство пользователя](docs/user-guide-ru.md) — подключение соленоидов,
  датчиков, RS-485, режимы DIP/TEST/LED и ввод в эксплуатацию.
- [Назначение и преимущества продукта](docs/product-overview-ru.md) —
  применение в постаматах, locker-системах и шкафах с множеством ячеек.

## Operating instructions

### DIP selector

`DIP_ADDR3..0` is read at startup. A closed DIP switch represents logical `1`
(active-low board wiring). The selected four-bit value has two meanings:

| DIP value | Operating mode | RS-485 / Modbus | TEST button action |
|---:|---|---|---|
| `0000` | Local functional mode | Disabled: the controller does not initialise the RS-485 transport and sends no Modbus traffic. | Starts one sequential functional pass through channels 1…24. Each channel receives one normal `LOCK_PULSE_MS` opening pulse (currently 300 ms). |
| `0001`…`1111` | Network mode | Modbus RTU slave address is exactly the DIP value (`1`…`15`), with **no `+1` offset**. | Starts one short diagnostic sweep through channels 1…24. It does not issue normal opening pulses. |

One debounced press starts at most one operation. Holding the button does not
repeat it; release it and press again for a new operation. A press while a
local pass or diagnostic sweep is already running is ignored.

> **Important:** Set DIP switches only while the controller is reset or
> unpowered. During operation firmware checks the selector continuously. Once
> a different stable value is detected it is **not** adopted live: the active
> pulse is safely aborted through its normal shutdown sequence, queued local
> and diagnostic pulses are cancelled, Modbus polling stops, and a manual reset
> is required. Restore/choose the intended DIP value and reset or power-cycle
> the controller.

### LED indications

`LED_STATUS` and `LED_ERROR` are active-high on the current board revision.

| Indication | Meaning |
|---|---|
| Both LEDs flash together five times at boot | Startup indication after the output safe-state has been asserted. |
| `LED_STATUS` heartbeat while idle | Firmware main loop is running. |
| `LED_STATUS` continuously on during `MASTER_SW_EN` pulse | A channel is energised. In local mode this occurs only during the TEST-initiated channel pass. |
| `LED_ERROR` steady on | Error condition, including unavailable/untrusted TIC SPI digital-input monitor, watchdog reset history, output state-machine fault, or unavailable RS-485 transport in network mode. |
| `LED_ERROR` fast blink | Current-sense detected a fault-level (short/overcurrent) condition on at least one channel since boot. This has priority over steady errors. Reset after eliminating the fault. |
| Both LEDs fast blink together | DIP value changed after startup; no further operation is allowed until manual reset. |

## Output safety

Public channel numbering is physical `1..24`. The output driver never enables
both decoders simultaneously. Every pulse uses break-before-make, has an
independent TIM16 hard timeout, and is shut down in the order channel off,
flyback blanking, master switch off, diagnostics off. A current-sense
fault-level sample ends the energised portion of the pulse early and is retained
for `LED_ERROR` reporting until reset.

## Hardware validation required

Before connecting production locks, validate on the actual board: DIP polarity,
all 24 output mappings, normal and diagnostic pulse durations, safe shutdown
order, TEST button debounce, Modbus addresses `1..15`, local-mode RS-485
silence, SPI error indication, DIP-change lockout, and short-circuit response.
