#include "studio/xbox/SdpRedaction.h"

#include <cstdio>

int main() {
    using studio::xbox::redactSdp;
    int failures = 0;
    const auto check = [&](bool ok, const char* what) { if (!ok) { std::printf("FAIL %s\n", what); ++failures; } };
    const std::string sdp = "v=0\r\no=- 123 2 IN IP4 192.168.1.20\r\ns=-\r\nm=video 9 UDP/TLS/RTP/SAVPF 96\r\nc=IN IP4 203.0.113.7\r\n"
        "a=ice-ufrag:UFRAG\r\na=ice-pwd:SECRETPWD\r\na=fingerprint:sha-256 AA:BB\r\na=candidate:1 1 UDP 1 192.168.1.20 9002 typ host\r\n"
        "a=rtcp:9 IN IP4 203.0.113.7\r\na=crypto:1 AES inline:KEY\r\na=rtpmap:96 H264/90000\r\na=fmtp:96 packetization-mode=1";
    const std::string out = redactSdp(sdp);
    for (const char* secret : {"UFRAG", "SECRETPWD", "AA:BB", "192.168.1.20", "203.0.113.7", "KEY"})
        check(out.find(secret) == std::string::npos, secret);
    for (const char* kept : {"v=0\n", "o=- 123 2 IN IP4 <redacted>\n", "m=video 9 UDP/TLS/RTP/SAVPF 96\n", "a=ice-pwd:<redacted>\n",
                             "a=rtpmap:96 H264/90000\n", "a=fmtp:96 packetization-mode=1\n"})
        check(out.find(kept) != std::string::npos, kept);
    check(redactSdp("").empty(), "empty");
    check(redactSdp("c=").find("<redacted>") != std::string::npos, "short line");
    if (!failures) std::puts("xbox sdp redaction: OK");
    return failures != 0;
}
