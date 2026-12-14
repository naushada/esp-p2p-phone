#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# File:        scripts/provision_name.py
# Created:     2026-12-14
# Description: Gives one unit its name over its USB serial port (stored on the unit, in NVS). The name
#              is the unit's SIP user (From, mDNS user=) and what the other phone's screen shows when it
#              calls. Letters, digits and '-', 1 to 24 characters. Without a name the unit uses
#              phone-<last 3 MAC bytes>. Needs pyserial: python3 -m pip install pyserial
#              Usage: provision_name.py <port> <name> | <port> --status | <port> --clear
# ---------------------------------------------------------------------------
import re
import sys
import time

from provision_psk import ask, serial

NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9-]{0,23}$")


def main(argv):
    if len(argv) != 3:
        sys.exit(__doc__.split("Usage:")[1].strip())
    port, what = argv[1], argv[2]
    if not what.startswith("--") and not NAME_RE.match(what):
        sys.exit("invalid name: letters, digits and '-', 1 to 24 characters, not starting with '-'")
    with serial.Serial(port, 115200, timeout=0.2) as ser:
        print("waiting for the unit to answer ...")
        status = ask(ser, "P2P-NAME-STATUS", "P2P-NAME-OK status", 20)
        if status is None:
            sys.exit("no answer: is this the console port, and is a firmware with names flashed?")
        print("unit:", status)
        if what == "--status":
            return 0
        if what == "--clear":
            reply = ask(ser, "P2P-NAME-CLEAR", "P2P-NAME-", 5)
            want = "unset"
        else:
            reply = ask(ser, "P2P-NAME-SET " + what, "P2P-NAME-", 5)
            want = what
        if reply is None or reply.startswith("P2P-NAME-ERR"):
            sys.exit("failed: " + (reply or "no reply"))
        print("unit:", reply, "(it restarts now)")
        time.sleep(2)
        status = ask(ser, "P2P-NAME-STATUS", "P2P-NAME-OK status", 20)
        print("unit after restart:", status or "no answer")
        return 0 if status and status.endswith(" " + want) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
