# Notice

## LILYGO board details

The board details in `led_web/led_board.h` and `led_web/led_board.c` come from LILYGO's documentation and examples for the T5 E-Paper S3 Pro. The Lite shares its schematic. No upstream source file is copied.

- Repository: [Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO](https://github.com/Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO/tree/87436b5c9d0d4fc09f44ef43a4fb5d41a757494a), branch `H752-01`, commit `87436b5c9d0d4fc09f44ef43a4fb5d41a757494a`.
- Pins: front light `BL_EN` on GPIO11 with the 1 kHz PWM limit, BOOT on GPIO0, and the e-paper and I2C pins, from `docs/pinmap.md` and `hardware/T5 E-paper S3 Pro V1.0 24-12-24.pdf`.
- E-paper set-up: VCOM 1560 mV, a 17 MHz pixel clock, the `EPD_ROT_INVERTED_PORTRAIT` rotation and `EPD_LUT_64K`, from `examples/factory/main/main.cpp` and `examples/factory/main/ui_port.cpp`.

The repository has no `LICENSE` file, and these files carry no licence or copyright notice. They are published by LILYGO (ShenZhen XinYuan Electronic Technology Co., Ltd).

## epdiy

The e-paper is driven by [epdiy](https://github.com/vroland/epdiy) 2.1.3 by Valentin Roland and contributors. It is LGPL-3.0-or-later and comes from the ESP Component Registry as `vroland/epdiy` (`led_web/idf_component.yml`). It is linked unmodified and is not copied into this repository. Its `lilygo_board_s3` board definition drives this board's TPS651851 and PCA9535.
