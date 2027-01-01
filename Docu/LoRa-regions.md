# TAC LoRaWAN regional test references

Reviewed 2026-12-30. These are engineering test inputs, not equipment approvals.
TAC targets [LoRaWAN MAC 1.0.3](https://resources.lora-alliance.org/home/lorawan-specification-v1-0-3)
with MCCI LMIC 4.1.1 and SX1276. Compare the implementation with
[LoRa Alliance RP002-1.0.5, sections 3.4, 3.5, 3.8 and 3.10–12](https://resources.lora-alliance.org/home/rp002-1-0-5-lorawan-regional-parameters).
Newer regional features need separate verification on this older MAC.
The [TTN plan catalogue](https://github.com/TheThingsNetwork/lorawan-frequency-plans/blob/master/frequency-plans.yml)
describes network choices. Match the actual site's plan, channel mask and device profile before deployment.

## Class A defaults

Frequencies in MHz. RX1 and RX2 nominally open 5 and 6 seconds after the end of a JoinRequest,
1 and 2 seconds after data. The radio starts listening slightly early. A successful RX1 cancels RX2.
JoinAccept and later MAC commands can change the data windows. DR indices are regional.

| Build | OTAA channels and rates | RX1 frequency | Initial RX2 | TTN example |
|---|---|---|---|---|
| EU EU868 | 868.1/868.3/868.5 DR0–5 | uplink | 869.525 DR0 | [EU_863_870_TTN](https://github.com/TheThingsNetwork/lorawan-frequency-plans/blob/master/EU_863_870_TTN.yml) uses DR3 (SF9) once configured |
| US US915 incl. Canada | 902.3 + 0.2i DR0 or 903 + 1.6j DR4 | R | 923.3 DR8 | [FSB2](https://github.com/TheThingsNetwork/lorawan-frequency-plans/blob/master/US_902_928_FSB_2.yml) 903.9–905.3 and 904.6 |
| AU AU915 | 915.2 + 0.2i DR2 or 915.9 + 1.6j DR6 | R | 923.3 DR8 | [FSB2](https://github.com/TheThingsNetwork/lorawan-frequency-plans/blob/master/AU_915_928_FSB_2.yml) 916.8–918.2 and 917.5 |
| AS AS923-1 | 923.2/923.4 DR2–5 | uplink | 923.2 DR2 | choose country and operator first |
| JP AS923-1 Japan | 923.2/923.4 DR2–5 | uplink | 923.2 DR2 | [JP 1](https://github.com/TheThingsNetwork/lorawan-frequency-plans/blob/master/AS_920_923_TTN_JP_1.yml) or [JP 2](https://github.com/TheThingsNetwork/lorawan-frequency-plans/blob/master/AS_920_923_TTN_JP_2.yml) |
| KR KR920 | 922.1/922.3/922.5 DR0–5 | uplink | 921.9 DR0 | [KR](https://github.com/TheThingsNetwork/lorawan-frequency-plans/blob/master/KR_920_923_TTN.yml) |
| IN IN865 (CFG_in866) | 865.0625/865.4025/865.985 DR0–5 | uplink | 866.55 DR2 | [IN](https://github.com/TheThingsNetwork/lorawan-frequency-plans/blob/master/IN_865_867.yml) |

i = 0…63 at 125 kHz, j = 0…7 at 500 kHz. R = 923.3 + 0.6 × (uplink channel index modulo 8).
US and AU have different RX1 rate mappings. FSB2 covers channels 8–15 and 65.
A gateway listening there can miss joins elsewhere. Check the regional join sequence separately from the assigned mask.

## Regulatory checks before transmitting

* **EU** — [Decision (EU) 2025/105, entry 48](https://eur-lex.europa.eu/eli/dec_impl/2025/105/oj/eng/pdf#page=15)
  allows 25 mW ERP in 868.0–868.6 MHz with suitable spectrum access mitigation or at most 1% duty cycle.
  Check each additional sub-band and [national implementation](https://docdb.cept.org/download/4863#page=8).
  This is about 16.13 dBm EIRP. Calculate worst-case EIRP from conducted power plus antenna gain in dBi
  minus feeder loss, allowing for tolerance. A 16 dBm join setting alone leaves almost no margin with a 0 dBi antenna.
  Keep the test override out of general releases. Amateur privileges do not replace the SRD conditions.
* **US and Canada** — [FCC 47 CFR 15.247](https://www.law.cornell.edu/cfr/text/47/15.247)
  and [ISED RSS-247 issue 4 §6](https://ised-isde.canada.ca/site/spectrum-management-telecommunications/en/devices-and-equipment/radio-equipment-standards/radio-standards-specifications-rss/rss-247-digital-transmission-systems-dtss-frequency-hopping-systems-fhss-and-licence-exempt-local)
  distinguish hopping, digital and hybrid operation. For pure FHSS in 902–928 MHz, below 250 kHz
  measured 20 dB bandwidth use at least 50 channels and at most 0.4 s per channel in 20 s.
  From 250 kHz use at least 25 and 0.4 s in 10 s. FCC hopping conducted limits are 1 W with
  50 or more channels and 0.25 W with 25–49, subject to antenna conditions. Verify the certified mode.
  Eight TTN channels and a 400 ms packet cap alone do not establish compliance.
* **AU** — [ACMA LIPD Class Licence 2025, Schedule 1 Part 8](https://www.legislation.gov.au/F2025L01047/asmade/2025-09-05/text/original/pdf#page=28)
  includes conditional 1 W EIRP operation at 915–928 MHz. Check the selected category, including
  at least 20 hopping frequencies for hopping or peak density at most 25 mW/3 kHz for digital modulation.
* **AS** — Start with 400 ms uplink dwell time pending network configuration. AS923-2, -3 and -4
  shift the defaults by −1.8, −6.6 and −5.9 MHz respectively. This build has no such shift.
  No single Asian power limit exists. For example, check [Singapore IMDA TS SRD](https://www.imda.gov.sg/-/media/Imda/Files/Regulation-Licensing-and-Consultations/ICT-Standards/Telecommunication-Standards/Radio-Comms/IMDATSSRD.pdf)
  for 920–925 MHz. Deployment country is still needed for a binding selection.
* **JP** — [ARIB STD-T108](https://www.arib.or.jp/kikaku/kikaku_tushin/desc/std-t108.html)
  distinguishes equipment classes. Verify the approved antenna power, carrier sense, transmission and pause
  times for the actual class. Check LMIC's Japan listen-before-talk (LBT) configuration separately from AS.
* **KR** — [Korean technical rules, Article 8(4)](https://www.law.go.kr/admRulLsInfoP.do?admRulSeq=2100000288352)
  cover USN in 917–923.5 MHz. Check the applicable access method and antenna limits. RP002 table 77
  gives end-device EIRP limits of 10 dBm at 920.9–921.9 and 14 dBm at 922.1–923.3 MHz.
  Check LBT and power again after channel changes.
* **IN** — [DoT G.S.R. 853(E), Table II](https://www.dot.gov.in/static/uploads/2025/07/84f33f09e137fa81930f44bcd5f2d238.pdf#page=136)
  gives a sensor/data-network route in 865–868 MHz with 500 mW ERP, automatic power control,
  bandwidth up to 200 kHz and end-device duty cycle up to 2.5% (10% for access points).
  Verify the device category and actual power control before using this limit. ADR alone is insufficient evidence.

A native test observes MAC requests. Verify actual output, occupied bandwidth, carrier sensing, timing,
antenna system and radio certification on hardware. Recheck national rules and live TTN plans before release.

## TAC workarounds for MCCI LMIC 4.1.1

The AU and KR PlatformIO environments and their native tests share
[the regional build script](../lib/lora_TAC/lmic_fixes.py). It generates corrected C
files in the environment's build directory. The downloaded library stays unchanged.
On a library upgrade, retest the unmodified upstream code and remove any workaround
that has been fixed upstream. An unexpected source pattern stops the build for review.

* **AU915** — RP002 §3.8.2 and §3.8.6 require starting with UplinkDwellTime = 1 until
  TxParamSetupReq. DR2 then allows 11 application bytes without FOpts. Upstream
  LMICau915_maxFrameLen selects the opposite table, allowing a 12-byte DR2 uplink
  with 411.68 ms calculated airtime. TAC corrects the table selection. Strict mode
  rejects that frame and automatic mode moves it to DR3. ADR and confirmed retries
  stay at DR2 or above while dwell is enabled. Re-enabling dwell at DR0/1 raises the
  rate to DR2. The RTC session saves the negotiated TxParam byte across deep sleep.
* **KR920** — RP002 §3.11.2 specifies LBT for this LoRaWAN profile. Upstream
  lmic_bandplan_kr920.h inherits an empty reset hook from lmic_eu_like.h.
  TAC connects it to LMICkr920_init, so reset restores LMIC's 128 µs and −80 dBm
  settings before joining or loading a session. Verify actual sensing time, calibrated
  threshold and busy-channel response on the SX1276 before deployment.

## Other native observations

* **US/AU** — The observed initial requests alternate narrow and wide uplinks. Compare with
  the recommended eight-group search in RP002 §3.5.2 and §3.8.2 when evaluating TTN join latency.
* **EU** — With one deterministic seed LMIC tried all three channels at each SF7 through SF12,
  emitted EV_JOIN_FAILED after 18 requests and kept trying. A battery restart test restores
  the next channel, rate and DevNonce after the first three requests. This does not prove
  long-term retransmission back-off compliance. See LMICeulike_nextJoinState in lmic_eu_like.c.
