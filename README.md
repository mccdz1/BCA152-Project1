# Smart Plant Monitoring System (ESP32-S3-N16R8 + ESP-IDF + FreeRTOS)

BCA152 Microcontrollers — Project No. 1

## Hardware & Pin Mapping (ESP32-S3-N16R8)

| Component | Signal | ESP32-S3-N16R8 Pin | Notes |
|---|---|---|---|
| DHT11 | `VCC` | `3V3` | 3.3 V supply (GPIOs are not 5 V tolerant) |
| DHT11 | `GND` | `GND` | Common ground |
| DHT11 | `DATA` | `GPIO5` | Add 10 kOhm pull-up to 3.3 V if using bare 4-pin sensor |
| Capacitive Soil Sensor | `VCC` | `3V3` | Keeps `AOUT` within ESP32-S3 ADC range |
| Capacitive Soil Sensor | `GND` | `GND` | Common ground |
| Capacitive Soil Sensor | `AOUT` | `GPIO4` (`ADC1_CH3`) | Adapted from classic ESP32 `GPIO34` (reserved for Octal PSRAM on N16R8) |

> **Sensor Note:** Substituting **DHT11** (`0–50 °C`, `20–90 %RH`) in place of DHT22 due to hardware availability; documented for instructor review.

## Build Requirements
- Visual Studio Code + PlatformIO IDE (`espressif32 @ 7.0.1`, `framework = espidf`, ESP-IDF `6.0.1`)
- Board: `esp32-s3-devkitc-1` configured for 16 MB QIO Flash + 8 MB Octal PSRAM (`sdkconfig.defaults`)

## Configuration Procedure
1. Copy `include/secrets.example.h` to `include/secrets.h`.
2. Fill in Wi-Fi, Gmail App Password, Telegram Bot Token/Chat ID, WhatsApp Cloud API Token/Phone ID, and X OAuth 1.0a credentials.
3. Update `SOIL_DRY_MV` and `SOIL_WET_MV` in `components/monitoring/include/monitoring.h` using your measured calibration values.

## Build, Flash, and Monitor in VS Code
1. Connect the ESP32-S3-N16R8 via its **`UART`** USB-C port.
2. Click **PlatformIO: Build** (checkmark icon) or **PlatformIO: Upload** (`→` icon) in the bottom VS Code status bar.
3. Click **PlatformIO: Serial Monitor** (plug icon) at `115200` baud.
