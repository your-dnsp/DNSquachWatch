#!/usr/bin/env python3
"""Check DNSquachWatch microSD output. No automatic port selection or reset."""
import argparse
import re
import sys
import time

READY = "[sd] FAT metadata and root validated without a free-space scan; SD ready"
PASS = "PASS - card mounted and root readable. Writes were not tested."
UNKNOWN = "INCONCLUSIVE - no current card result. The startup message may have passed."
COMMANDS = {"status": "SDSTATUS", "test": "SDTEST", "test_off": "SDTEST OFF"}


def boot_result(line):
    if line == READY:
        return 0, PASS
    if line.startswith(("[sd] no card,", "[sd] mounted volume failed validation:",
                        "[sd] insufficient working RAM;", "[sd] Mount failed:")):
        return 1, "FAIL - " + line
    return None


def check_log(lines):
    # Only the final boot or remount in a saved log counts.
    result = None
    for raw in lines:
        line = raw.strip()
        if line.startswith(("rst:", "DNSquachWatch v", "[sd] startup wait",
                            "[sd] mounting:", "[sd] card mounted:")):
            result = None
        result = boot_result(line) or result
    return result or (2, UNKNOWN)


def monitor(link, mode, clock=time.monotonic):
    command = COMMANDS.get(mode)
    started = clock()
    announce = 5
    next_who = 2
    sent = False
    result = None
    buf = bytearray()
    while clock() - started < 90:
        elapsed = clock() - started
        if elapsed >= announce:
            print(f"{int(elapsed)}s - waiting for {'shutdown' if result else 'the board'}...", flush=True)
            announce += 5
        if command and not sent and elapsed >= next_who:
            # A fresh board can spend 30 seconds waiting for calibration.
            # Ask for its build identity before sending the requested test.
            link.write(b"WHO\n")
            next_who += 12
        chunk = link.readline(1024)
        if not chunk:
            continue
        buf.extend(chunk)
        if len(buf) > 2048:
            buf.clear()
            continue
        if not buf.endswith(b"\n"):
            continue
        line = buf.decode("utf-8", errors="replace").strip()
        buf.clear()
        if line.startswith(("Touch: no five-target", "[sd] startup wait", "[sd] card mounted:")):
            print(line, flush=True)
        if not command:
            status = boot_result(line)
            if status:
                return status
            continue
        if sent and line.startswith(("rst:", "DNSquachWatch v")):
            return 2, "INCONCLUSIVE - board restarted during test. No automatic retry."
        if line.startswith(("[security] locked", "[sd-console] BUSY")):
            return 2, line
        if not sent:
            match = re.fullmatch(r"\[who\] board=cyd-fast version=(\d+)\.(\d+)\.(\d+)", line)
            if match and tuple(map(int, match.groups())) >= (2, 4, 1):
                print(line, flush=True)
                link.write((command + "\n").encode("ascii"))
                sent = True
            elif line.startswith("[who] "):
                return 2, "Unsupported board or version. No test sent. For v2.4.0 use --boot."
            continue
        prefix = command.split()[0] + " "
        if line.startswith(prefix):
            print(line, flush=True)
            detail = line[len(prefix):]
            if detail.startswith(("LOCKED", "BUSY", "TIMEOUT")):
                return 2, "No completed test. Keep the board powered."
            if detail.startswith(("PASS ", "FAIL ")):
                result = (0 if detail.startswith("PASS ") else 1, line)
                if mode != "test_off":
                    return result[0], "Use Safe Shutdown before disconnecting."
        if mode == "test_off" and result:
            if line == "[sd-console] SAFE TO POWER OFF":
                return result[0], "SAFE TO POWER OFF"
            if line.startswith("[sd-console] STOPPED"):
                return 2, line
    if sent:
        return 2, "INCONCLUSIVE - missing result or shutdown confirmation. Check the screen."
    return 2, UNKNOWN


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog=(
        "Opening a USB serial port can restart a board. Use only an idle board "
        "you intend to test. Never run during flashing, backup or other writes."))
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--log", metavar="FILE", help="check a saved boot log offline")
    group.add_argument("--boot", metavar="PORT", help="listen for a boot mount without sending commands")
    group.add_argument("--status", metavar="PORT", help="request a fresh read check (v2.4.1+)")
    group.add_argument("--test", metavar="PORT", help="write, read back and remove a temporary file (v2.4.1+)")
    group.add_argument("--test-off", metavar="PORT", help="test, then request Safe Shutdown (v2.4.1+)")
    args = parser.parse_args()
    mode, target = next((k, v) for k, v in vars(args).items() if v)
    if mode == "log":
        from pathlib import Path
        if not Path(target).is_file():
            parser.error("Use a saved text file for --log.")
        with open(target, encoding="utf-8", errors="replace") as f:
            return check_log(f)
    try:
        import serial
    except ImportError:
        return 2, "Install pyserial with python3 -m pip install pyserial"
    print(f"Opening {target} at 115200. The adapter may restart the board.", flush=True)
    link = serial.Serial(port=None, baudrate=115200, timeout=0.4, write_timeout=2, exclusive=True)
    link.dtr = link.rts = False
    link.port = target
    with link:
        return monitor(link, mode)


if __name__ == "__main__":
    try:
        code, message = main()
    except (OSError, KeyboardInterrupt):
        code, message = 2, "INCONCLUSIVE - check the file or connection. No automatic retry."
    print(message)
    sys.exit(code)
