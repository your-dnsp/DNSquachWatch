DNSquachWatch v1.11.0 — ST7789-80MHz, based on SquachWatch v1.51.2.

- Adds Human Sensing, separate Terminal Mode, confirmed Hunt address handoff and up to eight custom Wi-Fi name alerts.
- Includes alert skins, encounters, seasonal scenes and companion additions while preserving DNSP labels, research submissions, simulation provenance, recovery and signed updates.
- Uses shared drawing calculations, compact formatting and microSD extended text to fit the existing application slot. No partition changes or routine erase required.

**Copy the updated microSD content, then use the USB flashing kit.** Keep DNSP Content/v1.5 and add DNSP Content/v1.11. Extended text has built-in fallbacks; guides and languages still use v1.5. Older firmware rejects this new OTA content contract.

Native, focused sanitizer, desktop UI, pixel comparison and ESP32 formatting-emulator checks passed. Hardware verification of sensing, radio handoff, display timing and prolonged storage use on this exact build remains pending. Serial diagnostics: 115200 baud.
