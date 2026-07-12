# Agent workflow notes — l4-board-io-24

Практический справочник для последующих сессий агентов. Фиксирует **инструменты, кейсы, пути и правила**, отработанные в ходе PR1–PR8 (reset_reason/watchdog, channel_map, dip_address, TIC10024 driver, di_service).

Этот файл — рабочая память процесса. Нормативные требования (safe-state, pin-map, каналы, запреты) остаются в `AGENTS.md`; план — в `docs/FW_DEVELOPMENT_PLAN.md`. При конфликте `AGENTS.md` и HW-reference имеют приоритет над этим файлом.

---

## 1. Ключевые пути

```text
AGENTS.md                                  обязательные правила (читать первым)
docs/FW_DEVELOPMENT_PLAN.md                план PR1..PR14 (этапы 0..19)
docs/tic10024-spi-contract.md              выведенный SPI-контракт TIC (SCPS268A)
docs/validation/channel-map-validation.md  таблица каналов 1..24 + bench-колонки
docs/hardware-reference/l4-board-io-24/     read-only HW snapshot (схема/док)
docs/hardware-reference/.../datasheets/     tic10024-q1.pdf + tic10024-q1.txt
tools/extract_pdf.py                        извлечение текста из PDF datasheet

Core/Inc, Core/Src                          прошивка (модули + board_pins.h)
tests/                                      host-side тесты (HAL-free)
Debug/                                      активная сборка (makefile, objects.list)
Debug/build_pr7.log                         эталонный лог полной сборки
```

Правило: pin-map и полярности берутся только из `board_pins.h` (board layer). Cube-имена вида `EN_74HC4514__1_Pin` не выносить за пределы board layer.

---

## 2. Инструментальная цепочка

- Toolchain: `arm-none-eabi-gcc` (STM32CubeIDE managed build), Cortex-M0+, `--specs=nano.specs`, soft-float.
- Флаги: `-mcpu=cortex-m0plus -std=gnu11 -O0 -g3 -DUSE_HAL_DRIVER -DSTM32G071xx -Wall`.
- Линкер-скрипт: `STM32G071K8UX_FLASH.ld`.
- Программатор: ST-LINK через **STM32CubeProgrammer CLI**.
  - Путь установки: `D:\ST\STM32CubeProgrammer\bin` (`STM32_Programmer_CLI.exe`).
- Размерный ориентир (PR8): `text 24532`, растёт по мере добавления модулей.

### Сборка (PowerShell, из папки Debug)

```powershell
# Инкрементально
cd 'D:\Projects\STM32F4-main\l4-board-io-24\Debug'; make -j

# Чисто
cd 'D:\Projects\STM32F4-main\l4-board-io-24\Debug'; make clean; make -j 2>&1 | Tee-Object build.log
```

Итог сборки читать по `arm-none-eabi-size` (text/data/bss) в конце лога.

### Прошивка + верификация + reset (штатная, плата уже «ожила»)

```powershell
$cli = 'D:\ST\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe'
& $cli -c port=SWD -w 'D:\Projects\STM32F4-main\l4-board-io-24\Debug\l4-board-io-24.elf' -v -rst
```

### Первый bring-up новой/чистой платы STM32G0 (ОБЯЗАТЕЛЬНО — см. §5.9)

Свежая (никогда не прошитая) STM32G0 после первого программирования уходит в **системный
bootloader** на каждом reset (VTOR=`0x1FFF0000`, LED тёмный), пока не сброшена «empty-flash»
защёлка. Правильная последовательность первого запуска платы:

```powershell
$cli = 'D:\ST\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe'
$elf = 'D:\Projects\STM32F4-main\l4-board-io-24\Debug\l4-board-io-24.elf'

# 1. Полное стирание + программирование + verify (connect-under-reset)
& $cli -c port=SWD mode=UR -e all
& $cli -c port=SWD mode=UR -d $elf -v --start 0x08000000

# 2. Убрать принудительный уход в bootloader: nBOOT_SEL 1 -> 0
#    (запись option-байта делает OBL launch и переоценивает empty-флаг)
& $cli -c port=SWD mode=UR -ob nBOOT_SEL=0

# 3. Проверить, что реально исполняется flash (ожидаем 0x08000000)
& $cli -c port=SWD mode=HOTPLUG --halt -r32 0xE000ED08 0x4   # VTOR
```

