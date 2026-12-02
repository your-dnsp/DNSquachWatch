# Upstream review: DNSquachWatch v1.11.0

## Scope, identity, and recovery

Reviewed on 2026-12-02 (America/Indianapolis). Owner authorized looking for upstream updates, creating a new DNSP firmware version, and pushing to GitHub. The classic 2.8-inch ST7789 CYD at 80 MHz remains the receiver release target. Physical validation of this exact build is pending.

- Published starting branch: `2e8784ed912c8eaa621db803d66102da61f50bf4` (master, published firmware v1.9.5).
- Relevant local checkout: `github-v196`, at that same commit with unpublished v1.10.0 work. The available local branch and GitHub master matched at inspection; uncommitted source did not match the published tree.
- Preserved the complete relevant local source, including untracked sensing/Hunt files, in local checkpoint `62be6f5` before integrating. A SHA-256 inventory and original patch/status are retained alongside the isolated workspace. The original checkout remains byte-identical to that inventory.
- Prior reviewed upstream: v1.44.0, `a4303d5f00ee9f72be0b57f0f0db343eece61718`. Earlier integration was selective; it is not a Git merge base proving full adoption.
- Pinned reviewed target: v1.51.2, `a75f0bbf6ebd057a08df2d0c1d0d1d93f0c46571`.
- Result version: v1.11.0, distinct from both published v1.9.5 and the unpublished v1.10.0 prototype. Runtime card content remains v1.5.
- Method: selective three-source ports and DNSP adaptations, not a whole-tree upstream merge. No upstream ancestry is marked merged merely by this review.
- Recovery: retain published v1.9.5 and the original local checkout. The isolated workspace retains starting master plus checkpoint 62be6f5; the older four-file kit and unchanged partition layout remain available. No live data migration, erase, card formatting, or physical flashing was performed.

## Upstream dispositions

