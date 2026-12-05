# T5S3 Pro Lite LED Web

The LILYGO T5 E-Paper S3 Pro Lite has no RGB LED. Its warm front light, which lights the 4.7" e-paper from the front, is the closest thing to a lamp, so this project uses it as one. You control it from the BOOT button, a web page or EspHub. The e-paper shows the state.

## BOOT button

BOOT is the upper key on the left side.

| Action | Result |
|---|---|
| Click | Next effect: Steady, Breathe, Candle, Blink, Off |
| Hold for 0.7 s | Next brightness: 10, 25, 50, 75, 100%. Off switches to Steady so the new level shows. |

Settings are saved 2 s after the last change and restored at boot. The default is Steady at 50%.

The light is one warm-white LED string, so an effect only shapes its brightness:

- **Breathe** fades in and out every 4 s.
- **Candle** flickers between 55 and 100% of the set level.
- **Blink** switches on and off once a second.

The PWM duty follows the square of the level, so 50% looks about half as bright as 100%. Any level above zero gets at least 1% duty.

## E-paper

The 540×960 portrait screen shows:

- the EspHub connection;
- a gauge with the brightness;
- the effect and its position;
- the five effects, with the current one filled;
- the web address, or "Connecting to Wi-Fi...";
- the button help.

The panel refreshes only when something on it changes. It waits 0.5 s after the last change and refreshes at most every 1.5 s. The first refresh and every tenth one flash the whole panel to clear ghosting; the others are non-flashing GL16 updates. Breathe and Candle keep running between refreshes. They can pause for about a second while the panel refreshes, because epdiy's render tasks take both cores.

## Web page

- LAN: `http://<device-ip>/`, shown on the e-paper once Wi-Fi is up.
- Anywhere: `https://<device-slug>.esphub.sh` through the EspHub tunnel. You sign in with the EspHub account that owns the device. The tunnel's TLS buffers live in the board's 8 MB PSRAM (`EH_TUNNEL_CONFIG_DEFAULT()`).

The page polls every 2 s, so button presses show up in the browser.

### API

| Method | Path | Body | Response |
|---|---|---|---|
| `GET` | `/api/state` | | Status JSON |
| `POST` | `/api/state` | `{"effect":"breathe","brightness":75}`, `{"next":"effect"}` or `{"next":"brightness"}`. Absent fields are kept. | Status JSON, or `400` with `{"ok":false,"error":...}` |

Status JSON: `{"board":"T5S3 Pro Lite","effect":"breathe","effects":[...],"levels":[10,25,50,75,100],"brightness":75,"ip":"192.168.1.42","hub":true}`.

## EspHub

- **`devices_send`:** the payload is `"status"`, `"next"` (next effect), or the same object as `POST /api/state`. A message with an ID gets the status JSON as its reply; read it with `logs_read`.
- **Console command:** `led [status|next|effect <name>|brightness <0..100|next>]`.
- **Events:** every change is logged with `ESP_LOGI` and sent as an `led_state` event with its source: `button`, `web`, `esphub` or `command`.

## Hardware

Pins come from the board's schematic, `T5 E-paper S3 Pro V1.0 24-12-24`, as listed in `docs/pinmap.md` of [Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO](https://github.com/Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO/tree/87436b5c9d0d4fc09f44ef43a4fb5d41a757494a). LILYGO's README says the Lite and the Pro share that schematic; the Lite has no LoRa or GPS.

| Function | Pin | Notes |
|---|---|---|
| Front light | GPIO11 (`BL_EN`) | EN of the PT4103B23F LED boost driver. LEDC PWM at 1 kHz, 12-bit. `pinmap.md` asks for at most about 1 kHz. |
| BOOT button | GPIO0 | Low while pressed |
| E-paper | ED047TC1: 8-bit data on GPIO5–8 and GPIO15–18, CKH 4, CKV 48, STH 41, LE 42, STV 45 | Driven by [epdiy](https://github.com/vroland/epdiy) 2.1.3 with its `lilygo_board_s3` board definition |
| E-paper power | TPS651851 and PCA9535 on I2C GPIO39/40 | VCOM 1560 mV and a 17 MHz pixel clock, as in LILYGO's factory firmware |

The second key on the left side goes to PCA9535 IO1_2. LILYGO's Lite pin-map image calls it IO48. epdiy drives that PCA9535 port as outputs for the e-paper power sequence, so this project does not read the key.

Not tested on real hardware.
