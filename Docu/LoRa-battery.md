# LoRa battery operation

This branch uses the existing **Battery Mode** setting in Board Setup. Plugging in
USB does not change it. The firmware version and uplink format are unchanged.
The published 2.00 binaries predate these changes. Build this branch from source
for testing.

## Sampling and power

- On a normal battery wake the backlight stays off. A button wake allows the
  display to turn on. The setup portal remains available.
- On mains power, the first reading precedes the join. While offline the board
  samples at the configured upload interval, including during retry pauses.
  The dashboard reads the latest sample even with the TFT and SD logging off.
  The first uplink uses the latest available sample.
- Enable **Log to SD Card** for local recording at the configured upload
  interval, including before a join and when the radio is missing. Both
  power modes use this setting. On battery, the next SD slot and the next
  radio deadline are stored separately in RTC memory. The earlier one wakes
  the board. A radio-only wake does not create an extra record.
- Without logging or a mountable card, battery nodes defer measurement until
  a join or session restore. If logging is enabled, the next slot retries
  the card. An unavailable card does not block the radio. An active TX/RX
  can delay a measurement until the receive windows close.
- The board keeps its counters across deep sleep. A power cycle starts a
  new session.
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

On EU868, LMIC chooses the channel, data rate and next transmission time.
It tries the three default channels at each rate from SF7 to SF12. The time
to SF12 depends on the radio duty cycle and LMIC's randomized delays.
Mains nodes keep LMIC running throughout the round and continue local sampling.

Battery nodes sleep between requests. After the second receive window, LMIC
selects the next channel and rate. The firmware retains this selection, the
remaining channel mask, DevNonce and attempt count in RTC memory. It waits
until the scheduled time even if a button wakes the board early. A fresh
LMIC instance resumes the selection after the wait.

The TFT shows JOIN SF or RETRY SF with the LMIC rate. JOIN FAILED appears
after EV_JOIN_FAILED. A new round starts after 15, 30, 60, 120 and then
240 minutes, subject to longer radio band deadlines. Success clears the
backoff. A stalled EU868 TX/RX is stopped after 45 seconds. This watchdog
does not interrupt idle duty-cycle waits.

Other regions keep the native LMIC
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
   5 V rail stays off until a successful join with logging disabled.
3. Enable SD logging, then repeat without coverage. Verify one record per
   interval and no extra join before the stored retry deadline. Remove the
   card and check that radio attempts continue without offline sensor reads.
4. Trigger an early button wake. Check display operation and that radio
   duty-cycle waits are preserved. Compare current draw during boot, RX,
   and deep sleep with a 2.00 board under the same conditions.
5. Check a missing module and a low-voltage reading on a bench supply.
   Confirm that the board powers down and recovers after the pause.

## Optional EU868 join power bench test

With the intended board's local credentials header in place, build separately:

```sh
PLATFORMIO_BUILD_DIR="$PWD/.pio/test-join16" PLATFORMIO_BUILD_FLAGS="-DTAC_TEST_EU_JOIN_16DBM=1" pio run -e EU
```

This produces a private, board-specific image and performs no upload. Only
OTAA requests on 868.1, 868.3 and 868.5 MHz request 16 dBm when the LMIC
power limit allows it. Data uplinks, channel selection and timing are unchanged.
The dashboard reports requested power, not a calibrated measurement.

Use a conducted test setup or verify compliance before radiating. In the
868–868.6 MHz band the limit is 25 mW ERP (about 16.13 dBm EIRP). Include
antenna gain, feed losses and transmitter tolerance. See [EU 2025/105, row 48](https://eur-lex.europa.eu/eli/dec_impl/2025/105/oj/eng).

### Link monitoring in the same test image

The test forces ADR and LMIC link checking on for stationary use, regardless
of the stored ADR checkbox. It leaves the saved setting unchanged. A JoinAccept
starts the contact timer. After 24 hours without a valid downlink, the next
regular FPort 1 readings request an ACK. FPort 2 stays unconfirmed. There is
no additional wake or dedicated test packet. A received ACK or another valid
downlink (including a MAC-only reply) restarts the 24-hour timer and clears
the missed-check count. An unanswered check starts another 24-hour wait.
Frame-length errors and cancelled requests do not count.

The first miss is a warning, the second is critical, and the third schedules
a fresh OTAA round after the radio is idle and band deadlines have elapsed.
Session age, network contact, ACK time, misses and rejoin count use RTC memory
across deep sleep. They do not survive a power cycle. Dashboard events remain
per boot.

The single-attempt confirmed frame and ADR fallback rely on MCCI LMIC 4.x
internals. Recheck EV_TXSTART (after frame construction), processDnData_norx
and the post-EV_TXCOMPLETE link check when upgrading LMIC. During field testing,
compare the dashboard with TTN, including a valid downlink without an ACK.
Host test: `g++ -std=c++11 tests/link_health_test.cpp -o /tmp/tac-health && /tmp/tac-health`.
