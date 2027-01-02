# DNSquachWatch v2.4.0 · ST7789-80MHz

For the classic 2.8-inch ST7789 CYD. Based on SquachWatch v1.56.0 by Talking Sasquach / skizzophrenic with selected [upstream changes](https://github.com/skizzophrenic/SquachWatch-CYD/compare/511aa2296ab43d5769bd9c8f2d5e98972d075728...a275115bab4894a6f882dc8619d979b42dcfe8d0).

- **Field Journal → Radios → 24 Hours** counts unmarked events in retained history across restarts. It needs a trusted clock. Rows without timestamps are skipped.
- Tracker matching filters more phone and headphone signals. Signal arrows use several readings. Parrot Remote ID beacons are supported.
- Includes fixes for alert timing, Human Sensing setup, cancelled updates and shiny encounters. Device Health warns when settings space runs low.

**Upgrading** — Keep the complete `DNSP Content/v2.0/` folder. A normal USB update needs no full erase or reformat. [Installation guide](https://github.com/your-dnsp/DNSquachWatch/blob/master/docs/user/INSTALLATION.md)

Physical ST7789 testing is pending.
