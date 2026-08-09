# RS-485 / Modbus RTU test scripts

Скрипт `tools/controller_rs485_test.py` предназначен для HIL-проверки контроллера `l4-board-io-24` через RS-485 на хосте Windows/Linux/macOS.

Что умеет:

- сканировать адреса узла `1..16` и **запоминать активный найденный адрес** в `tools/controller_test_context.json`;
- считывать DI из регистров `0x0200..0x0203`;
- запускать импульс открытия замка на **канале 2**;
- читать диагностику и другие **реально внедрённые** в прошивке регистры MODBUS.

## Зависимость

```powershell
python -m pip install -r D:\Projects\STM32F4-main\l4-board-io-24\tools\requirements-rs485-tests.txt
```

## Быстрый старт

Самопроверка CRC/декодера без оборудования:

```powershell
python D:\Projects\STM32F4-main\l4-board-io-24\tools\controller_rs485_test.py self-test
```

Поиск контроллера на `COM7` c автоматическим подбором стандартной скорости:

```powershell
python D:\Projects\STM32F4-main\l4-board-io-24\tools\controller_rs485_test.py --port COM7 --baud auto scan
```

Полный прогон: scan + DI + импульс замка 2 + диагностика:

```powershell
python D:\Projects\STM32F4-main\l4-board-io-24\tools\controller_rs485_test.py --port COM7 --baud auto full
```

После успешного `scan` адрес и скорость запоминаются в `tools/controller_test_context.json`, после чего можно запускать короткие команды без `--address` и без повторного указания `--baud`.

## Отдельные проверки

Чтение DI:

```powershell
python D:\Projects\STM32F4-main\l4-board-io-24\tools\controller_rs485_test.py di
```

Импульс открытия замка 2:

```powershell
python D:\Projects\STM32F4-main\l4-board-io-24\tools\controller_rs485_test.py pulse-lock2 --pulse-ms 300
```

Чтение диагностики и внедрённых регистров:

```powershell
python D:\Projects\STM32F4-main\l4-board-io-24\tools\controller_rs485_test.py diagnostics
```

Ультракороткая диагностика выбранного канала с HIL raw-telemetry (`SNS`):

```powershell
python D:\Projects\STM32F4-main\l4-board-io-24\tools\controller_rs485_test.py --port COM7 --baud 115200 --address 1 diag-channel 2
```

Этот режим запускает один bounded diagnostic pulse через `DIAG_CMD_*`, затем
читает `DIAG_RESULT_*`, last-pulse current metrics и raw-регистры
`0x0117..0x011F`. Он предназначен для повторяемых HIL-снимков конкретного
канала, например сравнения исправного канала с КЗ/обрывом.

По умолчанию используется `--t-test-ms 1`. Прошивка дополнительно
останавливает импульс сразу после первого saturated `SNS` sample
(`raw >= CS_ADC_SATURATION_RAW`), поэтому фактическое включение КЗ-канала не
должно длиться до конца запрошенного окна. В отчёте это видно по
`saturation_ratio=1.0`, `DIAG_FLAG_SATURATED` и
`diag_result_status=OVERCURRENT`.

Polling scan пограничных состояний каналов:

```powershell
python D:\Projects\STM32F4-main\l4-board-io-24\tools\controller_rs485_test.py --port COM7 --baud 115200 --address 1 poll-boundary --start-channel 1 --end-channel 4 --repeats 2
```

`poll-boundary` повторяет 1 ms diagnostic probe по диапазону каналов и читает
DI до/после каждой пробы. Итоговая классификация:

- `OPEN_NO_SOLENOID` — raw/current около нуля, DI open;
- `SOLENOID_PRESENT` — ток есть, saturation нет;
- `SHORT_OR_OVERCURRENT` — saturated raw/SNS, `OVERCURRENT`;
- DI состояние дополнительно выводится как `DI=C`/`DI=O`.

## Что читает команда `diagnostics`

Скрипт читает не только протокольную документацию, но и ориентируется на реально реализованные в `Core/Src/modbus_device.c` регистры:

- `0x0000..0x000F` — device info и статус;
- `0x0105..0x0107`, `0x010A`, `0x010C..0x010F`, `0x0110..0x0112`, `0x0117..0x011F` — состояние/статистика последнего импульса и HIL raw-telemetry по `SNS`;
- `0x0200..0x0203` — DI snapshot;
- `0x0300`, `0x0302`, `0x0303`, `0x030B`, `0x030C` — диагностика питания/сбросов, которые реально реализованы сейчас;
- `0x0320..0x0327` — блок диагностики канала;
- `0x0400..0x0406`, `0x0420..0x0422` — конфигурация и DI verify.

Начиная с HIL-расширения телеметрии скрипт также декодирует raw-метрики `SNS`
(`raw_mean/stddev/min/max/first/last`, число saturation-сэмплов и число
отброшенных settle-сэмплов). Это полезно именно для подстройки следующей
ревизии PCB: можно сравнивать, насколько быстро выходит на полку `SNS`, где
начинается насыщение ADC и есть ли запас по `RCS` / фильтру / clamp.

## Важное замечание про `CMD_SEQ`

Прошивка использует `CMD_SEQ` (`0x0105`) для дедупликации повторных команд запуска/abort. Поэтому `pulse-lock2` автоматически увеличивает `CMD_SEQ` и сохраняет последний использованный номер в контексте. Это позволяет безопасно повторно запускать скрипт без «немого» игнорирования команды.

## Выходные файлы

- `tools/controller_test_context.json` — сохранённый активный адрес/скорость/последний `CMD_SEQ`;
- `tools/last_rs485_test_report.json` — JSON-отчёт последнего полного прогона `full`;
- `--output <path>` — любой пользовательский JSON-отчёт.
