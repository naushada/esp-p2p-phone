#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# File:        scripts/verify-calls.py
# Created:     2026-12-15
# Description: Drives two real boards through four call scenarios over their USB serial ports and
#              records everything for docs/VERIFICATION.md: a timed transcript (what was pressed, what
#              each screen showed, every UI event) and each board's raw serial log. Both boards are
#              reset first, so the logs start at boot. Run it with a Python that has pyserial.
#
#   scripts/verify-calls.py <port-1> <port-2> <output-dir>
#
#   1  board 1 calls, board 2 answers, board 1 hangs up
#   2  board 1 calls, then cancels before the answer
#   3  board 1 calls, board 2 declines
#   4  board 2 calls, board 1 answers, board 2 hangs up
# Not covered: a call to a unit already in a call ("busy": needs a third unit), volume holds, audio.
# ---------------------------------------------------------------------------
import os
import subprocess
import sys
import threading
import time

import serial

HERE = os.path.dirname(os.path.abspath(__file__))
UI = os.path.join(HERE, "phone_ui.py")


def main(argv):
    if len(argv) != 4:
        sys.exit("usage: scripts/verify-calls.py <port-1> <port-2> <output-dir>")
    ports = {"B1": argv[1], "B2": argv[2]}
    out = argv[3]
    os.makedirs(out, exist_ok=True)

    for port in ports.values():  # reset, so the raw logs start at boot
        with serial.Serial(port, 115200, timeout=0.2) as ser:
            ser.dtr = False
            ser.rts = True
            time.sleep(0.1)
            ser.rts = False
    time.sleep(0.3)

    t0 = time.time()
    transcript = []
    procs = {}

    def reader(name, proc):
        for line in proc.stdout:
            transcript.append((time.time() - t0, name, line.rstrip()))

    for name, port in ports.items():
        raw = os.path.join(out, "raw-%s.log" % name)
        proc = subprocess.Popen([sys.executable, UI, port, "--plain", "--log", raw], stdin=subprocess.PIPE,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
        procs[name] = proc
        threading.Thread(target=reader, args=(name, proc), daemon=True).start()

    def note(text):
        transcript.append((time.time() - t0, "##", text))

    def press(name, key, what):
        note("%s presses '%s'  (%s)" % (name, key, what))
        procs[name].stdin.write(key + "\n")
        procs[name].stdin.flush()

    time.sleep(22)  # boot, election, join, mDNS
    note("--- scenario 1: B1 calls, B2 answers, B1 hangs up")
    press("B1", "c", "call"); time.sleep(3)
    press("B2", "c", "answer"); time.sleep(6)
    press("B1", "e", "hang up"); time.sleep(4)
    note("--- scenario 2: B1 calls then cancels before the answer")
    press("B1", "c", "call"); time.sleep(2.5)
    press("B1", "e", "cancel"); time.sleep(4)
    note("--- scenario 3: B1 calls, B2 declines")
    press("B1", "c", "call"); time.sleep(2.5)
    press("B2", "e", "decline"); time.sleep(4)
    note("--- scenario 4: B2 calls, B1 answers, B2 hangs up")
    press("B2", "c", "call"); time.sleep(3)
    press("B1", "c", "answer"); time.sleep(5)
    press("B2", "e", "hang up"); time.sleep(4)

    for proc in procs.values():
        try:
            proc.stdin.write("q\n")
            proc.stdin.flush()
        except OSError:
            pass
    time.sleep(1.5)
    for proc in procs.values():
        proc.terminate()
    with open(os.path.join(out, "transcript.log"), "w", encoding="utf-8") as f:
        for t, name, line in transcript:
            f.write("%6.1f %-2s %s\n" % (t, name, line))
    print("wrote %s/transcript.log, raw-B1.log, raw-B2.log" % out)


if __name__ == "__main__":
    main(sys.argv)
