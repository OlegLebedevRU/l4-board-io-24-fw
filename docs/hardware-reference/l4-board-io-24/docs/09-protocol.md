# 09. Протокол обмена поверх RS-485

**TL;DR:** протокол совместим с Modbus RTU по формату кадра, CRC16 и таймингам T1.5/T3.5. Основные операции маппятся на стандартные функции чтения/записи регистров, а специфическая логика платы (импульсы канала, журнал DI, диагностика) описывается картой регистров.

См. также: [12. Диагностика: силовые линии, входы, верификация открытия](./12-diagnostics.md).

## Общий формат кадра

```text
[Addr][Func][Data...][CRC16-LSB][CRC16-MSB]
```

- `Addr`: адрес узла `1…16`.
- `Func`: код функции Modbus.
- `CRC16`: Modbus polynomial `0xA001`, младший байт первым.
- UART: `8N1`.

## Тайминги

| Параметр | Требование |
|---|---|
| Межсимвольный интервал `T1.5` | не более 1.5 символов внутри кадра |
| Пауза между кадрами `T3.5` | не менее 3.5 символов |
| Рекомендуемая базовая скорость | 115200 бод |
| Поддерживаемые скорости | 9600 / 19200 / 38400 / 57600 / 115200 |

Для скоростей 19200 бод и выше допустимо фиксировать минимальную паузу между кадрами по правилам Modbus RTU, но проще соблюдать эквивалент `T3.5` на всех скоростях.

## Коды функций

| Func | Назначение |
|---|---|
| `0x03` | Read Holding Registers |
| `0x04` | Read Input Registers |
| `0x06` | Write Single Register |
| `0x10` | Write Multiple Registers |
| `0x2B/0x0E` | Read Device Identification / discovery |

## Модель регистров

### 0x0000…0x001F — Device info и статус узла

| Адрес | R/W | Имя | Описание |
|---|---|---|---|
| 0x0000 | R | DEVICE_ID | `0x4C34` (`"L4"`) |
| 0x0001 | R | HW_VERSION | `major<<8 | minor` |
| 0x0002 | R | FW_VERSION | `major<<8 | minor` |
| 0x0003 | R | PROTOCOL_VERSION | версия протокола |
| 0x0004 | R | SERIAL_HI | старшие 16 бит серийного номера |
| 0x0005 | R | SERIAL_LO | младшие 16 бит серийного номера |
| 0x0006 | R | NODE_ADDR | текущий адрес 1…16 |
| 0x0007 | R | CHANNEL_COUNT | всегда `24` |
| 0x0008 | R | DI_COUNT | всегда `24` |
| 0x0009 | R | CAPABILITIES | bit0=double pulse, bit1=DI events, bit2=current sense. Для текущего HIL-варианта `1HC100Q`/`SNS` bit2 установлен (`CAPABILITIES=0x0006`): raw `SNS` telemetry доступна, насыщение ADC классифицируется как `OVERCURRENT` |
| 0x000A | R | UPTIME_HI | старшие 16 бит uptime, с |
| 0x000B | R | UPTIME_LO | младшие 16 бит uptime, с |
| 0x000C | R | STATUS_FLAGS | сводный статус узла |
| 0x000D | R | ACTIVE_CHANNEL | `0` если нет активного канала |
| 0x000E | R | LAST_ERROR | последний код ошибки |
| 0x000F | R | TIC_CONFIG_FAIL_STAGE | `0` = TIC10024-Q1 bring-up OK; non-zero = last failed step in `Tic_Configure()`/`Tic_VerifyConfiguration()` (see `tic10x24.c` for the code table); bring-up diagnostics aid, not a stable protocol contract |

`STATUS_FLAGS`:

| Бит | Значение |
|---|---|
| 0 | master switch enabled |
| 1 | pulse in progress |
| 2 | DI event overflow |
| 3 | DI verify warning latched |
| 4 | master switch fault latched |
| 5 | config dirty |
| 6 | DI fault (TIC10024-Q1 not configured / DI snapshot untrusted) |
| 7 | channel out_of_service present |
| 8..15 | резерв |

### 0x0100…0x011F — Управление импульсом канала

