# Руководство разработчика l4-board-io-24

Документ описывает интерфейс интеграции контроллера `l4-board-io-24` с мастер-модулем по RS-485 / Modbus RTU. Описание ориентировано на разработчика ПО мастера: встроенного Linux/MCU-контроллера, промышленного ПК, кассового/locker-сервера или сервисного тестового инструмента.

Версия документа: 2026-08-09.  
Основано на фактической реализации прошивки в `Core/Src/modbus_device.c`, `Core/Src/modbus_rtu.c`, `Core/Src/dip_address.c` и текущем `README.md`.

## 1. Назначение интерфейса

Через RS-485 мастер может:

- открывать конкретный замок/канал `1..24` коротким безопасным импульсом;
- быстро получать снимок 24 дискретных входов `DI1..DI24`;
- выполнять бюджетный polling входов по всем контроллерам на линии;
- читать состояние контроллера, ошибки, активный канал и uptime;
- получать телеметрию последнего импульса: ток, raw ADC `SNS`, saturation/fault признаки;
- запускать короткую диагностику силовой линии одного канала или sweep всех каналов;
- получать агрегированные маски наличия соленоида и fault/overcurrent по каналам;
- задавать часть конфигурации: скорость, parity mode, тайминги импульса, DO↔DI map, DI verify thresholds;
- сохранять конфигурацию, выполнять soft reset и factory default reset через ключевые регистры.

## 2. Физический и канальный уровень

| Параметр | Значение |
|---|---|
| Физический интерфейс | RS-485, half-duplex, один мастер — несколько slave |
| Протокол | Modbus RTU compatible |
| Формат кадра | `[Addr][Func][Data...][CRC16-LSB][CRC16-MSB]` |
| CRC | Modbus CRC16, polynomial `0xA001`, low byte first |
| UART | `8N1` в текущей прошивке |
| Базовая скорость | `115200` бод |
| Поддерживаемые коды скорости в конфиге | `0=9600`, `1=19200`, `2=38400`, `3=57600`, `4=115200` |
| Максимум контроллеров в текущей адресации | 15 slave-узлов на одной логической шине: адреса `1..15` |
| Broadcast address `0` | Не используется: прошивка игнорирует broadcast, power actions по broadcast не выполняются |

> В текущем build `SERIAL_BAUD_CODE` хранится в конфигурации и доступен через регистры, но инициализация UART генерируется CubeMX-кодом. Если меняется runtime-политика скорости, мастер должен учитывать конкретную сборку прошивки.

## 3. Адресация контроллеров

Адрес выбирается DIP-переключателями `DIP_ADDR3..0` при старте.

- DIP-линия активна низким уровнем: замкнутый переключатель означает логическую `1`.
- Значение DIP фиксируется после reset/power-up.
- В сетевом режиме Modbus-адрес равен DIP-значению напрямую, без `+1` offset.

| DIP value | Режим | RS-485 / Modbus | Действие кнопки TEST |
|---:|---|---|---|
| `0000` / `0` | Локальный функциональный режим | RS-485 transport не инициализируется, контроллер не отвечает в шину | Один последовательный проход открытия каналов `1..24` штатным импульсом `LOCK_PULSE_MS` |
| `0001..1111` / `1..15` | Сетевой режим | Modbus RTU slave address = DIP value | Один короткий диагностический sweep каналов `1..24`, без штатного открытия замков |

Во время работы прошивка продолжает мониторить DIP. Если обнаружено новое стабильное значение, оно не применяется live. Контроллер:

1. безопасно abort-ит текущий pulse через штатную последовательность shutdown;
2. отменяет queued local/diagnostic операции;
3. прекращает Modbus polling;
4. включает индикацию `reset required` — оба LED быстро мигают вместе;
5. требует manual reset или power-cycle.

## 4. Поддерживаемые Modbus function codes

| Function | Название | Поддержка | Назначение |
|---:|---|---|---|
| `0x03` | Read Holding Registers | Да | Чтение любой реализованной 16-bit register address |
| `0x04` | Read Input Registers | Да | То же чтение реализованной карты регистров; удобно для read-only блоков |
| `0x06` | Write Single Register | Да | Запись одного регистра, затем commit действия |
| `0x10` | Write Multiple Registers | Да | Атомарная запись диапазона, затем один commit действия |

