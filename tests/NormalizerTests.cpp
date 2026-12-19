#include "Normalizer.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void ExpectEqual(const std::wstring& actual, const std::wstring& expected, const char* label) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << label << " actual=[";
        for (wchar_t ch : actual) std::cerr << std::hex << static_cast<unsigned>(ch) << " ";
        std::cerr << "] expected=[";
        for (wchar_t ch : expected) std::cerr << std::hex << static_cast<unsigned>(ch) << " ";
        std::cerr << "]" << std::dec << "\n";
        ++g_failures;
    } else {
        std::cout << "[PASS] " << label << "\n";
    }
}

void ExpectTrue(bool condition, const char* label) {
    if (!condition) {
        std::cerr << "[FAIL] " << label << "\n";
        ++g_failures;
    } else {
        std::cout << "[PASS] " << label << "\n";
    }
}

} // namespace

int main() {
    using namespace ambs;

    // 1. Simplified / Traditional Chinese equivalence.
    ExpectEqual(NormalizeForSearch(L"\u9673\u5955\u8FC5").compact,
                NormalizeForSearch(L"\u9648\u5955\u8FC5").compact,
                "Eason Traditional/Simplified match");
    ExpectEqual(NormalizeForSearch(L"\u5468\u5091\u502B").compact,
                NormalizeForSearch(L"\u5468\u6770\u4F26").compact,
                "Jay Chou Traditional/Simplified match");

    // 2. Fullwidth, casing, leading "the ", and punctuation stripping.
    ExpectEqual(NormalizeForSearch(L"\uFF34\uFF48\uFF45\u3000\uFF37\uFF45\uFF45\uFF4B\uFF4E\uFF44").compact,
                NormalizeForSearch(L"weeknd").compact,
                "Fullwidth 'The Weeknd' matches 'weeknd'");
    ExpectEqual(NormalizeForSearch(L"The Weeknd").compact,
                NormalizeForSearch(L"weeknd").compact,
                "Leading 'The ' stripped");

    // 3. Katakana / Hiragana / middle-dot equivalence.
    ExpectTrue(ContainsKatakana(L"\u30B6\u30FB\u30A6\u30A3\u30FC\u30AF\u30A8\u30F3\u30C9"),
               "Katakana detection on The Weeknd JP name");
    ExpectTrue(!ContainsKatakana(L"The Weeknd"), "No katakana in ASCII artist");
    ExpectEqual(NormalizeForSearch(L"\u30B6\u30FB\u30A6\u30A3\u30FC\u30AF\u30A8\u30F3\u30C9").compact,
                NormalizeForSearch(L"\u3056\u3046\u3043\u30FC\u304F\u3048\u3093\u3069").compact,
                "Katakana matches Hiragana");

    // 4. Collaboration artist splitting.
    const auto split1 = SplitArtistNames(
        L"\u30B6\u30FB\u30A6\u30A3\u30FC\u30AF\u30A8\u30F3\u30C9 & \u30A2\u30EA\u30A2\u30CA\u30FB\u30B0\u30E9\u30F3\u30C7");
    ExpectTrue(split1.size() == 2 &&
                   split1[0] == L"\u30B6\u30FB\u30A6\u30A3\u30FC\u30AF\u30A8\u30F3\u30C9" &&
                   split1[1] == L"\u30A2\u30EA\u30A2\u30CA\u30FB\u30B0\u30E9\u30F3\u30C7",
               "Split on ampersand");

    const auto split2 = SplitArtistNames(L"Artist A feat. Artist B, Artist C");
    ExpectTrue(split2.size() == 3 &&
                   split2[0] == L"Artist A" &&
                   split2[1] == L"Artist B" &&
                   split2[2] == L"Artist C",
               "Split on feat. and comma");

    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All Normalizer tests passed.\n";
    return EXIT_SUCCESS;
}
