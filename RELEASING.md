# Releasing firmware

A release is a git tag and a published GitHub release on this repo, with the
seven region binaries and their checksums attached. The kits site reads the
latest published release through the GitHub API (drafts and pre-releases don't
count): a board that reports an older version gets an "update available" notice,
with a link to the release.

**Every rebuild that goes to boards gets a new version number, even a small
fix.** Two different builds under one number can't be told apart, on a board or
on the site.

## Version numbers

`TAC_VERSION` in `platformio.ini` is `major.minor` with a two-digit minor:
`1.98`, `1.99`, `2.00`. The major part is 0–255. The build refuses any other
form, because the LoRa layout carries the version as two bytes and the site
compares the parts as numbers.

## Before releasing a version with a new message format

Firmware 1.98 sends its LoRa layout as `0x4D` (with the version) where earlier
test builds sent `0x4C`. Before releasing it:

- the kits site must read `0x4D` (it does from the firmware-version change on);
- the payload formatter in each TTN application (`tac`, `tac-us`, `tac-asia`)
  must be the current `TTN_JS/ttn_encoder.js`. An older formatter reads a
  `0x4D` layout as readings.

## Steps

1. **Raise the version.** Set `TAC_VERSION` in `platformio.ini`, and the
   "current version" mentions in `README.md`, `Docu/setup.md` and
   `Docu/dev_docu.md`.
2. **Build.** Run `python build_firmware.py`. It builds all seven regions with
   no credentials and writes one file per region to `Firmware/`, named after
   the band with the version's dot as an underscore: `firmware_EU_868_v1_98.bin`,
   `firmware_US_CAN_915_v1_98.bin`, `firmware_AUS_915_v1_98.bin`,
   `firmware_ASIA_923_v1_98.bin`, `firmware_JP_923_v1_98.bin`,
   `firmware_KR_920_v1_98.bin` and `firmware_IND_866_v1_98.bin`. They replace
   the previous version's files.
3. **Commit and tag.** Commit the version change and the binaries, then tag
   that commit `v<version>` (for example `v1.98`) and push the commit and the
   tag.
4. **Checksums.** Write `SHA256SUMS.txt` for the seven files. It goes on the
   release, not in the repo:

   ```bash
   (cd Firmware && sha256sum firmware_*_v1_98.bin) > SHA256SUMS.txt
   ```

5. **Publish the release.** Create a GitHub release from the tag, titled
   `Firmware <version>`, with the seven `.bin` files and `SHA256SUMS.txt`
   attached and a few lines of notes: what changed, and anything owners must do
   after updating. It can start as a draft for review; the site sees it once it
   is published.

   ```bash
   gh release create v1.98 Firmware/*_v1_98.bin SHA256SUMS.txt \
     --title "Firmware 1.98" --notes-file notes.md --draft
   ```

The tag is what the site compares with a board's version, so keep the
`v<major>.<minor>` form. Within the hour the site shows "update available" on
kits running older versions (`php artisan tac:firmware:refresh` shows it at once).