Неподдерживаемые функции возвращают Modbus exception `0x01` (`Illegal Function`). Некорректный адрес — `0x02` (`Illegal Address`). Некорректное значение — `0x03` (`Illegal Value`).

## 5. Общие правила работы с регистрами

- Все регистры — 16-битные, big-endian внутри Modbus PDU.
- Адреса регистров указаны в zero-based Modbus notation, как в кадре.
- Чтение диапазона валидируется целиком: если хотя бы один адрес не реализован, весь read возвращает exception.
- `0x10 Write Multiple Registers` сначала staging-ит все значения; power action выполняется только после полной валидации диапазона.
- Для команд открытия и abort используется `CMD_SEQ`: мастер должен менять sequence number для каждой новой команды, чтобы повторный retransmit не открыл канал повторно.
- Команды, запускающие pulse/diagnostic/config action, исполняются на `commit_write`, т.е. после `0x06` или после завершения `0x10`.

## 6. Карта фактически реализованных регистров

Ниже перечислены именно регистры, доступные в текущей прошивке. Плановые регистры из старых протокольных документов, отсутствующие в `modbus_device.c`, здесь не считаются доступными.

### 6.1 Device info и статус: `0x0000..0x000F`

| Address | R/W | Name | Значение / описание |
|---:|:---:|---|---|
| `0x0000` | R | `DEVICE_ID` | `0x4C34` (`"L4"`) |
| `0x0001` | R | `HW_VERSION` | `0x0100` для hardware `1.0` |
| `0x0002` | R | `FW_VERSION` | `0x0100` для firmware `1.0` |
| `0x0003` | R | `PROTOCOL_VERSION` | `0x0100` |
| `0x0004` | R | `SERIAL_HI` | Сейчас `0` |
| `0x0005` | R | `SERIAL_LO` | Сейчас `0` |
| `0x0006` | R | `NODE_ADDR` | Адрес, зафиксированный по DIP: `1..15` в network mode |
| `0x0007` | R | `CHANNEL_COUNT` | `24` |
| `0x0008` | R | `DI_COUNT` | `24` |
| `0x0009` | R | `CAPABILITIES` | `0x0006`: bit1 DI events/snapshot, bit2 current sense; bit0 double pulse не включён |
| `0x000A` | R | `UPTIME_HI` | Uptime seconds, high word |
| `0x000B` | R | `UPTIME_LO` | Uptime seconds, low word |
| `0x000C` | R | `STATUS_FLAGS` | Сводные флаги состояния |
| `0x000D` | R | `ACTIVE_CHANNEL` | `0`, если нет активного канала; иначе physical channel `1..24` |
| `0x000E` | R | `LAST_ERROR` | Последний код `CMD_RESULT` / ошибки команды |
| `0x000F` | R | `TIC_CONFIG_FAIL_STAGE` | `0` = TIC bring-up OK; non-zero = диагностический код этапа отказа TIC configure/verify |

`STATUS_FLAGS`:

| Bit | Значение |
|---:|---|
| 0 | `MASTER_SW_ON`: master switch включён во время energised/flyback стадии |
| 1 | `PULSE_ACTIVE`: pulse или break-before-make активен |
| 2 | `DI_OVERFLOW`: DI service фиксировал overflow/change backlog |
| 4 | `MASTER_FAULT`: fault силовой части/канального state machine |
| 6 | `DI_FAULT`: TIC10024-Q1 не сконфигурирован или DI snapshot недостоверен |
| Остальные | Резерв / сейчас не выставляются этой реализацией |

### 6.2 Управление импульсом канала и телеметрия: `0x0100..0x011F`

