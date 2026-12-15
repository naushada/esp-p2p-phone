-- SIP trace on the serial console: one line per SIP message sent or received (restart-only keys).
-- Each line is a one-line JSON record: {"uptime_ms":..,"unit":..,"peer":..,"message":"SIP OUT text=..."}.
-- sip_hex adds the exact bytes (hex=...) so a call can be replayed with scripts/sip-trace.py; it is not
-- masked. The console runs at 115200 baud: a message with hex is a few KB, so leave both off in daily use.
return {
  log = { sip_trace = false, sip_hex = false },
}
