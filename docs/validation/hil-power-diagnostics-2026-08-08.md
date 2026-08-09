# HIL power diagnostics telemetry — 2026-08-08

## Setup

Firmware build: `Debug/l4-board-io-24.elf` after HIL telemetry extension.

Connection:

- RS-485: `COM7`, `115200`, Modbus node address `1`.
- DIP visible factory/default position: `0000`.
- Firmware mapping: `dip_raw + 1`, therefore `0000 -> node address 1`.
- Channel 2: normal lock/solenoid connected.
- Channel 3: intentionally shorted solenoid; DI3 is closed and is expected to remain closed after output attempts.
- Other channels: disconnected.

Important firmware limitation at this test point:

- `MODBUS_CAPABILITIES = 0x0002`, so current-sense capability bit2 is still disabled.
- `CurrentSense_IsHardwareSupported()` still returns `false` for the old hardware assumption.
- Therefore official diagnostic verdicts remain `SENSOR_UNAVAILABLE` even when raw `SNS` telemetry is useful.

## DIP / address check

Observed over RS-485 discovery:

| Field | Value |
|---|---:|
| `node_addr` | `1` |
| `device_id` | `0x4C34` |
| `capabilities` | `0x0002` |

Conclusion: factory-visible DIP `0000` maps to protocol node address `1`, as implemented in `DipAddress_GetNodeAddress()`.

## Channel 2 — normal lock, 300 ms pulse

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 pulse-lock2 --pulse-ms 300
```

Result:

| Metric | Value |
|---|---:|
| `cmd_result` | `OK` |
| `actual_time_ms` | `300` |
| `current_peak_ma` | `3290` |
| `current_mean_ma` | `2911` |
| `current_stddev_ma` | `163` |
| `sample_count` | `148` |
| `raw_mean` | `2385` |
| `raw_stddev` | `136` |
| `raw_min` | `2135` |
| `raw_max` | `2696` |
| `raw_first` | `2243` |
| `raw_last` | `2422` |
| `raw_span` | `561` |
| `saturation_count` | `0` |
| `saturation_ratio` | `0.0` |
| `settle_skip_count` | `2` |

Interpretation:

- Long pulse telemetry is useful for PCB tuning.
- The ADC does not saturate with the channel-2 lock in this scenario.
- `raw_mean ~= 2385` and `raw_max ~= 2696` leave measurable headroom below full-scale (`4095`).

## Channel 2 — short diagnostic, 5 ms

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 diag-channel 2 --t-test-ms 5 --settle-s 0.8
```

Result:

| Metric | Value |
|---|---:|
| `diag_result_status` | `SENSOR_UNAVAILABLE` |
| `diag_result_i_measured_ma` | `2595` |
| `diag_result_flags` | `0` |
| `current_peak_ma` | `2595` |
| `current_mean_ma` | `2595` |
| `sample_count` | `1` |
| `raw_mean` | `2126` |
| `raw_min/raw_max` | `2126 / 2126` |
| `saturation_count` | `0` |
| `saturation_ratio` | `0.0` |
| `settle_skip_count` | `2` |

Interpretation:

- The 5 ms diagnostic pulse is sufficient to show current presence on channel 2.
- It is not sufficient for a detailed profile with the current polling ADC implementation: after 2 settle-skipped samples only 1 accepted sample remains.

## Channel 3 — shorted solenoid, DI closed, short diagnostic 5 ms

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 diag-channel 3 --t-test-ms 5 --settle-s 0.8
```

Result:

| Metric | Value |
|---|---:|
| `diag_result_status` | `SENSOR_UNAVAILABLE` |
| `diag_result_i_measured_ma` | `5000` |
| `diag_result_flags` | `4` (`DIAG_FLAG_SATURATED`) |
| `master_fault_flags` | `0` |
| `current_peak_ma` | `5000` |
| `current_mean_ma` | `5000` |
| `sample_count` | `1` |
| `raw_mean` | `4095` |
| `raw_min/raw_max` | `4095 / 4095` |
| `raw_first/raw_last` | `4095 / 4095` |
| `saturation_count` | `1` |
| `saturation_ratio` | `1.0` |
| `settle_skip_count` | `2` |

Interpretation:

- The shorted channel is clearly distinguishable in raw `SNS` telemetry: ADC full-scale (`4095`) and `saturation_ratio = 1.0`.
- No channel hard fault latched during this 5 ms test (`master_fault_flags = 0`).
- Official status is still `SENSOR_UNAVAILABLE` only because firmware current-sense support is intentionally disabled for the old hardware assumption.

## DI behavior

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 di
```