После этого — **обязательный power-cycle (снять и подать VDD)**: только POR окончательно
переоценивает empty-флаг при уже непустой flash. Затем кнопка NRST/reset стартует приложение
штатно. Диагностика: `VTOR=0x1FFF0000` → bootloader (плохо); `VTOR=0x08000000` → приложение (ок).

Правило отчётности: не заявлять «собрано/прошито/проверено на плате», если команда реально не запускалась. Host-тесты и физическую проверку платы в отчёте разделять (требование AGENTS.md §24, §27).

---

## 3. Полезные tools и когда их применять

| Инструмент | Когда | Заметки |
|---|---|---|
| `read_file` | известный файл/чтение больших осмысленных кусков | не гадать содержимое |
| `grep_search` | точный символ/строка (имена функций, `TIC_INT_N_Pin`) | `includePattern` по типу файла |
| `file_search` | найти файл по имени/glob | |
| `semantic_search` | «где/как» по смыслу, незнакомый код | не для точных строк |
| Search subagent | исследование > 3 поисков | изолирует контекст, не дублировать поиск вручную |
| `insert_edit_into_file` | правка с `// ...existing code...` | после правки — `get_errors` только по этому файлу |
| `replace_string_in_file` | точечная замена с 3–5 строками контекста | предпочтительно для мелких правок |
| `get_errors` | валидация после каждой правки | не зацикливаться >3 раз на файле |
| `run_in_terminal` | сборка/прошивка/скрипты | одна команда за раз, ждать вывод |
| `tools/extract_pdf.py` | извлечь текст datasheet из PDF | результат рядом: `*.txt` |

Правило параллелизма: независимые чтения/поиски — батчем; правки и зависимые шаги — последовательно; `semantic_search` не параллелить.

---

## 4. Регистрация нового модуля в сборке (обязательный чеклист)

Managed build **не** авто-подхватывает новые файлы. При добавлении `Core/Src/<mod>.c`:

1. `Debug/Core/Src/subdir.mk` — добавить в `C_SRCS`, `OBJS`, `C_DEPS` и в правило `clean`.
2. `Debug/objects.list` — добавить `./Core/Src/<mod>.o`.
3. Заголовок — в `Core/Inc/<mod>.h`; подключить где используется.
4. Пересобрать `make -j`, проверить `text` вырос и 0 warnings.

Пропуск шага 1/2 → линкер не видит объект / «undefined reference».

---

## 5. Кейсы и извлечённые правила

### 5.1 Периферия вне .ioc (safety-таймер)
TIM16 как independent hard-timeout добавлен вручную в `USER CODE` секциях `main.c` (clock enable + NVIC + one-pulse), чтобы не регенерировать `.ioc`. Правило: если нужна одна safety-периферия — допускается ручная инициализация в `USER CODE`, с комментарием-обоснованием; крупные изменения конфигурации — через `.ioc` с проверкой diff.

### 5.2 IWDG без HAL-драйвера
HAL IWDG источник отсутствовал в проекте → реализовано прямой работой с регистрами (`watchdog.c`). Правило: не включать HAL-модуль, если его `.c` не в сборке; либо добавить драйвер осознанно, либо работать через регистры.

### 5.3 Reset diagnostics
`reset_reason.c`: захват и очистка RCC flags в самом начале `main` (до safe-init логики, влияющей на индикацию). Watchdog-reset → LED_ERROR и запрет возобновления импульса.

### 5.4 Health-gated watchdog
`Watchdog_Refresh()` вызывается только при консистентном power-path: latched fault допустим, если выходы реально safe (`Outputs_IsSafe()`); иначе refresh прекращается и MCU перезагружается. Не рефрешить безусловно и не из ISR.

### 5.5 Чистое ядро логики (host-testable)
Паттерн «pure core + HAL-обёртка»:
- `channel_map.c` — единственный источник преобразования 1..24 → decoder/address, без HAL.
- `tic_frame.c` — `Tic_OddParityBit`, `Tic_BuildFrame`, `Tic_CrcCcitt`, без HAL.
- `di_service.c` — снапшот/маска/FIFO 24 DI, без HAL.
Тесты в `tests/` линкуются на хосте. Обязательные значения каналов: `0,1,2,11,12,13,14,23,24,25,255`.

