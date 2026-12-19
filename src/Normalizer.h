#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace ambs {

struct NormalizedText final {
    std::wstring folded;   // Halfwidth, lowercase, accent-stripped, Simplified Chinese, Hiragana, collapsed spaces.
    std::wstring compact;  // Same as folded with whitespace and separators stripped.
};

enum class LookupScriptMode {
    Auto,         // Katakana, Hangul, Cyrillic, Thai, Greek, Arabic, Hebrew (skips pure ASCII & Han CJK).
    Katakana,     // Katakana only.
    AllNonAscii,  // Any non-ASCII character.
};

std::wstring ToSimplifiedChinese(std::wstring_view input);
std::wstring ToHiragana(std::wstring_view input);
std::wstring ToHalfwidthLower(std::wstring_view input);
std::wstring StripDiacritics(std::wstring_view input);
NormalizedText NormalizeForSearch(std::wstring_view raw);

bool ContainsKatakana(std::wstring_view input) noexcept;
bool ContainsHangul(std::wstring_view input) noexcept;
bool ContainsCyrillic(std::wstring_view input) noexcept;
bool ContainsThai(std::wstring_view input) noexcept;
bool ContainsGreek(std::wstring_view input) noexcept;
bool ContainsArabic(std::wstring_view input) noexcept;
bool ContainsHebrew(std::wstring_view input) noexcept;
bool ContainsNonAscii(std::wstring_view input) noexcept;

bool NeedsCrossRegionLookup(std::wstring_view artist, LookupScriptMode mode = LookupScriptMode::Auto) noexcept;
std::wstring SanitizeStorefront(std::wstring_view raw);
std::wstring InferStorefront(std::wstring_view artist, std::wstring_view configuredStorefront = L"auto");
LookupScriptMode ParseLookupScriptMode(std::wstring_view raw) noexcept;

std::vector<std::wstring> SplitArtistNames(std::wstring_view artist);

} // namespace ambs
