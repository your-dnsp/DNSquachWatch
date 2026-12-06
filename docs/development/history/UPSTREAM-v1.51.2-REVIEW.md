# Upstream v1.51.2 integration — DNSP v1.11.0

**Software-validated ST7789-80MHz release candidate.** All owner-approved
compatible features are retained and the complete image fits the unchanged
OTA slot. Physical RF, sensing, display timing and prolonged SD use on this
exact build still require hardware verification.

## References and recovery

- Published DNSP starting commit: `2e8784ed912c8eaa621db803d66102da61f50bf4`
  (v1.9.5, based on v1.44.0).
- Prior reviewed upstream: `a4303d5f00ee9f72be0b57f0f0db343eece61718` (v1.44.0).
- Frozen upstream target: `a75f0bbf6ebd057a08df2d0c1d0d1d93f0c46571`
  (v1.51.2). The owner selected this when v1.52.2 was unavailable.
- The owner approved Human Sensing, separate Terminal Mode and confirmed Hunt
  handoff, then additional compatible features. The new release identity is
  v1.11.0; no v1.10.0 firmware was published.
- Compare the identified old/custom/target snapshots. The upstream checkouts
  are shallow; do not describe a selective source port as a full ancestry merge.
- Local core and expanded checkpoints are outside the public repository in
  the integration workspace. Restore against the starting commit; preserve
  untracked sources too. No stored-data migration or live device operation
  has been performed by this integration.

## Dispositions

| Upstream change | DNSP disposition and integration boundary |
|---|---|
| Detection tables and explanations | Adapt Wyze/SimpliSafe, dashcam/fleet/setup names, smart-glasses and speaker clues. Keep DNSP experimental research grades and cautions. Append LISTENER and MINE IDs without renumbering existing types. Listener remains opt-in; iBeacon and Tile defaults remain off. |
| First PIN and update/mesh fixes | Integrate lock-at-boot for a newly enabled PIN; preserve an existing explicit boot-lock preference. Require the version marker and invalidate stale slot verdicts before OTA writes. Remove unauthenticated invite replay-state writes; randomize the initial message counter reservation. |
| OTA transport changes | Exclude replacement upstream HTTP/fixed-IP routing. Retain DNSP HTTPS/source, board-bound signatures, content contracts and explicit update checks. Saved Wi-Fi boot connection remains independent of update checking. |
| Human Sensing | Adapt actual CSI model, bounded callback queue, retry behavior and on-demand history. Classic CYD uses coordinated storage shutdown and a one-shot software-reset token to start without BLE. Show the radio restart notice, respect PIN unlock, and reboot back to normal detection on exit. Desktop simulation does not exercise this reset/radio path. |
| Terminal Mode | Integrate as a separate preference instead of replacing Boring Mode. Sorting/selection open existing Log actions. Preserve masking, user labels, simulation status, larger Field controls and navigation. |
| Hunt address handoff | Adapt as a bounded, conservative phone-hint proposal. Never automatically associate identities. Require confirmation, fail closed on candidate-table saturation, keep simulation status consistent, and clear only Hunt signal history after following. |
| My WiFi alerts | Integrate eight bounded patterns and labels with normal Ignore/filter behavior. Validate the pattern after truncation, check storage failures and roll back unsuccessful edits. Use stable bounded label snapshots so slot reuse cannot rename queued findings. Custom rule labels are private text for Masked Mode. |
| Estimated places/trails | Integrate Wi-Fi fingerprints separately from DNSP manual/verified-network location labels. Do not write estimates into logged location labels or research coordinates. Signal/trail/owner fields are session-only; old stored records restore without invented trail data. Label repeated observations as estimated stops, not proof of following. |
| New alert cards/skins | Adapt controls to Hunt, Quiet All, DNSP timed Snooze, Ignore and Info. Preserve evidence/details and SIMULATED presentation. Keep the plain alert as the default. Share remap scratch with mutually exclusive screens and reject half-height buffers in the optional direct-frame path. Clip remap loops to the current display band. All approved features retained after measured size reductions. |
| Encounters, seasonal scenes, journal/guide, companions | Selectively adapt to DNSP menus, Terminal/Boring behavior, accessibility and existing Desk button. Preserve stable existing outfit IDs. Goblin adverts publish a bounded pending copy rather than mutating the object being drawn. All approved features retained after measured size reductions. |
| Other boards, Ring, LoRa, GPS/WiGLE | Exclude unsupported hardware/radio paths. Receiver release scope stays classic 2.8-inch ST7789 CYD at 80MHz; no ILI9341 receiver reintroduction. No WiGLE or GPS-backed location claims. |

## Preservation checks

