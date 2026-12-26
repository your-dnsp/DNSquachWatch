# DNSquachWatch v2.1.0 integration review

[Upstream comparison](https://github.com/skizzophrenic/SquachWatch-CYD/compare/v1.52.0...v1.56.0) from b90ea77a3f057604a2d4b11c9384bb28a00c57df to d5179a1d687151c5efeec63547b54021617c265d. Applied selected changes to DNSP 42dbc198c27cc54266a6e4b64d3562bd58d8bd82. The base number identifies the reviewed tag. Feature coverage differs.

| Upstream | DNSP decision |
| --- | --- |
| 1.53 board and menu work | Keep classic dual-USB 2.8-inch ST7789 and existing accessible menus. Exclude additional targets. |
| 1.54–1.54.1 settings, identification, larger application and Cold Open | Bring in reviewed identifiers and separate recorder controls. Preserve the splash, safe boot, card contract, PIN and duress handling, two signed update slots, rollback and reserved storage. Omit the larger layout, intro and S3-specific work. |
| 1.55–1.55.2 NEWSROOM, network feed and intro storage changes | Leave these out. They add media and network dependencies. Keep local v2.0 content, VSPI display, HSPI card and software touch. |
| 1.56 Theater, priority alerts, heap and FIRE | Port the lighter FIRE renderer and adapt priority and memory sampling. Defer Theater. Keep existing receive buffers, per-address evidence and DNSP logging. |

## Field behavior

The detector adds 17 prefixes, nine Bluetooth service IDs and three company IDs, plus name and service combinations and a separate PLAUD recorder filter. Prefixes remain clues. No new identification from uncertain reference addresses or an unrelated data frame alone. No heuristic folding of rotating addresses across individual labels. Preserve Ignore, Snooze, Watch, local confidence thresholds, DEAUTH source attribution and DD:DD:DD simulation evidence. Research reports from forks still go to [DNSP research intake](https://github.com/your-dnsp/DNSquachWatch/issues/new?template=device_research.yml) after redaction.

The eight-card queue keeps equal priorities in arrival order. A higher priority can replace the newest lowest priority. Cards expire after two minutes. After dismissal, ordinary cards wait through the 15-second pause and watched cards can interrupt. The raw Bluetooth queue stays first-in, first-out.

Radio Activity Map → History holds 60 samples of channel 1–13 peaks in shared screen memory. Tap a row to select it or the bottom status line to pause. Leaving the screen clears the view on next entry. The weather names describe observed peaks, not congestion. Field Desk.html in the kit compares boot sessions offline. It uses the simulation flag, deduplicates record IDs and groups zero-channel events together. Its input CSV can contain sensitive identifiers. Keep it private.

## Resource budget

| Local measurement | 2.0.0 | 2.1.0 |
| --- | ---: | ---: |
| Complete image, bytes | 1,963,936 | 1,962,720 |
| Free per 1,966,080-byte slot | 2,144 | 3,360 |
| Static RAM, bytes | 123,976 | 123,960 |

Seven screens share one band-aware background renderer. The display library and sprite renderer share the fixed-width font. FIRE no longer needs its 6,400-byte heap grid. Device Health and crash reporting reuse one heap snapshot per second. Runtime heap savings depend on the active screen. Keep the complete-image size gate and compare the link map before adding more code.

[ESP-IDF size guidance](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/performance/size.html) informed the flash audit. [Heap diagnostics](https://docs.espressif.com/projects/esp-idf/en/v4.4/esp32/api-reference/system/heap_debug.html) informed memory sampling. [CYD touch examples](https://github.com/ddxfish/CYD-ESP32-LVGL-touch-example) and a [CYD weather dashboard](https://github.com/HenrysCat/CYD-Weather-Dashboard) informed the hardware and rolling-history review. No new graphics framework, GPS or network service is required.

## Checks and recovery

- Pinned espressif32 6.5.0, Arduino 2.0.14, Xtensa 8.4.0, cyd-fast. Native suite, 17 Python checks, passive scan check, Field Desk Node tests, 11 simulator suites and release build passed locally. Extra compiler diagnostics covered 18 changed source files. Warnings remain for touch configuration, object clearing, switch coverage, indentation and an unused flag.
- Compared 80 rendered fixtures in both orientations against v2.0.0. Only the two FIRE fixtures changed. Validated board-bound signatures, ZIP contents, checksums and byte-identical partition table.
- Before distribution, test touch, Radio Activity hold and exit, background changes, supervised mixed alert replay and dismissal, card reads after reset, backup and Safe Shutdown, then signed OTA and rollback on a spare. Monitor heap and largest block on serial at 115200. No physical results claimed.
- Keep the [previous ST7789 kit](../../../firmware/v2.0.0/ST7789-80MHz/DNSquachWatch-v2.0.0-ST7789-80MHz.zip) and current v2.0 card. For USB recovery use the kit's FLASH.txt without erasing saved settings.
