#include <gtest/gtest.h>

#include <string>

#include "sip/sip_trace.h"

using namespace phone::sip;

namespace {
const char kInvite[] =
    "INVITE sip:phone-58732c@10.190.155.10:5060 SIP/2.0\r\n"
    "Via: SIP/2.0/UDP 10.190.155.1:5060;branch=z9hG4bKabc\r\n"
    "Call-ID: c1@10.190.155.1\r\n"
    "Content-Length: 0\r\n\r\n";

TraceRecord record(bool out, bool hex) {
  TraceRecord r;
  r.outgoing = out;
  r.uptimeMs = 22123;
  r.unit = "phone-5a0d94";
  r.peer = "10.190.155.10:5060";
  r.bytes = kInvite;
  r.withHex = hex;
  return r;
}
}  // namespace

TEST(SipTrace, OneLineWithTextAndNoHexByDefault) {
  const std::string line = formatTraceLine(record(true, false));
  EXPECT_EQ(line.find('\n'), std::string::npos) << "a record is exactly one line";
  EXPECT_EQ(line.find('\r'), std::string::npos);
  EXPECT_EQ(line.rfind("{\"uptime_ms\":22123,\"level\":\"debug\",\"module\":\"sip\",\"unit\":\"phone-5a0d94\","
                       "\"peer\":\"10.190.155.10:5060\",\"message\":\"SIP OUT text=INVITE sip:phone-58732c@",
                       0),
            0U);
  EXPECT_NE(line.find("SIP/2.0\\r\\nVia: SIP/2.0/UDP"), std::string::npos) << "CR LF escaped, text readable";
  EXPECT_EQ(line.find("hex="), std::string::npos);
  EXPECT_EQ(line.back(), '}');
}

TEST(SipTrace, DirectionWordMatchesTheStunFormat) {
  EXPECT_NE(formatTraceLine(record(true, false)).find("\"message\":\"SIP OUT text="), std::string::npos);
  EXPECT_NE(formatTraceLine(record(false, false)).find("\"message\":\"SIP IN text="), std::string::npos);
}

TEST(SipTrace, HexIsTheExactBytesAndReplayable) {
  const std::string line = formatTraceLine(record(false, true));
  const auto at = line.find(" hex=");
  ASSERT_NE(at, std::string::npos);
  const std::string hex = line.substr(at + 5, line.size() - at - 5 - 2);  // up to the closing "}
  EXPECT_EQ(hex, hexEncode(kInvite));
  EXPECT_EQ(hex.size(), std::string(kInvite).size() * 2);
  EXPECT_EQ(hex.substr(0, 16), "494e564954452073");  // "INVITE s"
  // decoding gives the original datagram back
  std::string decoded;
  for (std::size_t i = 0; i + 1 < hex.size(); i += 2) decoded += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
  EXPECT_EQ(decoded, kInvite);
}

TEST(SipTrace, DigestResponseIsMaskedInTheTextButNotInTheHex) {
  const std::string auth =
      "REGISTER sip:x SIP/2.0\r\nAuthorization: Digest username=\"a\", realm=\"r\", response=\"0123abcd\", algorithm=MD5\r\n\r\n";
  EXPECT_EQ(maskDigestResponse(auth),
            "REGISTER sip:x SIP/2.0\r\nAuthorization: Digest username=\"a\", realm=\"r\", response=\"***\", algorithm=MD5\r\n\r\n");
  TraceRecord r = record(true, true);
  r.bytes = auth;
  const std::string line = formatTraceLine(r);
  EXPECT_EQ(line.find("0123abcd"), std::string::npos) << "masked in the text";
  EXPECT_NE(line.find(hexEncode("response=\"0123abcd\"")), std::string::npos) << "exact in the hex (documented)";
}

TEST(SipTrace, MaskHandlesNoResponseUnterminatedAndTwoResponses) {
  EXPECT_EQ(maskDigestResponse("no digest here"), "no digest here");
  EXPECT_EQ(maskDigestResponse("a response=\"x\" b response=\"y\" c"), "a response=\"***\" b response=\"***\" c");
  EXPECT_EQ(maskDigestResponse("Authorization: response=\"abc\r\nNext: 1\r\n"), "Authorization: response=\"***\r\nNext: 1\r\n");
}

TEST(SipTrace, JsonEscapeKeepsTheLineValidWhateverTheBytes) {
  EXPECT_EQ(jsonEscape("a\"b\\c\td"), "a\\\"b\\\\c\\td");
  EXPECT_EQ(jsonEscape(std::string("x\0y", 3)), "x\\u0000y");
  EXPECT_EQ(jsonEscape("caf\xc3\xa9"), "caf\\u00c3\\u00a9");
  EXPECT_EQ(jsonEscape("\x7f"), "\\u007f");
}

TEST(SipTrace, EmptyDatagramStillMakesAValidRecord) {
  TraceRecord r = record(false, true);
  r.bytes = "";
  const std::string line = formatTraceLine(r);
  EXPECT_NE(line.find("SIP IN text= hex="), std::string::npos);
  EXPECT_EQ(line.back(), '}');
}
