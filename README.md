# DNSquachWatch v2.2.2

DNSquachWatch is dnsprincess’s friends-and-family edition of [SquachWatch v1.56.0](https://github.com/skizzophrenic/SquachWatch-CYD) by **Talking Sasquach / skizzophrenic**. Squachy watches for Bluetooth and Wi-Fi signals. Inspect the evidence behind an alert, label familiar devices and review your findings offline.

**For the classic 2.8-inch ESP32 Cheap Yellow Display (CYD) with an ST7789 screen.** [Check your board](docs/user/HARDWARE.md) before flashing.

[Download v2.2.2 · ST7789-80MHz](https://github.com/your-dnsp/DNSquachWatch/releases/download/v2.2.2/DNSquachWatch-v2.2.2-ST7789-80MHz.zip) · [microSD files](firmware/v2.0.0/DNSquachWatch-v2.0.0-microSD-content.zip) · [Installation guide](docs/user/INSTALLATION.md) · [Checksums and release notes](https://github.com/your-dnsp/DNSquachWatch/releases/tag/v2.2.2)

> **Already using the complete v2.0 card files?** Keep them. For a blank card or 1.x content, extract the microSD ZIP and copy the entire **DNSP Content** folder to the card root. Check for `/DNSP Content/v2.0/packs/`. Keep your logs and backups. Flashing the board leaves the card alone. Upgrade 1.x firmware by USB without a full erase.

## Label a device and share OUI research

1. Open **Research & Data → Device Research**. Press and hold a **LOG** row to label or tag that device.
2. Choose **Research Report → Export Both**. Keep **PRIVATE** on your computer. In **REDACTED**, check that the address ends in `XX:XX:XX` and remove sensitive location labels, tags or notes.
3. Paste **only the REDACTED text** into the [public DNSP research form](https://github.com/your-dnsp/DNSquachWatch/issues/new?template=device_research.yml). Keep any simulation flags intact.

An OUI is a three-byte prefix that can identify a manufacturer. Products can share a prefix, and addresses can be randomized or spoofed. A label applies to the observed address. Reports start unverified. Add independent observations in the comments to help confirm or challenge a match. [Contribution guide](CONTRIBUTING.md)

## What changed in v2.2.2

Squachy animates more smoothly while the artwork loads. Automatic history refresh skips idle minutes and can resume when a saved position points past the end of a log. The update leaves 38.5 KiB free in each firmware slot. [Full changelog](CHANGELOG.md)

## DNSP’s Tools

| Tool | What to try |
|---|---|
| **Lab Mode** | Tap **New Run**, use your separate tester, then **Stop** to review marked events by type and radio. **Back** leaves the run active. Normal filters still apply. |
| **Board Check** | Check the colors, tap all four corners and cover the light sensor. Tap **Next** for radio activity, card status and backup verification. **Test Card** writes, reads and removes a temporary file. |
| **Field Journal** | Review recent and frequent unmarked findings. Use **Next Type** for counts by category or **Radios** for the Wi-Fi and Bluetooth/no-channel split. |

Lab Mode and Field Journal count events, so a returning device may count again. Restarting or clearing history resets both tallies. **SIMULATED** marks addresses ending in `DD:DD:DD` under the [DNSP test convention](docs/development/RECEIVER-SIMULATION.md). Real hardware can use that suffix too.

**Field Desk** runs offline on your computer. Open **Field Desk.html** from the firmware ZIP and try the sample or load `DNSP Readable Logs/Current/ALERT-HISTORY-v1.5.3.csv` from your card. Compare boots, print notes or set category minimums such as `CAMERA=1, SKIMMER=2`. The scorecard includes all marked records for the selected boot and radio, which can span several Lab Mode runs.

## What DNSquachWatch adds

- **Understand an alert** — Open **Why This Matched** to inspect the evidence behind a camera, tracker, smart glasses or other finding. **Sketchy Environment** pairs an ALPR clue with a deauthentication burst observed within 90 seconds for review. Timing alone can’t establish a connection.
- **In a busy room** — Set Wi-Fi name patterns in **My Alerts**, snooze popups while logging continues, or use **Terminal Mode** for a sortable home log. **Radio Activity Map → History** shows the last minute of channel peaks.
- **Location labels** — Use **Alerts & Detections → Set Location** for a manual label. A saved Wi-Fi network can recall it by network name, so check the label when travelling. Boot-time Wi-Fi can sync the clock without checking for firmware updates.
- **Radio tools** — Human Sensing uses a saved router to estimate motion along a radio path. The [FPV tools](docs/user/FIELD-TOOLS.md) cover Remote ID, ExpressLRS clues and pit planning. The classic CYD receives 2.4 GHz Wi-Fi and legacy BLE. It cannot receive 5.8 GHz video. Signal strength alone can’t tell you distance or direction.
- **Personalize Squachy** — Try high contrast, larger controls, reduced motion or adjustable glitch effects. There’s also Pocket Reader, a timer, Squach Snacks and an Alley Cat companion.

## Keep your data safe

Let backups finish, then use **Safe Shutdown**. Wait for the safe-to-power-off message before unplugging or removing the card. Charge Mode only reduces activity. Keep a separate computer copy of important files. For a card or boot problem, start with [Recovery](docs/user/RECOVERY.md).

**Masked Mode** hides identifiers on supported screens. Logs, backups and reader files can still contain private information. The PIN locks the interface without encrypting storage. Read the [Duress guide](docs/user/DURESS.md) before enabling cleanup.

## Hardware, gifts and credits

[Upstream SquachWatch](https://squachwatch.com/) supports many more boards. DNSP chooses affordable ST7789 boards with both microUSB and USB-C so it’s practical to prepare gifts in batches. DNSP uses ILI9341 boards for a separate simulator and has never gifted an ILI9341 receiver.

dnsprincess loves WiGLE and wants to contribute accurate data. Until there’s a dependable GPS setup for these boards, this edition leaves WiGLE uploads out. Manual location labels are never converted into GPS coordinates.

**DNSP gives these devices as gifts only.** Prepared kits aren’t for sale. If you received one, reach out to DNSP for help or modifications.

**Talking Sasquach / skizzophrenic** created Squachy, the original interface and the core detector. DNSP is responsible for this edition. Thanks to [FlipDeFlock](https://github.com/ReconGrunt/FlipDeFlock) for signature and visual verification guidance, [flock-detection](https://github.com/zmattmanz/flock-detection) for accessory and supplier research, [Ringmast4r/FLOCK](https://github.com/Ringmast4r/FLOCK) for OUI research and mapping, and the [Flock public records toolkit](https://github.com/rpriven/flock-public-records-toolkit) for records guidance. These projects are independent. No endorsement is implied.

[User guides](docs/README.md) · [Build from source](docs/BUILD.md) · [GNU GPL v3.0](LICENSE)
