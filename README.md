# Smart Plant Monitoring

BCA152 Microcontrollers · Project 1

The ESP32-S3 checks the soil, air temperature and relative humidity every five seconds. It sends a message when a condition persists and when the soil returns to normal. The owner decides when to water the plant.

Our instructor approved the BME280 in place of the DHT22 and the change from X to the messaging channels below. Our team received alerts through Gmail, WhatsApp, Telegram, Discord and Messenger during the earlier board test. The [test record](docs/results/README.md) distinguishes that run from the later offline checks.

[Technical report](technical-report.pdf) · [Wiring](docs/architecture/wiring.svg) · [FreeRTOS tasks](docs/architecture/freertos-tasks.svg) · [Data flow](docs/architecture/data-flow.svg) · [Account setup](docs/services.md)

![Sensor inputs, ESP32-S3 and five notification services](docs/architecture/system-block.svg)

## Build in VS Code

Open **Project 1 - Smart Plant Monitoring.code-workspace** with the PlatformIO IDE extension. The firmware uses C and ESP-IDF with FreeRTOS. The selected board profile is `esp32-s3-devkitc-1` with flash and PSRAM settings for the **ESP32-S3 N16R8**. The stock PlatformIO board label can still show N8. The generated configuration selects 16 MB flash and octal PSRAM. The factory app partition is 4 MB.

| Tool | Version used |
| --- | --- |
| PlatformIO Core | 6.2.0 |
| Espressif 32 platform | 7.0.1 |
| ESP-IDF | 6.0.1 |
| Xtensa GCC | 15.2.0 |
| Host tests | Apple Clang 21.0.0, C11, POSIX shell |

1. Choose **Terminal → Run Build Task** to compile. A fresh checkout works with no accounts and no board. An empty Wi-Fi name selects sensor-only operation.
2. Choose **Terminal → Run Test Task** for the native C checks. These require a local C compiler and `sh`. They do not access any accounts.
3. To enable notifications, copy [include/secrets.example.h](include/secrets.example.h) to `include/secrets.h` only if that private file is absent. Follow the [account checklist](docs/services.md). After adding or removing the private header, run `pio run -e esp32s3_n16r8 -t clean` and rebuild so the compiler picks up the change.
4. For a hardware demonstration, use **List USB ports** with the board connected through its UART USB port. Run **Upload ESP32-S3** only on the intended port. Use **Serial monitor** at 115200 baud. Stop the monitor before uploading again.

You can also run both checks from the project directory.

```sh
pio run -e esp32s3_n16r8
sh test/run.sh
```

## Wiring

Use the module labels and the [signal diagram](docs/architecture/wiring.svg). Both sensors share ground with the board.

| Part | Signal | ESP32-S3 connection |
| --- | --- | --- |
| BME280 breakout | VCC or VIN, GND | 3V3, GND |
| BME280 breakout | SDA or SDI | GPIO40 |
| BME280 breakout | SCL or SCK | GPIO41 |
| BME280 with mode pins | CSB, SDO | 3V3, GND for address `0x76` |
| Capacitive soil probe | VCC, GND | 3V3, GND |
| Capacitive soil probe | AOUT or AO | GPIO1, ADC1 channel 0 |

The sensor task probes `0x76` and `0x77`. Use 3.3 V compatible modules. If the breakout lacks pull-ups, fit a 4.7 kΩ pull-up on each I²C line to 3V3. Leave GPIO40 and GPIO41 free of external JTAG connections. See the [ESP-IDF I²C guide](https://docs.espressif.com/projects/esp-idf/en/v6.0.1/esp32s3/api-reference/peripherals/i2c.html) and [BME280 specifications](https://www.bosch-sensortec.com/products/environmental-sensors/humidity-sensors-bme280/). The included [Bosch BME280 SensorAPI](https://github.com/boschsensortec/BME280_SensorAPI/tree/c90d419492e26dd95586598a794e65eb2760753a) uses the [BSD 3-Clause license](components/sensors/bosch/LICENSE).

## Calibration and alerts

The dry pot produced **2,945–3,024 mV** over 43 readings. The wet pot produced **1,656–1,748 mV** over six. The current [calibration constants](components/monitoring/include/monitoring.h) round the recorded averages to 2,980 mV for dry and 1,700 mV for wet. Higher voltage means drier soil.

`moisture = clamp(100 × (2980 − millivolts) / (2980 − 1700), 0, 100)`

This relative index describes this probe and pot. The outer portions of the measured span flag the dry and wet ends, with a broad middle band to avoid frequent alerts during ordinary variation. Repeat both reference measurements at a consistent depth when changing the probe or soil. Tune the bands to the plant.

| Reading | State |
| --- | --- |
| Below 30% | DRY |
| 30% through 75% | NORMAL |
| Above 75% | WET |
| Invalid sensor data or a sample older than 10 s | SENSOR_FAULT |

Each state requires three consecutive matching samples. A normal startup is quiet unless `DEMO_SEND_STARTUP_REPORT` is enabled. A confirmed abnormal condition alerts even at startup. NORMAL after a fault or extreme reading gives a recovery message. Each state has its own 900-second cooldown. A lasting abnormal condition can send a reminder after that interval. Cooldowns and queues reset on restart.

## Reproduce the demonstration

1. Check for `Plant readings` every five seconds. The log uses uptime until the clock syncs, then UTC.
2. Test the probe in the reference samples. Keep it in each condition for at least three readings. Read the instantaneous state separately from a confirmed event.
3. For an authorized messaging run, configure the five channels and set `DEMO_SEND_STARTUP_REPORT` to `1`. Send a message to the WhatsApp business sender and to the Messenger Page from their intended recipients shortly before starting.
4. Match the device ID, measurement time, readings and reason in each inbox to the same serial event. `API acceptance` reports each provider's reply. Confirm receipt separately and save redacted evidence. Return the demo flag to `0` for normal operation.

The [test plan](docs/results/README.md) covers invalid readings, Wi-Fi loss, service errors and recovery. The firmware never needs a private header in version control. Keep local builds, raw logs and account screenshots out of Git.
