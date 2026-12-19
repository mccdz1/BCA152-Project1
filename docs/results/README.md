# Test record

**20 December 2026 · ESP32-S3 N16R8 · firmware `f74bada`**

Both PlatformIO builds passed, one with an empty configuration and one with the local channel settings. The native tests and sanitizer runs also passed. [Compiler output and test logs](static_analysis.txt) show the actual commands, versions, warning review and retest. No hardware was flashed and no provider was contacted during this review.

## Soil measurements

The original pot test used 2,982 mV and 1,701 mV in `220bfaf`. The current firmware uses the rounded 2,980 mV and 1,700 mV references introduced in `5d51f96`. The replay passes each recorded voltage through the current conversion function three times at simulated five-second intervals. It uses synthetic timing and air readings.

| Condition | Measured voltage | Original serial record | Current replay | State in both |
| --- | ---: | ---: | ---: | --- |
| Semi-dry soil | 2,477 mV | 39.4% | 39.3% | NORMAL |
| Before watering | 2,651 mV | 25.8% | 25.7% | DRY |
| After watering | 1,081 mV | 100.0% | 100.0% | WET |

The original last sample recorded 31.2 °C and 69.0% relative humidity. The wet reading reached the upper limit of the index. A value of 100% means the signal reached or crossed the wet reference.

## Acceptance checks

| Case | Procedure and expected behavior | Available evidence |
| --- | --- | --- |
| T1 · Startup | Boot at 115200 baud. Check both sensors, units and sample time over at least six readings, spaced about 5 s apart. | Earlier measurements in the table. A fresh serial trace is still needed. |
| T2 · Calibration | Use dry, intermediate and wet soil at the same probe depth. Check direction, clamping and the boundaries at 30% and 75%. | Earlier reference sets and all three recorded states. Current [replay](../../test/test_replay.c) and [boundary tests](../../test/test_monitoring.c) passed. |
| T3 · Invalid input | Start with the BME280 absent. Check unavailable fields, then SENSOR_FAULT after three readings. Check recovery with the sensor restored. | Host tests reject missing, stale, nonfinite, implausible and saturated readings. Board fault trace pending. |
| T4 · Policy | Change conditions for three readings. Check persistence, recovery, duplicates before 900 s and an abnormal reminder at 900 s. | Host tests passed, including interrupted sequences and the first recovery after a demo startup. Save a matching device and recipient trace. |
| T5 · Network | Interrupt Wi-Fi, check that readings continue, restore the network and confirm reconnection. Compare a short interruption with one longer than 90 s. | The replay checks reconstructed UTC and expiry. Actual Wi-Fi loss and reconnection still need a trace. |
| T6 · Provider error | Use a controlled failure or mock response. Verify that rejection does not report success and that rate limits do not cause rapid retries. | [Response tests](../../test/test_encoding.c) cover invalid acknowledgements and retry delay parsing. The team previously encountered WhatsApp error #10 and later received the message after account access was corrected. Record a device-side failure and recovery. |
| T7 · Delivery | Trigger one authorized event. Compare its ID, time, state, reason and readings in Gmail, WhatsApp, Telegram, Discord and Messenger. | Team confirmed all five receipts on the earlier build. Matching redacted screenshots and device output have not been archived here. Repeat after flashing revised code. |
| T8 · Recovery | Restart with and without Wi-Fi. Check for a clean boot, fresh samples and no private data in diagnostics. | Host state reset passed. A hardware restart log is still needed. |

## Changes and retests

- The build used to depend on a private header. An initial empty-config build also exposed an invalid offset in the webhook check. Empty and malformed URLs now have regression tests. Both final builds passed.
- Samples now keep their acquisition time across a clock sync. The offline replay checks delayed and expired events. Status confirmation and cooldown use uptime.
- The previous warning log described a different sensor driver. The current record covers the ESP-IDF build and these C modules. Pure C tests exercise the same code that runs on the board, while physical readings and external delivery require a live check.

## Demonstration evidence

Capture a labeled hardware photo, an uninterrupted serial excerpt and the five corresponding recipient views. Retain the same device label, timestamp, readings and reason across all six records. Remove names, addresses, personal IDs, tokens, webhook URLs and private conversations. Record short clips or give the live demonstration as directed. Keep the original account data and raw logs outside the repository.
