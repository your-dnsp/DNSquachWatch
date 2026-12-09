# Upstream v1.52.0 integration — DNSP v2.0.0

Software-validated ST7789-80MHz candidate. Physical sensing, Wi-Fi rejoin, companion frame timing and long-running storage tests on this exact build remain pending.

## Identity, destination and recovery

- DNSP starting/published commit: `84bad0a6ec8bea933a7599d31935ce4a770b445c` (v1.11.0).
- Previous reviewed upstream: `a75f0bbf6ebd057a08df2d0c1d0d1d93f0c46571` (v1.51.2).
- Frozen target: `b90ea77a3f057604a2d4b11c9384bb28a00c57df` (v1.52.0).
- Owner selected v2.0.x, one v2 content folder, all compatible features including Alley Cat, and further behavior-preserving optimization.
- Isolated integration checkout `github-v200`; starting checkout `github-v1101` retained outside the repository. These are selective ports from pinned shallow snapshots, not a full Git ancestry merge.
- Remote master matched the starting commit during the final review. No live device data was migrated. Source rollback does not remove newly copied card files; old versioned folders and historical kits remain independent.

## Upstream dispositions

| Change | Disposition / DNSP boundary |
|---|---|
| Alley Cat | Adapt all receiver companion states, artwork, dialogue, unlock and gestures. Versioned offline PAK; bounded idle CRC validation; close its handle before other storage work/unmount. Respect half-height display bands and lock/menu ownership. Pack is landscape-authored; portrait uses the normal fallback and releases companion capture. |
| Camera/glasses identifiers | Adapt upstream OUI/company updates while preserving DNSP precedence and confidence. Add HeyCyan's exact decoded 128-bit service list/service-data match as LOW with an accurate glasses-category explanation. |
| CSI motion model | Integrate data-tone/phase-fit corrections and frame-kind locking. Preserve the bounded synchronized callback queue, explicit radio-mode restart, PIN behavior and start-failure cleanup. |
| Passive sensing join | Adapt strongest observed BSSID selection, hysteresis, 20MHz and retry/backoff. No inferred location is substituted for a manual or remembered DNSP location. |
| Settings scrolling | Integrate full-height scrollbar, thumb drag and held arrows, routed only to Settings. Other gestures retain their own handlers. |
| Terminal | Append a persisted Terminal font setting without renumbering earlier font IDs. Preserve DNSP selection/actions, masking and Boring Mode independence; remove blinking prompt. |
| Art downloads / serial PACK PUT | Exclude unsigned automatic download and serial storage bypass. Offline installer and board-bound signed content contract remain authoritative. |
| Upstream sensing arena/display borrowing | Exclude the assumption of spare full-frame memory: DNSP has a real 320x120 banded buffer. Retain coordinated storage shutdown/restart and no-BLE sensing mode. |
| Other boards / GPS / WiGLE | Exclude unsupported targets and GPS-backed data. Classic 2.8-inch ST7789 CYD at 80MHz remains the sole receiver target. |

