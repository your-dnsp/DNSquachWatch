# DNSquachWatch v2.2.2 · ST7789-80MHz

This local build uses SquachWatch v1.56.0. Keep the existing DNSP Content/v2.0 folder, including packs/. Flash over USB without a full erase.

The receiver reads the art pack sequentially during startup. Automatic history refresh checks for new records and card activity before doing file work. It spreads directory, checkpoint and source-log checks across display frames. Manual refresh and backup still check the card every time.

If a saved copy position extends beyond a log, the receiver keeps any remaining text, marks the restart in nonempty copies and rebuilds from the original log. The source files stay intact.

After updating, try the walkthrough, Test Card, a backup and Safe Shutdown. Serial diagnostics use 115200 baud.
