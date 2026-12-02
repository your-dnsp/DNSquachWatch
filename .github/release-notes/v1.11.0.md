DNSquachWatch v1.11.0 for the classic ST7789 CYD at 80MHz.

This build preserves DNSP's custom firmware and the unpublished v1.10.0 screen/Hunt work, with a selective integration of SquachWatch changes reviewed through v1.51.2. It is not a wholesale replacement with upstream firmware.

- Human Sensing uses a coordinated restart into a Wi-Fi-only session on this board, retaining the normal PIN gate. Leaving restores Bluetooth detection by restarting normally. An unattended PIN-locked sensing boot returns to normal after one minute.
- Terminal Mode retains DNSP's masking, labels, navigation and controls, with cached ordering.
- Hunt preserves explicit Follow consent and fresh signal history, avoids uncertain crowd handoffs, and clears the title band before repainting.
- Firmware updates discard stale target-slot identity and refuse an image without a readable version marker. A first PIN also protects the next boot.
- BLE name parsing follows the pinned library's complete/short-name precedence without temporary allocations. Passive-scan deadlines do not rearm after wraparound.

Use existing DNSP Content/v1.5 and flash normally; no erase or card formatting is required. Physical validation of this exact build, including sensing reconnect and exit, remains pending. See the integration review for exact validation evidence and deferred upstream features.
