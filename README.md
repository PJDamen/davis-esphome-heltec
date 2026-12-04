# davis-esphome-heltec

ESPHome-ontvanger voor de Davis Vantage Vue **6357OV** (EU, 868 MHz) op een **Heltec Wireless Stick Lite V3** (ESP32-S3 + SX1262). Direct naar Home Assistant, zonder console of WeatherLink Live.

Gebaseerd op het CC1101-project van [sylvilaurelin](https://github.com/sylvilaurelin/Davis_Vantage_p2plus_EspHome), omgezet naar de SX1262 (`sx126x`-component, FSK).

## Onderdelen 

| Product | Model |
|---|---|
| SMA Female naar IPEX-uFL Female kabel, 10 cm | SMAF-UFLF-CABLE |
| JCG402LR-1 868 MHz antenne, SMA | JCG402LR-1 |
| Heltec Wireless Stick Lite V3, ESP32-S3, SX1262 LoRa 868 MHz | HTIT-WSL-HF_V3 |

De LoRa-antenne gaat op de bovenste uFL-connector van het bord (aan de kant van de USB-C, de andere is voor wifi/BLE).

## Belangrijkste bevinding: frequentie-offset

De ISS zendt bij mij ongeveer **20 kHz onder** de nominale Davis-kanalen en de SX1262 heeft geen AFC (de CC1101 wel). Daarom staan alle frequenties in de YAML 20 kHz lager (`868297250` Hz start, en de hop-tabellen). Bevestigd op hardware: 20/20 pakketten in de eerste minuut, 0 CRC-fouten. Is je eigen ISS anders afgesteld, test dan andere offsets (±10 kHz stappen; het werkvenster is ongeveer ±9 kHz).

## Instellingen voor dit bord

| Instelling | Waarde |
|---|---|
| SPI clk / miso / mosi | GPIO9 / 11 / 10 |
| NSS, RST, BUSY, DIO1 | GPIO8, 12, 13, 14 |
| `rf_switch` | true |
| `tcxo_voltage` | 1_8V |
| Modulatie | FSK, 19200 baud, deviation 9,5 kHz, sync 0xCB89, 10 byte |
| `preamble_detect` | 0 (alleen sync-woord) |

## Gebruik

1. Kopieer `secrets.example.yaml` naar `secrets.yaml` en vul in.
2. Open `davis-heltec-wsl-v3.yaml` in ESPHome (getest met 2026.11).
3. Flash via USB, daarna OTA.

Sensoren: temperatuur, luchtvochtigheid, windsnelheid, windstoot, windrichting (tekst en graden), regen totaal en regenintensiteit, RSSI, batterij. De 6357OV heeft geen UV, zonnestraling of bliksemsensor.

## Status

Werkt binnen. Nog te testen: windkopjes en regenbak, buitenopstelling, Home Assistant en Weather Underground.

Licentie: GPL-3.0.