### 5.6 TIC10024 SPI-контракт
Выведен из `datasheets/tic10024-q1.txt` (SCPS268A) и зафиксирован в `docs/tic10024-spi-contract.md`: 32-битный кадр MSB-first, SPI mode 1 (CPOL0/CPHA1 → `SPI_PHASE_2EDGE`), same-frame read, odd parity на слове, INT_STAT read-to-clear на фронте CS. Исправлено в `main.c`: SPI1 → 8-bit, `/8` (2 МГц), NSS pulse disabled; EXTI PA11 RISING→FALLING (INT_N active-low). Правило: не сохранять плейсхолдеры bring-up (`SPI_DATASIZE_4BIT`, RISING edge) без подтверждения datasheet.

### 5.7 ISR — только флаг
INT_N ISR ставит `tic_event_pending`; весь SPI-обмен — в main-контексте. Оба EXTI-колбэка (rising/falling) на время bring-up, чтобы не терять событие; продакшн-фронт — falling.

### 5.8 DI numbering
Задокументировано жёстко: DI N ↔ bit N-1. Публичная нумерация 1..24; битовые индексы 0..23 не смешивать (то же для каналов).

### 5.9 STM32G0 boot-latch: чистая плата уходит в bootloader (LED тёмный)
**Симптом:** после первого программирования LED тёмный; heartbeat есть только сразу после «Run»
из IDE; кнопка NRST на плате и снятие/подача питания (POR) не запускают приложение.

**Диагностика (SWD, CubeProgrammer):**
```powershell
& $cli -c port=SWD mode=HOTPLUG --halt -r32 0xE000ED08 0x4   # VTOR
```
- `VTOR=0x1FFF0000` → исполняется **системный bootloader** (плохо).
- `VTOR=0x08000000` → исполняется приложение (ок).
- Flash при этом валидна: `0x08000000`=начальный MSP, `0x08000004`=Reset_Handler.

**Корневая причина:** STM32G0 при первом программировании ранее пустой flash аппаратно защёлкивает
«empty-check» флаг → принудительный уход в bootloader. Обычный software/NRST reset этот флаг **не**
переоценивает — только POR при уже непустой flash. Дополнительно у платы стоял `nBOOT_SEL=1`, из-за
чего физический вывод BOOT0 игнорировался и boot определялся битом `nBOOT0`.

**BOOT0 / option-байты (RM0444), важно не спутать:**
- `nBOOT_SEL=1` → пин BOOT0 **игнорируется**, источник = бит `nBOOT0`. Внешний pull на BOOT0 не влияет.
- `nBOOT_SEL=0` → источник = **физический вывод BOOT0**: `0`=Main Flash, `1`+`nBOOT1=1`=bootloader.
- Внешний pull-down на BOOT0 (у нас 100 Ω) → BOOT0=0 → загрузка из flash. Это «правильный» резистор;
  он НЕ может завести в bootloader. (100 Ω необычно мало, штатно 10 кΩ; на логику не влияет.)

**Фикс (сработал):** mass-erase → чистая прошивка+verify → `nBOOT_SEL=1→0` (запись option-байта делает
OBL launch и переоценивает empty-флаг при непустой flash) → **обязательный power-cycle (POR)**. После
этого NRST/reset и POR штатно стартуют приложение. Команды — см. §2 «Первый bring-up».

**Правило:** при первом запуске любой новой STM32G0-платы проверять VTOR; если `0x1FFF0000` —
применять последовательность §2. Не путать это с BOOT0-резистором и не менять схемные pull без
подтверждения `nBOOT_SEL`.

### 5.10 Debug makefile: `make` без цели запускает `clean`, не `all`
`Debug/Core/Src/subdir.mk` определяет цель `clean` (через `-include` в `Debug/makefile`) раньше,
чем сам `Debug/makefile` определяет `all:`. Make берёт **первую встреченную цель** как default —
поэтому голый `make -j` в `Debug/` реально выполняет `clean` и ничего не собирает (в логе будут
только строки `rm -rf ...`, без единого `arm-none-eabi-gcc`). Правило: всегда собирать явной целью:
```powershell
cd 'D:\Projects\STM32F4-main\l4-board-io-24\Debug'; make -j8 all > build.log 2>&1
```
Проверять успех по наличию `Finished building target: l4-board-io-24.elf` и блока
`arm-none-eabi-size` в конце лога, а не только по `$LASTEXITCODE` (голый `clean` тоже вернёт 0).

