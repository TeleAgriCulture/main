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
1. **Long press:** hold the **BOOT BUTTON** for more than 5 seconds. If the board is in deep
   sleep, it has to boot first: keep holding until the display shows *Config MODE*.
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
([release v2.0](https://github.com/TeleAgriCulture/main/releases/tag/v2.0), firmware **2.00**).

Boards running an earlier 2.00 build may need a manual update because the
reported version is unchanged. See [the local dashboard](Docu/Local-dashboard.md),
[LoRa battery operation](Docu/LoRa-battery.md) and [local tests](tests/README.md).

> **If you use LoRa, pick the firmware that matches your region / LoRa module.**
> Each region has its own binary (`firmware_<region>_v<version>.bin`), because the
> LoRaWAN frequency band is compiled in.

**Updates from the kits site.** From 2.01, a board that uploads over WiFi can update
itself. Press *Update* on the kit's page: at its next upload the board downloads the
release from GitHub, checks its SHA-256 and restarts. The new firmware has to upload once
within 10 minutes to stay. If it can't, the board goes back to the old one and the kit's
page says why.

- Settings, keys and sockets are kept. On battery, it only updates above 3.5 V.
- LoRa and LIVE boards, and boards older than 2.01, are updated on the Config Portal or by USB.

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

Sensors are grouped by the connector they plug into. **ID** is the sensor-id the
board uses in its layout message. **Sends** lists each reading's key and unit.

### I2C (4 sockets)

| Part | ID | Address | Sends | Notes |
|---|---|---|---|---|
| **ADS1115** | 16 | `0x48` / `0x49` | `ORP` mV, `DO` mg/L, `EC` mS/cm, `PH` | Analog expansion for water-quality probes, see [below](#ads1115--analog-sensor-expansion). LoRa sends `ORP` as `OPR`. |
| **BH_1745** | 28 | `0x38` / `0x39` | `red`, `green`, `blue`, `clear` (raw counts) | RGBC colour sensor |
| **BH_1750** | 25 | `0x23` / `0x5C` | `lux` lx | Ambient light |
| **BME_280** | 15 | `0x77` / `0x76` | `temp` °C, `hum` %, `press` hPa, `alt` m | |
| **BMP_280** | 1 | `0x76` / `0x77` | `temp` °C, `press` hPa, `alt` m | |
| **BMP_680** | 24 | `0x77` / `0x76` | `temp` °C, `hum` %, `press` hPa, `alt` m, `resist` kΩ | BME680, gas resistance as `resist` |
| **Level** | 2 | `0x78` / `0x77` | `height` mm | Water level |
| **LIS331HH** | 32 | `0x18` / `0x19` | `acc_x`, `acc_y`, `acc_z` g | 3-axis accelerometer, ±6 g |
| **LTR_390** | 27 | `0x53` | `lux` lx, `UV Index` | |
| **RTCDS3231** | 11 | `0x68` | `temp` °C | Real-time clock, board temperature |
| **SCD4x CO2** | 33 | `0x62` | `co2` ppm, `temp` °C, `hum` % | SCD40/41/43, variant detected at boot |
| **SHT_21** | 26 | `0x40` | `temp` °C, `hum` % | |
| **VEML7700** | 3 | `0x10` | `lux` lx, `ambient` lx | Listed as `VELM7700` in the portal |

The first address is the default.

### I2C 5V (1 Grove socket)

| Part | ID | Address | Sends | Notes |
|---|---|---|---|---|
| **MultiGasV1** | 10 | `0x04` / `0x19` | `CO`, `NO2`, `NH3`, `C3H8`, `C4H10`, `CH4`, `H2`, `C2H5OH` ppm | Heats up for 20 s before reading |
| **MultiGasV2** | 9 | `0x08` / `0x55` | `CO`, `NO2` ppm | |

### Analog (3 sockets)

| Part | ID | Sends | Notes |
|---|---|---|---|
| **CAP Soil** | 5 | `mois` % | Capacitive soil moisture, calibrated |
| **CAP Groove** | 6 | `mois` (raw) | Grove capacitive soil moisture |
| **DFR FLAME** | 22 | `flame` V | |
| **DFR LIGHT** | 20 | `Light int.` lx | |
| **DFR LM35** | 21 | `temp` °C | |
| **DFRobot UV** | 19 | `UV Int.` mW/cm² | ML8511 |
| **Heart BPM** | 31 | `BPM` | Gravity heart rate monitor (AD8232) |
| **Pressure LVL** | 18 | `Pressure lvl` mm | Throw-in liquid level transmitter |
| **Sound LVL** | 17 | `Sound lvl` dBA | |
| **SPF_WINDVANE** | 29 | `wind_dir` ° | SparkFun weather kit, 16 directions |
| **TDS** | 4 | `TDS` ppm | Temperature-compensated |

### 1-Wire (3 sockets)

| Part | ID | Sends | Notes |
|---|---|---|---|
| **DHT11** | 23 | `temp` °C, `hum` % | |
| **DHT22** | 7 | `temp` °C, `hum` % | |
| **DS18B20** | 8 | `temp` °C | Several probes can share one socket |
| **SPF_ANEMOMETER** | 30 | `wind_spd` km/h | SparkFun weather kit, pulses counted over 5 s |

### Extra

| Part | ID | Sends | Notes |
|---|---|---|---|
| **Battery** | 12 | `Battery` V | Read on the board, sent by every board |
| **Servo** | 14 | `angle` ° | Control logic not implemented yet |
| **WS2812** | 13 | `LED` | Control logic not implemented yet |

### Keys and sockets

When two parts send the same kind of reading, the repeats are numbered `temp`, `temp1`,
`temp2`, in the order the board reads its sockets: battery, I2C, 1-Wire, analog, I2C 5V,
extra.

From 2.00 the numbers come from the configured sockets, not from the readings that
arrived. If a part fails to read, its key is missing from that upload and the other parts
keep theirs. Before, they moved up onto its name. A board whose parts all read sends the
same keys as before.

**Layout.** The board tells the kits site which part is on which socket, as
`[ID, port]` pairs. A port is one byte: `0x08`–`0x7F` is an I2C address, and
`0x80 + (connector << 4 | socket)` a numbered socket (connector 0 = analog, 1 = 1-Wire,
2 = I2C 5V, 3 = extra). It is sent after power-on and after the sockets change:

- Wi-Fi: a `_layout` field in an upload, also sent when the site replies `X-Layout: wanted`.
- LoRa: its own uplink on fport 2, and once a day: `0x4D`, the firmware version as two
  bytes (`2, 0`), then the pairs. After the readings complete, the board makes
  at most one layout submission per cycle. It allows up to 15 seconds for the
  transmission to start. Battery-powered boards back off after a failed layout
  attempt. See [LoRa battery operation](Docu/LoRa-battery.md).

**Firmware version.** Every Wi-Fi upload carries `X-Firmware: <version> <region>`, for
example `2.00 EU`. `TAC_REGION` is set per env in `platformio.ini`.

**LoRa readings** (fport 1, decoded by [`TTN_JS/ttn_encoder.js`](TTN_JS/ttn_encoder.js)):
a type byte per value, then the value. For a repeated kind the type byte has `0x80` set and
the value's number follows (`1` for `temp1`). Install the updated formatter in all TTN applications before deploying 2.00.
It also accepts legacy reading packets.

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
