#include "Normalizer.h"
#include "JapaneseKanjiMap.h"

#include <windows.h>
#include <winnls.h>

#include <algorithm>
#include <cwctype>

namespace ambs {
namespace {

std::wstring MapString(LPCWSTR locale, DWORD flags, std::wstring_view input) {
    if (input.empty()) return {};
    const int srcLen = static_cast<int>(input.size());
    const int needed = LCMapStringEx(locale, flags, input.data(), srcLen, nullptr, 0, nullptr, nullptr, 0);
    if (needed <= 0) return std::wstring(input);
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    const int written = LCMapStringEx(locale, flags, input.data(), srcLen, out.data(), needed, nullptr, nullptr, 0);
    if (written <= 0) return std::wstring(input);
    out.resize(static_cast<std::size_t>(written));
    return out;
}

bool IsSeparatorChar(wchar_t ch) noexcept {
    if (std::iswspace(ch)) return true;
    switch (ch) {
    case L'\u30FB': // Katakana middle dot ・
    case L'\uFF65': // Halfwidth katakana middle dot ･
    case L'\u00B7': // Middle dot ·
    case L'\u3000': // Ideographic space
    case L'-':
    case L'\u2010':
    case L'\u2013':
    case L'\u2014':
    case L'\uFF0D':
    case L'_':
    case L'\'':
    case L'\u2019':
    case L'"':
    case L'\u201C':
    case L'\u201D':
    case L'.':
    case L',':
    case L'/':
    case L'\\':
    case L'(':
    case L')':
    case L'[':
    case L']':
    case L'!':
    case L'?':
    case L':':
    case L';':
        return true;
    default:
        return false;
    }
}

void TrimInPlace(std::wstring& text) {
    const auto isSpace = [](wchar_t ch) { return std::iswspace(ch) != 0 || ch == L'\u3000'; };
    while (!text.empty() && isSpace(text.front())) text.erase(text.begin());
    while (!text.empty() && isSpace(text.back())) text.pop_back();
}

bool EqualsIgnoreCaseAscii(std::wstring_view a, std::wstring_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    }
    return true;
}

bool IsDelimiterToken(std::wstring_view text, std::size_t pos, std::size_t& advance) noexcept {
    const auto remaining = text.substr(pos);
    constexpr std::wstring_view kTokens[] = {
        L" featuring ",
        L" feat. ",
        L" feat ",
        L" ft. ",
        L" ft ",
        L" with ",
        L" & ",
        L" x ",
        L" \u00D7 ", // ×
    };
    for (const auto token : kTokens) {
        if (remaining.size() >= token.size() &&
            EqualsIgnoreCaseAscii(remaining.substr(0, token.size()), token)) {
            advance = token.size();
            return true;
        }
    }
    const wchar_t ch = text[pos];
    if (ch == L',' || ch == L'\u3001' || ch == L'\uFF0C' || ch == L';' || ch == L'\u00D7') {
        advance = 1;
        return true;
    }
    return false;
}

} // namespace

std::wstring ToSimplifiedChinese(std::wstring_view input) {
    return MapString(L"zh-CN", LCMAP_SIMPLIFIED_CHINESE, detail::NormalizeJapaneseKanji(input));
}

std::wstring ToHiragana(std::wstring_view input) {
    // Convert fullwidth katakana deterministically so matching does not depend on
    // whether optional Japanese NLS tables are installed on the host OS.
    std::wstring mapped = MapString(L"ja-JP", LCMAP_HIRAGANA, input);
    for (wchar_t& ch : mapped) {
        if (ch >= 0x30A1 && ch <= 0x30F6) {
            ch = static_cast<wchar_t>(ch - 0x60);
        } else if (ch == 0x30FD) {
            ch = 0x309D;
        } else if (ch == 0x30FE) {
            ch = 0x309E;
        }
    }
    return mapped;
}

std::wstring ToHalfwidthLower(std::wstring_view input) {
    return MapString(LOCALE_NAME_INVARIANT, LCMAP_HALFWIDTH | LCMAP_LOWERCASE, input);
}