Observed:

| Field | Value |
|---|---|
| `active_di` | `[2, 3]` |
| `changed_di` | `[3]` |
| `state_mask_hex` | `0x000006` |
| `change_mask_hex` | `0x000004` |

Interpretation:

- DI3 is closed and remains closed after channel-3 diagnostic attempts, matching the intended stuck/short scenario.
- DI2 is also active in the current bench state.

## Lock-map sweep

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 lock-map --t-test-ms 5 --settle-s 2.0
```

Observed after adding the channel-3 short case:

| Field | Value |
|---|---|
| `present_mask_hex` | `0x000006` |
| `locks_connected` | `[2, 3]` |
| `fault_mask_hex` | `0x000000` |
| `locks_fault` | `[]` |

Interpretation:

- Presence detection sees channels 2 and 3 as current-drawing channels.
- Fault map does not mark channel 3 yet, because the official diagnostic status remains `SENSOR_UNAVAILABLE` and `Diagnostics_GetLockFaultMask()` currently only checks `DIAG_STATUS_OVERCURRENT`.
- This is a firmware classification limitation, not an ADC telemetry limitation: raw channel-3 telemetry is saturated and clearly fault-like.

## Conclusions for firmware

1. Enable current-sense support for the `1HC100Q` / `SNS` hardware variant:
   - `CurrentSense_IsHardwareSupported() -> true` for this board variant.
   - `MODBUS_CAPABILITIES` bit2 should be set (`0x0006` with current DI-event bit layout).
2. Reclassify saturated raw samples as `OVERCURRENT` / `SHORT-like` when current sense is enabled.
3. Update lock fault map to consider saturation/fault flags directly, or ensure saturated channel diagnostics become `DIAG_STATUS_OVERCURRENT`.
4. Keep the HIL raw telemetry registers: they are already useful for distinguishing normal channel 2 from shorted channel 3.
5. The 5 ms diagnostic window is useful for presence/fault screening but too short for a high-quality profile with polling ADC. Use 300 ms pulse telemetry or add timer/DMA ADC burst capture for detailed waveforms.

## Conclusions for next PCB tuning

- With the normal lock on channel 2, `raw_max ~= 2696`, so there is headroom below ADC full-scale.
- With the shorted channel 3, raw saturates at `4095`, which is useful for fault discrimination.
- Current `SNS` scaling is therefore informative for these two scenarios; more channels/loads should be sampled before changing `RCS`.
- If sub-10 ms diagnostics must classify more than presence/saturation, firmware needs faster ADC sampling (timer-triggered ADC + DMA) more than a PCB-only change.

---

## Post-fix retest: current-sense enabled for `1HC100Q` / `SNS`, 2026-08-08

Firmware changes applied after the first HIL run:

- `MODBUS_CAPABILITIES`: `0x0002 -> 0x0006` (current-sense bit2 enabled).
- `CurrentSense_IsHardwareSupported()`: `false -> true` for the current `1HC100Q`/SNS HIL variant.
- `CS_RCS_OHM`: `330 -> 1200`, matching the measured/declared SNS-to-GND resistor.
- Existing saturation classification path now reports saturated SNS as `DIAG_STATUS_OVERCURRENT`.

Build/flash:

- Built target: `Debug/l4-board-io-24.elf`.
- STM32CubeProgrammer download + verify: OK.
- RS-485 discovery after flash: `COM7`, `115200`, node `1`, `capabilities=0x0006`.

### Channel 2 — normal lock, short diagnostic 5 ms after fix

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 diag-channel 2 --t-test-ms 5 --settle-s 0.8
```