| Address | R/W | Name | Ед. | Описание |
|---:|:---:|---|---|---|
| `0x0100` | RW | `CMD_CHANNEL` | channel | Physical channel `1..24` |
| `0x0101` | RW | `CMD_PULSE_MS` | ms | Длительность штатного импульса, если не используется default |
| `0x0102` | RW | `CMD_PULSE2_MS` | ms | Хранится, но текущий single-pulse build второй импульс не выполняет |
| `0x0103` | RW | `CMD_GAP_MS` | ms | Хранится, но текущий single-pulse build gap не использует |
| `0x0104` | RW | `CMD_OPTIONS` | bitfield | bit0 `START`, bit1 `ABORT`, bit2 `USE_DEFAULTS` |
| `0x0105` | RW | `CMD_SEQ` | count | Sequence token команды; нужен для дедупликации повторов |
| `0x0106` | R | `CMD_RESULT` | code | Результат последней команды |
| `0x0107` | RW | `DEFAULT_PULSE_MS` | ms | Default pulse duration; допустимо `50..500` |
| `0x010A` | RW | `MAX_PULSE_MS` | ms | Верхний предел pulse duration; clamp максимум `500`, минимум `50` |
| `0x010C` | R | `LAST_PULSE_CURRENT` | mA | Peak current последнего pulse по `SNS` |
| `0x010D` | R | `LAST_PULSE_TIME` | ms | Запрошенная/зафиксированная длительность последнего стартовавшего pulse |
| `0x010E` | R | `LAST_PULSE_FLAGS` | bitfield | bit0 started, bit1 aborted, bit2 fault |
| `0x010F` | R | `LAST_PULSE_SAMPLE_COUNT` | count | Число принятых ADC samples после settle-skip |
| `0x0110` | R | `LAST_PULSE_I_MEAN_MA` | mA | Средний ток последнего pulse |
| `0x0111` | R | `LAST_PULSE_I_STDDEV_MA` | mA | Stddev тока последнего pulse |
| `0x0112` | R | `LAST_PULSE_I_MINMAX_MA` | packed | high byte = `I_min/10mA`, low byte = `I_max/10mA`, clamp до `0xFF` |
| `0x0117` | R | `LAST_PULSE_RAW_MEAN` | ADC code | Среднее raw `SNS` |
| `0x0118` | R | `LAST_PULSE_RAW_STDDEV` | ADC code | Stddev raw `SNS` |
| `0x0119` | R | `LAST_PULSE_RAW_MIN` | ADC code | Min raw `SNS` |
| `0x011A` | R | `LAST_PULSE_RAW_MAX` | ADC code | Max raw `SNS` |
| `0x011B` | R | `LAST_PULSE_RAW_FIRST` | ADC code | Первый принятый raw sample |
| `0x011C` | R | `LAST_PULSE_RAW_LAST` | ADC code | Последний принятый raw sample |
| `0x011D` | R | `LAST_PULSE_SAT_COUNT` | count | Число samples `>= CS_ADC_SATURATION_RAW` |
| `0x011E` | R | `LAST_PULSE_SETTLE_SKIPS` | count | Сколько samples отброшено как settle |
| `0x011F` | R | `LAST_PULSE_HIL_SAMPLE_COUNT` | count | Дублирует sample count для HIL telemetry блока |

`CMD_OPTIONS` bits:

| Bit | Name | Действие |
|---:|---|---|
| 0 | `START` | Запустить pulse на `CMD_CHANNEL` |
| 1 | `ABORT` | Прервать активный pulse; имеет приоритет над `START` |
| 2 | `USE_DEFAULTS` | Использовать `DEFAULT_PULSE_MS` вместо `CMD_PULSE_MS` |

`CMD_RESULT` codes:

| Code | Значение |
|---:|---|
| `0` | OK / команда принята |
| `1` | Busy: канал/diagnostics/state machine заняты |
| `2` | Bad channel: канал вне `1..24` |
| `3` | Fault: активен отказ силовой части |
| `4` | Over max: pulse duration больше `MAX_PULSE_MS` |

Ограничения длительности:

- compile-time min: `MODBUS_MIN_PULSE_MS = 50` ms;
- default: `LOCK_PULSE_MS = 300` ms;
- protocol max: `MODBUS_MAX_PULSE_MS = 500` ms;
- independent hard safety limit: `HARD_SAFETY_LIMIT_MS = 700` ms.

### 6.3 Привязка выходов к входам: `0x0140..0x0157`

| Address | R/W | Name | Описание |
|---:|:---:|---|---|
| `0x0140 + (N-1)` | RW | `CHAN_DI_MAP_N` | Для physical output channel `N=1..24`: значение `0` = нет привязки, `1..24` = номер DI |

