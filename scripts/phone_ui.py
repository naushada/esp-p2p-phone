#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# File:        scripts/phone_ui.py
# Created:     2026-12-14
# Description: Stands in for the LCD and the two buttons while the board has none: shows the phone's
#              3-row screen in the terminal and sends button presses and commands to the board over
#              its USB serial port (the board's UI task mirrors itself there, ui/remote_ui.h).
#              Needs pyserial: python3 -m pip install pyserial
#
#   scripts/phone_ui.py <port> [--plain] [--log FILE]
#                       --log FILE writes every line the board sends (its own log included, colour
#                       codes removed) with the seconds since start, for a verification record
#   scripts/phone_ui.py --cmd "<command>" [--plain]    talk to a program instead of a board: it is
#                                                     started with the line pipes (scripts/ui-rig.sh)
#
#   c  green CALL (short press: call / answer)      e  red END (short press: hang up / decline)
#   +  hold CALL (volume up)                        -  hold END (volume down)
#   d  dial: type a sip: URI                        h  HANGUP        r  redraw   q  quit
#
# --plain skips the curses screen and reads the same keys as lines on stdin (for scripts and tests).
# ---------------------------------------------------------------------------
import re
import shlex
import subprocess
import sys
import threading
import time

try:
    import serial
except ImportError:  # only needed for a real board; --cmd works without it
    class _NoSerial:
        SerialException = OSError

        @staticmethod
        def Serial(*a, **k):
            sys.exit("pyserial is missing: python3 -m pip install pyserial")
    serial = _NoSerial()

COLS = 21


class ProcIO:
    """The same few calls as a serial port, over a child process's stdin and stdout."""

    def __init__(self, command):
        self.proc = subprocess.Popen(shlex.split(command), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT)

    def write(self, data):
        try:
            self.proc.stdin.write(data)
            self.proc.stdin.flush()
        except (BrokenPipeError, OSError):
            pass

    def readline(self):
        line = self.proc.stdout.readline()
        if not line:
            raise OSError("the program ended")
        return line

    def close(self):
        try:
            self.proc.stdin.close()
        except OSError:
            pass
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.kill()


class Link:
    """Serial side: parses the board's UI lines, sends keys and commands."""

    def __init__(self, port=None, command=None, log_path=None):
        self.ser = ProcIO(command) if command else serial.Serial(port, 115200, timeout=0.2)
        self.lock = threading.Lock()
        self.rows = ["waiting for the board", "", ""]
        self.backlight = True
        self.events = []     # UI-EVT lines from the core
        self.logs = []       # everything else (the board's log)
        self.running = True
        self.on_change = lambda: None
        self.rawlog = open(log_path, "w", encoding="ascii", errors="replace") if log_path else None
        self.t0 = time.time()
        if self.rawlog:  # the wall-clock start, so scripts/sip-trace.py can give each line a real timestamp
            self.rawlog.write("# started %s.%03dZ\n" % (time.strftime("%Y-%m-%dT%H:%M:%S", time.gmtime(self.t0)), int((self.t0 % 1) * 1000)))
            self.rawlog.flush()

    def start(self):
        threading.Thread(target=self._read, daemon=True).start()
        time.sleep(0.5)
        self.send("UI-SYNC")

    def send(self, line):
        with self.lock:
            self.ser.write(line.encode("ascii", "replace") + b"\n")

    def _read(self):
        while self.running:
            try:
                raw = self.ser.readline().decode("ascii", "replace").strip()
            except (serial.SerialException, OSError):  # port closed, or the program ended
                self.logs.append("serial port closed")
                self.running = False
                break
            if raw:
                if self.rawlog:
                    self.rawlog.write("%7.2f %s\n" % (time.time() - self.t0, re.sub(r"\x1b\[[0-9;]*m", "", raw)))
                    self.rawlog.flush()
                self.handle(raw)
                self.on_change()

    def handle(self, raw):
        """One line from the board. A log line can land in front of ours, so search for the prefix."""
        for tag in ("UI-SCREEN ", "UI-BACKLIGHT ", "UI-EVT "):
            i = raw.find(tag)
            if i < 0:
                continue
            body = raw[i + len(tag):]
            if tag == "UI-SCREEN ":
                self.rows = (body.split("|") + ["", "", ""])[:3]
            elif tag == "UI-BACKLIGHT ":
                self.backlight = body.strip() == "on"
            else:
                self.events.append(body)
                del self.events[:-50]
            return
        self.logs.append(raw)
        del self.logs[:-200]

    # gestures
    def tap(self, button):
        self.send("UI-KEY %s down" % button)
        time.sleep(0.08)
        self.send("UI-KEY %s up" % button)

    def hold(self, button):
        self.send("UI-KEY %s down" % button)
        time.sleep(0.7)  # past the 600 ms hold time: one volume step
        self.send("UI-KEY %s up" % button)


