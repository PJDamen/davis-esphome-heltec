# davis-esphome-heltec

ESPHome receiver for the Davis Vantage Vue **6357OV** (EU, 868 MHz) on a **Heltec Wireless Stick Lite V3** (ESP32-S3 + SX1262). Connects directly to Home Assistant, with no console or WeatherLink Live.

Based on the CC1101 project by [sylvilaurelin](https://github.com/sylvilaurelin/Davis_Vantage_p2plus_EspHome), converted to the SX1262 (`sx126x` component, FSK).

## Parts

| Product | Model |
|---|---|
| SMA female to IPEX-uFL female cable, 10 cm | SMAF-UFLF-CABLE |
| JCG402LR-1 868 MHz antenna, SMA | JCG402LR-1 |
| Heltec Wireless Stick Lite V3, ESP32-S3, SX1262 LoRa 868 MHz | HTIT-WSL-HF_V3 |

## Setting up the hardware (no soldering)

Everything clicks or screws together, so no soldering is needed.

1. **Attach the SMA cable to the board.** Press the small uFL plug on the end of the SMA-to-uFL cable straight onto the LoRa uFL connector of the Heltec board. The board has two uFL connectors: use the upper one (on the USB-C side). The other one is for wifi/BLE. Press down firmly and evenly until it clicks; the plug is small and easy to damage, so do not wiggle it.
2. **Screw the antenna onto the other end.** The SMA end of the cable has a threaded female connector. Screw the JCG402LR-1 antenna onto it by hand until it is snug, without using tools. Always connect the antenna before powering the board, so the radio never runs without a load.
3. **Place it and power it.** Put the antenna upright and a few centimetres away from the board and other electronics, then connect the board to USB-C for flashing and power. Only after this step, continue with the software below.

For the first tests, keep the Davis ISS 20-30 cm from the antenna. Once everything works, move the sensor to its final place and check the reception.

## Case

Case for the project:

Download on https://makerworld.com/nl/models/3747745-case-for-heltec-wireless-stick-lite-esp32s3

Use M3 insert and bolts.

![Case opened with the Heltec board, SMA cable and USB-C](images/case-open.jpg)

![Case closed with the lid](images/case-lid.jpg)

![Case with the external antenna attached](images/case-antenna.jpg)

## Key finding: frequency offset

My ISS transmits about **20 kHz below** the nominal Davis channels, and the SX1262 has no AFC (the CC1101 does). Without correction the bits are mis-sliced and no packet passes the CRC. Therefore all frequencies in the YAML are 20 kHz lower (`868297250` Hz start frequency and both hop tables).

Confirmed on hardware: 20/20 packets in the first minute, 0 CRC errors. The working window is only about ±9 kHz (the FSK deviation): with my ISS, -10 kHz and -30 kHz failed and -20 kHz worked.

Your own ISS may be off by a different amount. If you receive nothing, run the offset test below first.

## Settings for this board

| Setting | Value |
|---|---|
| SPI clk / miso / mosi | GPIO9 / 11 / 10 |
| NSS, RST, BUSY, DIO1 | GPIO8, 12, 13, 14 |
| `rf_switch` | true |
| `tcxo_voltage` | 1_8V |
| Modulation | FSK, 19200 baud, deviation 9.5 kHz, sync 0xCB89, 10 bytes |
| `preamble_detect` | 0 (sync word only) |

## Usage

1. Copy `secrets.example.yaml` to `secrets.yaml` and fill it in (incl. Weather Underground station ID/key and AWEKAS login; AWEKAS wants the MD5 hash of your password).
2. Keep the `components/` folder next to the YAML (local external component `davis_dash`). Set `altitude_m` in `substitutions` to your altitude. Open `davis-heltec-wsl-v3.yaml` in ESPHome (tested with 2026.11).
3. Flash over USB, then OTA.

Sensors: temperature, humidity, wind speed, wind gust, wind direction (text and degrees), rain total and rain rate, RSSI, battery. The 6357OV has no UV, solar radiation or lightning sensor.

### Extra features (v2)

- Rain total survives reboot and power loss (flash, saved at most every 10 min and at shutdown); phantom-rain filter on the 7-bit tip counter.
- Rain last hour / today / yesterday / week / month / year, 10-minute wind average, direction and gust.
- Feels-like, VPD, cloud base; frost, fog and sultry warnings (own thresholds, see the YAML).
- Pressure is the mean of the Sonoff pressure sensors from Home Assistant (edit the entity list), converted to sea level with `altitude_m`; 3 h change and weather trend.
- Direct upload to Weather Underground and AWEKAS every 5 min from the ESP32. Do not also upload via Home Assistant to the same station.
- Dashboard at `http://<device>/dash` (the stock ESPHome page stays at `/`): day (5 min), week (30 min), month (2 h) and year (1 day) graphs, kept in flash.

Not compiled on every setup: verify with your own `esphome compile` first. The AWEKAS time zone (local vs UTC) is unverified; check the first upload.

The log is quiet at `INFO` (a summary line per minute). Per-packet details are at `DEBUG`: set `logger: level: DEBUG` temporarily to see every received packet.

## Offset test: when and how to use `tools/davis-offset-test.yaml`

This is the YAML that finally found the solution. It is a diagnostic tool, not for permanent use.

**When to use it**
- The main YAML flashes and runs, but you see no valid packets (`DAVIS_STATS` shows 0/0 and no `VALID PACKET` lines).
- Raw noise packets show up at DEBUG level, but none has a valid CRC.
- Your ISS may transmit off-frequency, or you use a different SX1262 board.

**How to use it**
1. Put the Davis ISS 20-30 cm from the antenna, powered and transmitting.
2. Flash `tools/davis-offset-test.yaml` (it uses the same device name, so it can replace your config temporarily).
3. Let it run for at least 5 minutes. It steps the centre frequency through 0, ±10, ±20, ±30 and ±40 kHz around 868.317250 MHz, 27 seconds per step.
4. Watch the log for these tags:
   - `VARIANT`: which offset is currently active.
   - `TEST ... CRC OK!`: a valid Davis packet. The variant number tells you the offset that works.
   - `STRONG`: a strong signal without a valid CRC, which means you are close but not inside the working window.
5. Shift every frequency in `davis-heltec-wsl-v3.yaml` by that offset: the `frequency:` option and both hop tables in the lambdas (nominal channels are 868.077250, 868.317250, 868.557250, 868.197250 and 868.437250 MHz). Reflash the main YAML.
6. If packets drop out later (for example after outdoor placement or temperature changes), repeat the test, or try offsets in 5 kHz steps around the working value.

On my ISS the test gave `CRC OK` only at -20 kHz.


