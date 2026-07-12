# Channel map validation — l4-board-io-24

Status: **template + firmware-computed expected values.** Physical / oscilloscope
columns are **not yet filled** — they must be completed on the bench with real
hardware and instruments (see AGENTS.md §24, plan Этап 9).

The expected decoder/address values below are produced by the single source of
truth `Channel_Map()` (`Core/Src/channel_map.c`) and are cross-checked by the
host test `tests/test_channel_map.c`.

## Mapping formula

```
physical 1..12  -> decoder LOW  (EN_LO=0, EN_HI=1), address = channel - 1
physical 13..24 -> decoder HIGH (EN_LO=1, EN_HI=0), address = channel - 13
valid address    : 0..11   (A3..A0)
```

## Expected values (firmware-computed)

| Channel | Decoder | EN_LO | EN_HI | A3 | A2 | A1 | A0 | Addr | Connector (fill) | Pulse OK (fill) | Neighbours quiet (fill) |
|---:|:--:|:--:|:--:|:--:|:--:|:--:|:--:|---:|:--|:--:|:--:|
| 1  | LO | 0 | 1 | 0 | 0 | 0 | 0 | 0  |  |  |  |
| 2  | LO | 0 | 1 | 0 | 0 | 0 | 1 | 1  |  |  |  |
| 3  | LO | 0 | 1 | 0 | 0 | 1 | 0 | 2  |  |  |  |
| 4  | LO | 0 | 1 | 0 | 0 | 1 | 1 | 3  |  |  |  |
| 5  | LO | 0 | 1 | 0 | 1 | 0 | 0 | 4  |  |  |  |
| 6  | LO | 0 | 1 | 0 | 1 | 0 | 1 | 5  |  |  |  |
| 7  | LO | 0 | 1 | 0 | 1 | 1 | 0 | 6  |  |  |  |
| 8  | LO | 0 | 1 | 0 | 1 | 1 | 1 | 7  |  |  |  |
| 9  | LO | 0 | 1 | 1 | 0 | 0 | 0 | 8  |  |  |  |
| 10 | LO | 0 | 1 | 1 | 0 | 0 | 1 | 9  |  |  |  |
| 11 | LO | 0 | 1 | 1 | 0 | 1 | 0 | 10 |  |  |  |
| 12 | LO | 0 | 1 | 1 | 0 | 1 | 1 | 11 |  |  |  |
| 13 | HI | 1 | 0 | 0 | 0 | 0 | 0 | 0  |  |  |  |
| 14 | HI | 1 | 0 | 0 | 0 | 0 | 1 | 1  |  |  |  |
| 15 | HI | 1 | 0 | 0 | 0 | 1 | 0 | 2  |  |  |  |
| 16 | HI | 1 | 0 | 0 | 0 | 1 | 1 | 3  |  |  |  |
| 17 | HI | 1 | 0 | 0 | 1 | 0 | 0 | 4  |  |  |  |
| 18 | HI | 1 | 0 | 0 | 1 | 0 | 1 | 5  |  |  |  |
| 19 | HI | 1 | 0 | 0 | 1 | 1 | 0 | 6  |  |  |  |
| 20 | HI | 1 | 0 | 0 | 1 | 1 | 1 | 7  |  |  |  |
| 21 | HI | 1 | 0 | 1 | 0 | 0 | 0 | 8  |  |  |  |
| 22 | HI | 1 | 0 | 1 | 0 | 0 | 1 | 9  |  |  |  |
| 23 | HI | 1 | 0 | 1 | 0 | 1 | 0 | 10 |  |  |  |
| 24 | HI | 1 | 0 | 1 | 0 | 1 | 1 | 11 |  |  |  |

## Invalid channels (must be rejected, outputs stay safe)

| Input | Expected result |
|---:|:--|
| 0   | rejected, `EN_LO=1 && EN_HI=1`, `MASTER_SW_EN=0` |
| 25  | rejected, `EN_LO=1 && EN_HI=1`, `MASTER_SW_EN=0` |
| 255 | rejected, `EN_LO=1 && EN_HI=1`, `MASTER_SW_EN=0` |

## Boundary / transition checks (fill on bench)

| Case | Observed | Notes |
|:--|:--:|:--|
| Channel 1 |  |  |
| Channel 12 |  |  |
| Channel 13 |  |  |
| Channel 24 |  |  |
| 12 → 13 transition |  | no `EN_LO=0 && EN_HI=0` overlap |
| 13 → 12 transition |  | no `EN_LO=0 && EN_HI=0` overlap |
| 1 → 24 transition |  |  |
| Repeated pulse same channel |  |  |
| break-before-make (scope) |  | expected ~`BREAK_BEFORE_MAKE_MS` |
| flyback blanking (scope) |  | expected ~`FLYBACK_BLANKING_MS` |
| hard timeout (TIM16) |  | expected ≤ `HARD_SAFETY_LIMIT_MS` |

## Host test result

- Test: `tests/test_channel_map.c` (pure `Channel_Map`, no HAL).
- Result: _record pass/fail and date here once executed on the host._

## Reset-window observation (SWD live read, 2026-07-11) — CORRECTED

An initial SWD read via an old ST-Link (which asserts NRST on connect, target
sense ~0.01 V) showed `EN_LO`(PA12)/`EN_HI`(PB4) reading low and all ODR = 0.
That reading is now treated as an **artifact** of reading the target while held
in reset / effectively unpowered, **not** the real hardware behaviour.

The schematic-confirmed pull network (see hardware-reference
`08c-mcu-STM32G071K8U6-actual-state.md`) is authoritative:

| Line | Reset pull |
|:--|:--|
| `EN_LO` | **1** (10 kΩ pull-up) |
| `EN_HI` | **1** (10 kΩ pull-up) |
| `TIC_CS` | 1 (10 kΩ) |
| `TEST_N` | 1 (10 kΩ) |
| `TIC INT_N` | 1 (10 kΩ) |
| `MASTER_SW_EN` (TPS1H100 IN) | 0 (100 kΩ) |
| `DIAG_EN` | 0 (100 kΩ) |
| `RS485_DE` | 0 (100 kΩ) |
| `BOOT0` | 0 (100 kΩ) |

So the board **does** hold both decoder enables high (decoders disabled) at
reset, and the master switch / diagnostics low. The firmware early safe-state
reinforces this; it is not the sole guarantee.

Running-state pin levels still require verification with a hot-plug-capable
probe (ST-Link/V3) or a scope/DMM; the CLI + old ST-Link cannot read the
running GPIO without resetting the core.