Flock source snapshots and conservative identifier decisions are recorded in [the research guide](../../research/RESEARCH-GUIDE.md#v20-identifier-refresh). The only newly missing Flock prefix was `38:5B:44`; it remains a shared-supplier LOW clue, not a confirmed identity. Generic services and incompatible fingerprint hashes were not promoted.

## Preservation ledger

| DNSP capability | Result and evidence |
|---|---|
| Claimed-transmitter DEAUTH, thresholds, cooldowns, Ignore/filtering | Native tracker/detection/research tests retained and passed. No global counter imported. |
| DD:DD:DD simulation metadata, provenance, combined incidents, redaction | Native detection/history/export tests passed; exact suffix convention remains unchanged. |
| Labels, tags, central unverified research submissions | Existing tests passed; README retains the submission link near the top. PRIVATE stays local; REDACTED is submitted. No label is promoted into OUI identity. |
| Manual/recalled locations and saved Wi-Fi independent of Update Check | Existing native tests passed; production paths retained. Physical reconnection remains pending. |
| Backup, readable history, recovery, Test Card, Safe Shutdown | Native storage/progress/recovery tests and SD adapter checks passed. Art reader closes on card release; ordinary stored formats and flash reserves unchanged. |
| PIN, duress, lock/input ownership, signed OTA | Native security/interface tests passed. Runtime signature positive/negative checks and HTTPS trust failures tested on the pinned ESP32 SDK in QEMU. No validation bypass introduced. |
| Embedded personal artwork and interaction paths | Retained built in and reachable; source assets unchanged. Never moved to microSD. |
| Existing display modes/outfits and accessibility | 80 pixel-sequence comparisons matched the pre-optimization v2 renderer. Seven existing focused live UI modes and the new v2 mode passed; font control tested in both orientations. |

## Resource decisions

The complete ESP32 image is **1,963,936 bytes**, leaving **2,144 bytes** in the unchanged **1,966,080-byte** slot. That is 288 bytes smaller than the published v1.11.0 complete image. Static RAM is **123,976 bytes**, 176 bytes below v1.11.0. Margins remain tight; future updates still need complete-image checks, not just ELF section totals.

- 787 authored descriptions/dialogue records (47,647 card bytes) use the existing bounded asynchronous text cache and concise built-in fallbacks. Essential evidence, onboarding and recovery instructions remain available. Authored speech lengths preserve timing before optional text loads.
- OUI metadata uses five-byte entries with immutable labels; a frozen semantic fingerprint checks all 322 rows, labels, types and confidence.
- Glyph metadata uses five-byte entries; all 646 normal/Japanese variants match retained bitmap fixtures. Fonts and translations are versioned card assets.
- Companion animations keep all 29 clips and 81 authored frames, with compact immutable flags and no unused capacity slots. A semantic fingerprint checks exact frame choices, timing and offsets. Runtime companion state is approximately 604 bytes on ESP32, allocated on entry and released on exit. The optional text cache remains approximately 2.2KiB; filesystem buffers and peak stack/heap still require hardware measurements.
- TLS keeps the pinned SDK's public RSA/ECDSA verification, ECDH, AES-GCM and mesh AES-CCM. Only unused server/client-private-key/key-transport/sign/decrypt roles are refused. Four ECDHE AES-GCM suites are advertised; the SDK does not compile ChaCha20-Poly1305, so those suites are not advertised. The unchanged upstream cipher registration source is built against the exact SDK config with unused Camellia registration omitted. SDK version guard, attribution and Apache license included.
- Prebuilt NVS exception/recovery support remains intact. Rejected size experiments were reverted. No capacity reduction, partition expansion, history/security reserve reuse or protected-art externalization was used.

All runtime SD assets are under `DNSP Content/v2.0/`, including `packs/ALLEYCAT.PAK`. Content hashes are regenerated. Old on-card folders are not modified or read by v2.0. USB plus the separate card-content copy is required for the 1.x-to-2.0 transition; routine flash erase is not required. The signed OTA contract now requires v2.0 and fails closed for missing/corrupt required content.

## Validation

- 77 native suites passed, including new PAK parsing/corruption, band canaries, frame-kind/CSI, animation/glyph/OUI packing and extended-text lifetime/timing tests.
- 17 Python checks passed: version/target/flash layout, installer safety, passive Wi-Fi emissions, runtime SD/touch/display adapters, formatter restrictions, signed content contract, content hashes and generated metadata. Emissions check also passed independently.
- Eight focused AddressSanitizer/UndefinedBehaviorSanitizer binaries passed: art parser/bands, animation metadata, CSI/frame-kind, text cache, packed glyphs, research parsing and signature tables.
- Eight focused live desktop UI modes passed. The broad legacy UI mode still has ten timer/breather expectations that also fail on the untouched published v1.11.0 baseline; it is not reported as passed. Targeted current breather checks pass. No production behavior was changed to satisfy stale expectations.
- 80 outfit/background/interface pixel-sequence comparisons passed using independent fresh preference stores.
- Pinned ESP32 QEMU: exhaustive ROM formatter differential sweep; public ECDSA signature/altered-hash rejection; fail-closed private import; real mesh PBKDF2/AES-CCM vectors, tampered-tag rejection and Curve25519 agreement/zero-peer rejection; all four advertised TLS suites against RSA/ECDSA server chains, authenticated application payload, wrong-host rejection and untrusted-CA rejection passed. Test-only watchdog disabling avoids emulator wall-clock resets during slow cryptography; production watchdogs are unchanged. Test CAs/private keys are generated temporarily and are never release signing material.
- Xtensa GCC 8.4.0 syntax/API/static diagnostic pass covered 35 changed C/C++ production units, including TLS dispatcher, CSI and companion integration. Zero compile failures. New misleading TLS indentation was corrected. Remaining diagnostics were inspected: existing compact-line formatting, intentional format banks, object-clearing warnings and dependency/upstream shadow warnings; no unresolved new correctness finding. This is lightweight compiler analysis, supplemented by the focused memory/runtime checks, not proof of hardware correctness.
- Firmware builds with pinned espressif32 6.5.0 / Arduino 2.0.14; complete image and unchanged partition-table checks passed. Signed package checks are performed separately before publication.

Still verify on hardware: repeated cold/RST SD mounts, Test Card, walkthrough/content, backup then Safe Shutdown; Wi-Fi label recall; sensing enter/leave and passive BSSID choice; companion unlock/taps, menu/alert transitions, portrait fallback and actual frame timing. SD-backed animation can be limited by card latency. No universal card compatibility or hardware-smoothness claim is made.
