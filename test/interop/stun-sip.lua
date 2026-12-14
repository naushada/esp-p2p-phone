-- sip-client configuration for the interop test against our phone (scripts/interop-stun.sh).
-- Direct calls only: no registrar is contacted by the "call" and "answer" actions, so the
-- registrar field only has to be well formed. No STUN (no internet in the test network).
local phone = os.getenv("PHONE_IP") or "10.0.0.1"
local me = os.getenv("STUN_IP") or "127.0.0.1"
return {
	from = "sip:alice@" .. phone,
	registrar = "sip:alice@" .. phone .. ":5060",
	username = "alice",
	password = "unused-in-direct-calls",
	local_url = "sip:0.0.0.0:5090;transport=udp",
	stun_enabled = false,
	media_addr = me,  -- the address put in the SDP when STUN is off (the default, 127.0.0.1, only works on one host)
	rtp_port_min = 30000,
	rtp_port_max = 30100,
	mic_device = "tone",                  -- 440 Hz test tone
	speaker_device = "wav:/rec/sip.wav",  -- what the phone sent us
	call_duration_ms = 4000,              -- for "call": hang up after 4 s
	log_level = { sip = "debug", rtp = "notice" },
}
