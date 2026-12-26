# DNSquachWatch v2.1.0 · ST7789-80MHz

Based on selected changes through SquachWatch v1.56.0 by Talking Sasquach / skizzophrenic.

- Open **Radio Activity Map → History** for a rolling minute of channel peaks. Tap a channel to select it or the lower status line to freeze and resume the view.
- Open **Field Desk.html** from the extracted kit on your computer. Try the sample, then choose `DNSP Readable Logs/Current/ALERT-HISTORY-v1.5.3.csv` from your card. Compare boots, alert types, signal levels and simulation flags locally. Keep the original CSV private.
- Important alerts move up the queue in busy rooms. New identifiers expand recognition and a separate recorder filter gives you control over those alerts.

Keep your v2.0 microSD content. For a new card, use the [v2.0 content kit](https://github.com/your-dnsp/DNSquachWatch/releases/download/v2.0.0/DNSquachWatch-v2.0.0-microSD-content.zip). Upgrade 1.x devices by USB without erasing settings. Both OTA slots and the reserved storage layout remain unchanged.

Built and checked on the desktop and ESP32 toolchain. Physical display and touch, radio replay, card recovery under load and an OTA update and rollback still need a board test. [Integration review](https://github.com/your-dnsp/DNSquachWatch/blob/v2.1.0/docs/development/history/UPSTREAM-v1.56.0-REVIEW.md)
