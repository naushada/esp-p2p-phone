#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# File:        scripts/sip-trace.py
# Created:     2026-12-15
# Description: Works with the SIP trace the firmware writes when the Lua config has
#              log = { sip_trace = true, sip_hex = true } (DESIGN 9d). The trace is one JSON line
#              per SIP message in the console log; this tool pulls those lines out of a serial log
#              (scripts/phone_ui.py --log), adds a wall-clock timestamp, and can show, check, save
#              or replay the messages. Same record format as the stun project, so the same jq and
#              Elasticsearch pipelines work. Needs only the Python standard library.
#
#   sip-trace.py extract <serial.log>... [-o out.ndjson]   records as NDJSON (+ "timestamp", "source")
#   sip-trace.py list    <file>...                         one line per message, a call at a glance
#   sip-trace.py check   <file>...                         text and hex agree, hex present, ordering
#   sip-trace.py save    <file> <dir> [--unit U] [--dir in|out]   each message's exact bytes as NNN-<dir>-<unit>.sip
#   sip-trace.py replay  <file> --to host:port [--unit U] [--dir in|out] [--speed X] [--dry-run]
#                                  send the recorded datagrams as UDP, with the original spacing
#
# <file> is either a serial log or the NDJSON written by `extract`. Replay needs sip_hex records.
# Replay sends exactly what was recorded: addresses inside the messages (Via, Contact, SDP) are the
# originals, so it re-creates a call faithfully against the unit that originally received it (or a
# stand-in on the same addresses); it does not rewrite anything.
# ---------------------------------------------------------------------------
import argparse
import datetime
import json
import os
import re
import socket
import sys
import time

STARTED = re.compile(r"^# started (\S+)")
STAMP = re.compile(r"^\s*(\d+\.\d+)\s")
MODULE_SIP = re.compile(r'"module"\s*:\s*"sip"')


def parse_start(text):
    try:
        return datetime.datetime.strptime(text, "%Y-%m-%dT%H:%M:%S.%fZ").replace(tzinfo=datetime.timezone.utc)
    except ValueError:
        return None


