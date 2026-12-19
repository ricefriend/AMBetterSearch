#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace ambs {

struct ArtistCacheEntry final {
    std::wstring originalName;   // e.g. "The Weeknd" (empty if negative cache hit)
    std::int64_t updatedUnix{};
    std::uint64_t artistId{};
};

// Thread-safe persistent store mapping JP katakana artist name -> US original name.
class ArtistCache final {
public:
    bool Load(const std::filesystem::path& path);
    bool Save(const std::filesystem::path& path) const;

    bool HasFreshEntry(const std::wstring& jpName, std::int64_t nowUnix,
                       std::int64_t negativeTtlSeconds = 30LL * 24 * 3600) const;
    void Set(const std::wstring& jpName, const std::wstring& originalName,
             std::uint64_t artistId, std::int64_t nowUnix);
    std::wstring GetOriginal(const std::wstring& jpName) const;

    // Returns all known original-name aliases whose normalized key matches jpName
    // (or all original names registered for a given compact katakana key).
    std::unordered_map<std::wstring, std::wstring> SnapshotMap() const;

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::wstring, ArtistCacheEntry> entries_;
};

std::string WideToUtf8(std::wstring_view wide);
std::wstring Utf8ToWide(std::string_view utf8);

} // namespace ambs