### 5.11 ADC current-sense driver (PR11, Этап 15)
Новый модуль `current_sense.h/.c`: ADC-калибровка (`HAL_ADCEx_Calibration_Start`), управление
`DIAG_EN` (PB2/ADC1_IN10 включается только на время выбранного канала — владеет только этот
модуль), полярный single-conversion опрос (`HAL_ADC_PollForConversion`, таймаут 2 мс) и raw→мА
конвертация по формуле из `04-master-switch.md` (`RCS=330 Ω`, `K=500`). `channel_output.c`
включает `DIAG_EN`/сбрасывает аккумуляторы сразу после успешного `Channel_Select()` (до
`MASTER_SW_EN=1`), сэмплирует раз за проход `Channel_Task()` в `PULSE_ACTIVE`, завершает пулл в
начале `BeginFlyback()` (CS/SNS не отражает ток после выключения канального MOSFET — см. HW-док).
Раздача raw ADC >= `CS_ADC_SATURATION_RAW` трактуется как fault-level, не как реальный ток.
Modbus-регистры `0x0302/0x0303` (текущий/пиковый ток) и `0x010C/0x0110..0x0112` (метрики
последнего импульса) читаются из этого модуля через `Channel_GetInstantCurrentMa()` /
`Channel_GetLastPulseCurrentStats()`. Полноценный burst-сэмплинг (10..50 kS/s, ADC+DMA/таймер),
per-channel baseline и калибровочные команды `DIAG_CMD_*` (`0x0320..0x0327`) — не реализованы,
это PR12 (диагностика канала).

### 5.12 Channel diagnostics driver (PR12, Этап 16)
Новый модуль `channel_diagnostics.h/.c`: диагностический импульс — это просто короткий
`Channel_Start(channel, test_ms)` с `test_ms` ограниченным `DIAG_T_TEST_MAX_MS` (10 мс,
compile-time потолок, протокол не может его поднять) — переиспользует ту же state machine,
safety invariants и независимый hard-timeout, не заводит отдельный силовой путь. Внутренний
конечный автомат (`DIAG_STATE_IDLE/WAIT_PULSE/WAIT_GAP`) опрашивается из `Diagnostics_Task()` в
основном цикле после `Channel_Task()`; между импульсами sweep/калибровки — пауза
`DIAG_SWEEP_GAP_MS`. Baseline — RAM-only массив на 24 канала (`i_mean/i_peak/i_stddev_ma`,
`valid`), калибруется усреднением `DIAG_CALIBRATION_PULSES` (3) импульсов подряд на одном
канале; персистентность — предмет PR13. Классификация (`ClassifyStats`): `saturated` (fault-level
ADC, см. PR11) → `OVERCURRENT` (используется и как обобщение для `SHORT` — по одному
измерению отличить их нельзя без анализа фронта тока); `i_mean < DIAG_OPEN_THRESHOLD_MA` →
`OPEN`; без baseline → `NOT_CALIBRATED`; в допуске `±DIAG_BASELINE_TOLERANCE_PCT` (40%) →
`OK`; вне допуска (в любую сторону) → `DEGRADED`. Реальный `Channel_HasFault()` во время
диагностики (`CHANNEL_STATE_FAULT`) → `TIMEOUT`/`OVERCURRENT`, **не** очищается автоматически
(`Channel_ClearFault()` тут не вызывается) и обязательно прерывает sweep/калибровку. Modbus:
`0x0320..0x0322` (RW, канал/длительность/опции: bit0=start, bit1=sweep_all, bit2=calibrate —
приоритет calibrate > sweep > start), `0x0323..0x0327` (R, статус/измеренный ток/baseline/флаги/
потолок). Не реализовано: персистентность baseline, различение `SHORT` от `OVERCURRENT` по
времени нарастания, host-side тесты классификации (модуль зависит от `HAL_GetTick()`).