| Change / upstream evidence | Disposition and reason |
|---|---|
| v1.45 safe fixes (`cd723b0`) and second review (`5ad0309`), OTA records/version checks | Integrate: invalidate target-slot identity before it can be offered after a refused overwrite; refuse signed images without a readable release marker. DNSP's board-bound keys, content contract, HTTPS destinations and cancellation remain. |
| `cd723b0`, first PIN protects next boot | Integrate. Changing an existing PIN retains its chosen boot policy. Existing PIN/duress settings are not reset. |
| `5ad0309`, authenticated replay and fresh counters | Three-source port into DNSP's custom mesh transport: unauthenticated invite hashes do not advance replay state; absent persistent counters start in the reviewed random range. No nonce-collision impossibility is claimed. |
| `5ad0309`, bounded allocation-free BLE fields | Adapt the name reader from the final upstream helper, retaining DNSP's existing generic manufacturer-field reader and evidence pipeline. Complete names win; absent complete names use the last shortened name. The upstream 200,000-payload comparison test is included. |
| `cd723b0`, passive deadline and scan-check pacing | Integrate expiration/zero-sentinel fix and 100 ms scan-check pacing. Passive/manual scan policy and configured thresholds remain. |
| `cd723b0`, Terminal ordering cache | Adapt the 250 ms/order-change policy to DNSP's compact terminal, retaining masking, custom labels, Boring Mode independence and existing Log actions. |
| `cd723b0`, Hunt bystander/eviction safeguards | Adapt to the existing bounded eight-entry DNSP handoff table. Known bystanders keep their first-observed identity; replacing a recently heard entry marks a newcomer uncertain and prevents an offer. Explicit Follow consent, simulation segregation and fresh signal history remain. |
| `c3ab10c`, Hunt title repaint | Adapt the title-band clear around DNSP's gauge/handoff rendering. |
| `cd723b0`, core diagnostics default | Integrate the default CORE_DEBUG_LEVEL=0 unless explicitly configured. Pinned compiler/core/library versions remain. |
| `cc1cd32`, non-PSRAM Human Sensing | Adapt the approved Wi-Fi-only restart flow. The owner explicitly chose this behavior on 2026-12-02. Entry and exit use coordinated Safe Shutdown; one-shot no-init RTC markers are consumed only on software restart. PIN validation, safe mode and duress take priority. A live lock is retained across the return restart even when ordinary lock-at-boot is off. An unattended locked request returns to normal after one minute; failed startup restores normal radios. No general persistent auto-start setting was added. |
| `5ad0309`, log-writer concurrency; `bb158d2`, missed alert windows | Already addressed by DNSP's main-task observation merge and copied alert queue. Do not replace these with upstream's direct log writers or 200 ms announcement paths. |
| `cd723b0`, drone details tied to an address | DNSP already declines to attach another aircraft's live Remote ID to an addressless Info request. Its richer Drone Watch/evidence path remains. |
| `56aa7e1`, fleet-router false AXON classification | Those eight router blocks were never present in DNSP's AXON table. Preserve that exclusion and add negative regression checks using the exact removed upstream blocks. |
| `a75f0bb`, bounded crowd alert runs | Defer adaptation: DNSP has copied alerts, per-address evidence/Snooze and its own squad-sharing policy. Importing upstream's direct-pointer queue or silently dropping DNSP notices would alter those contracts. Existing queue capacity, omission accounting and all logged observations are retained. |
| v1.45–v1.51.2 new speaker/camera catalogs, personal alerts, alternate alert skins, trail/places, encounters/dice, December appearance, extra companions | Defer substantial new feature/schema/UI work to a dedicated integration. New upstream types collide with DNSP's appended FPV ID if copied wholesale. Preserve the existing conservative catalog and stored IDs. Flash headroom is measured below; these features were not built into a candidate and their exact size is not claimed. |
| Human Sensing SCOPE/SNEAK/VITALS, PSRAM/Tab5/C6 additions | Defer new sensing modes; retain the existing basic motion/spectrum session on the classic CYD. Other-board memory assumptions do not apply. |
| LoRa/Meshtastic, GPS/WiGLE uploads, RING requiring BLE-central mode, new boards, browser flasher/emulator/site changes | Outside this receiver's declared platform/transport scope; no board, radio role, update destination or publication workflow is substituted. Revisit shared changes if their integration points become applicable. |
| General upstream performance/storage/UI rewrites | Retain DNSP's checked SD/runtime adapters, journals, callbacks and data meaning. In particular do not fabricate more recent evidence timestamps merely to pause device ageing; a future adaptation needs separate observation and expiry clocks. |

The reviewed range is v1.44.0..v1.51.2. The entries above describe adopted versus deferred groups; the base label identifies the reviewed upstream release, not complete feature parity.

## Preservation ledger

