#pragma once

#include "ArtistCache.h"
#include "Normalizer.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace ambs {

struct LookupJob final {
    std::wstring jpArtistName;
    std::wstring optionalArtistId;
    int frequency{1};
    int retries{0};
};

struct LookupConfig final {
    bool enabled{true};
    std::wstring storefront{L"auto"};
    LookupScriptMode scriptMode{LookupScriptMode::Auto};
    int intervalMs{6000};
};

struct LookupProgress final {
    std::size_t done{};
    std::size_t total{};
    std::size_t pending{};
    bool rateLimited{};
    bool enabled{};
};

// Background localized -> canonical original artist name resolver via Apple's public iTunes API.
// Supports any storefront (auto-inferred per script or explicitly configured in config.ini).
// Respects rate limits with HTTP 403/429 backoff and caches results permanently on disk.
class CrossRegionLookup final {
public:
    using LogFn = std::function<void(const std::wstring&)>;
    using UpdatedFn = std::function<void(const std::wstring&, const std::wstring&)>;

    CrossRegionLookup(ArtistCache& cache, std::filesystem::path cachePath,
                      LookupConfig config, LogFn logFn, UpdatedFn onUpdated);
    ~CrossRegionLookup();

    void Enqueue(const std::wstring& jpArtistName, const std::wstring& optionalArtistId = {}, int frequency = 1);
    void EnqueueBatch(std::vector<LookupJob> jobs);
    LookupProgress GetProgress();
    void Stop();

private:
    enum class LookupStatus {
        Resolved,
        NotFound,
        RateLimited,
        Error,
    };

    void WorkerLoop();
    LookupStatus ResolveArtist(const std::wstring& jpArtistName, const std::wstring& optionalArtistId,
                               std::wstring& outOriginal, std::uint64_t& outArtistId, std::uint32_t& outHttpStatus);

    ArtistCache& cache_;
    std::filesystem::path cachePath_;
    LookupConfig config_;
    LogFn log_;
    UpdatedFn onUpdated_;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<LookupJob> queue_;
    std::unordered_set<std::wstring> seen_;
    std::size_t totalJobs_{};
    std::size_t doneJobs_{};
    bool inFlight_{};
    bool rateLimited_{};
    std::atomic<bool> stop_{};
    std::thread worker_;
};

} // namespace ambs