| Адрес | R/W | Имя | Ед. | Описание |
|---|---|---|---|---|
| 0x0100 | RW | CMD_CHANNEL | index | Канал 1…24 |
| 0x0101 | RW | CMD_PULSE_MS | ms | Длительность первого импульса |
| 0x0102 | RW | CMD_PULSE2_MS | ms | Длительность второго импульса, `0` = один импульс |
| 0x0103 | RW | CMD_GAP_MS | ms | Пауза между импульсами |
| 0x0104 | RW | CMD_OPTIONS | bitfield | bit0=start, bit1=abort, bit2=use defaults, bit3=verify |
| 0x0105 | R | CMD_SEQ | count | Последовательный номер последней принятой команды |
| 0x0106 | R | CMD_RESULT | code | 0=ok, 1=busy, 2=bad channel, 3=fault |
| 0x0107 | RW | DEFAULT_PULSE_MS | ms | Значение по умолчанию |
| 0x0108 | RW | DEFAULT_PULSE2_MS | ms | Значение по умолчанию для double pulse |
| 0x0109 | RW | DEFAULT_GAP_MS | ms | Пауза по умолчанию |
| 0x010A | RW | MAX_PULSE_MS | ms | Ограничение сверху, защита от некорректной команды |
| 0x010B | RW | MIN_BREAK_MS | ms | break-before-make |
| 0x010C | R | LAST_PULSE_CURRENT | mA/LSB | пик по SNS за последний импульс |
| 0x010D | R | LAST_PULSE_TIME | ms | фактическая длительность |
| 0x010E | R | LAST_PULSE_FLAGS | bitfield | завершение, fault, abort |
| 0x010F | R | LAST_PULSE_SAMPLE_COUNT | count | число принятых ADC-отсчётов после settle-skip |
| 0x0110 | R | LAST_PULSE_I_MEAN_MA | mA | средний ток на полке последнего импульса |
| 0x0111 | R | LAST_PULSE_I_STDDEV_MA | mA | стандартное отклонение тока на полке |
| 0x0112 | R | LAST_PULSE_I_MINMAX_MA | packed | `I_min`/`I_max` в одном регистре |
| 0x0113 | R | LAST_PULSE_DI_LATENCY_MS | ms | задержка DI-события; `0xFFFF` = не получено |
| 0x0114 | R | LAST_PULSE_DI_EXPECTED_STATE | bitfield | ожидаемое состояние привязанного DI |
| 0x0115 | R | LAST_PULSE_VERIFY_FLAGS | bitfield | результат верификации `Open + verify` |
| 0x0116 | R | LAST_PULSE_DI_SEQ | count | `seq` DI-события, связанного с импульсом |
| 0x0117 | R | LAST_PULSE_RAW_MEAN | ADC code | среднее сырого `SNS` за принятые отсчёты |
| 0x0118 | R | LAST_PULSE_RAW_STDDEV | ADC code | stddev сырого `SNS` |
| 0x0119 | R | LAST_PULSE_RAW_MIN | ADC code | минимум сырого `SNS` |
| 0x011A | R | LAST_PULSE_RAW_MAX | ADC code | максимум сырого `SNS` |
| 0x011B | R | LAST_PULSE_RAW_FIRST | ADC code | первый принятый raw-отсчёт после settle-skip |
| 0x011C | R | LAST_PULSE_RAW_LAST | ADC code | последний принятый raw-отсчёт |
| 0x011D | R | LAST_PULSE_SAT_COUNT | count | число отсчётов `>= CS_ADC_SATURATION_RAW` |
| 0x011E | R | LAST_PULSE_SETTLE_SKIPS | count | сколько первых отсчётов было отброшено как settle |
| 0x011F | R | LAST_PULSE_HIL_SAMPLE_COUNT | count | дублирует число принятых отсчётов для HIL-блока |

`LAST_PULSE_VERIFY_FLAGS`:

| Бит | Значение |
|---|---|
| 0 | `I_mean` внутри коридора baseline |
| 1 | `I_stddev` в пределах нормы |
| 2 | DI-событие получено в окне `T_di_wait` |
| 3 | DI-событие пришло после окна (`LATE`) |
| 4 | DI-событие не пришло (`MISSING`) |
| 5 | `FAULT` TPS1H100-Q1 во время импульса |
| 6 | канал помечен `DEGRADED` по DI-health |
| 7 | канал помечен `DEGRADED` по силовому профилю |

