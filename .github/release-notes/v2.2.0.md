# DNSquachWatch v2.2.0 · ST7789-80MHz

Based on SquachWatch v1.56.0 by Talking Sasquach / skizzophrenic. Keep the complete **DNSP Content/v2.0/** folder. Flash without erasing. Both OTA slots and the settings layout are unchanged.

## Under DNSP’s Tools

- **Lab Mode** — Tap **New Run**, operate your separate tester, then tap **Stop**. Back leaves the run active. Stop holds the result until New Run. Use Next Type to review counts and Radios to check the split. The decoded suffix **DD:DD:DD** is a DNSP convention. Real devices may match it too. Lab Mode adds no transmissions and leaves normal filtering, cooldowns, alerts and logging active.
- **Field Journal** — Review the most frequent and latest unmarked categories, then cycle through individual totals. Radios groups events with a recorded Wi-Fi channel separately from Bluetooth and other events without a channel. The woodland caption reflects event count.
- **Board Check** — Before gifting, check the red, green, blue, white and black sequence. Tap all four pads, cover and uncover the light sensor and check that the range changes. Tap Next. With known nearby activity, look for increasing Wi-Fi and BLE counts. Zero means no traffic observed during this check. Confirm 4/4 touch and a mounted card. **Test Card** explicitly writes, verifies and removes a temporary file using microSD Recovery. Check for a pass, then run a backup and reopen Board Check to confirm verification this boot. Use Safe Shutdown before cutting power. Repeat card access after restart. Gift Preparation remains a separate step.

The journal and lab count live events after eligibility checks, before the alert queue combines or drops entries. Counts can include reappearances. They do not measure unique devices, the number of popups or individual test profiles. Both tallies reset when history is cleared or the device restarts. They hold no identifiers and create no additional files.

## Offline review

Open **Field Desk.html** from the extracted kit. Try sample data or select your private card file at **DNSP Readable Logs/Current/ALERT-HISTORY-v1.5.3.csv**. Select one boot, then a second under Compare Against. Changes are raw counts, so consider how long each session ran. Print field notes for a local copy.

The lab scorecard always uses marked records from the selected boot and radio, even when the journal shows unmarked events. Enter category minimums such as **CAMERA=1, SKIMMER=2**. A boot may contain multiple runs. Saved history and live alert counts can differ. Use a fresh boot for a controlled comparison. Keep the original CSV private.

## Verification

Desktop checks cover both orientations, session boundaries and the simulated card failure path. Physical display colors, touch alignment, sensor response, marked and ordinary radio traffic, card write and reset cycles, backup, Safe Shutdown and OTA rollback still need a board test.
