# Результат ЛР3 ShiftToken

[PDF звіту](reports/Лабораторна_робота_3_Вікторія_Костроміна_ІО-36.pdf) · [Задачі](tasks.md) · [Межі super loop](limitations.md) · [База для ЛР4](baseline-lab4.md).

На Nucleo-C031C6 одна bare-metal прошивка читає UID і потенціометр, веде сесії, відповідає через UART і перевіряє запис журналу читанням microSD. На stress-сценарії виявлено перевищення дедлайнів FR-01, FR-03 і FR-07. Підтверджено host regression, ARM-збірку, S1, S3 та додаткові короткі сценарії на одному ELF.

S2 верифіковано у Wokwi: 3601000 мс MCU, 3602 послідовних heartbeat і 120 секторів із коректним CRC (30 сесій). Найбільший проміжок heartbeat 1185 мс, стек 864 Б, heap 0–0 Б, CPU в середньому 32,92%, максимум 68%. Найбільші LF→ACK 14,227 мс і commit 137,411 мс. [Результат](metrics/lab3/S2/S2.result.json), [верифікація експорту](metrics/lab3/S2/export-verification.json), [VCD](captures/lab3/S2.vcd.gz).

- [Ідентичність збірки](metrics/lab3/identity.json), [стек](metrics/lab3/stack-static.json) і [пам’ять по модулях](metrics/lab3/memory-by-module.json).
- [S1](metrics/lab3/S1/S1.result.json), [репетиція S2](metrics/lab3/S2-rehearsal/S2-rehearsal.result.json), [S3](metrics/lab3/S3/S3.result.json), [пари GPIO/MCU](metrics/lab3/S3/vcd.result.json).
- Попередні перервані спроби S2: [спроба 1](metrics/lab3/S2-attempt1/S2.result.json), [спроба 2](metrics/lab3/S2-attempt2/S2.result.json), [спроба 3](metrics/lab3/S2-attempt3/S2.result.json); raw UART/SD лежать поруч.
- [Таблиця вимірів](metrics/lab3/timing.csv), [SHA сирих і стиснутих доказів](metrics/lab3/compressed-provenance.json), [VCD і PulseView](captures/lab3), [кадри демонстрації](screenshots/lab3).

Відновлення SD перевірено через torn sector у секторному образі; цей дослід не характеризує атомарність внутрішнього FTL. Native UID7/WUPA має описані обмеження моделі, а правильні цифрові каскади перевірено через SPI-фікстуру і host.