### 0x0140…0x015F — Привязка DO↔DI

| Адрес | R/W | Имя | Описание |
|---|---|---|---|
| 0x0140 + (N-1) | RW | CHAN_DI_MAP_N | привязка DO_N к DI: `1…24`, `0` = нет привязки |

### 0x0200…0x023F — DI snapshot и журнал событий

| Адрес | R/W | Имя | Описание |
|---|---|---|---|
| 0x0200 | R | DI_STATE_LO | биты DI1…DI16 |
| 0x0201 | R | DI_STATE_HI | биты DI17…DI24 в младших 8 битах |
| 0x0202 | R | DI_CHANGE_LO | latched bitmap изменений DI1…DI16 |
| 0x0203 | R | DI_CHANGE_HI | latched bitmap изменений DI17…DI24 |
| 0x0204 | R | DI_EVENT_HEAD_SEQ | seq последнего записанного события |
| 0x0205 | R | DI_EVENT_ACK_SEQ | последний подтверждённый мастером seq |
| 0x0206 | R | DI_EVENT_COUNT | число неподтверждённых событий |
| 0x0207 | R | DI_EVENT_OVERFLOW | счётчик переполнений FIFO |
| 0x0208 | RW | DI_DEBOUNCE_MS | debounce по умолчанию |
| 0x0209 | RW | DI_EVENT_WINDOW | сколько событий вернуть в окне 1…8 |
| 0x020A | RW | DI_EVENT_ACK_WRITE | мастер пишет сюда последний обработанный seq |
| 0x020B | R | DI_SCAN_FLAGS | служебные флаги TIC10024/TIC12400 |
| 0x0210…0x0213 | R | EVENT0 | `seq`, `channel/state`, `timestamp_hi`, `timestamp_lo` |
| 0x0214…0x0217 | R | EVENT1 | то же |
| 0x0218…0x021B | R | EVENT2 | то же |
| 0x021C…0x021F | R | EVENT3 | то же |
| 0x0220…0x0223 | R | EVENT4 | то же |
| 0x0224…0x0227 | R | EVENT5 | то же |
| 0x0228…0x022B | R | EVENT6 | то же |
| 0x022C…0x022F | R | EVENT7 | то же |
| 0x0230…0x023F | R | RESERVED | резерв под расширение |

### 0x0240…0x02FF — DI health

| Адрес | R/W | Имя | Описание |
|---|---|---|---|
| 0x0240 + (N-1) | R | DI_HEALTH_N | packed: `bounce_avg`, `quality_score`, bit `OUT_OF_SERVICE` |
| 0x02C0 + (N-1) | R | DI_CHATTER_N | `chatter_events_per_hour` по каналу |
| 0x02E0 | R | DI_HEALTH_FLAGS_LO | bitmap каналов 1…16 с признаком `DEGRADED` |
| 0x02E1 | R | DI_HEALTH_FLAGS_HI | bitmap каналов 17…24 с признаком `DEGRADED` |
| 0x02E2 | RW | DI_HEALTH_WINDOW | окно агрегации DI-health, минуты |
| 0x02E3 | RW | DI_HEALTH_CAL_KEY | запуск калибровки baseline DI-health |
| 0x02E4…0x02FF | R | RESERVED | резерв под расширение DI-health |

Формат регистра `channel/state`:

- биты `0..4`: номер DI `1…24`;
- бит `8`: новое состояние (`1` = замкнут на GND);
- бит `9`: событие после debounce;
- остальные биты — резерв.

### 0x0300…0x031F — Диагностика питания и связи

| Адрес | R/W | Имя | Ед. | Описание |
|---|---|---|---|---|
| 0x0300 | R | MASTER_FAULT_FLAGS | bitfield | причина аварии TPS1H100 |
| 0x0301 | R | RESERVED_INPUT_STATUS | bitfield | резерв под будущую активную диагностику входного каскада |
| 0x0302 | R | MASTER_CURRENT_MA | mA | текущее значение SNS |
| 0x0303 | R | MASTER_CURRENT_PEAK_MA | mA | пик с момента последнего чтения |
| 0x0304 | R | BOARD_TEMP_CX10 | 0.1 °C | оценка температуры платы/МК |
| 0x0305 | R | SUPPLY_MV | mV | внутреннее питание после входной защиты |
| 0x0306 | R | RS485_CRC_ERR | count | ошибки CRC |
| 0x0307 | R | RS485_FRAME_ERR | count | framing errors |
| 0x0308 | R | RS485_OVERRUN_ERR | count | overrun errors |
| 0x0309 | R | RS485_TIMEOUT_ERR | count | timeouts |
| 0x030A | R | POWER_CYCLE_COUNT | count | число включений питания |
| 0x030B | R | WATCHDOG_RESET_COUNT | count | число рестартов по watchdog |
| 0x030C | R | LAST_RESET_REASON | code | причина последнего reset |
| 0x030D | R | RESERVED |  | резерв |

