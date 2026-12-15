[<img src="Docu/pictures/vscode.svg" alt="VS Code logo" width="50" height="50">](https://code.visualstudio.com)   &nbsp;   [<img src="https://cdn.platformio.org/images/platformio-logo-xs.fd6e881d.png" alt="PlatformIO logo" height="50">](https://platformio.org) &nbsp; [<img src="Docu/pictures/ESP32-S3.png" alt="ESP32-S3 logo" height="50">](https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf)

# TeleAgriCulture Board V2.1

![TeleAgriCulture Board V2.1](Docu/pictures/tac_board_V2_1_02.JPG)

_Picture by Daniel Fischer 2024_

A modular, open-source hardware platform for urban agriculture and ecology projects,
built around an **ESP32-S3**. Firmware is a VS Code / PlatformIO project.

> **New here?**
> - **Just got a board?** → jump to [Quick Start](#quick-start-for-board-owners).
> - **Want to build the firmware yourself?** → see [For Developers](#for-developers).

---

## Table of Contents

- [TeleAgriCulture Board V2.1](#teleagriculture-board-v21)
  - [Table of Contents](#table-of-contents)
  - [What is TeleAgriCulture?](#what-is-teleagriculture)
  - [What can you do with the board?](#what-can-you-do-with-the-board)
  - [Quick Start (for board owners)](#quick-start-for-board-owners)
  - [Board Functions](#board-functions)
    - [Navigation](#navigation)
    - [Configuration Mode](#configuration-mode)
    - [Serial Monitor](#serial-monitor)
    - [Upload modes \& LIVE mode](#upload-modes--live-mode)
    - [AP Mode (live dashboard)](#ap-mode-live-dashboard)
    - [SD Card Logging](#sd-card-logging)
  - [Firmware \& OTA Updates](#firmware--ota-updates)
  - [Troubleshooting](#troubleshooting)
  - [For Developers](#for-developers)
    - [Build \& flash from source](#build--flash-from-source)
    - [Platform-specific setup (CLI / no editor needed)](#platform-specific-setup-cli--no-editor-needed)
    - [Credentials \& helper scripts](#credentials--helper-scripts)
    - [Known issue: `ModuleNotFoundError: No module named 'intelhex'`](#known-issue-modulenotfounderror-no-module-named-intelhex)
    - [Architecture \& deep dive](#architecture--deep-dive)
    - [Contributing](#contributing)
  - [Documentation](#documentation)
  - [Implemented Sensors](#implemented-sensors)
  - [Community \& Data API](#community--data-api)

---

## What is TeleAgriCulture?

TeleAgriCulture is a community platform that provides a crowd/cloud data exchange
network to promote a more sustainable engagement with food, agriculture and ecology —
through creative innovation, community engagement and scientific education.

It aims to make environmental sensing technologies and data-visualization tools
accessible to anyone interested in exploring the interactions between plants, animals,
humans and their environments.

## What can you do with the board?

The TeleAgriCulture Board V2.1 is a versatile, customizable board for applications such as:

- **Monitor** soil moisture, temperature, humidity, light intensity and many more
  parameters of your plants or crops (see [Implemented Sensors](#implemented-sensors)).
- **Control** irrigation systems, LED lights, fans or other actuators based on sensor
  data or user input.
- **Connect** via WiFi or LoRaWAN and send/receive data to/from the TeleAgriCulture
  Platform or other services.
- **Create** interactive art installations or educational projects that use
  environmental data as input.

---

## Quick Start (for board owners)

Boards are **flashed with the latest firmware at shipping and ready to use** — no
computer or coding required. (You can later update over the air, see
[Firmware & OTA Updates](#firmware--ota-updates).)

**You need:** a TeleAgriCulture Board V2.1, a micro-USB cable, and optionally some
sensors/actuators. A step-by-step guide with pictures is
[here](Docu/setup.md).

1. **Power the board** via micro-USB or a Waveshare Solar Power Manager board.
2. The board opens a WiFi Access Point named after the board's MAC address, so it is
   **unique per board**:
   - **Config Portal AP:** `TAC_config_XXXX` (e.g. `TAC_config_A1B2`) — `XXXX` are 4 hex
     digits from the board's MAC address.
   - **Password:** `enter123`
   - _Older firmware used a static name (`TeleAgriCulture Board`) shared by all boards._
3. **Connect** to that WiFi with your phone or laptop.
4. Your browser is redirected to the board's **Config Portal** (IP `192.168.4.1`).
5. **Step through the setup pages**, choose your settings, and **save**.

> Using **LoRa**? Enter your LoRa credentials on the Config Portal, and make sure the
> board runs the firmware that matches your region / LoRa module
> (see [Firmware & OTA Updates](#firmware--ota-updates)).

---

## Board Functions

### Navigation
- **Move between pages:** use the **BOOT BUTTON** and **SELECT BUTTON**.
- **Wake from deep sleep:** press the **BOOT BUTTON**.

### Configuration Mode
To open the Config Portal again after setup, use either method:
1. **Long press:** hold the **BOOT BUTTON** for more than 5 seconds.
2. **Double reset:** reset the board, wait ~1 second, then reset again.

### Serial Monitor
Available at a baud rate of **115200**.

### Upload modes & LIVE mode
- **WiFi Upload** - JSON https POST + bearer to kits.teleagriculture.org
- **LoRa Upload** — long-range, low-power data transmission.
- **No Upload** — run without sending data; useful for local processing or storage.
- **LIVE Mode (MQTT / OSC)** — stream sensor data in real time over the local network,
  without uploading to the TAC server. Two protocols are supported:
  - **MQTT** — works with Home Assistant, Node-RED and similar tools.
  - **OSC** (Open Sound Control) — UDP-based, popular in Max/MSP, TouchDesigner, Pure Data.

  The send rate is capped at 20 messages per second to avoid flooding the network.

### AP Mode (live dashboard)
When the board is **not** battery-powered, it runs in AP Mode and serves a live
sensor dashboard. Connect to its WiFi:
- **SSID:** `TAC_dash_XXXX` — unique per board (same 4 MAC hex digits as the Config Portal AP).
- **Password:** `enter123`

Then open **192.168.4.1** to view real-time readings from the connected sensors.

> _Older firmware used a static name (`Teleagriculture DB`) shared by all boards._

### SD Card Logging
The board can log data to an SD card connected to the SPI connector. Use any
SPI SD-card module that runs at **3.3 V** (this one works well:
[example module](https://www.amazon.de/dp/B09YYG6BT3?ref=ppx_yo2ov_dt_b_fed_asin_title&th=1)).

1. **Find the SPI connector** on the board:

   ![SPI Connector](Docu/pictures/SPI_CON.jpeg)

   _Picture by Daniel Fischer 2024_

2. **Wire the SD-card module** to the SPI connector:

   ![SD Card Reader Module](Docu/pictures/SD_CARD-Modul.jpeg)

   _Picture by Daniel Fischer 2024_

   | Module pin | Board pin |
   |------------|-----------|
   | VCC        | VCC       |
   | GND        | GND       |
   | MOSI       | MOSI      |
   | MISO       | MISO      |
   | CS         | CS        |

3. **Format the SD card as FAT32** for compatibility.

---

## Firmware & OTA Updates

Pre-compiled firmware for **over-the-air (OTA) updates** — uploaded via *Board Setup*
on the Config Portal — lives in the [`Firmware/`](Firmware) folder
(current version **v1.97**).

> **If you use LoRa, pick the firmware that matches your region / LoRa module.**
> Each region has its own binary (`firmware_<region>_v<version>.bin`), because the
> LoRaWAN frequency band is compiled in.

---

## Troubleshooting

- **Can't connect to the board's WiFi:** reset the board or move closer to it.
- **Serial Monitor shows nothing/garbage:** confirm the baud rate is **115200**.
- **SD card not recognized:** make sure it is **FAT32** formatted and wired correctly.
- **Battery Mode limitations:** in Battery Mode some features are reduced to save power.

---

## For Developers

This is a **VS Code + PlatformIO** project for the ESP32-S3.
But you can for sure use your favorite IDE VIM/eMACs what ever with the platformio CLI setup

### Build & flash from source
1. Install [VS Code](https://code.visualstudio.com) and the
   [PlatformIO](https://platformio.org) extension, then open this folder.
2. Pick the PlatformIO **environment** for your LoRa region:
   `EU`, `US`, `AU`, `AS`, `JP`, `KR`, `IN` (defined in [`platformio.ini`](platformio.ini)).
3. Build and upload:
   ```bash
   pio run -e EU -t upload      # swap EU for your region
   ```

### Platform-specific setup (CLI / no editor needed)

Prefer the command line? The PlatformIO CLI works the same on every OS — see the
[official install docs](https://docs.platformio.org/en/latest/core/installation/index.html).
The recipes below get you from a clean machine to a flashed board.

<details>
<summary><b>Linux</b> (CLI, no editor needed)</summary>

```bash
# 1. Install dependencies
sudo apt install python3 python3-pip git    # Debian/Ubuntu
sudo pacman -S python python-pip git         # Arch
sudo dnf install python3 python3-pip git    # Fedora

# 2. Install PlatformIO
pip3 install --user platformio
export PATH="$HOME/.local/bin:$PATH"         # add to ~/.bashrc to persist

# 3. USB access (once)
sudo usermod -aG dialout $USER
sudo udevadm control --reload-rules && sudo udevadm trigger
# log out and back in

# 4. Clone & configure
git clone https://github.com/TeleAgriCulture/main.git
cd main
cp include/board_credentials.template.h include/board_credentials.h
nano include/board_credentials.h             # fill in BOARD_ID, API_KEY, ...

# 5. Build & upload (EU region)
pio run -e EU --target upload

# 6. Serial monitor
pio device monitor --baud 115200
```
</details>

<details>
<summary><b>macOS</b> (CLI, no editor needed)</summary>

```bash
# 1. Install Homebrew (if not already installed)
/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"

# 2. Install dependencies
brew install python git

# 3. Install PlatformIO
pip3 install --user platformio
export PATH="$HOME/.local/bin:$PATH"         # add to ~/.zshrc to persist

# 4. Clone & configure
git clone https://github.com/TeleAgriCulture/main.git
cd main
cp include/board_credentials.template.h include/board_credentials.h
open -e include/board_credentials.h          # fill in BOARD_ID, API_KEY, ...

# 5. Build & upload (EU region)
pio run -e EU --target upload

# 6. Serial monitor
pio device monitor --baud 115200
```
</details>

<details>
<summary><b>Windows</b> (recommended: VS Code + PlatformIO extension)</summary>

1. Install [VS Code](https://code.visualstudio.com).
2. Open Extensions (`Ctrl+Shift+X`) → search **"PlatformIO IDE"** → Install.
3. Install [Git for Windows](https://git-scm.com/download/win).
4. Open a terminal (Git Bash or the VS Code terminal) and clone:
   ```bash
   git clone https://github.com/TeleAgriCulture/main.git
   ```
5. In VS Code: **File → Open Folder** → select the cloned folder.
6. Copy `include/board_credentials.template.h` → `include/board_credentials.h` and fill in your data.
7. Use the PlatformIO toolbar (bottom bar) to **Build / Upload / Monitor** — `EU` is the default environment.
</details>

> In every case, see **[README_credentials.md](README_credentials.md)** for exactly which
> fields to fill in `board_credentials.h`.

### Credentials & helper scripts
Each board's credentials (API key, LoRaWAN keys, MQTT server) are **compiled into the
firmware** via `include/board_credentials.h`. That file is git-ignored, so you create
it once from the committed template.

See **[README_credentials.md](README_credentials.md)** for the full workflow:
- **Manual** — copy `board_credentials.template.h` → `board_credentials.h`, fill in
  your values, build. (No extra files needed.)
- **Maintainer scripts** — `flash_board.py <KIT_ID>` flashes a specific board, with
  credentials from `Boards_List.csv` or from a flashing token made on the kits site
  ([README_flashing.md](README_flashing.md)), and `build_firmware.py` builds the
  credential-free release binaries (one per region).

### Known issue: `ModuleNotFoundError: No module named 'intelhex'`
If the build fails with this error, install the missing module into PlatformIO's Python:
```bash
# Windows
C:\Users\YOUR_USERNAME\.platformio\penv\Scripts\python.exe -m pip install intelhex

# Linux / macOS
~/.platformio/penv/bin/python -m pip install intelhex
```

### Architecture & deep dive
For the full firmware reference — modular library layout, boot/loop flow, all
configuration flags, power management and the build-flag matrix — see
**[Docu/dev_docu.md](Docu/dev_docu.md)**.

### Contributing
We'd love to hear about your experiences and projects with the board! For source-code
details and contribution info, see [Docu/dev_docu.md](Docu/dev_docu.md#-contributing) or
the online [Docu Page](Docu).

---

## Documentation

| Document | What's inside |
|----------|---------------|
| **[Docu/setup.md](Docu/setup.md)** | Illustrated step-by-step board setup (with photos) |
| **[Docu/README.md](Docu/README.md)** | Build steps, board access, main-program overview, adding sensors, wishlist |
| **[Docu/dev_docu.md](Docu/dev_docu.md)** | Full developer reference: architecture, flags, power management, build config |
| **[README_credentials.md](README_credentials.md)** | Setting up credentials and building/flashing firmware |
| **[Docu/calibration_ADS1115.md](Docu/calibration_ADS1115.md)** | Sensor calibration wizard (pH, EC, DO, ORP, soil) |
| **[Docu/API.md](Docu/API.md)** | Reading kit data from the TeleAgriCulture API, and sending readings to it |
| **[Schematic](Docu/Schematic_teleAgriculture_Board_v2.1.pdf)** / **[PCB front](Docu/PCB_teleAgriculture_Board_v2.1_front.pdf)** / **[PCB back](Docu/PCB_teleAgriculture_Board_v2.1_back.pdf)** | Hardware schematic and PCB layout (PDF) |

---

## Implemented Sensors

<!-- sensors:start (generated by sensor_docs.py, do not edit) -->

Generated from `proto_sensors` in `lib/init_TAC/src/def_Sensors.cpp` by
`sensor_docs.py`. **sensor-id** is the number the board uses in its layout
message; **Sends** lists each reading's key, what it is, and its unit. Where
two configured parts send the same kind of reading, the repeats are
numbered (`temp`, `temp1`): see [Keys and sockets](#keys-and-sockets).

### I2C

Plugs into any of the 4 I2C sockets.

| Part | sensor-id | I2C address | Sends | LoRa name, where different | Notes |
|---|---|---|---|---|---|
| **ADS1115** | 16 | `0x48` / `0x49` (default first) | `ORP` Redox potential (mV)<br>`DO` Dissolved oxygen (mg/L)<br>`EC` Conductivity (mS/cm)<br>`PH` pH (pH) | `OPR` | 4-channel 16-bit ADC expansion for the DFRobot water-quality probes. See below. |
| **BH_1745** | 28 | `0x38` / `0x39` (default first) | `red` Red (raw)<br>`green` Green (raw)<br>`blue` Blue (raw)<br>`clear` Clear (raw) | – | ROHM BH1745NUC colour sensor: red, green, blue and clear counts. |
| **BH_1750** | 25 | `0x23` / `0x5C` (default first) | `lux` Illuminance (lx) | `LUX` | ROHM BH1750 ambient light sensor. |
| **BME_280** | 15 | `0x77` / `0x76` (default first) | `hum` Humidity (%)<br>`temp` Temperature (°C)<br>`press` Pressure (hPa)<br>`alt` Altitude (m) | – | Bosch BME280 temperature, humidity and barometric pressure. |
| **BMP_280** | 1 | `0x76` / `0x77` (default first) | `temp` Temperature (°C)<br>`press` Pressure (hPa)<br>`alt` Altitude (m) | – | Bosch BMP280 temperature and barometric pressure. Same keys as BME_280 without humidity. |
| **BMP_680** | 24 | `0x77` / `0x76` (default first) | `temp` Temperature (°C)<br>`hum` Humidity (%)<br>`press` Pressure (hPa)<br>`alt` Altitude (m)<br>`resist` Gas resistance (kΩ) | `KOHM` | Bosch BME680 temperature, humidity, pressure and gas resistance. |
| **Level** | 2 | `0x78` / `0x77` (default first) | `height` Water level (mm) | – | Water level sensor read on an I2C socket. |
| **LIS331HH** | 32 | `0x18` / `0x19` (default first) | `acc_x` Acceleration X (g)<br>`acc_y` Acceleration Y (g)<br>`acc_z` Acceleration Z (g) | – | 3-axis accelerometer, ±6 g. |
| **LTR_390** | 27 | `0x53` | `lux` Illuminance (lx)<br>`UV Index` UV index (mW/cm^2) | `LUX`, `UV_I` | Lite-On LTR-390 ambient light and UV index. |
| **RTCDS3231** | 11 | `0x68` | `temp` Temperature (°C) | – | DS3231 real-time clock. Its temperature is the board's own. |
| **SCD4x CO2** | 33 | `0x62` | `co2` CO₂ (ppm)<br>`temp` Temperature (°C)<br>`hum` Humidity (%) | `CO2` | Sensirion SCD40/41/43 CO₂, temperature and humidity. The variant is detected at boot. |
| **SHT_21** | 26 | `0x40` | `temp` Temperature (°C)<br>`hum` Humidity (%) | – | Sensirion SHT21 temperature and humidity. |
| **VELM7700** | 3 | `0x10` | `lux` Illuminance (lx)<br>`ambient` Ambient light (lx) | `LUX`, `Ambient` | Vishay VEML7700 high-accuracy ambient light sensor. |

### I2C 5V

Plugs into the Grove I2C 5V socket.

| Part | sensor-id | I2C address | Sends | LoRa name, where different | Notes |
|---|---|---|---|---|---|
| **MultiGasV1** | 10 | `0x04` / `0x19` (default first) | `CO` Carbon monoxide (ppm)<br>`NO2` Nitrogen dioxide (ppm)<br>`NH3` Ammonia (ppm)<br>`C3H8` Propane (ppm)<br>`C4H10` Butane (ppm)<br>`CH4` Methane (ppm)<br>`H2` Hydrogen (ppm)<br>`C2H5OH` Ethanol (ppm) | – | Grove Multichannel Gas Sensor V1 (MiCS-6814). Heats up for 20 s before reading. |
| **MultiGasV2** | 9 | `0x08` / `0x55` (default first) | `CO` Carbon monoxide (ppm)<br>`NO2` Nitrogen dioxide (ppm) | – | Grove Multichannel Gas Sensor V2. |

### Analog

Plugs into any of the 3 analog sockets.

| Part | sensor-id | I2C address | Sends | LoRa name, where different | Notes |
|---|---|---|---|---|---|
| **CAP Groove** | 6 | – | `mois` Soil moisture (raw) | `MOIS` | Grove capacitive soil moisture probe, raw reading. |
| **CAP Soil** | 5 | – | `mois` Soil moisture (%) | `MOIS` | Capacitive soil moisture probe, calibrated to %. |
| **DFR FLAME** | 22 | – | `flame` Flame (V) | – | DFRobot analog flame sensor, in volts. |
| **DFR LIGHT** | 20 | – | `Light int.` Light intensity (lx) | `LUX` | DFRobot analog ambient light sensor. |
| **DFR LM35** | 21 | – | `temp` Temperature (°C) | – | DFRobot LM35 analog temperature sensor. |
| **DFRobot UV** | 19 | – | `UV Int.` UV intensity (mW/cm^2) | `UV_I` | DFRobot ML8511 analog UV sensor. |
| **Heart BPM** | 31 | – | `BPM` Heart rate (bpm) | – | Gravity heart rate monitor (AD8232). |
| **Pressure LVL** | 18 | – | `Pressure lvl` Water pressure (mm) | `DEPTH` | DFRobot throw-in liquid level transmitter (pressure-based depth). |
| **Sound LVL** | 17 | – | `Sound lvl` Sound level (dBA) | `SOUND` | DFRobot Gravity analog sound level meter. |
| **SPF_WINDVANE** | 29 | – | `wind_dir` Wind direction (deg) | – | SparkFun Weather Meter Kit wind vane, 16 directions. |
| **TDS** | 4 | – | `TDS` Dissolved solids (ppm) | – | Analog total dissolved solids probe (water quality). Uses the best available temperature for compensation. |

### 1-Wire

Plugs into any of the 3 1-Wire sockets.

| Part | sensor-id | I2C address | Sends | LoRa name, where different | Notes |
|---|---|---|---|---|---|
| **DHT11** | 23 | – | `temp` Temperature (°C)<br>`hum` Humidity (%) | – | Digital temperature and humidity. |
| **DHT22** | 7 | – | `temp` Temperature (°C)<br>`hum` Humidity (%) | – | Digital temperature and humidity, more accurate than DHT11. |
| **DS18B20** | 8 | – | `temp` Temperature (°C) | – | Waterproof 1-Wire temperature probe. |
| **SPF_ANEMOMETER** | 30 | – | `wind_spd` Wind speed (km/h) | – | SparkFun Weather Meter Kit anemometer, pulses counted over 5 s. |

### Extra

Plugs into the board itself or an extra pin.

| Part | sensor-id | I2C address | Sends | LoRa name, where different | Notes |
|---|---|---|---|---|---|
| **Battery** | 12 | – | `Battery` Battery voltage (V) | – | Battery voltage, read on the board itself (no socket). Sent on every board. |
| **Servo** | 14 | – | `angle` Servo angle (°) | `ANGLE` | Servo output (control logic not implemented yet). |
| **WS2812** | 13 | – | `LED` LED state (OK) | `RGB` | RGB LED output (control logic not implemented yet). |

<!-- sensors:end -->

### Keys and sockets

A reading is sent under its key (`temp`, `hum`). When more than one configured part sends
the same kind of reading, the repeats are numbered in the order the board reads its sockets
(battery, I2C, 1-Wire, analog, I2C 5V, extra): `temp`, `temp1`, `temp2`. Several DS18B20
probes chained on one 1-Wire socket are numbered the same way, one after the other.

The numbers come from the configured sockets, not from what read this cycle. A part that
fails to read leaves its key out of that upload, and every other part keeps its key. (Older
firmware numbered whatever arrived, so the parts after a failed one moved onto its key.) A
board whose parts all read sends the same keys as older firmware. The one change: the DFR
flame sensor is sent as `flame`, its own kind, where older firmware counted it with the
battery voltage.

The board also tells the kits site which part is on which socket: a **layout** of
`[sensor-id, port]` pairs. Over Wi-Fi it is a `_layout` field in an upload, sent after a
power-on, after the sockets change, or when the site answers an upload with
`X-Layout: wanted`. Over LoRa it is its own uplink on fport 2, sent after a power-on,
after the sockets change, and once a day. A board with nothing set up sends an empty
layout, so the site does not keep the old one.

The board also tells the site which firmware it runs. Every Wi-Fi upload carries the header
`X-Firmware: <version> <region>`, for example `X-Firmware: 1.98 EU`. The region is the build's
LoRa region code (`EU`, `US`, `AU`, `AS`, `JP`, `KR`, `IN`), set as `TAC_REGION` in each
`platformio.ini` env. On LoRa the version travels in the layout uplink (below); the site knows
the region from the kit's TTN application.

In the layout, a socket is one byte: `0x08`–`0x7F` is an I2C address, and
`0x80 + (connector << 4 | socket)` is a numbered socket, with connector 0 = analog,
1 = 1-Wire, 2 = I2C 5V, 3 = extra.

**LoRa payload** (decoded by [`TTN_JS/ttn_encoder.js`](TTN_JS/ttn_encoder.js), which every
TAC application on The Things Network needs):

- fport 1, readings: per value a type byte, then the value. When the kind repeats, the type
  byte has `0x80` set and is followed by the value's number (0 for `temp`, 1 for `temp1`), so
  the decoder names it as the board does. Boards with no repeats send exactly what older
  firmware sent.
- fport 2, layout: `0x4D`, the firmware version as two bytes (major, minor, so `1, 98` for
  1.98), then a `[sensor-id, port]` byte pair per part (none when nothing is set up).
  Earlier test builds send `0x4C` and the pairs, without the version; the site reads both.


### ADS1115 — analog sensor expansion

The **ADS1115 is not a sensor itself** — it is an optional **analog-to-digital
expansion module** (a 4-channel, 16-bit ADC at I2C address `0x48`). It adds four
high-resolution analog inputs to the board, specifically for the **DFRobot Gravity
water-quality probes** used in **aquaponic / hydroponic** setups. These probes need
far more precision and a stable reference than the ESP32's built-in ADC can offer,
so they are read through the ADS1115 instead.

Pick **ADS1115** on an I2C connector; the four probes are then read from its fixed
channels:

| Channel | Probe | Output | DFRobot product |
|---------|-------|--------|-----------------|
| A0 | ORP / Redox | mV | Gravity Analog ORP Sensor PRO (SEN0464) |
| A1 | Dissolved Oxygen (DO) | mg/L | Gravity Analog DO Sensor (SEN0237) |
| A2 | Electrical Conductivity (EC) | mS/cm | Gravity Analog EC Meter V2, K=1 (DFR0300) |
| A3 | pH | pH | Gravity Analog pH Sensor V2 (SEN0161-V2) |

All four channels need a one-time **calibration** (stored in `board_cal.json`) to give
correct values — use the web wizard at `http://<board-ip>/calibrate`. Full procedure:
[Docu/calibration_ADS1115.md](Docu/calibration_ADS1115.md).

> One ADS1115 module = one set of these four water-quality probes. Without the module,
> the board has no analog water-quality channels (the ESP32's own ADC pins are used by
> the simpler analog sensors like TDS, soil moisture, UV, sound, etc.).

---

## Community & Data API

Join the community at **https://www.teleagriculture.org** to share your projects and
experiences.

To send readings to [kits.teleagriculture.org](https://kits.teleagriculture.org) you need
a **kit ID and API key**, which the kit's owner finds on the kits site. See the
[API documentation](Docu/API.md) for how to send readings and read your data back out.
