#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace ambs {

struct NormalizedText final {
    std::wstring folded;   // Halfwidth, lowercase, Simplified Chinese, Hiragana, collapsed spaces.
    std::wstring compact;  // Same as folded with whitespace and separators stripped.
};

std::wstring ToSimplifiedChinese(std::wstring_view input);
std::wstring ToHiragana(std::wstring_view input);
std::wstring ToHalfwidthLower(std::wstring_view input);
NormalizedText NormalizeForSearch(std::wstring_view raw);
bool ContainsKatakana(std::wstring_view input) noexcept;
std::vector<std::wstring> SplitArtistNames(std::wstring_view artist);

} // namespace ambs