Observed:

| Metric | Value |
|---|---:|
| `diag_result_status` | `NOT_CALIBRATED` |
| `diag_result_i_measured_ma` | `711` |
| `diag_result_flags` | `0` |
| `raw_mean` | `2120` |
| `raw_min/raw_max` | `2120 / 2120` |
| `saturation_count` | `0` |
| `saturation_ratio` | `0.0` |
| `sample_count` | `1` |

Interpretation:

- This is now a real current-sense verdict path, not `SENSOR_UNAVAILABLE`.
- The channel is current-present and non-saturated.
- Status is `NOT_CALIBRATED` because no per-channel baseline has been stored yet.

### Channel 3 — shorted solenoid, short diagnostic 5 ms after fix

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 diag-channel 3 --t-test-ms 5 --settle-s 0.8
```

Observed:

| Metric | Value |
|---|---:|
| `diag_result_status` | `OVERCURRENT` |
| `diag_result_i_measured_ma` | `1375` |
| `diag_result_flags` | `4` (`DIAG_FLAG_SATURATED`) |
| `raw_mean` | `4095` |
| `raw_min/raw_max` | `4095 / 4095` |
| `raw_first/raw_last` | `4095 / 4095` |
| `saturation_count` | `1` |
| `saturation_ratio` | `1.0` |
| `master_fault_flags` | `0` |
| `sample_count` | `1` |

Interpretation:

- Shorted channel 3 is now officially classified as `OVERCURRENT`.
- Raw SNS is pinned at ADC full-scale; this is the primary evidence.
- No latched master fault was created by the bounded 5 ms diagnostic pulse.

### DI after channel 3 attempts

Observed:

| Field | Value |
|---|---|
| `active_di` | `[2, 3]` |
| `changed_di` | `[]` |
| `state_mask_hex` | `0x000006` |

Interpretation: DI3 remains closed/stuck as expected for this fault scenario.

### Lock-map sweep after fix

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 lock-map --t-test-ms 5 --settle-s 2.0
```

Observed:

| Field | Value |
|---|---|
| `present_mask_hex` | `0x000006` |
| `locks_connected` | `[2, 3]` |
| `fault_mask_hex` | `0x000004` |
| `locks_fault` | `[3]` |

Interpretation:

- Channel 2: present, not fault.
- Channel 3: present and fault.
- Other channels: absent/open/disconnected in this bench setup.

