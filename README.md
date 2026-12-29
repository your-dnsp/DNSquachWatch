# DNSquachWatch v2.3.0

DNSquachWatch is dnsprincess’s friends-and-family edition of [SquachWatch v1.56.0](https://github.com/skizzophrenic/SquachWatch-CYD) by **Talking Sasquach / skizzophrenic**. Squachy watches for Bluetooth and Wi-Fi signals. See why an alert fired, label familiar devices and review your findings offline.

**For the classic 2.8-inch ESP32 Cheap Yellow Display (CYD) with an ST7789 screen.** [Check your board](docs/user/HARDWARE.md) before flashing.

[Download v2.3.0 · ST7789-80MHz](https://github.com/your-dnsp/DNSquachWatch/releases/download/v2.3.0/DNSquachWatch-v2.3.0-ST7789-80MHz.zip) · [Installation](docs/user/INSTALLATION.md) · [v2.0 microSD files](firmware/v2.0.0/DNSquachWatch-v2.0.0-microSD-content.zip) · [Release notes and checksums](https://github.com/your-dnsp/DNSquachWatch/releases/tag/v2.3.0)

> **Already using v2.0 card files?** Keep them. For a new card or 1.x content, copy the entire **DNSP Content** folder to the card root, including `/DNSP Content/v2.0/packs/`. Upgrade 1.x firmware by USB. A normal update needs no erase or reformat.

## Label a device and share OUI research

1. Open **Research & Data → Device Research**. Press and hold a **LOG** row to give that device a label or tags.
2. Choose **Research Report → Export Both**. Keep **PRIVATE** locally. Check that the address in **REDACTED** ends in `XX:XX:XX`. Remove sensitive location labels, tags and notes. Keep simulation flags intact.
3. Paste **only the REDACTED text** into the [public DNSP research form](https://github.com/your-dnsp/DNSquachWatch/issues/new?template=device_research.yml).

An OUI is the first three bytes of a MAC address. Different products can share a prefix, and addresses can be randomized or spoofed. Your label applies to the observed address. Reports start unverified. Add independent observations in the comments to help confirm or challenge a match. [Contribution guide](CONTRIBUTING.md)

## What changed in v2.3.0

**Text Speed** gives you more time to read Squachy’s dialogue without changing **Alert Length**. Detection resumes while you review a finished scan, and Desk starts your break even if you’ve switched screens. [Full changelog](CHANGELOG.md)

## DNSP’s Tools

| Tool | What to try |
|---|---|
| **Lab Mode** | Tap **New Run**, use a separate tester, then tap **Stop** to review marked events by type and radio. **Back** leaves the run active. Normal filters apply. |
| **Board Check** | Check colors, touch, the light sensor, radio activity, card status and backups. **Test Card** writes, reads and removes a temporary file. |
| **Field Journal** | Review recent and frequent unmarked findings. Tap **Next Type** for category counts or **Radios** for the radio breakdown. |

Lab Mode and Field Journal count events. The same device can appear more than once. Restarting or clearing history resets both tallies. **SIMULATED** marks addresses ending in `DD:DD:DD` under the [DNSP test convention](docs/development/RECEIVER-SIMULATION.md). Real hardware can use that suffix too.

**Field Desk** runs offline on your computer. Open **Field Desk.html** from the firmware ZIP and try the sample or load `DNSP Readable Logs/Current/ALERT-HISTORY-v1.5.3.csv` from your card. Compare boots, print field notes or set minimum counts such as `CAMERA=1, SKIMMER=2`. The scorecard covers the selected boot and radio, which can span multiple Lab Mode runs.

## What DNSquachWatch adds

- **Understand an alert** — Open **Why This Matched** to inspect the evidence. **Sketchy Environment** flags an ALPR clue and a deauthentication burst observed within 90 seconds. Timing alone can’t establish a connection.
- **In a busy room** — Set Wi-Fi name patterns in **My Alerts**, snooze popups while logging continues or use **Terminal Mode** for a sortable home log. **Radio Activity Map → History** shows the last minute of channel peaks.
- **Location labels** — Use **Alerts & Detection → Set Location**. A saved Wi-Fi network can recall a label by network name, so check it when travelling. Boot-time Wi-Fi can sync the clock independently of update checks.
- **Radio tools** — Human Sensing uses a saved router to estimate motion along a radio path. The [FPV tools](docs/user/FIELD-TOOLS.md) cover Remote ID, ExpressLRS clues and pit planning. The classic CYD receives 2.4 GHz Wi-Fi and legacy BLE. It cannot receive 5.8 GHz video.
- **Personalize Squachy** — Find **Text Speed** in **Display & Appearance** or **Accessibility & Language**. Try high contrast, larger controls, reduced motion or adjustable glitches. Explore Pocket Reader, Squach Snacks and the Alley Cat companion.

## Keep your data safe

Let backups finish, then use **Safe Shutdown**. Wait for the safe-to-power-off message before unplugging or removing the card. Charge Mode only reduces activity. Keep a computer copy of important files. [Recovery guide](docs/user/RECOVERY.md)

**Masked Mode** hides identifiers on supported screens. Logs, backups and reader files can still contain private information. The PIN locks the interface without encrypting storage. Read the [Duress guide](docs/user/DURESS.md) before enabling cleanup.

## Hardware, gifts and credits

[Upstream SquachWatch](https://squachwatch.com/) supports many more boards. DNSP chooses affordable ST7789 boards with both microUSB and USB-C to prepare gifts in batches. DNSP uses ILI9341 boards for a separate simulator and has never gifted an ILI9341 receiver.

dnsprincess loves WiGLE and wants to contribute accurate data. Until there’s a dependable GPS setup for these boards, this edition leaves WiGLE uploads out. Manual labels stay separate from GPS coordinates.

**DNSP gives these devices as gifts only.** Prepared kits aren’t for sale. If you received one, reach out to DNSP for help or modifications.

**Talking Sasquach / skizzophrenic** created Squachy, the original interface and the core detector. DNSP is responsible for this edition. Thanks to [FlipDeFlock](https://github.com/ReconGrunt/FlipDeFlock) for signature and visual verification guidance, [flock-detection](https://github.com/zmattmanz/flock-detection) for accessory and supplier research, [Ringmast4r/FLOCK](https://github.com/Ringmast4r/FLOCK) for OUI research and mapping, and the [Flock public records toolkit](https://github.com/rpriven/flock-public-records-toolkit) for records guidance. These projects are independent. No endorsement is implied.

[User guides](docs/README.md) · [Build from source](docs/BUILD.md) · [GNU GPL v3.0](LICENSE)
