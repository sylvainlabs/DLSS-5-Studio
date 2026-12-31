#pragma once
#include <string_view>

namespace studio {

// Saved files start with a tag such as "STUDIO_PRESET_LIBRARY". Files written before the
// application was renamed carry another first word, so only what follows it is compared.
template <class Char>
constexpr bool sameFormatTag(std::basic_string_view<Char> read, std::basic_string_view<Char> expected) {
    const auto a = read.find(Char('_')), b = expected.find(Char('_'));
    return a != read.npos && a > 0 && b != expected.npos && read.substr(a) == expected.substr(b);
}
inline bool formatTag(std::string_view read, std::string_view expected) { return sameFormatTag<char>(read, expected); }
inline bool formatTag(std::wstring_view read, std::wstring_view expected) { return sameFormatTag<wchar_t>(read, expected); }

}
