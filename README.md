# ShiftToken · FreeRTOS-B

Термінал обліку робочих сесій для Nucleo-C031C6. Версія для порівняння з активними об’єктами ЛР5.

[Вимоги](docs/PRD.md) · [Виміряні файли й контрольні суми](docs/firmware/lab4/identity.json)

Для відтворення у Docker з кореня проєкту виконайте

```sh
make image
docker run --rm -v "$PWD:/workspace" -w /workspace shifttoken-build:lab2 make -C firmware all BUILD_DIR=build-l4-runtimeclock20261115-product1000 BUILD_ID=37899b940a93a700 BENCH=0 TICK_HZ=1000
python3 tools/create_sd_image.py --path sim/lab4-demo.img
```

Wokwi завантажує збережений виміряний образ. UART працює на 115200 8N1.

[Звіт ЛР4](docs/reports/Лабораторна_робота_4_Вікторія_Костроміна_ІО-36.pdf).

[Порівняння, пропуски строків і перервані S2](docs/lab4-report.md).
