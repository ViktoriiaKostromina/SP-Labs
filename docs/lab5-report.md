# ShiftToken під навантаженням

[Український звіт](reports/Лабораторна_робота_5_Вікторія_Костроміна_ІО-36.pdf) · [Активні об’єкти](qp-design.md) · [Порівняння](comparison.md) · [ELF і контрольні суми](firmware/lab5/identity.json).

У S3 карта, кнопки та команди конкурують із перевіркою сектора microSD. 13 записів пройшли перевірку CRC, 12 мали замкнений імпульс підтвердження. У неперервному вікні UART отримано 18 с із 120 с. Максимальні строки порушено для FR-01, FR-03, FR-07 і FR-08. Окремий експорт 32 записів зайняв 18,064 с при межі 3 с.

[UART S3](metrics/lab5/FinalS3/uart.raw) · [Пари фронтів і записів](metrics/lab5/FinalS3/paired-journal.json) · [VCD S3, gzip](captures/lab5/FinalS3/signals.vcd.gz) · [Експорт](metrics/lab5/SeededExportComplete/export-only.result.json).

У репетиції S2 за 241 с отримано вісім CRC-записів та сім відмов RFID. Годинну стабільність QP/C не підтверджено. Окремий тест відмови датчика зафіксував відновлення через 707 мс.

[Репетиція](metrics/lab5/Rehearsal/S2-rehearsal.result.json) · [Відмова й повернення датчика](metrics/lab5/FinalFault/fault.result.json).