bool IsLatinCombiningMark(wchar_t ch) noexcept {
    return (ch >= 0x0300 && ch <= 0x036F) ||
           (ch >= 0x1AB0 && ch <= 0x1AFF) ||
           (ch >= 0x1DC0 && ch <= 0x1DFF) ||
           (ch >= 0x20D0 && ch <= 0x20FF) ||
           (ch >= 0xFE20 && ch <= 0xFE2F);
}

std::wstring NormalizeUnicodeForm(NORM_FORM form, std::wstring_view input) {
    if (input.empty()) return {};
    const int srcLen = static_cast<int>(input.size());
    int cap = NormalizeString(form, input.data(), srcLen, nullptr, 0);
    if (cap <= 0) return std::wstring(input);
    std::wstring out(static_cast<std::size_t>(cap), L'\0');
    int written = NormalizeString(form, input.data(), srcLen, out.data(), cap);
    if (written <= 0 && GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        cap = cap * 2;
        out.assign(static_cast<std::size_t>(cap), L'\0');
        written = NormalizeString(form, input.data(), srcLen, out.data(), cap);
    }
    if (written <= 0) return std::wstring(input);
    out.resize(static_cast<std::size_t>(written));
    return out;
}

std::wstring StripDiacritics(std::wstring_view input) {
    if (input.empty()) return {};
    // Decompose, drop only Latin/general combining diacritics (preserving kana
    // dakuten U+3099/U+309A and Hangul syllables), then recompose cleanly.
    const std::wstring nfd = NormalizeUnicodeForm(NormalizationD, input);
    std::wstring stripped;
    stripped.reserve(nfd.size());
    for (wchar_t ch : nfd) {
        if (!IsLatinCombiningMark(ch)) stripped.push_back(ch);
    }
    return NormalizeUnicodeForm(NormalizationC, stripped);
}

NormalizedText NormalizeForSearch(std::wstring_view raw) {
    NormalizedText out;
    if (raw.empty()) return out;
    // Normalize kana before LCMAP_HALFWIDTH so fullwidth katakana does not
    // become halfwidth katakana before hiragana folding.
    std::wstring step = ToHiragana(raw);
    step = ToHalfwidthLower(step);
    step = StripDiacritics(step);
    step = ToSimplifiedChinese(step);

    std::wstring folded;
    folded.reserve(step.size());
    bool prevSpace = true;
    for (wchar_t ch : step) {
        if (ch == L'\u30FB' || ch == L'\uFF65' || ch == L'\u00B7' || ch == L'\u3000' || std::iswspace(ch)) {
            if (!prevSpace) {
                folded.push_back(L' ');
                prevSpace = true;
            }
            continue;
        }
        folded.push_back(ch);
        prevSpace = false;
    }
    if (!folded.empty() && folded.back() == L' ') folded.pop_back();
    if (folded.rfind(L"the ", 0) == 0 && folded.size() > 4) {
        folded.erase(0, 4);
    }

    std::wstring compact;
    compact.reserve(folded.size());
    for (wchar_t ch : folded) {
        if (!IsSeparatorChar(ch)) compact.push_back(ch);
    }
    out.folded = std::move(folded);
    out.compact = std::move(compact);
    return out;
}

bool ContainsKatakana(std::wstring_view input) noexcept {
    for (wchar_t ch : input) {
        if ((ch >= 0x30A0 && ch <= 0x30FF) || (ch >= 0xFF66 && ch <= 0xFF9F)) {
            return true;
        }
    }
    return false;
}

bool ContainsHangul(std::wstring_view input) noexcept {
    for (wchar_t ch : input) {
        if ((ch >= 0xAC00 && ch <= 0xD7AF) ||
            (ch >= 0x1100 && ch <= 0x11FF) ||
            (ch >= 0x3130 && ch <= 0x318F)) {
            return true;
        }
    }
    return false;
}

bool ContainsCyrillic(std::wstring_view input) noexcept {
    for (wchar_t ch : input) {
        if (ch >= 0x0400 && ch <= 0x04FF) return true;
    }
    return false;
}

