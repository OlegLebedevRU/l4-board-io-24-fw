# TIC10024-Q1 SPI contract (firmware)

Source: `docs/hardware-reference/l4-board-io-24/datasheets/tic10024-q1.pdf`
(SCPS268A). This is the authoritative, datasheet-derived contract used by
`Core/Src/tic10x24.c`. Do not change values here without re-checking the PDF.

## Bus / electrical
- 4-wire SPI: `CS` (PA4), `SCLK` (PA5), `SI/MOSI` (PA7), `SO/MISO` (PA6).
- Max SCLK: **4 MHz**. (We run well below this.)
- `CS` idles high (external 10 kΩ pull-up on the board). `SCLK` must be **low**
  on every `CS` edge.
- `INT_N` (PA11) active-low; released on the **CS rising edge** of a READ to
  `INT_STAT`. Base EXTI edge = **falling**.

## SPI mode
- SI is latched by the device on the **falling** edge of SCLK.
- SO changes on the **rising** edge and is valid to sample on the **falling** edge.
- SCLK idles low.
- ⇒ STM32 master: **CPOL=0, CPHA=1 (SPI mode 1)** → `CLKPolarity=LOW`,
  `CLKPhase=SPI_PHASE_2EDGE`.
- Word size: **exactly 32 bits per transaction**, **MSB first**. The device
  latches data only if exactly 32 SCLK pulses occur during `CS` low; otherwise
  `SPI_FAIL` is set. We transfer 4 × 8-bit bytes in a single `CS`-low burst
  (`SPI_DATASIZE_8BIT`). The old bring-up `SPI_DATASIZE_4BIT` was wrong and is
  removed.

## Frame format (32 bits)
```
bit31        : R/W    (0 = READ, 1 = WRITE)
bit30..bit25 : 6-bit register address
bit24..bit1  : 24-bit data (READ: ignored on SI; WRITE: data to write)
bit0         : PAR    (odd parity over bits 31..1)
```
- Odd parity: `XOR(bit31..bit1) XOR PAR == 1`.
- On SO the device always returns: bits31..25 = status flags
  (`POR, SPI_FAIL, PRTY_FAIL, SSC, RES, TEMP, OI`), bits24..1 = register data,
  bit0 = parity.

## Register map (subset used)
| Addr | Type | Reset  | Name          | Notes |
|------|------|--------|---------------|-------|
| 0x01 | R    | 0x0120 | DEVICE_ID     | MAJOR=0x12 (bits10..4), MINOR=0 (bits3..0) |
| 0x02 | RC   | 0x0001 | INT_STAT      | read-to-clear; releases INT on CS rising |
| 0x03 | R    | 0xFFFF | CRC           | CCITT-16 result of config regs |
| 0x04 | R    | 0x0000 | IN_STAT_MISC  | UV/OV/TW/TSD status |
| 0x05 | R    | 0x0000 | IN_STAT_COMP  | INC_23..INC_0 = IN23..IN0 (1 = above threshold) |
| 0x1A | R/W  | 0x0000 | CONFIG        | TRIGGER b11, POLL_EN b10, CRC_T b9, INT_CONFIG b12, RESET b0 |
| 0x1B | R/W  | 0x0000 | IN_EN         | IN_EN_23..IN_EN_0 (1 = channel enabled) |
| 0x1C | R/W  | 0x0000 | CS_SELECT     | current source/sink select |
| 0x1D | R/W  | 0x0000 | WC_CFG0       | wetting current (per group) |
| 0x1E | R/W  | 0x0000 | WC_CFG1       | wetting current (per group) |
| 0x21 | R/W  | 0x0000 | THRES_COMP    | comparator threshold |
| 0x24 | R/W  | 0x0000 | INT_EN_CFG0   | global interrupt enables |

CRC is computed by the device over **0x1A…0x24** when `CRC_T` (CONFIG b9) is set;
result appears in `CRC` (0x03) and `CRC_CALC` (INT_STAT b8) is flagged.

## DI numbering
Physical DI **1..24** ↔ TIC **IN0..IN23** ↔ `IN_STAT_COMP` bit **(DI-1)**.
Final numbering must be confirmed on hardware during DI bring-up (PR8).

## Bring-up sequence (continuous mode)
1. Wait ≥ 45 µs after VDD valid (`tINITIATION`) before first SPI.
2. READ `DEVICE_ID`; require MAJOR == 0x12.
3. WRITE `CONFIG.RESET=1` (software reset); wait; READ `INT_STAT` to clear POR.
4. WRITE `IN_EN` = 0xFFFFFF (enable all 24 inputs).
5. (HW bring-up) set `CS_SELECT`, `WC_CFG0/1`, `THRES_COMP` for switch-to-GND.
6. WRITE `CONFIG`: POLL_EN=0 (continuous), INT_CONFIG=0 (static), TRIGGER=1.
7. Wait `tSTARTUP` (200–400 µs); first `INT_N` asserts after first detect cycle.
8. READ `IN_STAT_COMP` for the 24-bit snapshot; READ `INT_STAT` to clear/release INT.

## Error handling
- Every SI word must be 32 bits or `SPI_FAIL` is flagged.
- Odd-parity error on SI ⇒ device discards data, sets `PRTY_FAIL`, asserts INT.
- Status flags returned on **every** SO word; check `POR/SPI_FAIL/PRTY_FAIL`.
- On CRC mismatch or repeated parity/SPI failure: retry limited times, then fault.

## Open items (hardware bring-up, not yet done)
- CS setup/hold timing with hardware NSS must be scope-verified.
- Wetting current / threshold / CS_SELECT values for switch-to-GND.
- Final DI numbering confirmation.
