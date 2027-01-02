# DNSquachWatch changelog

## v2.4.1

- [Check the microSD over USB](docs/user/SD-CHECK.md) with `SDSTATUS`, `SDTEST` or `SDTEST OFF`.
- Keep the gift welcome armed during checks and protect existing files from the temporary write test.

## v2.4.0

- Review saved events across restarts in **Field Journal → Radios → 24 Hours**.
- Filter more phone and headphone signals from tracker alerts, steady the signal arrows and recognize Parrot Remote ID beacons.
- Warn when settings space runs low. Fix alert timing, Human Sensing setup, update cancellation and shiny encounters.

## v2.3.0

- Set Text Speed independently of Alert Length. Desk keeps time across screens, and Terminal Mode keeps the menu accessible.
- Resume detection while viewing scan results. Recognize nyanBOX and split Pwnagotchi beacons, and reduce false Axon matches on ZTE phones.
- Verify PIN saves before reporting success. Keep the v2.0 card files.

[Selected upstream changes since v1.56.0](https://github.com/skizzophrenic/SquachWatch-CYD/compare/v1.56.0...511aa2296ab43d5769bd9c8f2d5e98972d075728)

## v2.2.2

- Verify the companion artwork sequentially at startup and spread readable-history checks across frames. Skip idle refreshes when nothing changed.
- Recover from saved copy positions beyond the end of a log while retaining existing text. Manual backups and refreshes still check the card.
- Include the v2.2.1 rendering optimizations. The complete image leaves 39,392 bytes per app slot, up from 3,792 in v2.2.0. Keep the v2.0 microSD files.

## v2.2.0

- Count marked test events in Lab Mode, check a board before gifting and review unmarked events in Field Journal.
- Compare boots, print field notes and check minimum counts per category in the offline Field Desk.
- Share drawing code and compact internal text references. The existing v2.0 card, artwork and flash layout stay unchanged.

## v2.1.0

- Explore live Radio Activity history and review exported alert summaries locally with Field Desk.
- Prioritize queued alerts during busy periods and expand BLE and Wi-Fi recognition, including a separate recorder filter.
- Share menu rendering and font data, reduce FIRE memory use and retain both OTA slots. Existing v2.0 card content works unchanged.

## v2.0.0

- Integrate reviewed upstream v1.52.0: Alley Cat, camera/glasses identifiers, sensing refinements, settings scrollbar and Terminal font control.
- Refresh Flock research sources; keep the new supplier-prefix clue LOW and unverified.
- Consolidate runtime card assets under DNSP Content/v2.0 with validated optional text/art and built-in fallbacks. Upgrade from 1.x via USB without erasing saved settings.
- Compact immutable metadata and unused TLS roles while retaining the existing app slots, history/security reserves and DNSP behavior.

## v1.11.0

- Review upstream through v1.51.2; preserve DNSP detection evidence, per-source DEAUTH, signed updates, location labels, research submissions and recovery.
- Add Human Sensing with an explicit radio-mode restart, separate Terminal Mode, and confirmed phone-address handoff in Hunt.
- Adapt custom Wi-Fi name alerts, session-only estimated stops. Retain alert skins, encounters, seasonal scenes and companion additions.

- Move extended descriptions, DEX prose and optional dialogue to versioned microSD content, with built-in fallbacks. Optimize rendering and formatting to retain the fixed flash layout and every approved feature.

## v1.9.5

Supersedes v1.9.4 and restores SSID masking in the Wi-Fi scan list.

- Reviewed upstream v1.41 through v1.44. Manual Wi-Fi scans and network discovery in Wi-Fi setup and updates listen for beacons without sending probes.
- Replaced a misattributed Espressif camera prefix with the three Arlo Technology prefixes. Masked Mode preserves type and vendor text on the LOG action panel.
- Unnamed manual BLE results show tentative advertising hints. Watch and Hunt use the selected address and keep their existing behavior.
- ST7789-80MHz remains the sole receiver target. See [upstream review](docs/development/history/UPSTREAM-v1.44-REVIEW.md) for the scope of this integration.

## v1.9.3

- Integrate upstream v1.40 timed per-device Snooze: 10/30 minutes, one/four hours, repeated taps and a three-second confirmation interval. Acquisition and logging continue.
- Preserve permanent Ignore and DNSP’s separate Snooze All; transient timers never create another persistent suppression list. Full lists report failure without replacing an active timer.
- Apply speech-font sizing/restoration fixes to background characters. Preserve DNSP menus, research submissions, simulation provenance, recovery/security and ST7789-only scope.
- Keep the app-slot layout and DNSP Content/v1.5 unchanged.

## v1.9.2

- Integrate applicable upstream v1.39 false-positive fixes: the BUSY Bar vendor prefix/company ID no longer identify a Flipper Zero; Flipper name and service signatures remain.
- Require twelve deauthentication/disassociation frames, or six broadcast-destination frames, in three seconds from the same claimed transmitter. Preserve DNSP's true sliding window, per-source cooldown, Ignore/filtering and simulation provenance.
- Preserve research export subtype, bounded evidence, existing card content and storage layout. Unsupported LoRa/GPS/speaker-board additions remain outside the ST7789 receiver.

## v1.9.1

- Integrate applicable upstream v1.38 detection signatures, stricter Find Hub matching, font controls, 12/24-hour clocks, companion gestures and bubble placement.
- Preserve DNSP menus, address/evidence provenance, simulation labeling, research submissions, location labels, signed updates and tested SD/touch coordination.
- Explain body-camera payload signatures without claiming recording status; update sensor and drone explanations for the expanded matching paths.
- Keep font controls in DNSP Display & Appearance; fix the enlarged XP preview on portrait panels.
- Reclaim space with a tested bounded scanner for existing checkpoints/settings and pinned SDK queries, plus classic-CYD-only rendering specialization. No storage layout or card-content change.


## v1.9.0

- Integrate applicable upstream v1.36/v1.37 squad advertising, retry/status, live appearance refresh, clock reset handling, background math and companion improvements.
- Add M3@ty and Yeti interactions; Crowd NONE hides visitors while preserving squad traffic.
- Preserve DNSP detection evidence, DD-suffix simulation provenance, label/tag research submissions, Wi-Fi connection-only behavior, signed updates, recovery, accessibility and security.
- Include the pending full-width Cancel/Back hit-area fix in the label editor.
- Retain ST7789-only receiver scope, the existing flash layout and DNSP Content/v1.5. GPS, WiGLE and unrelated upstream board/radio additions remain excluded.


## v1.8.4

- Keep the creator subtitle visible by removing the boot-only speech bubble; update the modifier attribution to dnsprincess (your-dnsp).
- Preserve v1.8.3 storage behavior and existing card content.


## v1.8.3

- Require accepted SD write responses and programming completion; consume complete card-status responses.
- Report precise Test Card read-back results on screen and serial.
- DNSP confirmed Test Card, backup, Safe Shutdown and reset/remount on the tested device/card; touch appeared normal.


## v1.8.2

- Separate display and microSD SPI controllers; retain resistive-touch sampling through software SPI on existing pins.
- Preserve DNSP Content/v1.5 and flash layout. Image grows by 96 bytes; exact receiver hardware validation remains pending.


## v1.8.1 (ST7789)

- Integrate applicable upstream v1.34/v1.35 classic-CYD pet-movement, placement and brightness-button improvements.
- Adapt Pocket Mode to DNSP: touch cannot wake a manually darkened screen; later alerts borrow it for the configured duration without cancelling it. Keep Charge Mode, PIN and storage coordination.
- Preserve DNSP Wi-Fi connection-only screens, startup Safe Mode, signed GitHub OTA, manual labels, history names and formats, detection/simulation and accessibility behavior.
- Defer GPS relay, coordinate-over-name history encoding and WiGLE/wardriving additions. Clarify classic 2.8-inch CYD support and GPS data-quality rationale in README.
- No microSD content, partition or SD transport changes. Hardware verification remains pending.

## v1.8.0 (ST7789)

- Integrate upstream v1.31–v1.33 classic-CYD pets, throw interactions, jail costume, counter buttons and squad heads-up messages.
- Preserve DNSP per-source DEAUTH, simulation, labels, backups, recovery, built-in artwork, accessibility and menu organization. Ignore/Snooze remain effective in the new counters; simulated findings do not broadcast squad warnings.
- New jail flashing honors Glitch Effects and Reduced Motion.
- Keep DNSP signed GitHub OTA and the v1.5 card-content contract. Upstream website OTA and unrelated board targets are not substituted.
- Retain current ST7789 microSD experiments without further changes; intermittent initialization/reset failures are unresolved. Hardware validation is pending.

## v1.7.4

- Match the exact decoded DD:DD:DD address suffix for receiver simulation, compatible with DNSP tester v0.1.2. Remove zero-suffix automatic marking.
- Preserve detection confidence, signatures, user subtags, address provenance, mixed incidents and export layouts. Update regression fixtures and convention wording.
- Build both 80 MHz CYD displays with the updated simulation convention.

## v1.7.0

- Integrate upstream v1.29/v1.30: SHAMBLER, TH3 0N3, outfit unlocks, visitor aura and SQUAD SEND.
- Keep DNSP per-transmitter DEAUTH logic, simulation evidence, menu organization, recovery and backups.
- Make new lens/cat glitches honor Glitch Effects; Reduced Motion stops involuntary TH3 animation and payphone ringing. First touch ends ringing immediately.
- NEARBY respects explicit per-source Ignore and Snooze for DEAUTH as for other findings; unignored DEAUTH remains visible.
- Reject malformed or overflowing backup version numbers when archiving.
- Keep both application images smaller than v1.6.5 by using the integer scanner for a hash-verified SDK version parser; installed SDK files remain unchanged.
- Keep existing partitions and `/DNSP Content/v1.5/`; no flash erase or new card files required.

## v1.6.5

- Repair MicroSD Recovery text pagination, landscape result layout and Back navigation while tools are busy. Show a working frame before running an action and display its result.
- Report failed card-test creation/write/read/cleanup explicitly, validate filesystem/root access before marking a card ready, and preserve remount failure details.
- Mirror the existing Glitch Effects preference in Accessibility.
- Publish both ST7789 and ILI9341 80 MHz kits with consistent compiled versions. Keep v1.5 card content, partition layout, security and detection unchanged.
- Exclude temporary SD-driver diagnostics, reset-response experiments and the standalone probe.

## v1.5.7

- Identify the actual history-processing step and its slowest individual storage operation in slow-call serial diagnostics, instead of reporting the phase after a transition.
- Cache the location schema marker per refresh, avoiding a repeated filesystem lookup for every record while preserving journal verification.
- Verify diagnostic timing across timer rollover, per-step reset, interrupted refresh recovery, display checks and both CYD 80 MHz builds.
- Update all current firmware identities together. Existing microSD content and stored formats remain compatible; physical-card pauses still require measurement.

## v1.5.6

- Automatic readable refresh leaves 250 ms between steps; raw detection logging remains active and manual backup is not throttled.
- Checkpoints alternate CRC-checked files instead of repeated file rotations, retaining the previous valid generation during interruption.
- All current firmware labels and release packages advance together to v1.5.6. Existing microSD content and stored formats are unchanged.
- Hardware smoothness still requires retesting; individual synchronous card operations can still pause the main loop.

## v1.5.5

- Shared compiled version across splash, System Info, health reports, research exports and backup metadata; corrects the reused v1.5.3 build identity.
- Receiver simulation metadata retained through normal detection, history, rules and redacted research reports.
- MicroSD refresh journals advance across separate passes after drawing, with pauses during touch and alerts. Existing recovery formats remain compatible.
- Readable-history CSV text uses the existing sanitizer for radio names and labels.
- Existing `/DNSP Content/v1.5/` files remain unchanged. Hardware responsiveness and backup regression checks are still required.

## v1.5.2

- Wi-Fi connection has its own screen, returns to saved networks, and preserves connection-only mode across password entry. Startup joins saved networks for time and location recall; firmware checks require the explicit update action.
- Location-label persistence stores only populated entries. Existing saved labels load and migrate after a successful save; failed saves preserve the previous label/mapping. Success/failure is shown explicitly.
- Integrates compatible SquachWatch v1.28.0 changes: Over 9000, leaner aquarium/character rendering and five-bit squad outfit sharing. DNSP menus, research signatures, per-source DEAUTH, security/duress, built-in artwork and v1.5.1 backup fixes remain in place. The new ESP32-C5 hardware target is outside this classic-CYD release.
- Splash, System Info and new backup metadata display v1.5.2 / base v1.28.0.

Both ST7789 and ILI9341 80MHz kits include all four flashing binaries. **Keep DNSP Content/v1.5 unchanged.** Normal flashing retains settings, PIN/duress state and history; no erase or card format is needed. Diagnostic serial is 115200 baud.

Compilation, host regressions, landscape/portrait/reboot/banded UI checks, checksums and image integrity passed. On-device Wi-Fi connection, label save/recall and backup regression checks are still required for v1.5.2. The prior hardware-confirmed backup was v1.5.1 ST7789. The recorded label failure did not establish the exact physical NVS error.

## v1.5.1

Corrects the v1.5 backup crash confirmed as a loopTask stack-canary failure. History preparation and copying now use separate stack frames; a bounded cursor reads captured flash history without repeated full rescans. Backup yields between steps. Fresh empty readable collections skip unnecessary legacy duplicate scans; existing and interrupted collections retain recovery checks.

DNSP reports that backup completed on the physical ST7789-80MHz device. Serial output was captured at 115200 baud with no panic in the supplied run. This verifies that tested device/card combination, not every card or hardware revision. Host tests cover 1,800 stored events, bounded reads, cancellation/retry, duplicate prevention, write failures and snapshot invalidation. ESP32 build and image-integrity checks passed.

Download the kit matching your display; all four flashing binaries are together. **Keep existing /DNSP Content/v1.5 unchanged.** No new card-content package is required. Normal flashing retains settings, PIN/duress state and onboard history. Do not erase or format for this correction. See the [installation guide](docs/user/INSTALLATION.md) for commands.

v1.5 is superseded because backup could crash. Both ST7789 and ILI9341 80 MHz kits are available, each with all four flashing binaries. ILI9341 compilation, image integrity and board-bound signature checks passed; ILI9341 hardware validation is pending. Display starts at 80 MHz; flash bus is 40 MHz. Diagnostic serial is 115200 baud. ST7789 app image is 1,950,096 bytes (15,984 bytes free); ILI9341 is 1,950,176 bytes (15,904 bytes free), in the same 1,966,080-byte slot.

Repository cleanup: Linux test header fix, expanded installer/submission/content checks, DNSP bug-report form, accurate package inventory, separate upstream release history and a tagged release with checksummed assets.

## v1.5 — superseded

Saved Wi-Fi connects at ordinary boot independently of Update Check; selected networks can connect without requesting updates. Introduced DNSP-signed public-repository updates and separate v1.5 card content. Backup still had a main-task stack overflow; use v1.5.1.

The current feature overview is in README.md; earlier milestones are recorded below. Inherited upstream notes are kept separately under .github/upstream-release-notes and do not describe DNSP versions.

### Splash-label correction — 2026-10-02

Both v1.5.1 display kits and signed update images were rebuilt to show **DNSP v1.5.1 | base v1.27.0** on boot. The splash now reads the build version instead of a hard-coded label. The corrected kits replace the earlier same-version downloads; SHA256 checksums have changed. Detection, backup behavior, settings and card content are unchanged. An already-flashed device keeps its old splash label until the corrected image is flashed.

## Earlier feature milestones

The following notes preserve the former README release history. They describe changes at the time of each version; use v1.5.1 and the current README for present behavior.

## Included from v1.5

- Saved Wi-Fi is attempted at ordinary boot, including PIN-locked boots, regardless of **Update Check**. A successful connection attempts time sync and recalls a remembered network location. The radio then returns to detection; this is not a permanent Wi-Fi connection. Safe boot and persistent duress mode retain their radio restrictions.
- **Wi-Fi Networks > CONNECT** joins the selected saved network and synchronizes time without checking for updates. It also makes that network preferred at the next boot. Connection failures are visible; a timeout is not reported as a wrong password.
- Backup preparation uses separate bounded stack frames instead of combining large snapshots in the main task. Firmware completion is checked in small blocks. Backup progress and operation behind the PIN lock are retained.
- Updates use DNSP's public repository and a dedicated DNSP firmware signing key. They do not install the original creator's firmware. The board verifies the signature and matching display target before activating an image. HTTPS metadata is a notice, not authenticated research or a permission to install; downloads are authenticated by the image signature.
- Installer **--erase** is an optional recovery operation with a default-No confirmation. It removes PIN/duress state, saved Wi-Fi, preferences and onboard history. Card data is untouched, but microSD backups do not contain the security secrets needed to reconstruct those settings.
- Whole-program optimization retains the features and reserved flash regions while making room for the GitHub update transport.

### Included from v1.4

- **Complete card walkthrough:** larger-text pages cover location labels and research submissions early, followed by all major menus, security and recovery. Missing or corrupt content shows an installation message instead of breaking boot.
- **Automatic readable history:** enabled by default, adjustable under Storage & Recovery. It uses the existing interruption-safe journal and small background steps, without creating full firmware backups automatically.
- **Reliable storage feedback:** bounded finding-log retries, counted queue losses and visible storage warnings. Session filenames distinguish reboots/outings without needing Wi-Fi or a clock; rows include trusted epoch time when available and explicitly say when time is unset.
- **Long backups:** an authorized backup continues behind PIN auto-lock. Its percentage is visible without exposing findings; unlock to access or cancel it. History copying releases file handles between steps so normal logging can continue.
- **Research pairs:** clearly marked REDACTED and PRIVATE reports share one report ID. Only REDACTED is intended for submission. The offline checker and prepared GitHub workflow detect complete MAC addresses in pasted reports; they cannot prevent arbitrary attachments from reaching GitHub.
- **Masked Mode:** renamed from Privacy Mode. It masks supported screens only; logs, backups and Pocket Reader files are not anonymized. Charge Mode now explicitly directs users to Safe Shutdown before removing power or the card.
- **Upstream features retained:** compatible v1.26/v1.27 features, Legend aura, wizard outfit, terminal secrets, runtime history and bidirectional time zones remain. DNSP menu organization and detection rules retain priority.


## Retained from v1.2.1


Backups now copy and read back each history file in **1 KiB steps**, keeping screen updates and cancellation responsive between storage calls. Progress shows elapsed time and file/firmware byte counts. A healthy backup may take more than five minutes; cancellation occurs after **two minutes without progress**, rather than five minutes total.

Readable history saves a checked cursor after each complete record and journals the pending record. Ordinary subsequent refreshes avoid rescanning all old text for every new event. Interrupted records are checked for duplicates before retrying. The first refresh of older-format history may take longer while it performs the compatibility checks. A fixed snapshot keeps the export head stable while scanning continues; if the flash ring overwrites a captured sector, the export fails visibly and can be retried. Logs already on the same microSD remain in place rather than being duplicated into every backup. Automatic readable refresh is incremental, not an independent backup of the whole card. Copy the card to a computer for protection against card loss or failure.

## New in v1.2

- Wi-Fi password entry repaints the keyboard correctly during banded screen rendering, addressing the black-screen behavior reported on hardware.
- System Credits now scrolls through the full text using the same controls as Update, including the independent ALPR researchers.
- **Alerts & Detections → Set Location** provides a manual 24-character label, Home/Work/Driving/Con presets and Clear. Each stored detection retains its original label; unset events say `no-label-set`.
- A label assigned while connected to authenticated Wi-Fi is remembered for that network. **Remember for verified Wi-Fi** also lets you associate a label after a successful connection earlier in the current boot. Scanning an SSID is insufficient. Clear forgets the relevant association. Manually selected labels survive disconnect for that session; automatically recalled labels survive the intentional boot radio release and remain visibly marked as recalled. A fresh boot starts unlabeled until a network recalls a label.
- Location metadata appears in detection history, research and Remote ID capture, readable exports, rule incidents and backups. Backups include the label dictionary and remembered network names, without Wi-Fi passwords. Location labels remain visible in research's redacted mode: avoid sensitive names when sharing files.

Location storage is deliberately bounded: 64 unique labels and six Wi-Fi associations. Existing labels remain reusable at capacity; new entries fail visibly instead of evicting historical label text. Allowed characters are letters, numbers, spaces, hyphens, dots and underscores; a label cannot begin with a hyphen. Old records without location metadata remain unlabeled.
