return {
  sip = { port = 5060, user = "unit", codecs = { "PCMU", "PCMA" } },
  call = { peer = "", ring_timeout_ms = 30000 },  -- empty peer: the other unit
}
