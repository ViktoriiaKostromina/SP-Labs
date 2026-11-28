# Обробка подій у ShiftToken

| AO | Пріоритет | Подія та результат |
|---|---:|---|
| Panel | 4 | Кожні 5 мс знімає стан кнопок, кожні 10 мс отримує ADC. Передає прийняті KEY та ADC до Shift. |
| Shift | 3 | Зберігає UID, код роботи та проміжки часу. Після APPEND чекає STORED з відповідним номером, наступні зміни відкладає. |
| SpiLedger | 2 | Володіє SPI1. Обслуговує RFID та запити Shift до SD, перевіряє запис повторним читанням і CRC. |
| Console | 1 | Приймає рядки UART і передає команди Shift. Після завершення TX звільняє буфер, RECORD_SENT дозволяє продовжити експорт. |

[Переходи станів](statecharts/states5.png) · [Взаємодія](statecharts/actors.png) · [Послідовність у S3](statecharts/sequence5.png) · [Витіснення](statecharts/preemption5.png) · [Сигнали та типи подій](../firmware/AO/events.h).