| DNSP requirement | Evidence/status |
|---|---|
| Claimed-transmitter DEAUTH, sliding burst threshold/cooldown, Ignore/filtering | Existing tracker and native tests retained. No global cross-device counter imported. RF behavior not hardware-tested. |
| DD:DD:DD exact simulation marker, normal classifications and evidence | Native detection/export/redaction/incident checks passed. Alert rendering preserves stored confidence; simulated UI text does not change the underlying rule grade. |
| Labels/tags and paired research reports | Existing native tests passed; central submission form/guide remain near the README top. No automatic promotion of submitted labels into OUI identity. |
| Manual/recalled locations and saved Wi-Fi | Existing location tests passed and source paths retained. New place estimates are separate transient state. Hardware rejoin testing remains pending. |
| Storage, readable history, backup/recovery, Safe Shutdown | Native storage/recovery/progress tests and runtime-SD adapter checks passed. Existing flash regions, record formats and v1.5 guide/language files remain unchanged. Extended prose is now a separately versioned card asset. New session trails are not persisted. New My WiFi patterns are private NVS settings, excluded from the limited public-preference backup and immediately forgotten from RAM when the PIN-failure secret wipe clears their namespace. |
| PIN/duress and radio ownership | Native PIN/duress tests and desktop sensing-lock interruption passed. Classic sensing reboot and on-device memory remain pending. |
| Permanent visual assets/interaction | Existing asset hash verification passed; Tools and shooting-star behavior remain in source. No asset externalization. |
| Source/update identity and content | Shared on-device/base version checks passed for 1.11.0 / 1.51.2. The existing DNSP Content/v1.5 files remain intact; versioned v1.11 extended text and a matching content contract are now added. Release image, separate card content and board-bound OTA metadata use the shared 1.11.0 identity; physical verification is pending. |

## Validation and resource gate

- Native suite passed after the imports and again after hardening changes.
- Focused AddressSanitizer/UndefinedBehaviorSanitizer checks passed for the actual
  CSI model/session store, Hunt handoff, My WiFi patterns, places/trails,
  alert colour roles, goblin parsing and encounter dice.
- Desktop setup/loop tests passed Terminal menu/Log actions, sensing entry
  notice/OFF/PIN interruption, and confirmed Hunt handoff. These compile the
  real navigation, but use simulated RF/CSI and storage.
- Five existing desktop regression modes passed after updating the old outfit
  count and scheduling Snooze trials outside the new breather. A separate
  breather test verifies retained Log rows, Watch priority and timed resumption;
  the simulator now includes the same radio-independent Watch bookkeeping as
  the device instead of an inert callback.
- Alert layout checks passed all available skins in landscape and portrait,
  all five control centres, bounded half-frame access, original confidence and
  simulation provenance, and a pixel comparison of masked custom rule labels.
- Xtensa GCC 8.4.0 syntax/API and extended diagnostics completed over 45 changed
  firmware source units. Existing library touch configuration, curated format
  strings, shadowed drawing locals and intentional zero-initialization warnings
  remain; new misleading-indentation warnings were corrected. This is not a
  whole-program proof or a concurrency sanitizer for the real radio tasks.
- Passive-scan emissions, fixed flash layout, pinned coexistence/SD/touch/timezone
  adapters, installer tools, card-content hashes and shared version checks passed.
- The enlarged monolithic LTO text section caused a dangerous longcall
  relocation error. Passing explicit function/data-section options through the
  final LTO pass resolves that error without suppressing linker diagnostics.
- Final ST7789 build passes both ELF and complete-image size gates: 1,957,913
  linked bytes and **1,964,224 complete image bytes**, leaving **1,856 bytes**
  in the original 1,966,080-byte slot. No partition or reserved-area changes.
  The margin remains tight; new features need fresh full-image measurements.
- Xtensa ABI measurement: Detection grows from 68 to 104 bytes (36 bytes) for
  transient trails/spark/owner data. With 64 live rows, eight queued alerts and
  eight pending SD records, those arrays add 2,880 bytes before other state.
  Latest measured static RAM was 124,152 bytes. Background arena/scratch sharing
  offsets static growth; runtime largest-block headroom still needs hardware
  measurement. The stable My WiFi label pool allocates at most 256 bytes on
  demand; after sixteen distinct labels in one boot it uses a generic rule label
  while retaining the observed SSID/evidence.

## Approved content migration

The owner approved moving extended descriptions, DEX prose and optional dialogue
onto microSD while retaining concise built-in fallbacks and every feature. The
candidate now carries 60 device paragraphs, 76 DEX fields, 21 type explanations
and 365 optional host/pet speech lines in `DNSP Content/v1.11/extended-text.bin`:
**522 records, 37,238 bytes**. The old v1.5 guides, translations and fonts remain
byte-for-byte unchanged. Short labels, essential WHY evidence, matching rules,
onboarding, formatted conversation/visit timing and permanent artwork remain
built in. No feature, history limit or security reserve was removed.

