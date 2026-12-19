#include "Normalizer.h"
#include "ArtistCache.h"
#include "MiniJson.h"

#include <cstdlib>
#include <filesystem>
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

    // 4. Diacritic stripping and global script preservation.
    ExpectEqual(NormalizeForSearch(L"Beyonc\u00E9").compact,
                L"beyonce", "Accent folding on Beyonce");
    ExpectEqual(NormalizeForSearch(L"AV\u012ACI").compact,
                L"avici", "Macron folding on AVICI");
    ExpectEqual(NormalizeForSearch(L"Bj\u00F6rk").compact,
                L"bjork", "Umlaut folding on Bjork");
    ExpectTrue(NormalizeForSearch(L"\u304C").compact != NormalizeForSearch(L"\u304B").compact,
               "Japanese dakuten preserved (ga != ka)");
    ExpectTrue(ContainsHangul(L"\uBE44\uD2C0\uC988"), "Hangul detection on The Beatles KR name");
    ExpectEqual(NormalizeForSearch(L"\uBE44\uD2C0\uC988").compact,
                L"\uBE44\uD2C0\uC988", "Hangul syllable preserved");

    // 4b. Japanese shinjitai / kyujitai / itaiji <-> Simplified / Traditional Chinese.
    ExpectEqual(NormalizeForSearch(L"\u6CA2\u91CE\u5F18\u4E4B").compact,
                NormalizeForSearch(L"\u6CFD\u91CE\u5F18\u4E4B").compact,
                "Sawano shinjitai matches Simplified");
    ExpectEqual(NormalizeForSearch(L"\u6FA4\u91CE\u5F18\u4E4B").compact,
                NormalizeForSearch(L"\u6CFD\u91CE\u5F18\u4E4B").compact,
                "Sawano kyujitai matches Simplified");
    ExpectEqual(NormalizeForSearch(L"\u4E45\u77F3\u8B72").compact,
                NormalizeForSearch(L"\u4E45\u77F3\u8BA9").compact,
                "Joe Hisaishi shinjitai matches Simplified");
    ExpectEqual(NormalizeForSearch(L"\u685C\u574246").compact,
                NormalizeForSearch(L"\u6A31\u574246").compact,
                "Sakurazaka46 shinjitai matches Simplified");
    ExpectEqual(NormalizeForSearch(L"\u6B05\u574246").compact,
                NormalizeForSearch(L"\u6989\u574246").compact,
                "Keyakizaka46 shinjitai matches Simplified");
    ExpectEqual(NormalizeForSearch(L"\u9AD9\u6A4B\uFA11").compact,
                NormalizeForSearch(L"\u9AD8\u6865\u5D0E").compact,
                "Takahashi/saki variant kanji match Simplified");
    ExpectEqual(NormalizeForSearch(L"\u5927\u585A\u611B").compact,
                NormalizeForSearch(L"\u5927\u51A2\u7231").compact,
                "Ai Otsuka variant kanji match Simplified");
    ExpectEqual(NormalizeForSearch(L"\u69C7\u539F\u656C\u4E4B").compact,
                NormalizeForSearch(L"\u69D9\u539F\u656C\u4E4B").compact,
                "Makihara variant kanji matches Simplified");
    ExpectEqual(NormalizeForSearch(L"\u9ED2").compact,
                NormalizeForSearch(L"\u9ED1").compact,
                "Japanese kuro kanji matches Simplified hei");

    // 5. Multi-region script gating and storefront inference.
    ExpectTrue(NeedsCrossRegionLookup(L"\u30B6\u30FB\u30A6\u30A3\u30FC\u30AF\u30A8\u30F3\u30C9", LookupScriptMode::Auto),
               "Auto lookup includes katakana");
    ExpectTrue(NeedsCrossRegionLookup(L"\uBE44\uD2C0\uC988", LookupScriptMode::Auto),
               "Auto lookup includes Hangul");
    ExpectTrue(NeedsCrossRegionLookup(L"\u0411\u0438\u0442\u043B\u0437", LookupScriptMode::Auto),
               "Auto lookup includes Cyrillic");
    ExpectTrue(!NeedsCrossRegionLookup(L"The Weeknd", LookupScriptMode::Auto),
               "Auto lookup skips pure ASCII");
    ExpectTrue(!NeedsCrossRegionLookup(L"\u9673\u5955\u8FC5", LookupScriptMode::Auto),
               "Auto lookup skips pure Han CJK");
    ExpectTrue(NeedsCrossRegionLookup(L"\u9673\u5955\u8FC5", LookupScriptMode::AllNonAscii),
               "AllNonAscii lookup includes Han CJK");
    ExpectTrue(!NeedsCrossRegionLookup(L"\uBE44\uD2C0\uC988", LookupScriptMode::Katakana),
               "Katakana mode skips Hangul");
    ExpectEqual(InferStorefront(L"\u30A2\u30F4\u30A3\u30FC\u30C1\u30FC", L"auto"),
                L"jp", "Infer jp storefront for katakana");
    ExpectEqual(InferStorefront(L"\uBE44\uD2C0\uC988", L"auto"),
                L"kr", "Infer kr storefront for Hangul");
    ExpectEqual(InferStorefront(L"\u0411\u0438\u0442\u043B\u0437", L"auto"),
                L"ru", "Infer ru storefront for Cyrillic");
    ExpectEqual(InferStorefront(L"\u30A2\u30F4\u30A3\u30FC\u30C1\u30FC", L"KR"),
                L"kr", "Explicit storefront overrides inference");
    ExpectEqual(SanitizeStorefront(L"jp!"),
                L"auto", "Invalid storefront falls back to auto");

    // 6. Collaboration artist splitting.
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

    // 5. MiniJson Unicode escape & ArtistCache round-trip.
    json::Value parsed;
    const bool parsedOk = json::Parse(
        R"({"results":[{"artistId":479756766,"artistName":"\u30b6\u30fb\u30a6\u30a3\u30fc\u30af\u30a8\u30f3\u30c9"}]})",
        parsed);
    ExpectTrue(parsedOk && parsed.IsObject(), "MiniJson parses iTunes-style response");
    const auto* arr = parsed.Get("results");
    ExpectTrue(arr && arr->IsArray() && !std::get<json::Array>(arr->data).empty(),
               "MiniJson results array present");
    if (arr && arr->IsArray() && !std::get<json::Array>(arr->data).empty()) {
        const auto& first = std::get<json::Array>(arr->data)[0];
        ExpectEqual(Utf8ToWide(first.Get("artistName")->AsString()),
                    L"\u30B6\u30FB\u30A6\u30A3\u30FC\u30AF\u30A8\u30F3\u30C9",
                    "MiniJson decodes katakana \\uXXXX escapes");
        ExpectTrue(first.Get("artistId")->AsInt64() == 479756766,
                   "MiniJson parses artistId");
    }

    const auto tempCache = std::filesystem::temp_directory_path() / L"ambs_test_cache.json";
    ArtistCache cache;
    cache.Set(L"\u30B6\u30FB\u30A6\u30A3\u30FC\u30AF\u30A8\u30F3\u30C9", L"The Weeknd", 479756766, 1700000000);
    cache.Set(L"\u30C6\u30B9\u30C8", L"", 0, 1700000000);
    ExpectTrue(cache.Save(tempCache), "ArtistCache save");
    ArtistCache reloaded;
    ExpectTrue(reloaded.Load(tempCache), "ArtistCache load");
    ExpectEqual(reloaded.GetOriginal(L"\u30B6\u30FB\u30A6\u30A3\u30FC\u30AF\u30A8\u30F3\u30C9"),
                L"The Weeknd", "ArtistCache round-trip mapping");
    ExpectTrue(reloaded.HasFreshEntry(L"\u30C6\u30B9\u30C8", 1700000100),
               "ArtistCache negative TTL fresh");
    ExpectTrue(!reloaded.HasFreshEntry(L"\u30C6\u30B9\u30C8", 1700000000 + 31LL * 24 * 3600),
               "ArtistCache negative TTL expired");
    std::error_code ec;
    std::filesystem::remove(tempCache, ec);

    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All Normalizer tests passed.\n";
    return EXIT_SUCCESS;
}
