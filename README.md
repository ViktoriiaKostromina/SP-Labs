# ShiftToken

Термінал обліку робочих сесій для Nucleo-C031C6. MFRC522 зчитує UID 4/7, потенціометр задає код роботи, дві кнопки керують паузою й завершенням. Перехід підтверджується після запису сектора microSD і читання з перевіркою CRC32.

`make build` створює ELF, HEX та BIN у `firmware/build`, а `make test` запускає перевірки драйверів і прикладних автоматів. Проєкт використовує образ збірки, описаний у `docker/Dockerfile`. Звичайна конфігурація Wokwi запускає виміряний HEX із `docs/firmware/lab5` та окремий образ `sim/demo.img`. UART працює на 115200 8N1. Команди: status, pause, resume, close, sessions, export, stats, selftest, tasks, stack, qstat, capture.

У `firmware/AO` реалізовано автомати Panel, Shift, SpiLedger і Console. Вони використовують QP/C v8.1.6 (1a078e8ff21e36ab7c3a2b98a09e43712f18ec9e), порт FreeRTOS, ядро V11.1.0 та tick 1000 Гц. Ліцензія QP/C: GPL-3.0-or-later або комерційна Quantum Leaps. Тексти умов містяться у `firmware/Middlewares/QPC/LICENSE.txt` і `firmware/Middlewares/QPC/LICENSES/`. Походження компонентів ядра зазначене у `firmware/Middlewares/FreeRTOS/UPSTREAM.json`.

Діагностика черг, пулів та порядку обслуговування збирається окремо через `tests/diagnostic.mk` під Linux. Вона використовує порт ядра для POSIX і власні тестові задачі.

Для відтворення зупинки під відлагоджувачем звичайний образ утримує причину FATAL. Команда `make release` збирає той самий термінал з обмеженим очікуванням завершення UART та системним скиданням після фатального порушення. Вихідні файли цієї конфігурації містяться у `firmware/build-release`.

Окремі діагностичні конфігурації для аналізу SPI збираються через `make build FW_OPTIONS="BUILD_DIR=build-spi-owner SPI_EXPERIMENT=owner"` та `make build FW_OPTIONS="BUILD_DIR=build-spi-mutex SPI_EXPERIMENT=mutex"`. У другій конфігурації Panel виконує RFID безпосередньо під тим самим м’ютексом, який SpiLedger утримує до кінця перевірки SD. В обох конфігураціях RFWAIT містить кількість обслужених релізів, найбільше очікування, об’єднані релізи, абсолютний джитер і вибірковий пік черги.

[Звіт ЛР5, вимірювання та межі чотирьох FR](docs/lab5-report.md) · [Порівняння трьох версій](docs/comparison.md).
