# awesome-lilygo-t5

EspHub projects and firmware examples for the LILYGO T5 e-paper series.

## On EspHub

[EspHub](https://esphub.ai) gives coding agents such as Claude Code, Codex, and Cursor MCP tools to build, wirelessly OTA-flash, roll back, and remotely access ESP32 boards. The projects in this repository are published to the EspHub catalog and can be installed over the air.

- **Board pages:** [LILYGO T5 E-Paper S3 Pro Lite](https://esphub.ai/boards/lilygo/t5s3-pro-lite)
- **Project pages:** [T5S3 Pro Lite LED Web](https://esphub.ai/projects/t5s3-pro-lite-led-web)
- **Compare:** [ESP32-S3 boards with display](https://esphub.ai/boards/best/esp32-s3-display) · [ESP32 e-paper boards](https://esphub.ai/boards/best/esp32-epaper) · [Battery-powered ESP32 boards](https://esphub.ai/boards/best/esp32-battery)
- **Browse:** [All LILYGO boards](https://esphub.ai/boards/lilygo) · [All ESP32 boards](https://esphub.ai/boards) · [All projects](https://esphub.ai/projects)

## Supported Boards

| Board ID | Model | SoC | Flash | PSRAM |
|---|---|---|---|---|
| `lilygo/t5s3-pro-lite` | LILYGO T5 E-Paper S3 Pro Lite | `esp32s3` | 16 MB (Quad) | 8 MB (Octal) |

## Projects (1)

| Slug | Name | Boards | EspHub Project ID |
|---|---|---|---|
| [t5s3-pro-lite-led-web](projects/t5s3-pro-lite-led-web) | T5S3 Pro Lite LED Web | `lilygo/t5s3-pro-lite` | `db995382-f043-40d4-9856-385be2a77270` |

## Local Validation & Build

```bash
npm run validate
npm test
python3 scripts/build.py --all --out dist
```

## Return to EspHub Bootloader

For an in-app **Return to EspHub Bootloader** action, include `eh_agent.h` and call `eh_enter_bootloader()` after `eh_agent_start()` succeeds. The device restarts on success. If the call returns an error, report it in the application.

Without network access, hold **BOOT** on the left side, press **RST** on the right side, then release BOOT to enter the ROM download mode and flash the EspHub Bootloader again over USB.
