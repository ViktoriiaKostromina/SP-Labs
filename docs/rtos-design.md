# ShiftToken — організація на FreeRTOS

Продукт, MCU, SPI375kHz і UART115200 збережено. Ядро: official FreeRTOS-Kernel V11.1.0, source subset з UPSTREAM.json (archive+fileSHA), GCC/ARM_CM0, MPU0. На C031C6 немає BASEPRI/FPU/DWT; CM4F і NVIC priority grouping до цього порту не застосовуються. Порт захищає критичні секції PRIMASK; USART2 IRQ priority1, SysTick/PendSV — найнижчі.

| Task | Priority | Release | Initial reserved stack |
|---|---:|---|---:|
| inputs | 4 | delayUntil5ms; ADC кожні10ms |320words/1280B|
| rfid |3|delayUntil50ms; retry1000ms|320words/1280B|
| session |2|notification LF/event або1tick timeout; journalscan/export по сектору|512words/2048B|
| IDLE |0|kernel|128words/512B|

Inputs має найкоротший дедлайн й ADC без SPI. RFID ізольовано від parser/export, проте фізична шина спільна. Session є єдиним власником current/pending/session accounting, SD journal, parser і export. Створення задач лише на init. Queue16 містить копії кнопкових/UID подій; timeout0 і явні q_lost/q_high. LF ISR будить session через FromISR notification; RX ring256 і лічильники ЛР3 збережено. Deadline реакції не прирівнюється до факту enqueue: PA9 як раніше означає прийняття переходу до durable read-back. Очікування service+SPI вимірюється і може залишити FR failed.

Після затриманого виклику inputs/rfid пропущені releases не виконуються поспіль: наступна межа лишається на початковій фазі, а worker блокується до найближчої майбутньої межі. Це запобігає тривалому catch-up витісненню session та idle.

```mermaid
flowchart LR
  IRQ[USART2 ISR: ring256 + LF time] -->|notification| S[session p2: state + journal + commands]
  I[inputs p4: buttons5ms / ADC10ms] -->|queue16 copies| S
  R[rfid p3:50ms] -->|queue16 UID copy| S
  R --> M[SPI mutex with inheritance]
  S --> M
  I -->|short critical ADC snapshot| S
  I --> TX[UART mutex, complete line]
  R --> TX
  S --> TX
```

SPI mutex тримається від CS active до CS inactive; SD і RF не можуть перервати один одному HAL transaction. Mutex UART охоплює один рядок. SPI owner може писати UART тільки після зняття CS; у log немає SPI API — циклу lock order немає. Emit використовує локальний буфер замість спільного app.message; state і journal не захищаються довгими critical sections. ADC snapshot копіюється в короткій critical section.

Heap_4 reserved6144B включає TCB, stacks, queue та два mutex. C heap128B окремо; MSP1024B. Резерви — стартові, peak/HWM і мінімальний heap мають походити з MCU. configCHECK_FOR_STACK_OVERFLOW2, mallocFailedHook і assert з прямим bounded UART без mutex; fatal зупиняє цей MCU. Runtime stats uint64 microseconds; TASK виводить high/low32, бо nano printf не слід вважати сумісним з %llu. Runtime=hi·2^32+lo.

SysTick має єдиний wrapper: HAL_IncTick перед kernel tick, без blocking операцій в ISR. Замість другого таймера збережено baseline HALtick+VAL. При1000Hz це той самий метод/quantum1ms; при100Hz HAL uwTickFreq=10ms, micros враховує quantum і VAL. Це явне відхилення від прикладу з перенесенням HAL на інший таймер: спільний власник вектора забезпечує один increment, а HAL timeout при100Hz грубіший. Цей наслідок належить експерименту, не приховується. pdMS_TO_TICKS для worker periods округлюється вгору;5ms у100Hz стає10ms, без нульової затримки.

Trace GPIO PA10/11:00IDLE,01inputs,10rfid,11session. PA12 — kernel tick wrapper (без прологу/епілогу вектора); PB6 — lower notify→high first statement; PB7 — ISR notification→high. Software timing включає preemption/wait; runtime stats приписує поточній задачі також IRQ і частину ядра, тому не є чистим корисним CPU-time. Tick total не включає PendSV; notify handoff — вимір повного API+dispatch, не чистої assembly інструкції. Усі абсолютні числа є simulator results, з перевіркою VCD.

Розширення runtime clock відрізняє справжнє переповнення32bit від невеликого зворотного читання HALtick+VAL. Мале відхилення утримує попереднє значення, збільшує clk_back і clk_max; воно не додає помилкові2^32мкс. У звіті ці лічильники та сума часу задач перевіряються окремо.

Шість OS experiments: bench1 містить32notify/32ISR,32mutex/32binary inversion,100ms starvation іqueue4/100nonblocking sends. bench2 — small stack96words +400B local, check2; bench3 — та сама провокація check0. Heap128 запускає справжній allocator failure. Tick100 — повний S3 продукту. Це окремі diagnostic ELF, вони не замінюють frozen product S1/S2/S3.
