# Project 1 - Smart Plant Monitoring

BCA152 Microcontrollers — Project No. 1

## Hardware & Pin Mapping (ESP32-S3-N16R8)

| Component | Signal | ESP32-S3-N16R8 Pin | Notes |
|---|---|---|---|
| BME280 | `VCC` / `VIN` | `3V3` | Temperature and humidity |
| BME280 | `GND` | `GND` | Common ground |
| BME280 | `SDA` / `SDI` | `GPIO40` | I²C data |
| BME280 | `SCL` / `SCK` | `GPIO41` | I²C clock |
| BME280, if exposed | `CSB` | `3V3` | Selects I²C |
| BME280, if exposed | `SDO` | `GND` | Selects address `0x76` |
| Capacitive Soil Sensor | `VCC` | `3V3` | Keeps `AOUT` within ESP32-S3 ADC range |
| Capacitive Soil Sensor | `GND` | `GND` | Common ground |
| Capacitive Soil Sensor | `AOUT` / `AO` | `GPIO1` (`ADC1_CH0`) | Analog soil moisture reading |

The firmware checks for the BME280 at `0x76` and `0x77`. GPIO40 and GPIO41 are available when those pins are free of an external JTAG probe. If your BME280 breakout lacks pull-ups, connect a 4.7 kΩ resistor from each I²C line to 3V3.

The BME280 driver uses the [Bosch BME280 SensorAPI](https://github.com/boschsensortec/BME280_SensorAPI/tree/c90d419492e26dd95586598a794e65eb2760753a).

## Build Requirements
- Visual Studio Code + PlatformIO IDE (`espressif32 @ 7.0.1`, `framework = espidf`, ESP-IDF `6.0.1`)
- Board: `esp32-s3-devkitc-1` configured for 16 MB QIO Flash + 8 MB Octal PSRAM (`sdkconfig.defaults`)

## Configuration Procedure
1. Create `include/secrets.h` from `include/secrets.example.h` if needed.
2. Leave the Wi-Fi SSID blank to check the sensors in the serial monitor. Enter your Wi-Fi and notification settings in `include/secrets.h` when you are ready to test alerts. Git ignores this file.
3. Recheck `SOIL_DRY_MV` and `SOIL_WET_MV` in `components/monitoring/include/monitoring.h` when changing the probe or soil. The dry pot measured 2,945–3,024 mV across 43 readings, and the wet pot measured 1,656–1,748 mV across six readings. The firmware maps the rounded averages of 2,982 mV to 0% and 1,701 mV to 100%.

## Build, Flash, and Monitor in VS Code
1. Open **Project 1 - Smart Plant Monitoring.code-workspace** in VS Code and connect the ESP32-S3-N16R8 via its **`UART`** USB-C port.
2. Click **PlatformIO: Build** (checkmark icon) or **PlatformIO: Upload** (`→` icon) in the bottom VS Code status bar.
3. Open **PlatformIO: Serial Monitor** at `115200` baud. Look for the air temperature, humidity, and soil values on a `Plant readings` line about every five seconds.

## Soil test results

These readings came from the ESP32 serial monitor after the new calibration was uploaded. Water was added to the same pot.

| Test point | Probe voltage | Soil moisture | Status |
| --- | ---: | ---: | --- |
| Semi-dry soil | 2,477 mV | 39.4% | NORMAL |
| Last reading before watering | 2,651 mV | 25.8% | DRY |
| After watering | 1,081 mV | 100.0% | WET |

The software caps moisture at 100% when the voltage falls below the wet reference of 1,701 mV. The BME280 reported 31.2 °C and 69.0% relative humidity in the final sample.