| ID | Required behavior / integration | Evidence and validation |
|---|---|---|
| P01 | DNSP navigation, ST7789 target, separate Terminal/Boring controls, accessibility and masking | Existing settings/dispatcher retained; eight receiver UI scenarios including portrait, fonts and masked scans pass. Compact Terminal changes keep labels and Log actions. |
| P02 | Conservative detection, FPV/Remote ID provenance, per-transmitter DEAUTH, stable stored IDs | Catalog and shared state remain byte-identical to checkpoint; existing detection/DEAUTH/Remote ID tests and the added fleet negative cases pass. |
| P03 | Main-task merging, copied bounded queues, alerts/Snooze and Watch behavior | Custom engine/queue pipeline retained; native tests and UI Snooze scenarios pass. Broader upstream alert replacement deferred. |
| P04 | Device labels, manual location context, OUI research discoverability and paired PRIVATE/REDACTED exports to DNSP | Label/submission modules and README contribution route retained; native export/provenance tests and installer/submission screening checks pass. |
| P05 | Readable history, journals, backup/restore, SD retry and safe shutdown | Core storage implementations and flash layout unchanged; native storage/backup checks and runtime SD tests pass. Sensing restarts use the existing shutdown path. Physical card timing remains unverified. |
| P06 | PIN, duress, decoy, recovery and settings retention | Existing duress/recovery modules unchanged. First-PIN boot default and one-shot sensing lock handling tested; no live NVS migration. Hardware reboot/lock behavior remains pending. |
| P07 | Board-bound signed firmware/content, intended update destinations and cancellation | Existing key and content-v1.5 contract retained. Firmware and manifest signatures verify against the compiled public key. Update-validation fixes are target-compiled and analyzed. |
| P08 | Intentional built-in personal visuals, tools and companion interactions | Critical built-in visual module unchanged, asset verifier passes, prior companion/UI scenarios pass; nothing is externalized onto microSD. |
| P09 | Manual passive scans and evidence-preserving BLE parser | Emissions guard passes; raw-scan masking UI and parser tests pass. Name precedence corrected without changing manufacturer matching. |
| P10 | Basic Human Sensing, explicit operation, saved-router selection and safe exit | Approved restart adaptation; one-shot/PIN/recovery/timer tests and native sensing controls pass. Real radio join/CSI and physical reboot sequence remain pending. |
| P11 | Hunt confirmation, no implicit identity transfer, simulation segregation | Handoff regression and sanitized checks pass, including crowd eviction, old bystanders and millis rollover; UI Follow scenario passes. |
| P12 | Custom mesh transport, consent and existing formats | Existing primary transport/airtime/appearance/visit tests pass; only reviewed replay/counter fixes ported. Hardware cross-version mesh remains unverified. |
| P13 | Current app capacity and reserved flash | Complete image fits unchanged 1,966,080-byte slot with 35,168 bytes free. Partitions are byte-identical to v1.9.5; no custom feature/data capacity reduced. |
| P14 | Existing content, installers and recovery kits | DNSP Content/v1.5 unchanged. Installer dry-run, checksums, paths, submission screening, language/content and runtime adapter checks pass. |

## Validation evidence and limits

- Baseline native suite and pinned `cyd-fast` build passed before integration; the older interrupted build logs were not treated as current results.
- All **65 native test executables** pass, including new sensing-boot and upstream advertising-field checks. The modified security and Hunt checks run with the full suite.
- **Eight** receiver UI scenarios pass: main UI, portrait, unpublished v1.44 follow-up features, Snooze, fonts, companions, prior upstream UI and raw-scan privacy. Host UI does not exercise ESP32 radio startup or real RTC retention.
- AddressSanitizer and UndefinedBehaviorSanitizer pass for upstream advertisement fields, DNSP advertisement bounds, Hunt handoff, and the one-shot sensing policy.
- Post-integration static analysis uses **Xtensa GCC 8.4.0**, the final `cyd-fast` compile database and all **125 project source translation units**, with syntax/type checks, Wall/Wextra, format=2 and return-type errors. Compared with checkpoint 62be6f5: **zero new warnings and zero errors**; 44 pre-existing warning kinds remain. This is lightweight target-aware analysis, not a proof of runtime correctness.
- Passive emissions, shared version/base, reserved flash layout, coexistence sizing, runtime touch/SD/timezone adapters, installers, research screening, languages/card content and personal asset verification pass.
- Final complete ESP32 image: **1,930,912 bytes**, leaving **35,168 bytes** in the unchanged app slot. No app slot, black-box area, NVS or coredump reservation was expanded.
- Firmware and OTA content contract are signed for `cyd-fast` with the existing DNSP key; both signatures verify. Private keys remain outside the repository and packages. Package manifests/checksums and ZIP read-back verify.

Physical hardware remains required for Wi-Fi-only entry through a locked boot, CSI join and sustained readings, PIN locking during sensing, exit/timeout restoring Bluetooth/mesh, card-error behavior during coordinated restarts, and real memory/display timing. No board was flashed. Avata 2 field validation and human translation review remain pending from earlier work.

Status: software integration verified within the listed scope; physical device validation pending. GitHub integration should remain a reviewable branch/PR until the owner chooses release publication; uploading the source/artifacts does not itself flash or validate a device.