### 0x0320…0x033F — Диагностика силовой линии канала

| Адрес | R/W | Имя | Ед. | Описание |
|---|---|---|---|---|
| 0x0320 | RW | DIAG_CMD_CHANNEL | index | канал `1…24` для диагностики |
| 0x0321 | RW | DIAG_CMD_T_TEST_MS | ms | длительность теста, ограничивается `DIAG_T_TEST_MAX_MS` |
| 0x0322 | RW | DIAG_CMD_OPTIONS | bitfield | bit0=start, bit1=sweep_all, bit2=calibrate |
| 0x0323 | R | DIAG_RESULT_STATUS | code | `OK/OPEN/SHORT/OVERCURRENT/DEGRADED/NOT_CALIBRATED/TIMEOUT/INTERNAL_ERROR/SENSOR_UNAVAILABLE`; `SENSOR_UNAVAILABLE` используется только для вариантов платы без usable analog SNS/current-sense. На текущем HIL-варианте `1HC100Q`/`SNS` насыщение ADC (`DIAG_FLAG_SATURATED`) даёт `OVERCURRENT` |
| 0x0324 | R | DIAG_RESULT_I_MEASURED_MA | mA | измеренный ток тест-импульса |
| 0x0325 | R | DIAG_RESULT_I_BASELINE_MA | mA | baseline тока канала |
| 0x0326 | R | DIAG_RESULT_FLAGS | bitfield | FAULT, watchdog cutoff и служебные признаки |
| 0x0327 | R | DIAG_T_TEST_MAX_MS | ms | аппаратный верхний предел тест-импульса (read-only) |
| 0x0328…0x033F | R | RESERVED |  | резерв |

### 0x0400…0x043F — Конфигурация и сервис

| Адрес | R/W | Имя | Описание |
|---|---|---|---|
| 0x0400 | RW | SERIAL_BAUD_CODE | 0=9600, 1=19200, 2=38400, 3=57600, 4=115200 |
| 0x0401 | RW | MODBUS_PARITY_MODE | для будущего расширения, пока `0=8N1` |
| 0x0402 | RW | NODE_OPTIONS | общие флаги конфигурации |
| 0x0403 | RW | SAVE_CONFIG_KEY | запись `0xA55A` сохраняет конфигурацию |
| 0x0404 | RW | RESET_KEY | запись `0xDEAD` вызывает soft reset |
| 0x0405 | RW | FACTORY_DEFAULT_KEY | запись `0xCAFE` сбрасывает конфиг |
| 0x0406 | R | CONFIG_CRC | CRC сохранённой конфигурации |
| 0x0407 | R | RESERVED | резерв |
| 0x0420 | RW | DI_VERIFY_WINDOW_MS | окно ожидания DI-события для verify |
| 0x0421 | RW | DI_MISSING_STREAK_MAX | порог подряд идущих `MISSING` |
| 0x0422 | RW | DI_MISSING_TOTAL_MAX | суммарный порог `MISSING` за окно |
| 0x0423…0x043F | R | RESERVED | резерв |

## Обязательные операции