def iso(dt):
    return dt.strftime("%Y-%m-%dT%H:%M:%S.") + "%03dZ" % (dt.microsecond // 1000)


def records_from_lines(lines, source):
    """Yield trace records found in `lines`: NDJSON lines, or serial-log lines holding a JSON object."""
    start = None
    for line in lines:
        line = line.rstrip("\n")
        m = STARTED.match(line)
        if m:
            start = parse_start(m.group(1))
            continue
        brace = line.find("{")
        if brace < 0 or not MODULE_SIP.search(line):
            continue
        try:
            rec = json.loads(line[brace:])
        except ValueError:
            continue
        if rec.get("module") != "sip" or "message" not in rec:
            continue
        rel = STAMP.match(line[:brace]) if brace else None
        if "timestamp" not in rec and start is not None and rel:
            rec["timestamp"] = iso(start + datetime.timedelta(seconds=float(rel.group(1))))
        rec.setdefault("source", source)
        yield rec


def load(paths):
    out = []
    for path in paths:
        with open(path, encoding="utf-8", errors="replace") as f:
            out.extend(records_from_lines(f, os.path.basename(path)))
    return out


def split_message(rec):
    """(direction 'in'|'out', text with CR LF as in the datagram, hex or None)."""
    msg = rec["message"]
    m = re.match(r"SIP (IN|OUT) text=(.*?)(?: hex=([0-9a-f]*))?$", msg, re.S)
    if not m:
        return None, msg, None
    return m.group(1).lower(), m.group(2), m.group(3)


def first_line(text):
    return text.split("\r\n", 1)[0]


def cmd_extract(args):
    recs = load(args.files)
    out = open(args.output, "w", encoding="utf-8") if args.output else sys.stdout
    for rec in recs:
        out.write(json.dumps(rec, separators=(",", ":")) + "\n")
    if args.output:
        out.close()
    print("%d record(s)" % len(recs), file=sys.stderr)
    return 0 if recs else 1


def cmd_list(args):
    recs = load(args.files)
    for rec in recs:
        d, text, hexs = split_message(rec)
        print("%-24s %9s ms  %-14s %-3s %-22s %s%s" % (rec.get("timestamp", "-"), rec.get("uptime_ms", "-"),
              rec.get("unit", "-"), (d or "?").upper(), rec.get("peer", "-"), first_line(text),
              "" if hexs else "   (no hex)"))
    print("%d message(s)" % len(recs), file=sys.stderr)
    return 0 if recs else 1


def cmd_check(args):
    recs = load(args.files)
    problems = 0
    last = {}
    for i, rec in enumerate(recs):
        d, text, hexs = split_message(rec)
        where = "record %d (%s %s)" % (i + 1, rec.get("unit", "?"), (d or "?").upper())
        u = rec.get("unit")
        if "uptime_ms" in rec:
            if u in last and rec["uptime_ms"] < last[u]:
                print(where, ": uptime_ms goes backwards (board reset in the capture?)"); problems += 1
            last[u] = rec["uptime_ms"]
        if d is None:
            print(where, ": not a SIP IN/OUT message"); problems += 1; continue
        if not hexs:
            print(where, ": no hex (sip_hex was off)"); problems += 1; continue
        if len(hexs) % 2:
            print(where, ": odd-length hex"); problems += 1; continue
        raw = bytes.fromhex(hexs)
        # the text is the datagram with digest responses masked and every byte read as one character
        masked = re.sub(rb'response="[^"]*"', b'response="***"', raw).decode("latin-1")
        if text != masked:
            print(where, ": text and hex disagree"); problems += 1
    print("%d record(s), %d problem(s)" % (len(recs), problems))
    return 0 if recs and problems == 0 else 1


def select(recs, unit, direction):
    for rec in recs:
        d, _, hexs = split_message(rec)
        if (unit and rec.get("unit") != unit) or (direction and d != direction) or not hexs:
            continue
        yield rec, bytes.fromhex(hexs)


def cmd_save(args):
    os.makedirs(args.dir, exist_ok=True)
    n = 0
    for rec, raw in select(load([args.file]), args.unit, args.dir_filter):
        n += 1
        d = split_message(rec)[0]
        with open(os.path.join(args.dir, "%03d-%s-%s.sip" % (n, d, rec.get("unit", "unit"))), "wb") as f:
            f.write(raw)
    print("%d message(s) written to %s" % (n, args.dir))
    return 0 if n else 1


def cmd_replay(args):
    host, _, port = args.to.rpartition(":")
    if not host or not port.isdigit():
        sys.exit("--to host:port")
    items = list(select(load([args.file]), args.unit, args.dir_filter or "in"))
    if not items:
        print("nothing to replay (no records with hex for that unit and direction)")
        return 1
    sock = None if args.dry_run else socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    prev = None
    for rec, raw in items:
        up = rec.get("uptime_ms")
        if prev is not None and up is not None and args.speed > 0:
            time.sleep(max(0.0, (up - prev) / 1000.0 / args.speed))
        prev = up if up is not None else prev
        print("%s %s -> %s:%s  %s" % ("would send" if args.dry_run else "send", rec.get("unit", "?"), host, port,
                                       first_line(raw.decode("latin-1"))))
        if sock:
            sock.sendto(raw, (host, int(port)))
    print("%d datagram(s)" % len(items))
    return 0


def main(argv):
    ap = argparse.ArgumentParser(description="Extract, check, save and replay the firmware's SIP trace (see the header of this file).")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("extract"); p.add_argument("files", nargs="+"); p.add_argument("-o", "--output"); p.set_defaults(fn=cmd_extract)
    p = sub.add_parser("list"); p.add_argument("files", nargs="+"); p.set_defaults(fn=cmd_list)
    p = sub.add_parser("check"); p.add_argument("files", nargs="+"); p.set_defaults(fn=cmd_check)
    p = sub.add_parser("save"); p.add_argument("file"); p.add_argument("dir"); p.add_argument("--unit")
    p.add_argument("--dir", dest="dir_filter", choices=["in", "out"]); p.set_defaults(fn=cmd_save)
    p = sub.add_parser("replay"); p.add_argument("file"); p.add_argument("--to", required=True); p.add_argument("--unit")
    p.add_argument("--dir", dest="dir_filter", choices=["in", "out"]); p.add_argument("--speed", type=float, default=1.0)
    p.add_argument("--dry-run", action="store_true"); p.set_defaults(fn=cmd_replay)
    args = ap.parse_args(argv[1:])
    return args.fn(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
