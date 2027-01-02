# DNSP firmware downloads

**Current: v2.4.1 (ST7789-80MHz)**, based on SquachWatch v1.56.0.

- [Complete USB flashing kit](v2.4.1/ST7789-80MHz/DNSquachWatch-v2.4.1-ST7789-80MHz.zip) · [SHA-256](v2.4.1/RELEASE-SHA256SUMS)
- [Separate v2.0 microSD content](v2.0.0/DNSquachWatch-v2.0.0-microSD-content.zip)
- [Installation](../docs/user/INSTALLATION.md) · [Hardware](../docs/user/HARDWARE.md) · [Release notes and testing](../.github/release-notes/v2.4.1.md)

Use this kit only on a classic 2.8-inch ST7789 ESP32 CYD. The display starts at 80 MHz and can switch to 40 MHz in System. Flash stays at 40 MHz.

The kit includes all four binaries, checksums, the optional installer, Field Desk and the [microSD check](../docs/user/SD-CHECK.md). Use USB to upgrade from 1.x. A normal update preserves settings and needs no full erase.

**No card changes are needed for v2.4.1.** Keep the complete `DNSP Content/v2.0/` folder, including **packs**. If the card is blank or has only older files, extract the separate content ZIP and copy **DNSP Content** to the card root. Keep existing logs and backups. Flashing the ESP32 does not update the card.