| Операция | Реализация |
|---|---|
| Discovery / Ping | опрос адресов 1…16 через `0x2B/0x0E` или чтение `0x0000…0x0003` |
| Get device info | `0x03` по диапазону `0x0000…0x000F` |
| Set channel pulse | `0x10` запись регистров `0x0100…0x0104` |
| Abort channel | `0x06` запись `CMD_OPTIONS.bit1=1` в `0x0104` |
| Get DI state | `0x04` чтение `0x0200…0x0203` |
| Get DI change events | `0x03` чтение `0x0204…0x022F`, затем ack записью в `0x020A` |
| Get diagnostics | `0x03` чтение `0x0300…0x030C` |
| Run channel power-line diagnostic | запись `DIAG_CMD_*` (`0x0320…0x0322`), чтение `DIAG_RESULT_*` (`0x0323…0x0327`) |
| Run sweep diagnostic for all channels | `DIAG_CMD_OPTIONS.bit1=1` (`sweep_all`) |
| Calibrate channel baseline | `DIAG_CMD_OPTIONS.bit2=1` (`calibrate`) |
| Read DI health | `0x03` чтение `0x0240…0x02E3` |
| Reset / save config | `0x06`/`0x10` запись в `0x0403…0x0405` |

## Модель событий DI без потерь

1. Каждое подтверждённое изменение DI получает монотонный `seq`.
2. Событие помещается в кольцевой буфер FIFO.
3. `DI_EVENT_HEAD_SEQ` показывает последний записанный `seq`.
4. `DI_EVENT_ACK_SEQ` показывает последний `seq`, который мастер подтвердил.
5. `DI_EVENT_COUNT = HEAD - ACK` (с учётом переполнения modulo).
6. Мастер читает окно событий `EVENT0…EVENT7`.
7. После успешной обработки мастер пишет в `0x020A` последний обработанный `seq`.
8. Если FIFO переполняется, инкрементируется `DI_EVENT_OVERFLOW`, а флаг переполнения поднимается в `STATUS_FLAGS`.

Такой механизм устойчив к поллингу, который идёт реже, чем реальные изменения входов: мастер всегда видит, были ли пропуски.

## Примеры кадров

Ниже — примеры для узла с адресом `0x05`.

### 1. Чтение device info (`0x03`, 4 регистра с 0x0000)

Запрос:

```text
05 03 00 00 00 04 45 8D
```

Ответ (пример: `DEVICE_ID=0x4C34`, HW 1.0, FW 1.2, protocol 1.0):

```text
05 03 08 4C 34 01 00 01 02 01 00 51 3C
```

### 2. Запуск одиночного импульса на канале 7 длительностью 300 мс (`0x10`)

Пишем регистры `0x0100…0x0104`:

- `CMD_CHANNEL = 7`
- `CMD_PULSE_MS = 300`
- `CMD_PULSE2_MS = 0`
- `CMD_GAP_MS = 0`
- `CMD_OPTIONS = 1` (`start`)

Запрос:

```text
05 10 01 00 00 05 0A 00 07 01 2C 00 00 00 00 00 01 49 C7
```

Ответ:

```text
05 10 01 00 00 05 00 72
```

### 3. Чтение снимка DI (`0x04`, 4 регистра с 0x0200)

Запрос:

```text
05 04 02 00 00 04 F1 F5
```

Ответ (пример: активны DI1 и DI18, есть изменение по DI18):

```text
05 04 08 00 01 00 02 00 00 00 02 D9 FC
```

### 4. Аварийное прерывание активного канала (`0x06`, запись в CMD_OPTIONS)

Запрос:

```text
05 06 01 04 00 02 49 B2
```

Ответ:

```text
05 06 01 04 00 02 49 B2
```

## Коды ошибок `CMD_RESULT`

| Код | Значение |
|---|---|
| 0 | команда принята / выполнена |
| 1 | плата занята предыдущим импульсом |
| 2 | недопустимый канал |
| 3 | отказ master switch / power input |
| 4 | превышен `MAX_PULSE_MS` |
| 5 | конфигурация не сохранена |
| 16 | импульс выполнен, DI verify = `MISSING` (`WARNING`) |
| 17 | импульс выполнен, DI verify = `LATE` (`WARNING`) |
| 18 | импульс выполнен, ток вне baseline (`WARNING`) |
| 19 | импульс выполнен, комбинированный `WARNING` |

Правило интерпретации:

- коды `< 16` — терминальные ошибки выполнения;
- коды `>= 16` — импульс физически выполнен, но есть предупреждение.

## Замечания по совместимости

- Формат кадра, CRC и интервалы соответствуют Modbus RTU.
- Большинство операций используют стандартные коды функций, поэтому мастер может применять готовую Modbus-библиотеку.
- Специфика платы вынесена только в карту регистров и правила интерпретации данных.
