#include "ArtistCache.h"
#include "MiniJson.h"

#include <windows.h>

#include <fstream>
#include <sstream>

namespace ambs {

std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                      nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                        out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                      nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                        out.data(), n);
    return out;
}

bool ArtistCache::Load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream buf;
    buf << in.rdbuf();
    json::Value root;
    if (!json::Parse(buf.str(), root) || !root.IsObject()) return false;
    const auto* mapVal = root.Get("entries");
    if (!mapVal || !mapVal->IsObject()) return false;

    std::lock_guard lock(mutex_);
    entries_.clear();
    for (const auto& [jpUtf8, val] : std::get<json::Object>(mapVal->data)) {
        if (!val.IsObject()) continue;
        ArtistCacheEntry entry;
        if (const auto* orig = val.Get("orig")) entry.originalName = Utf8ToWide(orig->AsString());
        if (const auto* ts = val.Get("ts")) entry.updatedUnix = ts->AsInt64();
        if (const auto* id = val.Get("id")) entry.artistId = static_cast<std::uint64_t>(id->AsInt64());
        entries_[Utf8ToWide(jpUtf8)] = std::move(entry);
    }
    return true;
}

bool ArtistCache::Save(const std::filesystem::path& path) const {
    std::string out = "{\n  \"entries\": {\n";
    {
        std::lock_guard lock(mutex_);
        std::size_t idx = 0;
        for (const auto& [jp, entry] : entries_) {
            out += "    " + json::EscapeString(WideToUtf8(jp)) + ": {";
            out += "\"orig\": " + json::EscapeString(WideToUtf8(entry.originalName));
            out += ", \"id\": " + std::to_string(entry.artistId);
            out += ", \"ts\": " + std::to_string(entry.updatedUnix) + "}";
            if (++idx < entries_.size()) out.push_back(',');
            out.push_back('\n');
        }
    }
    out += "  }\n}\n";

    const auto tmp = path.wstring() + L".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(out.data(), static_cast<std::streamsize>(out.size()));
        if (!f.good()) return false;
    }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

bool ArtistCache::HasFreshEntry(const std::wstring& jpName, std::int64_t nowUnix,
                                std::int64_t negativeTtlSeconds) const {
    std::lock_guard lock(mutex_);
    const auto it = entries_.find(jpName);
    if (it == entries_.end()) return false;
    if (!it->second.originalName.empty()) return true;
    return (nowUnix - it->second.updatedUnix) < negativeTtlSeconds;
}

void ArtistCache::Set(const std::wstring& jpName, const std::wstring& originalName,
                      std::uint64_t artistId, std::int64_t nowUnix) {
    std::lock_guard lock(mutex_);
    entries_[jpName] = ArtistCacheEntry{originalName, nowUnix, artistId};
}

std::wstring ArtistCache::GetOriginal(const std::wstring& jpName) const {
    std::lock_guard lock(mutex_);
    const auto it = entries_.find(jpName);
    return it == entries_.end() ? std::wstring{} : it->second.originalName;
}

std::unordered_map<std::wstring, std::wstring> ArtistCache::SnapshotMap() const {
    std::lock_guard lock(mutex_);
    std::unordered_map<std::wstring, std::wstring> out;
    for (const auto& [jp, entry] : entries_) {
        if (!entry.originalName.empty()) out[jp] = entry.originalName;
    }
    return out;
}

} // namespace ambs