Последний реализованный адрес диапазона — `0x0157` для channel 24. Адреса `0x0158..0x015F` в текущем build не реализованы.

### 6.4 Снимок дискретных входов DI: `0x0200..0x0203`

| Address | R/W | Name | Описание |
|---:|:---:|---|---|
| `0x0200` | R | `DI_STATE_LO` | Биты `DI1..DI16` |
| `0x0201` | R | `DI_STATE_HI` | Биты `DI17..DI24` в младших 8 битах |
| `0x0202` | R | `DI_CHANGE_LO` | Latched bitmap изменений `DI1..DI16` |
| `0x0203` | R | `DI_CHANGE_HI` | Latched bitmap изменений `DI17..DI24` |

Bit mapping:

- bit0 регистра `DI_STATE_LO` = `DI1`;
- bit15 регистра `DI_STATE_LO` = `DI16`;
- bit0 регистра `DI_STATE_HI` = `DI17`;
- bit7 регистра `DI_STATE_HI` = `DI24`.

DI работает как `switch-to-GND`: замкнутый на GND контакт соответствует активному состоянию входа. При проблемах TIC/SPI проверяйте `STATUS_FLAGS.bit6 = DI_FAULT`; DI snapshot в этом состоянии считается недостоверным.

> В текущей реализации для быстрого polling мастера первичным источником является snapshot `0x0200..0x0201` и локальное сравнение с предыдущим snapshot, сохранённым на стороне мастера. Регистры событий `0x0204+` из старого планового протокола не являются доступными в текущем `modbus_device.c`.

### 6.5 Диагностика питания/сбросов/тока: отдельные регистры `0x0300..0x030C`

| Address | R/W | Name | Ед. | Описание |
|---:|:---:|---|---|---|
| `0x0300` | R | `MASTER_FAULT_FLAGS` | bitfield | Сейчас `1`, если `Channel_HasFault()`, иначе `0` |
| `0x0302` | R | `MASTER_CURRENT_MA` | mA | Текущий instant current по `SNS` |
| `0x0303` | R | `MASTER_CURRENT_PEAK_MA` | mA | Peak current последнего pulse |
| `0x030B` | R | `WATCHDOG_RESET_COUNT` | count | RAM-only indication: `1`, если последний reset был watchdog |
| `0x030C` | R | `LAST_RESET_REASON` | code | Код причины последнего reset |

Адреса `0x0301`, `0x0304..0x030A`, `0x030D+` сейчас не реализованы и при чтении диапазоном вызовут `Illegal Address`.

### 6.6 Диагностика силовой линии канала: `0x0320..0x032B`

| Address | R/W | Name | Ед. | Описание |
|---:|:---:|---|---|---|
| `0x0320` | RW | `DIAG_CMD_CHANNEL` | channel | Канал `1..24` для single diagnostic test/calibration |
| `0x0321` | RW | `DIAG_CMD_T_TEST_MS` | ms | Длительность diagnostic pulse; `0` = default, clamp до `DIAG_T_TEST_MAX_MS` |
| `0x0322` | RW | `DIAG_CMD_OPTIONS` | bitfield | bit0 start, bit1 sweep_all, bit2 calibrate |
| `0x0323` | R | `DIAG_RESULT_STATUS` | code | Последний diagnostic status |
| `0x0324` | R | `DIAG_RESULT_I_MEASURED_MA` | mA | Измеренный средний ток последней диагностики |
| `0x0325` | R | `DIAG_RESULT_I_BASELINE_MA` | mA | Baseline тока канала, если есть |
| `0x0326` | R | `DIAG_RESULT_FLAGS` | bitfield | Fault/saturation/sweep/calibration flags |
| `0x0327` | R | `DIAG_T_TEST_MAX_MS` | ms | Compile-time максимум diagnostic pulse, сейчас `10` ms |
| `0x0328` | R | `DIAG_LOCK_PRESENT_LO` | bitmap | Каналы `1..16`, где последняя диагностика показала наличие нагрузки |
| `0x0329` | R | `DIAG_LOCK_PRESENT_HI` | bitmap | Каналы `17..24` в младших 8 битах |
| `0x032A` | R | `DIAG_LOCK_FAULT_LO` | bitmap | Каналы `1..16`, где последняя диагностика показала fault/overcurrent |
| `0x032B` | R | `DIAG_LOCK_FAULT_HI` | bitmap | Каналы `17..24` в младших 8 битах |