### 5.13 Config storage driver (PR13, Этап 17)
Новый модуль `config_store.h/.c`: версионированная запись (`magic "L4CF"` + `version` + `length` +
payload + `crc16` в хвосте) в последней 2 КБ странице flash. Линкер-скрипт
`STM32G071K8UX_FLASH.ld` ужат с 64K→**62K** (`FLASH LENGTH = 62K`), последняя страница
(`0x0800F800..0x0800FFFF`, page 31) **исключена** из видимой линкеру области, чтобы код/данные
никогда не легли поверх конфига; доступ — по абсолютному адресу `CONFIG_FLASH_ADDR`, не через
секцию. Проверено по `.map`: FLASH-регион = `0x08000000 len 0xF800`, ни одна секция не заходит в
`0xF800+`. `Config_Init()` валидирует запись (magic/version/length/CRC16) на старте до
`ModbusDevice_Init()`; при любом несовпадении/стёртой flash — компайл-тайм safe defaults и
`Config_IsValid()==false`. Запись flash **только 64-битными double-word** (структура padded до
кратности 8 через `reserved[3]`), page-erase + program; ошибочный `FLASH_FLAG_ALL_ERRORS` на G0
**не существует** — HAL сам чистит/проверяет SR через `FLASH_WaitForLastOperation`, ручной
pre-clear убран. `Config_Save()` **отказывается** (без обращения к flash), если канал не в
`CHANNEL_STATE_SAFE` (многомиллисекундный stall flash не должен пересекаться с силовым путём) или
не прошёл `CONFIG_SAVE_MIN_INTERVAL_MS` (5 с, защита от износа). Modbus: `0x0400..0x0402`
(baud/parity/node_options), `0x0403/0x0404/0x0405` — write-only ключи `SAVE_CONFIG_KEY`(0xA55A)/
`RESET_KEY`(0xDEAD)/`FACTORY_DEFAULT_KEY`(0xCAFE), обрабатываются в `commit_write` (save →
factory_reset → reset; перед `HAL_NVIC_SystemReset()` обязательный `Outputs_EmergencyOff()`),
`0x0406` `CONFIG_CRC` (R), `0x0140+（N-1)` `CHAN_DI_MAP_N`, `0x0420..0x0422` DI verify/missing.
**Live-настройки** (реально влияют на поведение): `default_pulse_ms`/`max_pulse_ms` (сидятся в
`ModbusDevice_Init()` из config и ре-синкаются при записи `0x0107/0x010A`), `chan_di_map`.
**Stored-only** (валидируются и хранятся, но рантайм ещё не читает — задокументировано в каждом
getter): baud/parity (переинициализация UART требует переупорядочивания generated init — отдельная
задача), `min_break_ms`/DI-debounce/verify (safety-тайминги канала и TIC-side debounce ещё на
compile-time константах, AGENTS.md §22). Потолки не поднимаются через config (`max_pulse_ms`
клампится к `MODBUS_MAX_PULSE_MS`, §17). Персистентный `WATCHDOG_RESET_COUNT` — всё ещё RAM-only
(отдельное поле записи не добавлял). Линкер-варнинг «LOAD segment with RWX permissions» —
известный безобидный артефакт binutils ≥2.39 на STM32-скриптах (Cortex-M без MMU/NX), появился при
изменении раскладки сегментов, на корректность не влияет. Не проверено на плате: реальный
save/load цикл через flash, factory reset, soft-reset по ключу, сохранность конфига между POR.

---

## 6. Порядок работы над PR (проверенный цикл)

1. Прочитать `AGENTS.md` + релевантный этап плана.
2. Определить затронутый HW-контракт и safety impact; свериться с board layer/схемой при изменении pin-map/последовательностей.
3. Реализовать pure-логику отдельно от HAL, если применимо.
4. Зарегистрировать новые файлы в сборке (раздел 4).
5. `get_errors` на изменённых файлах.
6. `make -j` → 0 warnings, проверить рост `text`.
7. Прошить `-w ... -v -rst` при доступном ST-LINK.
8. Host-тесты (если есть нативный компилятор) — отдельно от заявлений о плате.
9. Отчёт по формату AGENTS.md §27: изменение, файлы, HW-сигналы, `.ioc`?, safe-state, timeout, сборка, тесты, что НЕ проверено на плате.

---

## 7. Открытые/отложенные HW-проверки (для будущих сессий)

- EN/WAKE полярность TIC, совпадение `DEVICE_ID`, осциллограмма CS-таймингов.
- Wetting current / CS_SELECT / THRES_COMP для switch-to-GND; домен device-CRC.
- Финальная нумерация DI против разъёма; INT→snapshot latency; поведение FIFO при burst-overflow.
- Полный bring-up каналов 1..24, break-before-make и flyback на осциллографе.
- Event ack через будущий Modbus (PR10).
- RS-485 DE timing на осциллографе; реальное срабатывание receiver-timeout (T3.5); framing/overrun на шине (PR9).
- Modbus на реальной шине: discovery/чтение info, запуск/abort импульса, дедуп по токену, ответы на общей RS-485 шине (PR10).
- Персистентный `WATCHDOG_RESET_COUNT` — всё ещё RAM-only (config storage PR13 добавил запись, но отдельного поля счётчика нет). Реальный save/load/factory-reset/soft-reset цикл config storage (PR13) на плате не проверен: нужен прогон через RS-485 + сохранность между POR.