bool ContainsThai(std::wstring_view input) noexcept {
    for (wchar_t ch : input) {
        if (ch >= 0x0E00 && ch <= 0x0E7F) return true;
    }
    return false;
}

bool ContainsGreek(std::wstring_view input) noexcept {
    for (wchar_t ch : input) {
        if (ch >= 0x0370 && ch <= 0x03FF) return true;
    }
    return false;
}

bool ContainsArabic(std::wstring_view input) noexcept {
    for (wchar_t ch : input) {
        if (ch >= 0x0600 && ch <= 0x06FF) return true;
    }
    return false;
}

bool ContainsHebrew(std::wstring_view input) noexcept {
    for (wchar_t ch : input) {
        if (ch >= 0x0590 && ch <= 0x05FF) return true;
    }
    return false;
}

bool ContainsNonAscii(std::wstring_view input) noexcept {
    for (wchar_t ch : input) {
        if (static_cast<unsigned int>(ch) > 0x7Fu) return true;
    }
    return false;
}

bool NeedsCrossRegionLookup(std::wstring_view artist, LookupScriptMode mode) noexcept {
    if (artist.empty()) return false;
    switch (mode) {
    case LookupScriptMode::Katakana:
        return ContainsKatakana(artist);
    case LookupScriptMode::AllNonAscii:
        return ContainsNonAscii(artist);
    case LookupScriptMode::Auto:
    default:
        return ContainsKatakana(artist) || ContainsHangul(artist) ||
               ContainsCyrillic(artist) || ContainsThai(artist) ||
               ContainsGreek(artist) || ContainsArabic(artist) ||
               ContainsHebrew(artist);
    }
}

std::wstring SanitizeStorefront(std::wstring_view raw) {
    std::wstring trimmed(raw);
    TrimInPlace(trimmed);
    for (wchar_t& ch : trimmed) ch = static_cast<wchar_t>(std::towlower(ch));
    if (trimmed.empty() || trimmed == L"auto") return L"auto";
    if (trimmed.size() == 2 &&
        trimmed[0] >= L'a' && trimmed[0] <= L'z' &&
        trimmed[1] >= L'a' && trimmed[1] <= L'z') {
        return trimmed;
    }
    return L"auto";
}

std::wstring InferStorefront(std::wstring_view artist, std::wstring_view configuredStorefront) {
    const std::wstring clean = SanitizeStorefront(configuredStorefront);
    if (clean != L"auto") return clean;
    if (ContainsKatakana(artist)) return L"jp";
    if (ContainsHangul(artist)) return L"kr";
    if (ContainsCyrillic(artist)) return L"ru";
    if (ContainsThai(artist)) return L"th";
    if (ContainsHebrew(artist)) return L"il";
    if (ContainsGreek(artist)) return L"gr";
    if (ContainsArabic(artist)) return L"sa";
    return L"us";
}

LookupScriptMode ParseLookupScriptMode(std::wstring_view raw) noexcept {
    std::wstring lower(raw);
    TrimInPlace(lower);
    for (wchar_t& ch : lower) ch = static_cast<wchar_t>(std::towlower(ch));
    if (lower == L"katakana") return LookupScriptMode::Katakana;
    if (lower == L"all_non_ascii" || lower == L"all") return LookupScriptMode::AllNonAscii;
    return LookupScriptMode::Auto;
}

std::vector<std::wstring> SplitArtistNames(std::wstring_view artist) {
    std::vector<std::wstring> parts;
    std::wstring current;
    for (std::size_t i = 0; i < artist.size();) {
        std::size_t advance = 0;
        if (IsDelimiterToken(artist, i, advance)) {
            TrimInPlace(current);
            if (!current.empty()) {
                parts.push_back(std::move(current));
                current.clear();
            }
            i += advance;
            continue;
        }
        current.push_back(artist[i]);
        ++i;
    }
    TrimInPlace(current);
    if (!current.empty()) parts.push_back(std::move(current));
    return parts;
}

} // namespace ambs
