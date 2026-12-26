# DNSquachWatch v2.2.0

DNSquachWatch is dnsprincess’s friends-and-family edition of [SquachWatch v1.56.0](https://github.com/skizzophrenic/SquachWatch-CYD) by **Talking Sasquach / skizzophrenic**. Squachy watches for Bluetooth and Wi-Fi clues. You can see why an alert fired, label your own gear, and review saved alerts offline.

**Receiver hardware** · Classic 2.8-inch ESP32 Cheap Yellow Display (CYD) with an **ST7789** screen. [Check your board](docs/user/HARDWARE.md) before flashing.

[Download v2.2.0 · ST7789-80MHz](firmware/v2.2.0/ST7789-80MHz/DNSquachWatch-v2.2.0-ST7789-80MHz.zip) · [Get the v2.0 microSD files](firmware/v2.0.0/DNSquachWatch-v2.0.0-microSD-content.zip) · [Installation guide](docs/user/INSTALLATION.md) · [Releases and checksums](https://github.com/your-dnsp/DNSquachWatch/releases)

> **Upgrading an older microSD?** If your card only has 1.x content, or you’re starting with a blank card, extract the card download and copy its **DNSP Content** folder to the card root. You should see `/DNSP Content/v2.0/packs/` alongside the other v2.0 files. Keep your logs and backups. Flashing the board doesn’t update the card.
>
> **Already have the complete v2.0 folder?** You’re set. If the receiver is still on 1.x, upgrade by USB. No routine erase or reformat is needed.

## Label a device and share OUI research

1. Open **Research & Data → Device Research**. Press and hold a **LOG** row to add a label or tag to that device.
2. Choose **Research Report → Export Both**. Keep the **PRIVATE** copy. Review **REDACTED** for sensitive location labels, tags and notes. The last three MAC bytes should read `XX:XX:XX`.
3. Paste **only the REDACTED text** into the [DNSP research form](https://github.com/your-dnsp/DNSquachWatch/issues/new?template=device_research.yml). Keep any simulation flags intact. The form is public.

An OUI is a manufacturer prefix. Several products can share one, so a label applies to the observed address. Reports start unverified. Independent observations in the comments help confirm or challenge a match. [How to review and share a report](CONTRIBUTING.md)

## New in v2.2.0

Open **DNSP’s Tools** on the receiver.

| Tool | Try it |
|---|---|
| **Lab Mode** | Tap **New Run**, use your separate tester, then **Stop** to review marked events by type and radio. **Back** leaves the run active. Normal alert filters still apply. |
| **Board Check** | Check the color bars, tap all four corners and cover the light sensor. Tap **Next** for Wi-Fi and Bluetooth activity, card status and backup verification. **Test Card** writes, reads back and removes a temporary file. |
| **Field Journal** | See the latest and most frequent unmarked findings since startup. Tap **Next Type** for category counts or **Radios** for the Wi-Fi and Bluetooth/no-channel split. |

Lab Mode and Field Journal count eligible events. A returning device can count again. Both tallies clear on restart or when you clear history. **SIMULATED** marks the [DNSP test-address convention](docs/development/RECEIVER-SIMULATION.md) ending in `DD:DD:DD`. Real hardware can use that suffix too.

**On your computer**, open **Field Desk.html** from the firmware ZIP. Try the sample or open `DNSP Readable Logs/Current/ALERT-HISTORY-v1.5.3.csv` from the card. Compare two boots, print field notes or enter `CAMERA=1, SKIMMER=2` to check category minimums. The scorecard uses all marked records from the selected boot and radio, which may span several Lab Mode runs. The file stays local.

[Release notes and hardware checks](.github/release-notes/v2.2.0.md) · [Changelog](CHANGELOG.md)

## What DNSquachWatch adds

- **Understand an alert.** Open **Why This Matched** to inspect the evidence behind a camera, tracker, smart glasses or other finding. **Sketchy Environment** pairs an ALPR clue with a deauthentication burst observed within 90 seconds for review. Timing alone can’t establish a connection.
- **Make a busy room manageable.** Set Wi-Fi name patterns in **My Alerts**, snooze popups while logging continues, or use **Terminal Mode** for a sortable home log. **Radio Activity Map → History** shows the last minute of channel peaks.
- **Remember an outing.** Use **Alerts & Detections → Set Location** for a manual label. A saved Wi-Fi network can recall it by network name, so check the label when travelling. Boot-time Wi-Fi can sync the clock without checking for firmware updates.
- **Explore the radio environment.** Human Sensing uses a saved router to estimate motion along a radio path. The [FPV tools](docs/user/FIELD-TOOLS.md) cover Remote ID, ExpressLRS clues and pit planning. The classic CYD receives 2.4 GHz Wi-Fi and legacy BLE. It cannot receive 5.8 GHz video. Signal strength alone can’t tell you distance or direction.
- **Make Squachy yours.** Try high contrast, larger controls, reduced motion or adjustable glitch effects. There’s also Pocket Reader, a timer, Squach Snacks and an Alley Cat companion.

## Keep your data safe

**Finish backups before Safe Shutdown.** Wait for the safe-to-power-off message before unplugging or removing the card. Charge Mode only reduces activity. Keep a separate computer copy of important files. For a card or boot problem, start with [Recovery](docs/user/RECOVERY.md).

**Masked Mode** hides identifiers on supported screens. Logs, backups and reader files can still contain private information. The PIN locks the interface without encrypting storage. Read the [Duress guide](docs/user/DURESS.md) before enabling cleanup.

## Hardware, gifts and credits

[Upstream SquachWatch](https://squachwatch.com/) supports many more boards. DNSP chooses affordable ST7789 boards with both microUSB and USB-C so it’s practical to prepare gifts in batches. DNSP uses ILI9341 boards for a separate simulator and has never gifted an ILI9341 receiver.

dnsprincess loves WiGLE and wants to contribute accurate data. Until there’s a dependable GPS setup for these boards, this edition leaves WiGLE uploads out. Manual location labels are never converted into GPS coordinates.

**DNSP gives these devices as gifts only.** Prepared kits aren’t for sale. If you received one, reach out to DNSP for help or modifications.

**Talking Sasquach / skizzophrenic** created Squachy, the original interface and the core detector. DNSP is responsible for this edition. Thanks to [FlipDeFlock](https://github.com/ReconGrunt/FlipDeFlock) for signature and visual verification guidance, [flock-detection](https://github.com/zmattmanz/flock-detection) for accessory and supplier research, [Ringmast4r/FLOCK](https://github.com/Ringmast4r/FLOCK) for OUI research and mapping, and the [Flock public records toolkit](https://github.com/rpriven/flock-public-records-toolkit) for records guidance. These projects are independent. No endorsement is implied.

[User guides](docs/README.md) · [Build from source](docs/BUILD.md) · [GNU GPL v3.0](LICENSE)
