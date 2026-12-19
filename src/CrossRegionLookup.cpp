#include "CrossRegionLookup.h"
#include "MiniJson.h"
#include "Normalizer.h"

#include <windows.h>
#include <winhttp.h>

#include <chrono>
#include <ctime>
#include <string>

namespace ambs {
namespace {

std::int64_t NowUnix() {
    return static_cast<std::int64_t>(std::time(nullptr));
}

bool IsAllAsciiDigits(std::wstring_view s) {
    if (s.empty()) return false;
    for (wchar_t c : s) {
        if (c < L'0' || c > L'9') return false;
    }
    return true;
}

std::wstring UrlEncodeUtf8(std::wstring_view text) {
    const std::string utf8 = WideToUtf8(text);
    std::wstring out;
    out.reserve(utf8.size() * 3);
    static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
    for (unsigned char c : utf8) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<wchar_t>(c));
        } else {
            out.push_back(L'%');
            out.push_back(kHex[(c >> 4) & 0xF]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

bool HttpsGetItunes(const std::wstring& pathAndQuery, std::string& responseBody) {
    responseBody.clear();
    HINTERNET session = WinHttpOpen(L"AMBetterSearch/0.2",
                                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return false;
    WinHttpSetTimeouts(session, 5000, 5000, 5000, 8000);

    HINTERNET connect = WinHttpConnect(session, L"itunes.apple.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connect) {
        WinHttpCloseHandle(session);
        return false;
    }
    HINTERNET request = WinHttpOpenRequest(connect, L"GET", pathAndQuery.c_str(),
                                           nullptr, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    bool ok = false;
    if (request &&
        WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(request, nullptr)) {
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                                WINHTTP_NO_HEADER_INDEX) &&
            status == 200) {
            constexpr std::size_t kMaxBytes = 512u * 1024u;
            for (;;) {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(request, &avail)) break;
                if (avail == 0) { ok = true; break; }
                if (responseBody.size() + avail > kMaxBytes) break;
                const std::size_t prev = responseBody.size();
                responseBody.resize(prev + avail);
                DWORD read = 0;
                if (!WinHttpReadData(request, responseBody.data() + prev, avail, &read)) break;
                responseBody.resize(prev + read);
            }
        }
    }
    if (request) WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return ok && !responseBody.empty();
}

} // namespace

CrossRegionLookup::CrossRegionLookup(ArtistCache& cache, std::filesystem::path cachePath,
                                     bool enabled, LogFn logFn, UpdatedFn onUpdated)
    : cache_(cache),
      cachePath_(std::move(cachePath)),
      enabled_(enabled),
      log_(std::move(logFn)),
      onUpdated_(std::move(onUpdated)) {
    if (enabled_) {
        worker_ = std::thread([this] { WorkerLoop(); });
    }
}

CrossRegionLookup::~CrossRegionLookup() {
    Stop();
}

void CrossRegionLookup::Stop() {
    stop_.store(true);
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void CrossRegionLookup::Enqueue(const std::wstring& jpArtistName, const std::wstring& optionalArtistId) {
    if (!enabled_ || stop_.load() || jpArtistName.empty()) return;
    if (!ContainsKatakana(jpArtistName)) return;
    if (cache_.HasFreshEntry(jpArtistName, NowUnix())) return;
    {
        std::lock_guard lock(mutex_);
        if (!seen_.insert(jpArtistName).second) return;
        queue_.emplace_back(jpArtistName, optionalArtistId);
    }
    cv_.notify_one();
}

bool CrossRegionLookup::ResolveArtist(const std::wstring& jpArtistName,
                                      const std::wstring& optionalArtistId,
                                      std::wstring& outOriginal,
                                      std::uint64_t& outArtistId) {
    outOriginal.clear();
    outArtistId = 0;

    // 1. If we already have a verified numeric Apple Music artist adamId, skip JP search.
    std::uint64_t artistId = 0;
    if (IsAllAsciiDigits(optionalArtistId)) {
        try { artistId = std::stoull(optionalArtistId); } catch (...) { artistId = 0; }
    }

    // 2. Otherwise search JP storefront and require exact normalized artistName match.
    if (artistId == 0) {
        std::string jpBody;
        const std::wstring jpPath = L"/search?term=" + UrlEncodeUtf8(jpArtistName) +
                                    L"&country=jp&entity=musicArtist&limit=5";
        if (!HttpsGetItunes(jpPath, jpBody)) return false;
        json::Value jpRoot;
        if (!json::Parse(jpBody, jpRoot)) return false;
        const auto* results = jpRoot.Get("results");
        if (!results || !results->IsArray()) return false;
        const auto wantCompact = NormalizeForSearch(jpArtistName).compact;
        for (const auto& item : std::get<json::Array>(results->data)) {
            if (!item.IsObject()) continue;
            const auto* nameVal = item.Get("artistName");
            const auto* idVal = item.Get("artistId");
            if (!nameVal || !idVal) continue;
            const auto candName = Utf8ToWide(nameVal->AsString());
            if (NormalizeForSearch(candName).compact == wantCompact) {
                artistId = static_cast<std::uint64_t>(idVal->AsInt64());
                break;
            }
        }
    }
    if (artistId == 0) return true; // Completed lookup cleanly, no match (cache negatively).

    // 3. Look up the same artistId on the US storefront for the canonical original name.
    Sleep(300);
    std::string usBody;
    const std::wstring usPath = L"/lookup?id=" + std::to_wstring(artistId) + L"&country=us";
    if (!HttpsGetItunes(usPath, usBody)) return false;
    json::Value usRoot;
    if (!json::Parse(usBody, usRoot)) return false;
    const auto* usResults = usRoot.Get("results");
    if (!usResults || !usResults->IsArray()) return true;
    const auto& arr = std::get<json::Array>(usResults->data);
    if (arr.empty() || !arr[0].IsObject()) return true;
    if (const auto* origVal = arr[0].Get("artistName")) {
        const auto orig = Utf8ToWide(origVal->AsString());
        if (!orig.empty()) {
            outArtistId = artistId;
            if (NormalizeForSearch(orig).compact != NormalizeForSearch(jpArtistName).compact) {
                outOriginal = orig;
            }
        }
    }
    return true;
}

void CrossRegionLookup::WorkerLoop() {
    while (!stop_.load()) {
        std::pair<std::wstring, std::wstring> job;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return stop_.load() || !queue_.empty(); });
            if (stop_.load()) break;
            job = std::move(queue_.front());
            queue_.pop_front();
        }
        if (cache_.HasFreshEntry(job.first, NowUnix())) continue;

        std::wstring orig;
        std::uint64_t id = 0;
        const bool completed = ResolveArtist(job.first, job.second, orig, id);
        if (completed) {
            cache_.Set(job.first, orig, id, NowUnix());
            cache_.Save(cachePath_);
            if (!orig.empty()) {
                if (log_) {
                    log_(L"lookup resolved \"" + job.first + L"\" -> \"" + orig +
                         L"\" (id=" + std::to_wstring(id) + L")");
                }
                if (onUpdated_) onUpdated_(job.first, orig);
            } else if (log_) {
                log_(L"lookup no alias for \"" + job.first + L"\" (id=" + std::to_wstring(id) + L")");
            }
        } else if (log_) {
            log_(L"lookup transient network error for \"" + job.first + L"\"");
        }
        // Soft rate-limit: ~1 artist/second.
        for (int i = 0; i < 10 && !stop_.load(); ++i) Sleep(100);
    }
}

} // namespace ambs
