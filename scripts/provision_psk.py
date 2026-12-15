#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# File:        scripts/provision_psk.py
# Created:     2026-12-14
# Description: Sends a per-pair Wi-Fi key to one unit over its USB serial port. The firmware stores it
#              in NVS (encrypted in the secure flavor) and restarts. The key is read from a file, never
#              from the command line (command lines are visible to other users), and is not printed.
#              Usage: provision_psk.py <port> <key-file> [--status | --clear]
#              Needs pyserial: python3 -m pip install pyserial
# ---------------------------------------------------------------------------
import sys
import time

try:
    import serial
except ImportError:
    sys.exit("pyserial is missing: python3 -m pip install pyserial")


def ask(ser, command, want, seconds):
    """Send `command` every second until a line starting with `want` (or P2P-PSK-ERR) arrives."""
    end = time.time() + seconds
    while time.time() < end:
        ser.reset_input_buffer()
        ser.write(command.encode() + b"\n")
        t = time.time() + 1.0
        while time.time() < t:
            line = ser.readline().decode("ascii", "replace").strip()
            if line.startswith(want):
                return line
            if line.startswith("P2P-PSK-ERR"):
                return line
    return None


def main(argv):
    if len(argv) < 3 or argv[1].startswith("-"):
        sys.exit(__doc__.split("Usage:")[1].strip())
    port, key_file = argv[1], argv[2]
    mode = argv[3] if len(argv) > 3 else "--set"
    with serial.Serial(port, 115200, timeout=0.2) as ser:
        # Opening the port resets most dev boards (DTR/RTS): wait for the firmware to come up.
        print("waiting for the unit to answer ...")
        status = ask(ser, "P2P-PSK-STATUS", "P2P-PSK-OK status", 20)
        if status is None:
            sys.exit("no answer: is this the console port, and is firmware 0.1.0 or later flashed?")
        print("unit:", status)
        if mode == "--status":
            return 0
        if mode == "--clear":
            reply = ask(ser, "P2P-PSK-CLEAR", "P2P-PSK-OK cleared", 5)
        else:
            key = open(key_file, encoding="ascii").read().strip()
            # "P2P-PSK-OK set" only: a late "P2P-PSK-OK status ..." line answering an earlier
            # status request must not be taken for the answer to this command
            reply = ask(ser, "P2P-PSK-SET " + key, "P2P-PSK-OK set", 5)
        if reply is None or reply.startswith("P2P-PSK-ERR"):
            sys.exit("failed: " + (reply or "no reply"))
        print("unit:", reply, "(it restarts now)")
        time.sleep(3)  # the unit restarts after answering
        # After the restart, check that the key survived and is picked up.
        status = ask(ser, "P2P-PSK-STATUS", "P2P-PSK-OK status", 20)
        print("unit after restart:", status or "no answer")
        want = "unset" if mode == "--clear" else "set"
        return 0 if status and status.endswith(" " + want) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