### Channel 2 — normal lock, 300 ms pulse after RCS update

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 pulse-lock2 --pulse-ms 300
```

Observed:

| Metric | Value |
|---|---:|
| `cmd_result` | `OK` |
| `actual_time_ms` | `300` |
| `current_peak_ma` | `867` |
| `current_mean_ma` | `776` |
| `current_stddev_ma` | `48` |
| `sample_count` | `148` |
| `raw_mean` | `2314` |
| `raw_stddev` | `129` |
| `raw_min/raw_max` | `1975 / 2583` |
| `raw_span` | `608` |
| `saturation_count` | `0` |
| `saturation_ratio` | `0.0` |

Interpretation:

- Long-pulse raw telemetry remains stable and useful after the RCS constant update.
- mA values are lower because `CS_RCS_OHM` now matches the 1.2 kOhm SNS resistor.
- Raw ADC metrics should remain the primary tuning evidence until the exact SNS transfer ratio is confirmed.

## Final state matrix from this HIL session

| Channel state | Observed example | Expected telemetry / protocol state |
|---|---|---|
| Disconnected / open load | Channels other than 2/3 in sweep | Not in `locks_connected`; should classify `OPEN` when individually tested with current-sense enabled |
| Normal lock/solenoid | Channel 2 | Current present, raw below saturation, `NOT_CALIBRATED` until baseline exists; no fault bit |
| Shorted solenoid / overcurrent-like | Channel 3 | Raw ADC full-scale (`4095`), `DIAG_FLAG_SATURATED`, `OVERCURRENT`, included in `locks_fault` |
| DI stuck/closed after attempt | DI3 | `active_di` contains `3`; remains closed after channel-3 attempts |
| Normal DI active in bench state | DI2 | `active_di` contains `2` |

Next firmware improvements:

1. Add persistent or runtime per-channel baseline calibration so normal channel 2 can become `OK` instead of `NOT_CALIBRATED`.
2. Add explicit host command/report for per-channel `OPEN` single tests to document disconnected-channel telemetry without relying only on sweep masks.
3. For sub-10 ms pulse shape analysis, replace polling ADC with timer-triggered ADC + DMA burst capture.

---

## Post-fix retest: immediate cutoff on saturated `SNS`, 2026-08-08

Motivation: with a shorted solenoid on channel 3, a 5 ms diagnostic pulse was
audibly clicking even though the lock did not actuate. The desired behavior is
to stop energizing the channel as soon as fault-level/saturated `SNS` is
observed, i.e. not longer than the time needed to detect saturation.

Firmware change:

- `CurrentSense_ActivePulseIsFaultLevel()` exposes active-pulse saturation.
- `Channel_Task()` calls `BeginFlyback()` immediately after `CurrentSense_Sample()`
  observes saturation.
- `CurrentSense_Sample()` now records a saturated raw ADC sample even during
  the settle-skip window, so a short can cut off on the first saturated sample
  instead of waiting for `CS_SETTLE_SAMPLES_TO_SKIP` non-fault samples.

Build/flash:

- Built target: `Debug/l4-board-io-24.elf`, `text=49848`, `bss=7872`.
- STM32CubeProgrammer download + verify: OK.
- RS-485 after flash: node `1` on `COM7 @ 115200`, `CAPABILITIES=0x0006`.

### Channel 3 short, 5 ms request, after immediate cutoff

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 diag-channel 3 --t-test-ms 5 --settle-s 0.8
```

Observed:

| Metric | Value |
|---|---:|
| `diag_result_status` | `OVERCURRENT` |
| `diag_result_flags` | `4` (`DIAG_FLAG_SATURATED`) |
| `diag_result_i_measured_ma` | `1375` |
| `raw_mean` | `4095` |
| `raw_min/raw_max` | `4095 / 4095` |
| `saturation_count` | `1` |
| `saturation_ratio` | `1.0` |
| `settle_skip_count` | `0` |
| `sample_count` | `1` |
| `master_fault_flags` | `0` |

Interpretation:

- Channel 3 remains correctly classified as `OVERCURRENT`.
- `settle_skip_count=0` confirms the saturated sample was not discarded as a
  settle transient; the channel was eligible for cutoff immediately after the
  first saturated ADC conversion.
- No master fault latched during the short diagnostic pulse.

