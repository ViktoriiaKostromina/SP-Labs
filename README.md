# ShiftToken · Суперцикл

Термінал обліку робочих сесій для Nucleo-C031C6. Версія для порівняння з активними об’єктами ЛР5.

[Вимоги](docs/PRD.md) · [Виміряні файли й контрольні суми](docs/firmware/lab3/identity.json)

Для відтворення у Docker з кореня проєкту виконайте

```sh
make image
docker run --rm -v "$PWD:/workspace" -w /workspace shifttoken-build:lab2 make -C firmware all BUILD_DIR=build BUILD_ID=4553ba0c86129c6f
python3 tools/create_sd_image.py
```

Wokwi завантажує збережений виміряний образ. UART працює на 115200 8N1.

[Звіт ЛР3](docs/reports/Лабораторна_робота_3_Вікторія_Костроміна_ІО-36.pdf).

[Сценарії, UART, VCD та результат S2](docs/lab3-report.md).