`DIAG_CMD_OPTIONS` bits:

| Bit | Name | Действие |
|---:|---|---|
| 0 | `START` | Один short diagnostic pulse на `DIAG_CMD_CHANNEL` |
| 1 | `SWEEP_ALL` | Последовательная диагностика каналов `1..24` |
| 2 | `CALIBRATE` | Калибровка baseline для `DIAG_CMD_CHANNEL` |

При одновременной установке нескольких bits приоритет: `CALIBRATE` > `SWEEP_ALL` > `START`.

`DIAG_RESULT_STATUS` values:

| Code | Name | Значение |
|---:|---|---|
| `0` | `OK` | Нагрузка соответствует baseline |
| `1` | `OPEN` | Обрыв / ток ниже `DIAG_OPEN_THRESHOLD_MA` |
| `2` | `SHORT` | Зарезервированный alias; текущая saturated классификация обычно `OVERCURRENT` |
| `3` | `OVERCURRENT` | Saturated/fault-level `SNS`, КЗ или токовое ограничение |
| `4` | `DEGRADED` | Ток вне baseline tolerance без saturation |
| `5` | `NOT_CALIBRATED` | Нагрузка есть, но baseline ещё нет |
| `6` | `TIMEOUT` | Hard timeout / fault path |
| `7` | `INTERNAL_ERROR` | Внутренняя ошибка диагностики |
| `8` | `SENSOR_UNAVAILABLE` | Нет usable analog current-sense hardware |

`DIAG_RESULT_FLAGS` bits:

| Bit | Name | Значение |
|---:|---|---|
| 0 | `FAULT` | Fault силовой части был latched during test |
| 1 | `HARD_TIMEOUT` | Сработал independent hard timeout |
| 2 | `SATURATED` | ADC `SNS` достиг fault-level / saturation |
| 3 | `SWEEP_ACTIVE` | Выполняется sweep |
| 4 | `CALIBRATING` | Выполняется calibration |
| 5 | `BASELINE_UPDATED` | Calibration завершилась и baseline обновлён |
| 6 | `BUSY` | Diagnostics state machine занята |

### 6.7 Конфигурация и сервис: `0x0400..0x0406`, `0x0420..0x0422`

| Address | R/W | Name | Описание |
|---:|:---:|---|---|
| `0x0400` | RW | `SERIAL_BAUD_CODE` | `0=9600`, `1=19200`, `2=38400`, `3=57600`, `4=115200` |
| `0x0401` | RW | `MODBUS_PARITY_MODE` | Сейчас допустимо только `0` (`8N1`) |
| `0x0402` | RW | `NODE_OPTIONS` | Generic bitfield, сохраняется в config |
| `0x0403` | W/R0 | `SAVE_CONFIG_KEY` | Запись `0xA55A` сохраняет config во flash; чтение возвращает `0` |
| `0x0404` | W/R0 | `RESET_KEY` | Запись `0xDEAD` выполняет safe emergency off и soft reset; чтение `0` |
| `0x0405` | W/R0 | `FACTORY_DEFAULT_KEY` | Запись `0xCAFE` сбрасывает config на defaults; чтение `0` |
| `0x0406` | R | `CONFIG_CRC` | CRC текущей сохранённой/рабочей конфигурации |
| `0x0420` | RW | `DI_VERIFY_WINDOW_MS` | Окно DI verify, допустимо до `5000` ms |
| `0x0421` | RW | `DI_MISSING_STREAK_MAX` | Порог подряд идущих missing DI verify |
| `0x0422` | RW | `DI_MISSING_TOTAL_MAX` | Суммарный порог missing DI verify |

Flash save защищён от опасных условий: сохранение отказывается выполняться, если канал не в `SAFE`, и имеет rate limit `CONFIG_SAVE_MIN_INTERVAL_MS = 5000` ms.

## 7. Главная функция: открыть замок `N`

### 7.1 Рекомендуемый алгоритм мастера

Для открытия замка `N` на контроллере с Modbus-адресом `A`:

1. Проверить, что `N` в диапазоне `1..24`.
2. Увеличить локальный `cmd_seq[A]` на стороне мастера.
3. Одним `0x10 Write Multiple Registers` записать диапазон `0x0100..0x0105`:
   - `CMD_CHANNEL = N`;
   - `CMD_PULSE_MS = 300` или нужная длительность `50..500`;
   - `CMD_PULSE2_MS = 0`;
   - `CMD_GAP_MS = 0`;
   - `CMD_OPTIONS = START` или `START|USE_DEFAULTS`;
   - `CMD_SEQ = новое значение`.
4. Прочитать `CMD_RESULT` (`0x0106`) и при необходимости `STATUS_FLAGS`/`ACTIVE_CHANNEL`.
5. После завершения pulse можно прочитать telemetry `0x010C..0x0112` и `0x0117..0x011F`.

Почему лучше писать `0x0100..0x0105` одной операцией `0x10`:

- команда становится логически атомарной;
- power action выполняется только после полной валидации всех регистров;
- меньше кадров на шине;
- меньше шанс, что старые staged values случайно участвуют в новой команде.

### 7.2 Пример значения register payload

Открыть канал `7` на `300 ms`:

| Register | Value |
|---|---:|
| `0x0100 CMD_CHANNEL` | `7` |
| `0x0101 CMD_PULSE_MS` | `300` |
| `0x0102 CMD_PULSE2_MS` | `0` |
| `0x0103 CMD_GAP_MS` | `0` |
| `0x0104 CMD_OPTIONS` | `0x0001` |
| `0x0105 CMD_SEQ` | следующий sequence token |

### 7.3 Дедупликация и retransmit

Прошивка запоминает последний принятый `CMD_SEQ`. Если мастер повторит тот же `START` с тем же `CMD_SEQ`, повторный pulse не запускается. Это защищает от дублирования открытия при повторной передаче кадра после timeout мастера.

Практика мастера:

- для каждой новой бизнес-команды открытия — новый `CMD_SEQ`;
- для retry той же Modbus-транзакции — тот же `CMD_SEQ`;
- если нужен повторный физический pulse на тот же замок — новый `CMD_SEQ` после осознанного решения бизнес-логики.

### 7.4 Abort

Для аварийного прекращения активного pulse:

- записать `CMD_SEQ = новый token`;
- записать `CMD_OPTIONS = 0x0002` (`ABORT`).

`ABORT` имеет приоритет над `START` и выполняет безопасную последовательность остановки канала.

## 8. Главная функция: быстрый polling DI

### 8.1 Задача мастера

Мастер должен бюджетно и быстро понять, изменились ли входы ячеек/дверей/датчиков. Текущая оптимальная модель — polling snapshot и сравнение с предыдущим состоянием, сохранённым на стороне мастера.

На каждом контроллере 24 DI. На шине может быть до 15 контроллеров, поэтому полный polling всей установки — это опрос всех активных адресов `1..15`.

### 8.2 Минимальный DI read

Для каждого адреса `A` мастер читает 2 регистра:

- `0x0200 DI_STATE_LO`;
- `0x0201 DI_STATE_HI`.

Полученный 24-bit state:

```text
state24 = DI_STATE_LO | ((DI_STATE_HI & 0x00FF) << 16)
```

Изменения на стороне мастера:

```text
changed24 = state24 XOR previous_state24[A]
previous_state24[A] = state24
```

Такой polling требует один короткий Modbus read на контроллер.

### 8.3 Расширенный DI read

Если нужна проверка latched change bitmap прошивки, читать 4 регистра `0x0200..0x0203`:

```text
state24   = DI_STATE_LO   | ((DI_STATE_HI   & 0x00FF) << 16)
changedFW = DI_CHANGE_LO  | ((DI_CHANGE_HI  & 0x00FF) << 16)
changedByMaster = state24 XOR previous_state24[A]
```

Практически для low-cost fast polling главным является `changedByMaster`, потому что именно мастер отвечает за сравнение с предыдущим снимком по всем контроллерам.

### 8.4 Полный polling всех контроллеров

Рекомендуемый цикл мастера:

```text
for address in configured_addresses:   # обычно 1..15, но можно только реально установленные
    read 0x0200 count=2 or count=4
    if response ok and STATUS not DI_FAULT:
        detect changed bits by XOR with previous snapshot
        enqueue business events: cell closed/opened, tamper, service signal...
    else:
        mark controller offline/untrusted and retry by policy
```

Для ускорения:

- хранить список реально найденных адресов после commissioning, а не всегда сканировать все `1..15`;
- использовать `count=2` для частого polling и `count=4`/status read реже;
- не опрашивать диагностику токов в каждом DI polling cycle;
- делать отдельный slow loop для `STATUS_FLAGS`, `LAST_ERROR`, `DIAG_*`.

### 8.5 Проверка достоверности DI

Периодически читать `STATUS_FLAGS` (`0x000C`). Если установлен bit6 `DI_FAULT`, snapshot может быть нулевым/устаревшим/недостоверным. В этом случае мастер должен:

- не принимать изменение DI как подтверждённое физическое событие;
- подсветить fault контроллера в верхнем ПО;
- при необходимости запретить операции, где DI является обязательным бизнес-подтверждением;
- сохранить возможность выполнения открытия, если бизнес-логика допускает degraded mode.

## 9. Диагностика соленоидов и силовых линий

### 9.1 Single channel diagnostic

Чтобы проверить канал `N` без штатного открытия замка:

1. Записать `DIAG_CMD_CHANNEL = N` (`0x0320`).
2. Записать `DIAG_CMD_T_TEST_MS = 1..10` или `0` для default (`0x0321`).
3. Записать `DIAG_CMD_OPTIONS = 0x0001` (`START`, `0x0322`).
4. Подождать завершения: polling `DIAG_RESULT_FLAGS` и/или small delay.
5. Прочитать `0x0323..0x0327`.
6. При необходимости прочитать last-pulse telemetry `0x010C..0x011F`.

Diagnostic pulse использует тот же безопасный channel state machine, что и штатное открытие, но с очень короткой длительностью и hard ceiling `DIAG_T_TEST_MAX_MS`.

### 9.2 Sweep всех каналов контроллера

Для проверки всего контроллера:

1. Записать `DIAG_CMD_T_TEST_MS = 0` или нужную короткую длительность.
2. Записать `DIAG_CMD_OPTIONS = 0x0002` (`SWEEP_ALL`).
3. Периодически читать `DIAG_RESULT_FLAGS`; пока bit3 `SWEEP_ACTIVE`/bit6 `BUSY` — sweep выполняется.
4. После завершения прочитать:
   - `0x0328..0x0329` — маска каналов, где видна нагрузка/соленоид;
   - `0x032A..0x032B` — маска каналов с fault/overcurrent;
   - при необходимости отдельный последний scalar status `0x0323..0x0327`.

Bit mapping масок такой же: bit0 = channel 1, bit23 = channel 24.

### 9.3 Диагностика всех контроллеров системы

Для установки с несколькими платами мастер должен обойти каждый адрес:

```text
for address in active_controller_addresses:
    start sweep_all
    wait/poll completion
    read present_mask24 and fault_mask24
    store diagnostics per controller address
```

Эту операцию не нужно выполнять в частом DI polling loop. Обычно она относится к:

- commissioning;
- сервисному меню;
- ночному/периодическому health check;
- диагностике после жалобы/ошибки открытия;
- проверке после замены замка или жгута.

## 10. Рекомендуемые polling loops мастера

### 10.1 Fast loop: DI changes

Цель: быстро понять, какие двери/ячейки изменили состояние.

- Период: зависит от приложения, например `50..200 ms` на полный обход установленных контроллеров.
- Чтение: `0x0200 count=2` или `count=4`.
- Логика: XOR с previous snapshot на стороне мастера.
- Не делать: не читать всю диагностику и raw telemetry каждый цикл.

### 10.2 Medium loop: controller health

Цель: состояние плат.

- Период: `1..5 s`.
- Чтение: `0x000C STATUS_FLAGS`, `0x000D ACTIVE_CHANNEL`, `0x000E LAST_ERROR`, возможно `0x0300`, `0x030B`, `0x030C`.
- Реакция: offline/untrusted/error indication в UI/верхнем ПО.

### 10.3 Slow loop: diagnostics inventory

Цель: проверка соленоидов и качества силовых линий.

