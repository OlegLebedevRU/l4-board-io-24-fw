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
- `EN/WAKE` (PA8) is **active-LOW** on this board, confirmed on hardware
  (HIL bring-up): driving it HIGH left the device completely unresponsive
  (every SPI transaction read back an all-zero frame failing the odd-parity
  check, i.e. no answer at all); driving it LOW produced immediate,
  odd-parity-valid responses. Do not revert to active-high without
  re-verifying on a scope/hardware.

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

## DI polarity (switch-to-GND, implemented)
Board wiring (`06-digital-inputs.md`): field switch closes IN*x* to GND;
service LED lights when the contact is **closed**. With `CS_SELECT=0`
(current source, CSO) the raw `IN_STAT_COMP` bit reads:
- `0` when the switch is **closed** (INx pulled near GND, below `THRES_COMP`);
- `1` when the switch is **open** (INx pulled toward `VS` by the wetting
  current source, above `THRES_COMP`).

`Tic_ReadInputs()` inverts this once at the driver boundary so its output
(and everything built on top of it — `di_service.c`, the Modbus DI
registers) uses the board's logical convention: **bit=1 means DI active /
contact closed / LED lit**. No other module re-derives or re-inverts
polarity.

## Bring-up sequence (continuous mode)
1. Wait ≥ 45 µs after VDD valid (`tINITIATION`) before first SPI.
2. READ `DEVICE_ID`; require MAJOR == 0x12.
3. WRITE `CONFIG.RESET=1` (software reset); wait; READ `INT_STAT` to clear POR.
4. WRITE `IN_EN` = 0xFFFFFF (enable all 24 inputs).
5. Switch-to-GND analog front-end (implemented in `Tic_Configure()`,
   §10.2.2 design example), written while `TRIGGER=0`:
   - `CS_SELECT = 0x000000` — all 24 inputs = current source (CSO), required
     for switch-to-GND.
   - `WC_CFG0 = 0x924924`, `WC_CFG1 = 0x124924` — 10 mA (typ.) wetting
     current on every input group (code `0x4` per 3-bit field), auto-scale
     to 2 mA on steady closure left **enabled** (datasheet reset default,
     `AUTO_SCALE_DIS_CSO/CSI` = 0).
   - `THRES_COMP = 0x000000` — 2 V comparator threshold (reset default);
     adequate because a closed contact sits near GND and an open contact is
     pulled toward `VS` by the wetting current, both well clear of 2 V.
   - `Tic_VerifyConfiguration()` reads all four registers back and fails
     configuration if any write did not stick.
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
- DI numbering: HIL smoke test (DI2/`LOCK_TEST_CHANNEL` closed contact read
  back as the sole active DI bit) is consistent with the assumed physical
  DI N ↔ `IN(N-1)` mapping, but a full 1..24 walk has not been done yet.
- Debounce/chatter filtering above the raw TIC snapshot (see `06-digital-inputs.md`).
