# Call flow: board 2 calls board 1, rings, nobody answers (2026-12-18)

For review later. **Observed** lines come from `03-ring-call-board2-phone-58732c.log` (board 2's serial console) and
from the user (board 1's speaker and screen). **From the code** lines are read from the source and not seen on the
wire: `log.sip` (the one-line SIP trace) was off, so no SIP message was captured. Enabling it
(`log = { sip_trace = true, sip_hex = true }`, DESIGN 9d) and replaying with `scripts/sip-trace.py` would
turn the "from the code" steps into evidence.

Boards: board 2 `phone-58732c` (caller, build `0.1.0-plain.54+3297500.dirty`, USB `/dev/cu.usbserial-3`),
board 1 `phone-5a0d94` (callee, build `0.1.0-plain.72+0408230` plus the speaker fix, leader at `10.190.155.1`
in this run, speaker on the amp).

| # | Where | What | Evidence |
|---|---|---|---|
| 1 | board 2 | Boots as follower, `SIP ready ip=10.190.155.10`, finds board 1 over mDNS (`phone-5a0d94.local ... role=leader`) | observed, log |
| 2 | board 2, UI | Serial key `UI-KEY CALL down/up` (as `scripts/phone_ui.py` sends it) reaches `UiController::onButton`, then `shortPress` sends the core `CALL -` (`ui/ui_controller.cpp` about line 203) | key sent: observed (the script); the path: from the code |
| 3 | board 2, core | Control server parses `CALL -` (`core/control/line_protocol.cpp`, `control_server.cpp` `CommandType::Call`); `-` means the configured peer, else the first mDNS peer, else the leader at `.1` | from the code; the peer `phone-5a0d94@10.190.155.1:5060` is in the log |
| 4 | board 2, SIP | `UserAgent` sends an INVITE to `10.190.155.1:5060` and gets a provisional ringing reply | inferred: the next line is the proof |
| 5 | board 2 | `UI-EVT RINGING`, screen `Connected --%\|Calling` (`UserAgent` `onRinging`, `user_agent.cpp` line 417) | observed, log |
| 6 | board 1, SIP | Incoming INVITE: `state_ = Incoming`, `listener_->onIncoming(peer_)` (`user_agent.cpp` lines 355-361) | from the code; the effect is observed in the next line |
| 7 | board 1 | `CallManager::onIncoming` calls `startRinger()` (`core/call/call_manager.cpp`): opens `EspAudio`, then `tick()` writes the ring tone (20 ms frames, `ringOn`/`ringOff` cadence) to the speaker. With the speaker fix (`slot_mask = BOTH`) the tone is audible | the user heard the ring tone and saw `Ringing` on board 1: observed. Board 1's own log was not captured (opening its port resets it) |
| 8 | board 2 | Nobody answers: the ring deadline (`UaOptions.ringTimeout`, default 30000 ms, `user_agent.h` line 32) passes, the UA sends CANCEL and ends the call with `EndReason::NoAnswer` | from the code; the cause is not logged |
| 9 | board 2 | `UI-EVT ENDED not answered`, screen `Ended\|not answered`, then back to `Connected --%\|Ready\|Press CALL` (`control_server.cpp` line 16 maps `NoAnswer` to "not answered") | observed, log |

Not seen in this run: the timestamps between steps 5 and 9 (the `UI-EVT` lines carry none; the capture ran 57 s and
the CALL key was sent at about 22 s, which fits the 30 s ring timeout but does not measure it); board 1's `Ended`
event and its ring-tone stop (`stopRinger` on the end of the call); an answered call, `onEstablished`, RTP and the
call audio; the SIP messages themselves.

Related earlier events on board 1 (touch, 2026-12-18, `01-*` and `02-*`): a touch at raw y 627-656 became the CALL
key and the same path ran from step 2, ending `UI-EVT ENDED not answered` or `ENDED finished` (an END-half tap).