The indexed reader has seven purpose slots (**2,204 bytes allocated on demand**).
A 640-byte device slot handles type paragraphs; other slots are 256 bytes each.
The main loop loads at most one record outside rendering and competing storage
operations, using reads of at most 128 bytes, checked bounds and compiled hashes.
It closes its sole handle and backs off ten seconds after failure. Host and pet
speech have independent buffers; held bubbles retain tokens rather than evictable
cache pointers. Missing content uses concise built-in help and speech. The
installer covers both namespaces and preserves unrelated files. Older receivers
reject the signed v1.11 content requirement; update those with USB plus card copying.

Focused native and sanitizer tests passed busy/unmounted behavior, missing and
corrupt files, forged offsets/lengths, truncated files, per-purpose lifetime,
read-only operation and bounded retry. Authored-data tests check every record,
original layout bounds, hashes and speech references; five desktop modes passed
after migration. The installer copies the new file while retaining existing user
files and path/symlink protections. A no-cloning/partial-inlining LTO experiment
saved no space and was reverted.

## Final resource work and validation

The owner explicitly approved optimization to retain all additional compatible
features. Drawing caches preserve the authored floating-point operations and
truncation, instead of replacing them with different fixed-point rounding. The
integer model cache saves 12,132 bytes; subsequent proportional-coordinate
caches and legal Xtensa linker call relaxation save additional space. A model
cache uses 260 stack bytes; selected nested helpers add a second cache. This
requires physical loop-stack headroom checks; the static drawing-frame estimates
are not a worst-case whole-call-chain guarantee.

The classic no-PSRAM ESP32 ROM formatter removes roughly 46 KB of duplicate
formatter code. The bounded adapter restores missing 64-bit integer formatting,
uses independent variadic copies, preserves truncation/counts and recursive FILE
locking, and installs the pinned floating extension for both CPU syscall tables.
The imported object is hash checked; scanf, allocators and FILE layout remain
unchanged. Native comparisons and ASan/UBSan pass. More importantly, Espressif
QEMU executes the actual rev3 ESP32 ROM and Xtensa ABI against the pinned full
formatter: mixed 32/64-bit/floating/string arguments, boundaries, padding,
precision, counts, truncation and stdout output all pass. Valid DNSP public-key
signature verification passes and an altered hash is rejected in the same target
test. `test/rom_format_probe.py` reproduces this without accessing a device.

The generic TLS connection routine also retained an unused private-key importer.
The receiver never supplies a TLS client key; that path now fails closed instead
of pulling encrypted private-key parsers into the application (5,000 linked bytes
saved). TLS server mode was already explicitly refused. Public-key parsing,
peer-client handshake code and DNSP ECDSA verification remain. A source regression
guard rejects future client-key users until this restriction is deliberately
revisited; this is not permission to weaken future mutual-TLS authentication.

Final software checks:

- Full native suite passed, including long type paragraphs, independent host/pet
  caches, corrupted/missing content, backoff and one-handle/read-only operation.
- Focused ASan/UBSan formatting, all four coordinate scaling modes and content
  reader tests passed. Earlier CSI/Hunt/My Alerts/place/skin/goblin checks remain
  applicable; their source was not changed during resource work.
- Seven real setup/loop desktop modes passed: approved-feature navigation,
  expanded alert layouts/masking, alert breather, and upstream 1.37/1.38/1.40/UI
  regressions. The harness must create its isolated NVS directory before boot;
  a nonexistent directory prevents onboarding suppression from being persisted.
- Optimization comparisons preserve all 1,081 authored coordinate mappings,
  9,504 mascot pose/outfit/orientation frames and 192 background frames exactly.
- Extended Xtensa syntax/API diagnostics cover 45 changed source units with zero
  errors. Existing touch-library, curated-format, shadowed-local, explicit
  zero-initialization and state-switch warnings remain; unused cache lambdas
  introduced during optimization were removed.
- Passive emissions, shared versions, fixed flash layout, display target scope,
  runtime SD/touch/display/timezone adapters, content hashes, asset pixel hashes
  and installer checks passed. The stale display-target test was corrected to
  enforce the existing ST7789-only policy rather than require removed ILI targets.

Not hardware-verified: Human Sensing's no-BLE restart and CSI quality, real phone
handoff, saved-router rejoining, SD content/read/backup/shutdown soak, display frame
times, loop-stack watermark and peak/largest free heap with the optional cache.
No claim of universal card compatibility or flawless field behavior is made.
The compatible upstream target is frozen at 1.51.2; later upstream releases
require a separate review. Recovery checkpoints, raw test/build logs, QEMU and
local size reports remain outside the public repository.

## Cross-host packaging check

The immutable macOS build/package source snapshot is commit
`dd8f1974aa1ce68c65050100f01164cb5cb820fa`; the kit's input fingerprint describes
that build. Before moving the public branch, the Linux toolchain object was also
reviewed from the pinned official archive. Its floating formatter has identical
allocated sections, executable disassembly and non-debug relocations; only debug
metadata differs. The follow-up build adapter accepts both exact reviewed hashes
and still rejects unknown objects. The delivered firmware and ZIP are unchanged.
