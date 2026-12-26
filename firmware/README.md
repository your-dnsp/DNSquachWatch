# DNSP firmware downloads

**Current: v2.2.0 (ST7789-80MHz)**, based on SquachWatch v1.56.0.

- [ST7789-80MHz complete flashing kit](v2.2.0/ST7789-80MHz/DNSquachWatch-v2.2.0-ST7789-80MHz.zip)
- [Separate microSD content](v2.0.0/DNSquachWatch-v2.0.0-microSD-content.zip)
- [Hardware scope and board selection](../docs/user/HARDWARE.md)

Receiver support is limited to classic 2.8-inch ST7789 CYDs. DNSP selects boards with both microUSB and USB-C. ILI9341 boards are used for the separate simulation transmitter; DNSP has never gifted an ILI9341 receiver.

The kit contains all four flashing binaries, checksums, the optional installer and recovery instructions. The display starts at 80 MHz and can switch to 40 MHz in System; flash stays at 40 MHz. Flash normally without erasing settings.

For v2.0.x through v2.2.x, keep your existing v2.0 card. For a new card, copy the supplied **DNSP Content** folder to the card root. All runtime assets are under **v2.0/**, including the companion pack in **packs/**. Copy the entire folder. Older version folders are not read by these versions. Missing extended prose uses built-in fallbacks; the companion needs a valid art pack. Firmware flashing does not install card content. Upgrade from 1.x using USB without erasing saved settings; older OTA checks reject the new contract.

Validation covers the unchanged flash layout, complete image size, native tests, focused desktop UI and the pinned ESP32 runtime. Physical sensing, radio handoff, display timing and storage soak testing of this exact build remain pending. See the [release notes](../.github/release-notes/v2.2.0.md), [installation guide](../docs/user/INSTALLATION.md) and [changelog](../CHANGELOG.md).
