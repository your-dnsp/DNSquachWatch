# DNSP firmware downloads

**Current: v1.11.0 (ST7789-80MHz)**, based on SquachWatch v1.51.2.

- [ST7789-80MHz complete flashing kit](v1.11.0/ST7789-80MHz/DNSquachWatch-v1.11.0-ST7789-80MHz.zip)
- [Separate microSD content](v1.11.0/DNSquachWatch-v1.11.0-microSD-content.zip)
- [Hardware scope and board selection](../docs/user/HARDWARE.md)

Receiver support is limited to classic 2.8-inch ST7789 CYDs. DNSP selects boards with both microUSB and USB-C. ILI9341 boards are used for the separate simulation transmitter; DNSP has never gifted an ILI9341 receiver.

The kit contains all four flashing binaries, checksums, the optional installer and recovery instructions. The display starts at 80 MHz and can switch to 40 MHz in System; flash stays at 40 MHz. Flash normally without erasing settings.

For v1.11.0, copy the supplied **DNSP Content** folder to the card root. Keep **v1.5/** for guides and languages, and add **v1.11/** for extended descriptions, DEX prose and optional dialogue. Missing extended text uses concise built-in help. Firmware flashing does not install card content. Older receivers reject this new OTA content contract, so use the USB kit and copy the updated content for this update.

Native, desktop UI, rendering comparison and ESP32 formatting-emulator checks passed. Physical sensing, radio handoff, display timing and storage soak testing of this exact build remain pending. See the [release notes](../.github/release-notes/v1.11.0.md), [installation guide](../docs/user/INSTALLATION.md) and [changelog](../CHANGELOG.md).