- Период: вручную, при старте сервисного режима или редко по расписанию.
- Действие: `DIAG_SWEEP_ALL` по каждому контроллеру, затем чтение masks.
- Не выполнять во время активной выдачи заказа, если это может создать задержки или шум в бизнес-логике.

## 11. Commissioning sequence для мастера

1. На выключенном устройстве выставить DIP адреса контроллеров `1..15`; не использовать одинаковые адреса на одной шине.
2. Включить питание, дождаться startup LED blink.
3. Просканировать адреса `1..15` чтением `0x0000..0x0003`.
4. Для каждого найденного контроллера проверить:
   - `DEVICE_ID == 0x4C34`;
   - `CHANNEL_COUNT == 24`;
   - `DI_COUNT == 24`;
   - `STATUS_FLAGS.bit6 == 0`, если DI обязателен.
5. Настроить `CHAN_DI_MAP_N`, если бизнес-логике нужна связь output channel ↔ DI channel.
6. При необходимости записать `DEFAULT_PULSE_MS`, `MAX_PULSE_MS`, DI verify settings.
7. Сохранить config ключом `SAVE_CONFIG_KEY = 0xA55A`.
8. Выполнить diagnostic sweep и сохранить `present/fault masks` как baseline commissioning.
9. Проверить открытие тестовой ячейки командой `open lock n`.
10. Перейти к штатному fast DI polling.

## 12. Ошибки и отказоустойчивость мастера

Мастер должен различать:

- Modbus timeout: узел не ответил, проверить адрес/шину/питание;
- Modbus exception `Illegal Address`: попытка чтения не реализованного регистра или слишком широкого диапазона;
- `CMD_RESULT_BUSY`: не повторять немедленно бесконечно, дождаться safe/idle;
- `CMD_RESULT_BAD_CHANNEL`: ошибка бизнес-маппинга канала;
- `CMD_RESULT_FAULT`: силовая fault condition, требуется диагностика/сервис;
- `STATUS_FLAGS.DI_FAULT`: входы недостоверны, не использовать DI как подтверждение;
- fast blink ERROR на плате: latched short/overcurrent до reset после устранения причины.

## 13. Безопасность power actions

Прошивка сохраняет следующие инварианты:

- при старте все power outputs disabled;
- включается максимум один physical channel;
- оба декодера не включаются одновременно;
- перед переключением используется break-before-make;
- каждый pulse имеет independent TIM16 hard timeout;
- shutdown order: channel off → flyback blanking → master switch off → diagnostics off;
- current-sense fault-level sample завершает energised portion досрочно;
- DIP change live не меняет адрес, а требует reset.

Мастер не должен пытаться обходить эти ограничения частыми повторными командами или параллельными business actions на один контроллер. На одном контроллере в каждый момент физически возможен только один активный канал.

## 14. Практический минимум для интеграции

Для базовой интеграции постамата/locker достаточно реализовать:

1. Scan addresses `1..15`: read `0x0000..0x0003`.
2. Open lock:
   - `0x10` write `0x0100..0x0105`;
   - read `0x0106`.
3. Fast DI polling:
   - read `0x0200..0x0201` на каждом активном address;
   - XOR с previous snapshot мастера.
4. Health check:
   - read `0x000C`, `0x000E`, `0x0300`.
5. Service diagnostics:
   - start `DIAG_SWEEP_ALL`;
   - read `0x0328..0x032B`.

## 15. Ссылки на исходные материалы

- `Core/Src/modbus_device.c` — фактическая карта регистров и command commit.
- `Core/Src/modbus_rtu.c` — Modbus RTU parser и supported function codes.
- `Core/Src/dip_address.c` — DIP polarity, latch и runtime reset-required detection.
- `Core/Src/channel_diagnostics.c` — diagnostic statuses, flags и masks.
- `README.md` — эксплуатационные режимы DIP/LED/TEST и safety summary.
- `docs/hardware-reference/l4-board-io-24/docs/07-rs485.md` — физика RS-485.
- `docs/hardware-reference/l4-board-io-24/docs/05-channel-outputs.md` — силовые каналы.
- `docs/hardware-reference/l4-board-io-24/docs/06-digital-inputs.md` — дискретные входы.
