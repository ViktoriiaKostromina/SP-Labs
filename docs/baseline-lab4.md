# Базова лінія ShiftToken для ЛР4

ЛР3: Nucleo-C031C6, 48 МГц, SPI375 кГц, UART115200 8N1, STM32 HAL, native Wokwi VS Code 4.1.0. Звичайний апаратний pinout і MFRC522 з ЛР2 збережені. Автоматичні досліди використовують окремий fixture SPI/GPIO, native SD та ADC. Результати fixture не є виміром фізичного RF.

Build ID `4553ba0c86129c6f`. Виміряний ELF SHA-256 `4b24d72e112c3baa9b56cf588f3734144db9a257372dac9384150aead97b67bb`, HEX `dbf61f47178dc1f684d472c70336b27e9e2e741aa2651abb0834fa9b3c55668b`. Повний локальний архів ELF/HEX/BIN, map, .su, дисасемблер, вихідний snapshot і список хешів: Lab03/Work/frozen.

## Умови повторення

| Сценарій | Вхід і тривалість |
|---|---|
| S1 | fixture mode1, новий пустий 8 MiB образ, ADC центр, без команд/карток, ≥60000 мс MCU. |
| S2 | mode2, пустий образ; старт картки на 5 с, кожні 120 с, утримання 2 с; PAUSE +30 с, RESUME +50 с, CLOSE +60 с; status кожні 10 с; ≥3600000 мс неперервного MCU часу. |
| S3 | mode3, seed 0x19a73505, новий образ. 30 карток поперемінно UID4/7, 30 PAUSE на випадковому зсуві 5…89 мс у вікні запису, 30 CLOSE; ~20 status/с і export через 6,5 с після 37 с. ≥120000 мс MCU. |
| Відмова | mode4: ID відсутній до 1900 мс, B-конфлікт, від’єднання, no IRQ, BCC, CRC і повернення. ≥30000 мс. |
| Межа | mode1, образ із 78 записами S3, ступені1/5/10/20/40/80 команд/с по10 с; export у верхніх ступенях. |
| Flood | mode1, той самий образ, export і burst512 рядків status, далі stats. |
| Recovery | mode1, seed із двома valid секторами та 17 байтами torn seq3, той самий MCU і SPI. |
| Startup | 30 окремих native стартів із пустим образом; raw BOOT, DEVICE і VCD кожного. |

Команди від Git-кореня: `python3 tools/lab3_workspace.py ...`, `python3 tools/lab3_collect.py ...`, `python3 tools/lab3_vcd.py ...`. Точні параметри, окремі порти, запуск власного Wokwi і керування вікном — у локальному GUIDE ЛР3. У тесті не змішувати runtime з host arrival і не склеювати частини S2.

Періоди: кнопка5мс, ADC10мс, RFID50мс, retry1000мс, heartbeat1000мс. Мітка USART LF з ISR; PA7 ADC, PA9 від прийняття до read-back. `stats`: task min/avg/max, Jitter min/max, skipped, busy %, stack watermark та heap arena. `tools/lab3_vcd.py`: sourceSHA, ADC, paired input→reaction→durable, невідповідні фронти, VCD vs store_us. В S2 D5 = LED для буфера аналізатора, в S1/S3 D5 = TX; інші сигнали відповідають input.json. Нативний VCD 1ns-unit, експорт .sr 4 МГц для читання UART.

## Результати і гіпотези

Короткі вимірювання: S1 61015 мс, S3 121015 мс MCU. S3: кнопка max224,404 мс і 12 з 30 overlap PAUSE без реакції; RFID durable max253,575 мс, UART LF→ACK max1786,210 мс, export max3746,530 мс. SD commit max137,616 мс; 78 перевірених секторів. У номіналі export32 2637,526 мс. Linker flash23268 B, RAM6152 B із резервами; stack painting S3 848 B, heap arena0 B.

S2 верифіковано у Wokwi: 3601000 мс MCU, 3602 послідовних heartbeat і 120 секторів із коректним CRC (30 сесій). Найбільший проміжок heartbeat 1185 мс, стек 864 Б, heap 0–0 Б, CPU в середньому 32,92%, максимум 68%. Найбільші LF→ACK 14,227 мс і commit 137,411 мс. [Результат](metrics/lab3/S2/S2.result.json), [верифікація експорту](metrics/lab3/S2/export-verification.json), [VCD](captures/lab3/S2.vcd.gz).

Повторити всі гіпотези [реєстру обмежень](limitations.md). У ЛР4 повторити обидві версії в один день за тими самими входами, MCU/baud, способом відліку та stack/heap методом. Окремо оцінити kernel flash/RAM, ISR→task/context/tick та дедлайни і шість RTOS сценаріїв методички. Додаткові задачі/ОС зараз не реалізовані.
