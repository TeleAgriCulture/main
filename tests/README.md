# Local LoRa tests

Run from the project root on Linux with Python 3, g++, PlatformIO Core,
OpenSSL 3 development headers and either Node.js or cjs.

```sh
pio pkg install -e EU
python3 tests/run_native.py
```

The first command is only needed if the firmware libraries are missing. PlatformIO
fetches Native and Unity on first use. No board, credentials, TTN account or CI required.
The runner checks battery/SD scheduling and link health, encodes fixtures with the
firmware C++ code and LoRa Serialization, runs the TTN JavaScript decoder, then
runs Unity against all seven regional builds. Run a single MAC suite with e.g.

```sh
pio test -d tests/native -e EU
```

Native builds reuse the EU dependency directory for the common library sources.
The region and MAC flags come from the corresponding root platformio.ini sections.
The native HAL supplies a deterministic clock, entropy and simulated radio completion.
OpenSSL generates synthetic network responses. LMIC runs its actual scheduler, MAC,
frame verification and regional channel selection. Tests exercise fixed-rate payload
limits, ADR fallback at the link-loss threshold, missed interrupts, joins in both
windows, bad JoinAccept MIC, ACK, downlink and session counters across reset.

The test excludes ESP32 peripherals, the actual SX1276 driver, the Arduino main loop,
physical RTC retention and the optional 16 dBm override. A missing interrupt simulates
the stalled MAC state only. The session test restores keys, counters and rate through
LMIC APIs. It does not execute the ESP32 sleep code. The policy tests use separate
simulated RTC time. A successful native test cannot certify RF compliance.

See [regional sources and LMIC fixes](../Docu/LoRa-regions.md).
AU exercises both TxParamSetupReq dwell states, the initial payload boundary,
automatic rate selection, ADR and confirmed retries. KR checks the LBT settings
on the first join, after a reset and after restoring a session. The firmware and
native targets compile the same corrected LMIC source files for those regions.
