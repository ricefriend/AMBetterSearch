#pragma once

#include "ArtistCache.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>

namespace ambs {

// Background JP katakana -> US original artist name resolver via Apple's public iTunes API.
// Rate-limited, strictly validated (JP artistName match -> US lookup by artistId), cached forever.
class CrossRegionLookup final {
public:
    using LogFn = std::function<void(const std::wstring&)>;
    using UpdatedFn = std::function<void(const std::wstring&, const std::wstring&)>;

    CrossRegionLookup(ArtistCache& cache, std::filesystem::path cachePath,
                      bool enabled, LogFn logFn, UpdatedFn onUpdated);
    ~CrossRegionLookup();

    void Enqueue(const std::wstring& jpArtistName, const std::wstring& optionalArtistId = {});
    void Stop();

private:
    void WorkerLoop();
    bool ResolveArtist(const std::wstring& jpArtistName, const std::wstring& optionalArtistId,
                       std::wstring& outOriginal, std::uint64_t& outArtistId);

    ArtistCache& cache_;
    std::filesystem::path cachePath_;
    bool enabled_{true};
    LogFn log_;
    UpdatedFn onUpdated_;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::pair<std::wstring, std::wstring>> queue_;
    std::unordered_set<std::wstring> seen_;
    std::atomic<bool> stop_{};
    std::thread worker_;
};

} // namespace ambs
