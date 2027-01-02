# Check the microSD over USB

Use an idle ST7789 board with the card seated before power-up. Finish flashing and close other monitors first. Opening a serial port can reboot a board. Never connect a monitor during a flash, backup or other write. The helper uses only the port you name. It never scans ports, flashes firmware, formats a card or requests a reset.

## One command for v2.4.1 and later

From the extracted kit, replace the example port with the board you want to check.

```sh
python3 check_sd.py --test-off /dev/cu.usbserial-XXXX
```

Leave calibration and the welcome screen alone. Allow about a minute for a fresh boot. The helper checks the board version with `WHO` before sending a command. It needs Python 3 and pyserial. From a source checkout, the helper is `tools/check_sd.py`.

Wait for **both** `SDTEST PASS` and `SAFE TO POWER OFF`. The first means the card passed the temporary file test. The second means the firmware finished Safe Shutdown. The screen stays powered until you disconnect. A shutdown confirmation after a failed test does not make the card good.

## Already in a terminal at 115200 baud?

Type one command and press Enter. Use a newline or CRLF.

| Command | Helper option | Result |
|---|---|---|
| `SDSTATUS` | `--status` | Checks the mounted FAT volume and opens the root directory. Reports capacity without a test write. |
| `SDTEST` | `--test` | Also writes a 32-byte file, closes and reopens it, checks length and contents, then removes it. Keeps the board running. |
| `SDTEST OFF` | `--test-off` | Runs that test and then starts Safe Shutdown, including after a failed card check. |

If you see `WAIT`, allow the normal startup delay to finish. If locked, unlock on the board. If busy, finish other tools and try again from home. An incomplete command, timeout or disconnect is inconclusive. Check the screen before removing power. For a running board use **Power → Safe Shutdown**.

The armed gift welcome survives a hands-off check. Back, the walkthrough button or the menu on that welcome dismisses it. A serial check pauses automatic first-run dialogue until a tap or restart. It cannot restore an intro that already finished. The check covers the card path and a small file, not every asset, all sectors or a full backup.

## Already flashed v2.4.0?

If you saved the serial output, check the last boot **offline**. This option opens only a text file.

```sh
python3 check_sd.py --log /path/to/boot.txt
```

Look for `[sd] FAT metadata and root validated without a free-space scan; SD ready`. This confirms the volume and root opened on that boot. An additional `[pack] ALLEY CAT verified` line confirms an actual artwork file was read and checked. A capacity line alone is insufficient.

If you choose to watch a future boot, `--boot PORT` listens without sending commands. Opening the port may reset the board and v2.4.0 may consume an armed welcome just by showing it. If preserving the welcome matters, use a saved trace instead. A missing message means no result. v2.4.0 requires the on-screen **Test Card** for a write check.

The helper returns 0 on success, 1 on a failed card check and 2 on an inconclusive run.
