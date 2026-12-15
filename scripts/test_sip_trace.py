#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# File:        scripts/test_sip_trace.py
# Created:     2026-12-15
# Description: Tests for scripts/sip-trace.py with records built the way core/sip/sip_trace.cpp builds
#              them (see test/sip_trace_test.cpp): extraction from a serial log with a wall-clock
#              timestamp, the text/hex check, saving the exact bytes, and a UDP replay on loopback.
#              Run: python3 -I scripts/test_sip_trace.py
# ---------------------------------------------------------------------------
import importlib.util
import json
import os
import socket
import subprocess
import sys
import tempfile
import threading
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "sip-trace.py")

INVITE = (b"INVITE sip:phone-58732c@10.190.155.10:5060 SIP/2.0\r\nVia: SIP/2.0/UDP 10.190.155.1:5060;branch=z9hG4bKabc\r\n"
          b"Call-ID: c1@10.190.155.1\r\nContent-Length: 0\r\n\r\n")
OK = b"SIP/2.0 200 OK\r\nCall-ID: c1@10.190.155.1\r\nContent-Length: 0\r\n\r\n"
AUTH = b'REGISTER sip:x SIP/2.0\r\nAuthorization: Digest response="0123abcd", algorithm=MD5\r\n\r\n'


def line(outgoing, up, unit, raw, hexed=True):
    """The record as the firmware writes it: masked text, optional exact hex."""
    import re
    text = re.sub(rb'response="[^"]*"', b'response="***"', raw).decode("latin-1")
    msg = "SIP %s text=%s" % ("OUT" if outgoing else "IN", text) + (" hex=" + raw.hex() if hexed else "")
    return json.dumps({"uptime_ms": up, "level": "debug", "module": "sip", "unit": unit, "peer": "10.190.155.10:5060",
                       "message": msg}, separators=(",", ":"))


def run(*args):
    return subprocess.run([sys.executable, TOOL, *args], capture_output=True, text=True)


class SipTraceTool(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = self.tmp.name
        self.serial = os.path.join(self.dir, "raw.log")
        with open(self.serial, "w") as f:
            f.write("# started 2026-12-15T15:20:00.000Z\n")
            f.write("   0.50 I (620) phone: firmware 0.1.0\n")
            f.write("  22.10 I (22600) sip: %s\n" % line(True, 22100, "phone-5a0d94", INVITE))
            f.write("  22.20 UI-EVT RINGING\n")
            f.write("  22.30 I (22700) sip: %s\n" % line(False, 22300, "phone-5a0d94", OK))
            f.write("  23.00 I (23000) sip: %s\n" % line(False, 23000, "phone-5a0d94", AUTH))

    def tearDown(self):
        self.tmp.cleanup()

    def test_extract_finds_only_trace_lines_and_adds_timestamps(self):
        out = os.path.join(self.dir, "t.ndjson")
        r = run("extract", self.serial, "-o", out)
        self.assertEqual(r.returncode, 0, r.stderr)
        recs = [json.loads(x) for x in open(out)]
        self.assertEqual(len(recs), 3)
        self.assertEqual(recs[0]["timestamp"], "2026-12-15T15:20:22.100Z")
        self.assertEqual(recs[1]["timestamp"], "2026-12-15T15:20:22.300Z")
        self.assertEqual(recs[0]["source"], "raw.log")
        self.assertTrue(recs[0]["message"].startswith("SIP OUT text=INVITE "))

    def test_the_stun_replay_one_liner_works_on_the_extracted_file(self):
        out = os.path.join(self.dir, "t.ndjson")
        run("extract", self.serial, "-o", out)
        first = json.loads(open(out).readline())["message"]
        self.assertEqual(bytes.fromhex(first.split(" hex=")[1]), INVITE)

    def test_extract_output_can_be_read_again(self):
        out = os.path.join(self.dir, "t.ndjson")
        run("extract", self.serial, "-o", out)
        r = run("list", out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("OUT", r.stdout)
        self.assertIn("INVITE sip:phone-58732c@10.190.155.10:5060 SIP/2.0", r.stdout)
        self.assertIn("SIP/2.0 200 OK", r.stdout)
        self.assertIn("3 message(s)", r.stderr)

    def test_check_passes_on_good_records_and_masked_digest(self):
        r = run("check", self.serial)
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertIn("3 record(s), 0 problem(s)", r.stdout)

    def test_check_flags_text_that_disagrees_with_hex(self):
        bad = os.path.join(self.dir, "bad.log")
        rec = json.loads(line(True, 1, "u", INVITE))
        rec["message"] = rec["message"].replace("INVITE", "INVITX", 1)
        open(bad, "w").write(json.dumps(rec) + "\n")
        r = run("check", bad)
        self.assertEqual(r.returncode, 1)
        self.assertIn("text and hex disagree", r.stdout)

    def test_check_flags_missing_hex_and_a_backwards_clock(self):
        f = os.path.join(self.dir, "x.log")
        open(f, "w").write(line(True, 5000, "u", INVITE, hexed=False) + "\n" + line(True, 4000, "u", INVITE) + "\n")
        r = run("check", f)
        self.assertEqual(r.returncode, 1)
        self.assertIn("no hex", r.stdout)
        self.assertIn("goes backwards", r.stdout)

    def test_save_writes_the_exact_bytes(self):
        d = os.path.join(self.dir, "msgs")
        r = run("save", self.serial, d, "--dir", "in")
        self.assertEqual(r.returncode, 0, r.stderr)
        files = sorted(os.listdir(d))
        self.assertEqual(files, ["001-in-phone-5a0d94.sip", "002-in-phone-5a0d94.sip"])
        self.assertEqual(open(os.path.join(d, files[0]), "rb").read(), OK)
        self.assertEqual(open(os.path.join(d, files[1]), "rb").read(), AUTH, "hex is unmasked, by design")

    def test_replay_sends_the_recorded_datagrams_in_order_on_loopback(self):
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.bind(("127.0.0.1", 0))
        sock.settimeout(5)
        port = sock.getsockname()[1]
        got = []

        def receive():
            try:
                for _ in range(2):
                    got.append(sock.recvfrom(65535)[0])
            except socket.timeout:
                pass
        t = threading.Thread(target=receive)
        t.start()
        r = run("replay", self.serial, "--to", "127.0.0.1:%d" % port, "--dir", "in", "--speed", "100")
        t.join()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(got, [OK, AUTH])

    def test_replay_dry_run_sends_nothing_and_default_direction_is_in(self):
        r = run("replay", self.serial, "--to", "127.0.0.1:9", "--dry-run")
        self.assertEqual(r.returncode, 0)
        self.assertIn("would send", r.stdout)
        self.assertNotIn("INVITE", r.stdout)
        self.assertIn("2 datagram(s)", r.stdout)

    def test_replay_without_hex_refuses(self):
        f = os.path.join(self.dir, "nohex.log")
        open(f, "w").write(line(False, 1, "u", OK, hexed=False) + "\n")
        r = run("replay", f, "--to", "127.0.0.1:9", "--dry-run")
        self.assertEqual(r.returncode, 1)
        self.assertIn("nothing to replay", r.stdout)


if __name__ == "__main__":
    unittest.main()
