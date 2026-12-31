#pragma once

// Session descriptions reach the log so a refused offer can be compared with one that
// connects. Logs are shared in public bug reports: the ICE password, certificate
// fingerprint, SRTP keys and network addresses are masked, the rest is kept as sent.

#include <regex>
#include <string>
#include <string_view>

namespace studio::xbox {

inline std::string redactSdp(std::string_view sdp) {
    constexpr std::string_view secrets[] = {"a=ice-ufrag:", "a=ice-pwd:", "a=fingerprint:", "a=crypto:", "a=candidate:",
                                            "a=rtcp:", "a=identity:", "a=remote-candidates:"};
    std::string out;
    out.reserve(sdp.size());
    while (!sdp.empty()) {
        const size_t end = sdp.find('\n');
        std::string_view line = sdp.substr(0, end);
        sdp.remove_prefix(end == std::string_view::npos ? sdp.size() : end + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        std::string_view kept = line;
        bool masked = false;
        for (const auto prefix : secrets)
            if (line.starts_with(prefix)) { kept = prefix; masked = true; break; }
        // "c=IN IP4 <address>" and "o=<user> <id> <version> IN IP4 <address>"
        if (!masked && (line.starts_with("c=") || line.starts_with("o="))) {
            const size_t address = line.rfind(' ');
            kept = address == std::string_view::npos ? line.substr(0, 2) : line.substr(0, address + 1);
            masked = true;
        }
        out += kept;
        if (masked) out += "<redacted>";
        out += '\n';
    }
    return out;
}

// Free text from a library or the player page: masks the values of SDP secrets and anything
// shaped like an IP address, and cuts long messages.
inline std::string redactAddresses(std::string text) {
    static const std::regex secrets(R"((ice-ufrag|ice-pwd|fingerprint|crypto|ufrag|candidate|authorization|bearer|[a-z_]*token)([":=\s]+)[^\r\n]*)",
                                    std::regex::icase | std::regex::optimize);
    static const std::regex ipv4(R"(\b\d{1,3}(?:\.\d{1,3}){3}\b)", std::regex::optimize);
    static const std::regex ipv6(R"([0-9a-f]{0,4}(?::[0-9a-f]{0,4}){3,7})", std::regex::icase | std::regex::optimize);
    if (text.size() > 2000) { text.resize(2000); text += "..."; }
    text = std::regex_replace(text, secrets, "$1$2<redacted>");
    text = std::regex_replace(text, ipv4, "<address>");
    return std::regex_replace(text, ipv6, "<address>");
}

} // namespace studio::xbox