### Channel 2 normal, 5 ms request, after immediate cutoff

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 diag-channel 2 --t-test-ms 5 --settle-s 0.8
```

Observed:

| Metric | Value |
|---|---:|
| `diag_result_status` | `NOT_CALIBRATED` |
| `diag_result_flags` | `0` |
| `diag_result_i_measured_ma` | `756` |
| `raw_mean` | `2253` |
| `saturation_count` | `0` |
| `saturation_ratio` | `0.0` |
| `settle_skip_count` | `2` |
| `sample_count` | `1` |

Interpretation:

- Normal channel behavior is unchanged: non-saturated channel 2 is not cut off
  early by the saturation path and remains `NOT_CALIBRATED` until a baseline is
  stored.

### Lock-map after immediate cutoff

Observed:

| Field | Value |
|---|---|
| `locks_connected` | `[2, 3]` |
| `locks_fault` | `[3]` |
| `present_mask_hex` | `0x000006` |
| `fault_mask_hex` | `0x000004` |

Conclusion: immediate cutoff reduces energy into the shorted channel while
preserving the diagnostic result: channel 2 is present/non-fault, channel 3 is
present/fault.

Note: the current diagnostic telemetry is polling-based and only reports one
post-settle sample in a 5 ms window. For exact energized-time measurement or
front-shape analysis, add timer-triggered ADC + DMA and/or a dedicated pulse
duration counter.

---

## Post-fix retest: 1 ms boundary polling, no settle-skip, 2026-08-08

Motivation: even the previous short diagnostic could still produce an audible
click. For boundary detection (no solenoid / normal solenoid / shorted
solenoid + DI open/close) a single first ADC sample is enough if it is not
discarded. Firmware was changed to:

- `DIAG_T_TEST_DEFAULT_MS = 1`.
- `CS_SETTLE_SAMPLES_TO_SKIP = 0`.
- Keep immediate saturated-SNS cutoff.
- Host tool defaults `diag-channel` and `lock-map` to 1 ms.
- Add `poll-boundary` host command for repeated ultra-short channel polling.

Build/flash:

- Build OK, `text=49848`, `bss=7872`.
- Flash + verify OK.
- RS-485 OK: `COM7 @ 115200`, node `1`, `CAPABILITIES=0x0006`.

### Single-channel 1 ms probes

| Channel | Bench state | Result | Raw/current evidence | DI |
|---:|---|---|---|---|
| 2 | normal solenoid | `NOT_CALIBRATED` | `raw_mean=1827`, `Imean=613 mA`, `sample_count=1`, no saturation | closed |
| 3 | shorted solenoid | `OVERCURRENT` | `raw_mean=4095`, `saturation_ratio=1.0`, `DIAG_FLAG_SATURATED` | closed |
| 4 | no solenoid/open | `OPEN` | `raw_mean=1`, `Imean=0 mA`, `sample_count=1` | open |

The earlier `INTERNAL_ERROR` on normal channel 2 with a 1 ms pulse was caused
by `CS_SETTLE_SAMPLES_TO_SKIP=2`: the only non-saturated sample was discarded.
With `CS_SETTLE_SAMPLES_TO_SKIP=0`, the 1 ms pulse produces usable telemetry
for open, normal and short states.

### Polling boundary scan, channels 1..4, 2 repeats

Command:

```powershell
python tools/controller_rs485_test.py --port COM7 --baud 115200 --address 1 poll-boundary --start-channel 1 --end-channel 4 --repeats 2 --t-test-ms 1 --settle-s 0.08 --gap-s 0.02
```

Human summary:

```text
Boundary polling: ch1=OPEN_NO_SOLENOID/DI=O, ch2=SOLENOID_PRESENT/DI=C, ch3=SHORT_OR_OVERCURRENT/DI=C, ch4=OPEN_NO_SOLENOID/DI=O
```

Final summaries:

| Channel | `load_state` | `di_closed` | `raw_mean` | `current_ma` | `saturation_ratio` |
|---:|---|---:|---:|---:|---:|
| 1 | `OPEN_NO_SOLENOID` | false | 3 | 0 | 0.0 |
| 2 | `SOLENOID_PRESENT` | true | 2166 | 727 | 0.0 |
| 3 | `SHORT_OR_OVERCURRENT` | true | 4095 | 1375 | 1.0 |
| 4 | `OPEN_NO_SOLENOID` | false | 3 | 0 | 0.0 |

### 1 ms lock-map sweep

Observed:

| Field | Value |
|---|---|
| `locks_connected` | `[2, 3]` |
| `locks_fault` | `[3]` |
| `present_mask_hex` | `0x000006` |
| `fault_mask_hex` | `0x000004` |

Conclusion:

- 1 ms polling is sufficient to identify the three tested electrical states:
  open/no-solenoid, normal solenoid, short/overcurrent.
- DI state can be combined with current classification to distinguish e.g.
  `SOLENOID_PRESENT + DI=CLOSED` vs `OPEN_NO_SOLENOID + DI=OPEN`.
- For audible-click reduction, the practical firmware default is now the
  shortest polling-compatible pulse. Further reduction below 1 ms requires a
  timer-triggered ADC/DMA or hardware comparator/interrupt path because the
  main loop currently samples at millisecond granularity.