def act(link, key, ask_uri=None):
    """Runs one key; returns False to quit."""
    if key == "c":
        link.tap("CALL")
    elif key == "e":
        link.tap("END")
    elif key == "+":
        link.hold("CALL")
    elif key == "-":
        link.hold("END")
    elif key == "h":
        link.send("UI-CMD HANGUP")
    elif key == "r":
        link.send("UI-SYNC")
    elif key == "d" and ask_uri:
        uri = ask_uri()
        if uri:
            link.send("UI-CMD CALL " + uri)
    elif key == "q":
        return False
    return True


def run_plain(link):
    link.on_change = lambda: None
    shown = [None, 0]
    def printer():
        while link.running:
            snap = (tuple(link.rows), link.backlight)
            if snap != shown[0]:
                shown[0] = snap
                print("SCREEN | " + " | ".join(r.ljust(COLS) for r in link.rows) + " |" + ("" if link.backlight else " (backlight off)"), flush=True)
            while shown[1] < len(link.events):
                print("EVENT  | " + link.events[shown[1]], flush=True)
                shown[1] += 1
            time.sleep(0.05)
    threading.Thread(target=printer, daemon=True).start()
    for line in sys.stdin:
        parts = line.strip().split(None, 1)
        if not parts:
            continue
        uri = parts[1] if len(parts) > 1 else None
        if not act(link, parts[0], (lambda: uri) if uri else None):
            break
    time.sleep(0.3)


def run_curses(link):
    import curses

    def main(scr):
        curses.curs_set(0)
        scr.nodelay(True)
        scr.timeout(100)
        while link.running:
            scr.erase()
            scr.addstr(0, 0, "P2P phone (serial UI)   c call/answer  e end  + / - volume  d dial  h hangup  q quit")
            attr = curses.A_REVERSE if link.backlight else curses.A_DIM
            scr.addstr(2, 2, "+" + "-" * COLS + "+")
            for i, r in enumerate(link.rows):
                scr.addstr(3 + i, 2, "|")
                scr.addstr(3 + i, 3, r[:COLS].ljust(COLS), attr)
                scr.addstr(3 + i, 3 + COLS, "|")
            scr.addstr(6, 2, "+" + "-" * COLS + "+")
            scr.addstr(8, 0, "core events:")
            for i, e in enumerate(link.events[-6:]):
                scr.addstr(9 + i, 2, e[:70])
            h, w = scr.getmaxyx()
            scr.addstr(16, 0, "board log:")
            for i, e in enumerate(link.logs[-(h - 18):] if h > 18 else []):
                scr.addstr(17 + i, 2, e[: w - 3])
            scr.refresh()
            k = scr.getch()
            if k < 0:
                continue
            ch = chr(k) if k < 256 else ""

            def ask():
                curses.echo()
                scr.nodelay(False)
                scr.addstr(h - 1, 0, "dial (sip:user@host): ")
                text = scr.getstr(h - 1, 22, 120).decode("ascii", "replace").strip()
                curses.noecho()
                scr.nodelay(True)
                return text

            if not act(link, ch, ask):
                break

    curses.wrapper(main)


def main(argv):
    log_path = argv[argv.index("--log") + 1] if "--log" in argv and argv.index("--log") + 1 < len(argv) else None
    if len(argv) >= 3 and argv[1] == "--cmd":
        link = Link(command=argv[2], log_path=log_path)
    elif len(argv) >= 2 and not argv[1].startswith("-"):
        link = Link(port=argv[1], log_path=log_path)
    else:
        sys.exit(__doc__)
    link.start()
    try:
        (run_plain if "--plain" in argv else run_curses)(link)
    finally:
        link.running = False
        if link.rawlog:
            link.rawlog.close()
        try:
            link.ser.close()
        except Exception:
            pass


if __name__ == "__main__":
    main(sys.argv)
