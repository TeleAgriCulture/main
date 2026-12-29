# LoRa battery operation

This branch uses the existing **Battery Mode** setting in Board Setup. Plugging in
USB does not change it. The firmware version and uplink format are unchanged.
The published 2.00 binaries predate these changes. Build this branch from source
for testing.

## Sampling and power

- On a normal battery wake the backlight stays off. A button wake allows the
  display and an immediate local sample. The setup portal remains available.
- On mains power, the first reading precedes the join. While offline the board
  samples at the configured upload interval, including during retry pauses.
  The dashboard reads the latest sample even with the TFT and SD logging off.
  The first uplink uses the latest available sample.
- On a battery cold start without SD logging the board joins before sampling.
  A valid RTC session skips the
  join. The board keeps its counters across deep sleep and no longer forces a
  rejoin every 720 boots. A power cycle starts a new session.
- SD logging and button wakes take a sample even when offline. An uplink in the
  same wake reuses it. SD logging can wake the board during a radio pause
  without triggering an early join. Failed SD mounts do not cancel radio work.
- The 3.3 V rail supplies the radio and sensors together. Deferring a sensor
  read avoids the 5 V rail and sensor warm-up routines during an unsuccessful
  join. It cannot isolate loads on the shared rail.
- Before enabling 3.3 V, the board averages eight battery readings. Values from
  1.0 V up to but excluding 3.2 V cause 60 minutes of sleep. Lower readings
  are treated as an absent battery or invalid measurement to allow USB testing.
  The threshold follows the existing charge gauge. Validate the ADC against
  the actual board revision before field deployment. A brownout also triggers
  the existing recovery sleep.

## Joining and retries

EU868 uses the same retry schedule on mains and battery power. Battery nodes
sleep between attempts. Mains-powered nodes keep the dashboard and optional
SD logging running while the radio waits. A missing JoinAccept does not reboot
an EU868 board. After each missed JoinAccept, progress
is stored in RTC memory. LMIC chooses the channel. The next wake advances the
spreading factor. A successful join resets both the rate sequence and the pause.

The TFT shows the current or upcoming rate (JOIN SF7 through JOIN SF12).
Only after the first unsuccessful SF12 attempt does it show JOIN FAILED
during pauses. RETRY SF12 indicates a subsequent attempt. Retries continue
until a join succeeds, even when the pause reaches four hours.

| Attempt since cold start | SF | Pause after failure |
| --- | --- | --- |
| 1 | 7 | 2 min |
| 2 | 8 | 3 min |
| 3 | 9 | 5 min |
| 4 | 10 | 8 min |
| 5 | 11 | 15 min |
| 6 | 12 | 30 min |
| 7 | 12 | 60 min |
| 8 | 12 | 120 min |
| 9 and later | 12 | 240 min |

The first SF12 attempt follows 33 minutes of pauses plus boot and radio time.
A longer LMIC band restriction always takes priority. Further failures keep
SF12 and increase the pause up to four hours. A successful join resets the
retry policy. This does not force the established session back to SF7.

EU868 has a 45-second join timeout. Other regions keep the native LMIC
channel and rate sequence, limited to six attempts or 12 minutes per wake
in battery mode. A failed module probe is repeated
once. If both probes fail or LMIC initialization returns an error, the radio
waits an hour before retrying. During battery operation an active data
transaction stalled for 45 seconds discards the session and waits one hour.

LMIC runs at one scheduler tick during active radio transactions. Screen and
dashboard work wait until the receive windows close. EU868 restores band
deadlines using elapsed RTC time, including early button wakes.

## Layout uplink

Readings on FPort 1 take priority. For a due layout on FPort 2, the board
allows 15 seconds for TX to start. A battery node can cancel a queued layout
earlier if the channel delay already exceeds that budget. A started transmission
keeps its receive windows. Failed attempts for the same layout use a separate
15 to 240 minute pause sequence independently of OTAA. A changed layout is
eligible immediately after the next readings. Completion means local TX
completion. The network does not acknowledge these uplinks.

## Checks

Run the policy tests from the project root.

```sh
g++ -std=c++11 -Wall -Wextra -Werror tests/lora_power_test.cpp -o /tmp/lora_power
/tmp/lora_power
```

For field tests, connect the correct antenna and enable battery mode. Opening a
serial monitor can reset the board and clear RTC state. Keep the same monitor
open throughout a retry test or observe externally.

1. With coverage, verify a join followed by one sample, a readings uplink, and
   the optional layout. Check that the next timer wake increments the uplink
   frame counter without a fresh join.
2. With poor coverage, check the SF and retry sequence above. Check that the
   5 V rail stays off until a successful join when SD logging is disabled.
3. Enable SD logging, then repeat without coverage. Verify one record per
   sampling wake and no extra join before the stored retry deadline.
4. Trigger an early button wake. Check display operation and that radio
   duty-cycle waits are preserved. Compare current draw during boot, RX,
   and deep sleep with a 2.00 board under the same conditions.
5. Check a missing module and a low-voltage reading on a bench supply.
   Confirm that the board powers down and recovers after the pause.
