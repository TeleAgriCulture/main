# Releasing firmware

A release is a git tag plus a GitHub release with the seven region binaries.
The kits site reads the latest published release (not drafts or pre-releases)
and shows "update available" on kits running an older version.

Every build that goes to boards gets a new version number, even a small fix.

## Version numbers

`TAC_VERSION` in `platformio.ini` is `major.minor` with a two-digit minor
(`1.98`, `1.99`, `2.00`), major 0–255. The LoRa layout sends it as two bytes
and the site compares the parts as numbers.

Release v2.0 retains firmware version 2.00 and filenames ending in `_v2_00.bin`.
The earlier tag v2.00 points to an older build. Release v2.0 was replaced once, on
2027-01-01, with a fixed build of the same version. Keep both tags immutable from now on.

## Steps

1. Set `TAC_VERSION` in `platformio.ini`, and the version mentions in
   `README.md`, `Docu/setup.md` and `Docu/dev_docu.md`.
2. Run `python build_firmware.py`. It builds all seven regions into `Firmware/`
   and generates a versioned checksum file. Run `python build_firmware.py --verify`
   to check all seven files against their expected region, version, credential
   placeholders and SHA-256 checksums. Only a full build refreshes the checksums.
3. Commit the version change and the binaries, tag the commit `v<version>`
   (for example `v2.01`), and push both. Boards build the download address from
   the version, so the tag has to match it exactly.
4. Create the GitHub release from the tag, with the binaries and checksums:

   ```bash
   gh release create v2.01 Firmware/*_v2_01.bin Firmware/SHA256SUMS_v2_01.txt \
     --title "Firmware 2.01" --notes-file notes.md --draft
   ```

   Publish it once reviewed. The site picks it up within the hour.

From 2.01 boards download these files themselves. Keep the tag format and the
file names, and never replace a file in a published release: make a new version.

## When the message format changes

Before boards get the new firmware, install the current `TTN_JS/ttn_encoder.js`
as the payload formatter in each TTN application (`tac`, `tac-us`, `tac-asia`),
and check that the kits site reads the new format.
