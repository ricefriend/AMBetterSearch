#include "CrossRegionLookup.h"
#include "MiniJson.h"
#include "Normalizer.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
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

bool HttpsGetItunes(const std::wstring& pathAndQuery, std::string& responseBody, DWORD& outStatus) {
    responseBody.clear();
    outStatus = 0;
    HINTERNET session = WinHttpOpen(L"AMBetterSearch/0.3",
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
                                WINHTTP_NO_HEADER_INDEX)) {
            outStatus = status;
            if (status == 200) {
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
    }
    if (request) WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return ok && !responseBody.empty();
}

} // namespace

CrossRegionLookup::CrossRegionLookup(ArtistCache& cache, std::filesystem::path cachePath,
                                     LookupConfig config, LogFn logFn, UpdatedFn onUpdated)
    : cache_(cache),
      cachePath_(std::move(cachePath)),
      config_(std::move(config)),
      log_(std::move(logFn)),
      onUpdated_(std::move(onUpdated)) {
    config_.storefront = SanitizeStorefront(config_.storefront);
    config_.intervalMs = std::clamp(config_.intervalMs, 1500, 60000);
    if (config_.enabled) {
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

void CrossRegionLookup::Enqueue(const std::wstring& jpArtistName, const std::wstring& optionalArtistId, int frequency) {
    if (!config_.enabled || stop_.load() || jpArtistName.empty()) return;
    if (!NeedsCrossRegionLookup(jpArtistName, config_.scriptMode)) return;
    if (cache_.HasFreshEntry(jpArtistName, NowUnix())) return;
    {
        std::lock_guard lock(mutex_);
        if (!seen_.insert(jpArtistName).second) return;
        queue_.push_back(LookupJob{jpArtistName, optionalArtistId, frequency, 0});
        ++totalJobs_;
    }
    cv_.notify_one();
}

void CrossRegionLookup::EnqueueBatch(std::vector<LookupJob> jobs) {
    if (!config_.enabled || stop_.load() || jobs.empty()) return;
    std::sort(jobs.begin(), jobs.end(), [](const LookupJob& a, const LookupJob& b) {
        return a.frequency > b.frequency;
    });
    const auto now = NowUnix();
    bool added = false;
    {
        std::lock_guard lock(mutex_);
        for (auto& job : jobs) {
            if (job.jpArtistName.empty() || !NeedsCrossRegionLookup(job.jpArtistName, config_.scriptMode)) continue;
            if (cache_.HasFreshEntry(job.jpArtistName, now)) continue;
            if (!seen_.insert(job.jpArtistName).second) continue;
            queue_.push_back(std::move(job));
            ++totalJobs_;
            added = true;
        }
        if (added) {
            std::stable_sort(queue_.begin(), queue_.end(), [](const LookupJob& a, const LookupJob& b) {
                return a.frequency > b.frequency;
            });
        }
    }
    if (added) cv_.notify_one();
}

LookupProgress CrossRegionLookup::GetProgress() {
    std::lock_guard lock(mutex_);
    LookupProgress p;
    p.done = doneJobs_;
    p.total = totalJobs_;
    p.pending = queue_.size() + (inFlight_ ? 1 : 0);
    p.rateLimited = rateLimited_;
    p.enabled = config_.enabled;
    return p;
}

CrossRegionLookup::LookupStatus CrossRegionLookup::ResolveArtist(const std::wstring& jpArtistName,
                                                                 const std::wstring& optionalArtistId,
                                                                 std::wstring& outOriginal,
                                                                 std::uint64_t& outArtistId,
                                                                 std::uint32_t& outHttpStatus) {
    outOriginal.clear();
    outArtistId = 0;
    outHttpStatus = 0;

    std::uint64_t numericId = 0;
    if (IsAllAsciiDigits(optionalArtistId)) {
        try { numericId = std::stoull(optionalArtistId); } catch (...) { numericId = 0; }
    }

    // Single-request resolution:
    // - Numeric artistId -> US /lookup?id=<id>&country=us
    // - Otherwise -> storefront /search?term=<artist>&country=<sf>&entity=musicArtist&limit=3
    //   Apple's public iTunes Search API returns canonical original names (e.g.
    //   "The Weeknd", "The Beatles", "陶喆", "張國榮", "sakanaction") at results[0].
    std::wstring path;
    if (numericId != 0) {
        path = L"/lookup?id=" + std::to_wstring(numericId) + L"&country=us";
    } else {
        const std::wstring sf = InferStorefront(jpArtistName, config_.storefront);
        path = L"/search?term=" + UrlEncodeUtf8(jpArtistName) +
               L"&country=" + sf + L"&entity=musicArtist&limit=3";
    }

    std::string body;
    DWORD httpStatus = 0;
    if (!HttpsGetItunes(path, body, httpStatus)) {
        outHttpStatus = static_cast<std::uint32_t>(httpStatus);
        if (outHttpStatus == 403 || outHttpStatus == 429) return LookupStatus::RateLimited;
        return LookupStatus::Error;
    }
    outHttpStatus = static_cast<std::uint32_t>(httpStatus);

    json::Value root;
    if (!json::Parse(body, root)) return LookupStatus::Error;
    const auto* results = root.Get("results");
    if (!results || !results->IsArray()) return LookupStatus::NotFound;
    const auto& arr = std::get<json::Array>(results->data);
    if (arr.empty() || !arr[0].IsObject()) return LookupStatus::NotFound;

    const auto& first = arr[0];
    const auto* nameVal = first.Get("artistName");
    if (!nameVal) return LookupStatus::NotFound;
    const auto orig = Utf8ToWide(nameVal->AsString());
    if (orig.empty()) return LookupStatus::NotFound;

    if (const auto* idVal = first.Get("artistId")) {
        outArtistId = static_cast<std::uint64_t>(idVal->AsInt64());
    } else {
        outArtistId = numericId;
    }

    if (NormalizeForSearch(orig).compact != NormalizeForSearch(jpArtistName).compact) {
        outOriginal = orig;
        return LookupStatus::Resolved;
    }
    return LookupStatus::NotFound;
}

void CrossRegionLookup::WorkerLoop() {
    auto sleepInterruptible = [this](int totalMs) {
        for (int elapsed = 0; elapsed < totalMs && !stop_.load(); elapsed += 100) {
            Sleep(100);
        }
    };

    while (!stop_.load()) {
        LookupJob job;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return stop_.load() || !queue_.empty(); });
            if (stop_.load()) break;
            job = std::move(queue_.front());
            queue_.pop_front();
            inFlight_ = true;
        }
        if (cache_.HasFreshEntry(job.jpArtistName, NowUnix())) {
            std::lock_guard lock(mutex_);
            inFlight_ = false;
            ++doneJobs_;
            continue;
        }

        std::wstring orig;
        std::uint64_t id = 0;
        std::uint32_t status = 0;
        const auto result = ResolveArtist(job.jpArtistName, job.optionalArtistId, orig, id, status);
        if (result == LookupStatus::Resolved) {
            cache_.Set(job.jpArtistName, orig, id, NowUnix());
            cache_.Save(cachePath_);
            {
                std::lock_guard lock(mutex_);
                inFlight_ = false;
                rateLimited_ = false;
                ++doneJobs_;
            }
            if (log_) {
                const std::wstring sf = InferStorefront(job.jpArtistName, config_.storefront);
                log_(L"lookup resolved \"" + job.jpArtistName + L"\" -> \"" + orig +
                     L"\" (sf=" + sf + L", id=" + std::to_wstring(id) +
                     L", count=" + std::to_wstring(job.frequency) + L")");
            }
            if (onUpdated_) onUpdated_(job.jpArtistName, orig);
        } else if (result == LookupStatus::NotFound) {
            cache_.Set(job.jpArtistName, L"", id, NowUnix());
            cache_.Save(cachePath_);
            {
                std::lock_guard lock(mutex_);
                inFlight_ = false;
                rateLimited_ = false;
                ++doneJobs_;
            }
            if (log_) {
                log_(L"lookup no alias for \"" + job.jpArtistName + L"\" (id=" + std::to_wstring(id) + L")");
            }
            if (onUpdated_) onUpdated_(job.jpArtistName, L"");
        } else if (result == LookupStatus::RateLimited) {
            if (log_) {
                log_(L"lookup rate-limited HTTP " + std::to_wstring(status) +
                     L" for \"" + job.jpArtistName + L"\"; backing off 60s");
            }
            {
                std::lock_guard lock(mutex_);
                inFlight_ = false;
                rateLimited_ = true;
                if (job.retries < 3) {
                    ++job.retries;
                    queue_.push_front(std::move(job));
                } else {
                    ++doneJobs_;
                }
            }
            if (onUpdated_) onUpdated_(L"", L"");
            sleepInterruptible(60000);
            continue;
        } else {
            {
                std::lock_guard lock(mutex_);
                inFlight_ = false;
                rateLimited_ = false;
                ++doneJobs_;
            }
            if (log_) {
                log_(L"lookup error HTTP " + std::to_wstring(status) +
                     L" for \"" + job.jpArtistName + L"\"");
            }
            if (onUpdated_) onUpdated_(L"", L"");
        }
        // Pace background lookups according to config.ini (default 6000ms) to minimize HTTP 403s.
        sleepInterruptible(config_.intervalMs);
    }
}

} // namespace ambs
