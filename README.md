# Heart Monitor

An ESP32 reads a heart rate sensor, shows the result on an OLED screen,
and sends it to a cloud database. A phone web app shows the live reading,
a 10-minute chart, an AI explanation, and out-of-range alerts.

## Parts
- Freenove ESP32-WROVER board
- DFRobot Gravity heart rate sensor (switch on D)
- SSD1306 OLED display (I2C)

## Wiring
| Part | Wire | ESP32 pin |
|---|---|---|
| OLED | SDA / SCL | 21 / 22 |
| Sensor | Signal (green) | 32 |
| Both | Power / Ground | 3.3V / GND |

## Folders
- `index.html`: the phone app (served by GitHub Pages)
- `device/`: the ESP32 program
- `cloud/`: database setup, alerts, and the AI function.
