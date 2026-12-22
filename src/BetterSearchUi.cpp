#include "AppleSearchAbi.h"
#include "ArtistCache.h"
#include "CrossRegionLookup.h"
#include "Normalizer.h"

#include <windows.h>
#include <objbase.h>
#include <unknwn.h>
#include <winstring.h>

#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Text.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

using namespace winrt;
namespace Xaml = winrt::Microsoft::UI::Xaml;
namespace Controls = winrt::Microsoft::UI::Xaml::Controls;
namespace Primitives = winrt::Microsoft::UI::Xaml::Controls::Primitives;
namespace Media = winrt::Microsoft::UI::Xaml::Media;
namespace Collections = winrt::Windows::Foundation::Collections;

struct ArtistRef final {
    std::wstring name;
    std::wstring id;
};

struct TrackEntry final {
    std::wstring title;
    std::wstring artistsJoined;
    std::wstring album;
    std::vector<ArtistRef> artists;
    ambs::NormalizedText normTitle;
    ambs::NormalizedText normArtists;
    ambs::NormalizedText normAlbum;
    Windows::Foundation::IInspectable rawItem{nullptr};
};

struct SearchHit final {
    std::size_t trackIndex{};
    int score{};
    bool missedByNative{};
    std::wstring rewriteCandidate; // Single literal spelling in playlist to feed native filter.
    std::wstring badge;
};

HMODULE g_module{};
std::filesystem::path g_baseDir;
std::filesystem::path g_logPath;
std::filesystem::path g_cachePath;
std::filesystem::path g_iniPath;
std::mutex g_logMutex;
std::atomic<bool> g_started{};
std::atomic<bool> g_stop{};
std::atomic<bool> g_suppressFilterWrite{};

ambs::ArtistCache g_artistCache;
std::unique_ptr<ambs::CrossRegionLookup> g_lookup;
ambs::LookupScriptMode g_scriptMode = ambs::LookupScriptMode::Auto;
bool g_uiChinese = false;

Microsoft::UI::Dispatching::DispatcherQueue g_dispatcher{nullptr};
Microsoft::UI::Dispatching::DispatcherQueueTimer g_scanTimer{nullptr};
Microsoft::UI::Dispatching::DispatcherQueueTimer g_debounceTimer{nullptr};
Microsoft::UI::Dispatching::DispatcherQueueTimer g_hideTimer{nullptr};

winrt::weak_ref<Controls::TextBox> g_activeFilterBox;
winrt::weak_ref<Controls::ListViewBase> g_activeListView;
std::uintptr_t g_activeListViewId{};
std::vector<TrackEntry> g_tracks;
std::vector<SearchHit> g_displayedHits;
std::wstring g_displayedRewriteText;
std::unordered_set<std::uintptr_t> g_hookedFilterBoxes;
bool g_loggedSampleTracks{};
bool g_loggedZeroTrackDiag{};
std::uint32_t g_lastZeroLogCount{};

Primitives::Popup g_popup{nullptr};
Controls::Border g_popupBorder{nullptr};
Controls::TextBlock g_popupHeader{nullptr};
Controls::Button g_rewriteButton{nullptr};
Controls::ListView g_resultsList{nullptr};
std::wstring g_pendingQuery;
double g_popupWidth = 380.0;

constexpr std::uintmax_t kMaxLogBytes = 2u * 1024u * 1024u;
constexpr std::size_t kMaxDisplayedResults = 40;

void Log(const std::wstring& line) {
    std::lock_guard lock(g_logMutex);
    std::error_code ec;
    if (std::filesystem::exists(g_logPath, ec) &&
        std::filesystem::file_size(g_logPath, ec) > kMaxLogBytes) {
        return;
    }
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t prefix[64]{};
    swprintf_s(prefix, L"%04u-%02u-%02uT%02u:%02u:%02u.%03u pid=%lu ",
               st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
               st.wMilliseconds, GetCurrentProcessId());
    const std::string utf8 = ambs::WideToUtf8(std::wstring(prefix) + line + L"\r\n");
    std::ofstream out(g_logPath, std::ios::binary | std::ios::app);
    if (out) out.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
}

using GetAppPropertyFn = Windows::Foundation::IInspectable(__cdecl*)(hstring const&);

GetAppPropertyFn GetAppPropertyFunction() {
    static std::atomic<GetAppPropertyFn> cached{};
    if (auto fn = cached.load(std::memory_order_acquire)) return fn;
    HMODULE utils = GetModuleHandleW(L"AMP.Utils.dll");
    if (!utils) return nullptr;
    constexpr char kExport[] =
        "?GetAppProperty@SharedUtils@@YA?AUIInspectable@Foundation@Windows@winrt@@AEBUhstring@5@@Z";
    auto fn = reinterpret_cast<GetAppPropertyFn>(GetProcAddress(utils, kExport));
    if (fn) cached.store(fn, std::memory_order_release);
    return fn;
}

Xaml::Window GetMainWindow() {
    auto fn = GetAppPropertyFunction();
    if (!fn) return nullptr;
    try {
        return fn(hstring(L"MainWindow")).try_as<Xaml::Window>();
    } catch (...) {
        return nullptr;
    }
}

std::wstring ReadHStringAndDelete(HSTRING hs) {
    if (!hs) return {};
    UINT32 len = 0;
    PCWSTR raw = WindowsGetStringRawBuffer(hs, &len);
    std::wstring out(raw ? raw : L"", len);
    WindowsDeleteString(hs);
    return out;
}

bool ContainsIgnoreCase(std::wstring_view haystack, std::wstring_view needle) {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    auto lower = [](wchar_t c) { return std::towlower(c); };
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (lower(haystack[i + j]) != lower(needle[j])) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

std::vector<ArtistRef> ReadLinks(void* listPtr) {
    std::vector<ArtistRef> out;
    if (!listPtr) return out;
    auto* unk = static_cast<::IUnknown*>(listPtr);
    auto readFromVec = [&](auto* vec) {
        std::uint32_t size = 0;
        if (FAILED(vec->get_Size(&size)) || size > 64) return;
        for (std::uint32_t i = 0; i < size; ++i) {
            void* elemPtr{};
            if (FAILED(vec->GetAt(i, &elemPtr)) || !elemPtr) continue;
            auto* elemUnk = static_cast<::IUnknown*>(elemPtr);
            void* linkPtr{};
            if (SUCCEEDED(elemUnk->QueryInterface(__uuidof(ambs::abi::v173::ILink), &linkPtr)) && linkPtr) {
                auto* link = static_cast<ambs::abi::v173::ILink*>(linkPtr);
                HSTRING t{}, id{};
                std::wstring title = SUCCEEDED(link->get_Title(&t)) ? ReadHStringAndDelete(t) : L"";
                std::wstring lid = SUCCEEDED(link->get_Id(&id)) ? ReadHStringAndDelete(id) : L"";
                if (!title.empty()) out.push_back({std::move(title), std::move(lid)});
                link->Release();
            }
            elemUnk->Release();
        }
    };
    void* vecPtr{};
    if (SUCCEEDED(unk->QueryInterface(__uuidof(ambs::abi::v173::IVectorLink), &vecPtr)) && vecPtr) {
        auto* vec = static_cast<ambs::abi::v173::IVectorLink*>(vecPtr);
        readFromVec(vec);
        vec->Release();
    } else if (SUCCEEDED(unk->QueryInterface(__uuidof(ambs::abi::v173::IVectorViewLink), &vecPtr)) && vecPtr) {
        auto* vec = static_cast<ambs::abi::v173::IVectorViewLink*>(vecPtr);
        readFromVec(vec);
        vec->Release();
    }
    return out;
}

std::wstring HexHr(HRESULT hr) {
    wchar_t buf[16]{};
    swprintf_s(buf, L"0x%08X", static_cast<unsigned int>(hr));
    return buf;
}

void DumpVisualTextBlocks(const Xaml::DependencyObject& node, std::wstring& out, int depth, int& hits) {
    if (!node || depth > 12 || hits >= 10) return;
    if (auto tb = node.try_as<Controls::TextBlock>()) {
        const auto txt = std::wstring(tb.Text());
        if (!txt.empty()) {
            if (!out.empty()) out += L" | ";
            out += L"\"" + txt + L"\"";
            ++hits;
        }
    }
    const int n = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < n && hits < 10; ++i) {
        DumpVisualTextBlocks(Media::VisualTreeHelper::GetChild(node, i), out, depth + 1, hits);
    }
}

void FindAndLogFirstTrackRowVisual(const Xaml::DependencyObject& node, bool& done, int depth = 0) {
    if (!node || done || depth > 40) return;
    if (auto fe = node.try_as<Xaml::FrameworkElement>()) {
        if (std::wstring(fe.Name()) == L"TrackLockupMusicPlaylistContent") {
            done = true;
            std::wstring texts;
            int hits = 0;
            DumpVisualTextBlocks(fe, texts, 0, hits);
            Log(L"  diag visual TrackLockupMusicPlaylistContent texts=[" + texts + L"]");
            return;
        }
    }
    const int n = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < n && !done; ++i) {
        FindAndLogFirstTrackRowVisual(Media::VisualTreeHelper::GetChild(node, i), done, depth + 1);
    }
}

void DumpItemDiagnostics(std::uint32_t idx, const Windows::Foundation::IInspectable& item, const Xaml::DependencyObject& page) {
    if (!item) {
        Log(L"  diag item[" + std::to_wstring(idx) + L"] is null");
        return;
    }
    std::wstring cls;
    try { cls = std::wstring(winrt::get_class_name(item)); } catch (...) { cls = L"<err>"; }
    auto* raw = static_cast<::IUnknown*>(winrt::get_abi(item));
    std::wstring line = L"  diag item[" + std::to_wstring(idx) + L"] class=" + cls;

    void* ptr{};
    HRESULT hr = raw->QueryInterface(__uuidof(ambs::abi::v173::ILockup), &ptr);
    line += L" qiLockup=" + HexHr(hr);
    if (SUCCEEDED(hr) && ptr) {
        auto* lk = static_cast<ambs::abi::v173::ILockup*>(ptr);
        HSTRING h{};
        hr = lk->get_Headline(&h);
        line += L" headline(" + HexHr(hr) + L")=\"" + (SUCCEEDED(hr) ? ReadHStringAndDelete(h) : L"") + L"\"";
        void* sp{};
        hr = lk->get_SubtitleLinks(&sp);
        line += L" sub(" + HexHr(hr) + L",ptr=" + std::to_wstring(sp != nullptr) + L")";
        if (SUCCEEDED(hr) && sp) {
            auto* spUnk = static_cast<::IUnknown*>(sp);
            void* vp{};
            HRESULT vhr = spUnk->QueryInterface(__uuidof(ambs::abi::v173::IVectorLink), &vp);
            if (FAILED(vhr) || !vp) vhr = spUnk->QueryInterface(__uuidof(ambs::abi::v173::IVectorViewLink), &vp);
            line += L" subVec=" + HexHr(vhr);
            if (SUCCEEDED(vhr) && vp) {
                auto* v = static_cast<ambs::abi::v173::IVectorLink*>(vp);
                std::uint32_t sz = 0;
                v->get_Size(&sz);
                line += L" subSz=" + std::to_wstring(sz);
                if (sz > 0) {
                    void* ep{};
                    if (SUCCEEDED(v->GetAt(0, &ep)) && ep) {
                        void* lp{};
                        if (SUCCEEDED(static_cast<::IUnknown*>(ep)->QueryInterface(__uuidof(ambs::abi::v173::ILink), &lp)) && lp) {
                            auto* ln = static_cast<ambs::abi::v173::ILink*>(lp);
                            HSTRING lt{}, lid{};
                            std::wstring t = SUCCEEDED(ln->get_Title(&lt)) ? ReadHStringAndDelete(lt) : L"";
                            std::wstring id = SUCCEEDED(ln->get_Id(&lid)) ? ReadHStringAndDelete(lid) : L"";
                            line += L" sub[0]={title=\"" + t + L"\",id=\"" + id + L"\"}";
                            ln->Release();
                        }
                        static_cast<::IUnknown*>(ep)->Release();
                    }
                }
                v->Release();
            }
            spUnk->Release();
        }
        lk->Release();
    }

    ptr = nullptr;
    hr = raw->QueryInterface(__uuidof(ambs::abi::v173::ITitledComponent), &ptr);
    if (SUCCEEDED(hr) && ptr) {
        auto* tc = static_cast<ambs::abi::v173::ITitledComponent*>(ptr);
        HSTRING h{};
        hr = tc->get_Title(&h);
        line += L" titled(" + HexHr(hr) + L")=\"" + (SUCCEEDED(hr) ? ReadHStringAndDelete(h) : L"") + L"\"";
        tc->Release();
    } else {
        line += L" qiTitled=" + HexHr(hr);
    }

    ptr = nullptr;
    hr = raw->QueryInterface(__uuidof(ambs::abi::v173::ITrackLockup), &ptr);
    if (SUCCEEDED(hr) && ptr) {
        auto* tl = static_cast<ambs::abi::v173::ITrackLockup*>(ptr);
        HSTRING h{};
        hr = tl->get_SecondaryTitle(&h);
        line += L" sec(" + HexHr(hr) + L")=\"" + (SUCCEEDED(hr) ? ReadHStringAndDelete(h) : L"") + L"\"";
        void* tp{};
        hr = tl->get_TertiaryLinks(&tp);
        line += L" tert(" + HexHr(hr) + L",ptr=" + std::to_wstring(tp != nullptr) + L")";
        if (SUCCEEDED(hr) && tp) {
            auto albums = ReadLinks(tp);
            if (!albums.empty()) line += L" tert[0]=\"" + albums[0].name + L"\"";
            static_cast<::IUnknown*>(tp)->Release();
        }
        tl->Release();
    } else {
        line += L" qiTrack=" + HexHr(hr);
    }

    ptr = nullptr;
    hr = raw->QueryInterface(__uuidof(ambs::abi::v173::IAccessibility), &ptr);
    if (SUCCEEDED(hr) && ptr) {
        auto* ac = static_cast<ambs::abi::v173::IAccessibility*>(ptr);
        HSTRING h{};
        hr = ac->get_AccessibilityLabel(&h);
        line += L" a11y(" + HexHr(hr) + L")=\"" + (SUCCEEDED(hr) ? ReadHStringAndDelete(h) : L"") + L"\"";
        ac->Release();
    } else {
        line += L" qiA11y=" + HexHr(hr);
    }

    ptr = nullptr;
    hr = raw->QueryInterface(__uuidof(ambs::abi::v173::IStringable), &ptr);
    if (SUCCEEDED(hr) && ptr) {
        auto* st = static_cast<ambs::abi::v173::IStringable*>(ptr);
        HSTRING h{};
        hr = st->ToString(&h);
        line += L" str(" + HexHr(hr) + L")=\"" + (SUCCEEDED(hr) ? ReadHStringAndDelete(h) : L"") + L"\"";
        st->Release();
    }
    Log(line);
    if (idx == 0 && page) {
        bool done = false;
        FindAndLogFirstTrackRowVisual(page, done);
    }
}

bool ExtractTrack(const Windows::Foundation::IInspectable& item, TrackEntry& entry) {
    if (!item) return false;
    auto* raw = static_cast<::IUnknown*>(winrt::get_abi(item));
    if (!raw) return false;

    void* lockupPtr{};
    if (SUCCEEDED(raw->QueryInterface(__uuidof(ambs::abi::v173::ILockup), &lockupPtr)) && lockupPtr) {
        auto* lockup = static_cast<ambs::abi::v173::ILockup*>(lockupPtr);
        HSTRING headline{};
        if (SUCCEEDED(lockup->get_Headline(&headline))) {
            entry.title = ReadHStringAndDelete(headline);
        }
        void* subPtr{};
        if (SUCCEEDED(lockup->get_SubtitleLinks(&subPtr)) && subPtr) {
            entry.artists = ReadLinks(subPtr);
            static_cast<::IUnknown*>(subPtr)->Release();
        }
        lockup->Release();
    }

    if (entry.title.empty()) {
        void* titledPtr{};
        if (SUCCEEDED(raw->QueryInterface(__uuidof(ambs::abi::v173::ITitledComponent), &titledPtr)) && titledPtr) {
            auto* titled = static_cast<ambs::abi::v173::ITitledComponent*>(titledPtr);
            HSTRING t{};
            if (SUCCEEDED(titled->get_Title(&t))) {
                entry.title = ReadHStringAndDelete(t);
            }
            titled->Release();
        }
    }

    void* trackPtr{};
    if (SUCCEEDED(raw->QueryInterface(__uuidof(ambs::abi::v173::ITrackLockup), &trackPtr)) && trackPtr) {
        auto* track = static_cast<ambs::abi::v173::ITrackLockup*>(trackPtr);
        void* tertPtr{};
        if (SUCCEEDED(track->get_TertiaryLinks(&tertPtr)) && tertPtr) {
            auto albums = ReadLinks(tertPtr);
            if (!albums.empty()) entry.album = std::move(albums[0].name);
            static_cast<::IUnknown*>(tertPtr)->Release();
        }
        track->Release();
    }

    if (entry.title.empty()) return false;
    for (std::size_t i = 0; i < entry.artists.size(); ++i) {
        if (i > 0) entry.artistsJoined += L", ";
        entry.artistsJoined += entry.artists[i].name;
    }
    entry.normTitle = ambs::NormalizeForSearch(entry.title);
    entry.normArtists = ambs::NormalizeForSearch(entry.artistsJoined);
    entry.normAlbum = ambs::NormalizeForSearch(entry.album);
    entry.rawItem = item;
    return true;
}

void ApplyNativeFilterText(const Controls::TextBox& box, const std::wstring& text) {
    if (!box) return;
    g_suppressFilterWrite.store(true);
    struct ResetGuard final {
        ~ResetGuard() { g_suppressFilterWrite.store(false); }
    } guard;
    try {
        box.Text(winrt::hstring(text));
        if (auto dc = box.DataContext()) {
            auto* rawDc = static_cast<::IUnknown*>(winrt::get_abi(dc));
            void* fbPtr{};
            if (rawDc &&
                SUCCEEDED(rawDc->QueryInterface(__uuidof(ambs::abi::v173::IFilterAccessoryButton), &fbPtr)) &&
                fbPtr) {
                auto* fb = static_cast<ambs::abi::v173::IFilterAccessoryButton*>(fbPtr);
                HSTRING hs{};
                if (SUCCEEDED(WindowsCreateString(text.c_str(), static_cast<UINT32>(text.size()), &hs))) {
                    fb->put_FilterText(hs);
                    WindowsDeleteString(hs);
                }
                fb->Release();
            }
        }
        box.Select(static_cast<std::int32_t>(text.size()), 0);
    } catch (...) {}
}

void HidePopup() {
    if (g_popup) {
        try { g_popup.IsOpen(false); } catch (...) {}
    }
    g_displayedHits.clear();
    g_displayedRewriteText.clear();
}

Controls::ListViewBase FindPlaylistListView(const Xaml::DependencyObject& node,
                                            Controls::ListViewBase& best,
                                            std::uint32_t& bestCount,
                                            int depth = 0) {
    if (!node || depth > 80) return best;
    if (auto lv = node.try_as<Controls::ListViewBase>()) {
        const auto cls = std::wstring(winrt::get_class_name(lv));
        if (cls.find(L"AMP.UI.Controls.ListView") != std::wstring::npos) {
            const auto count = lv.Items().Size();
            if (!best || count >= bestCount) {
                best = lv;
                bestCount = count;
            }
        }
    }
    const int count = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count; ++i) {
        FindPlaylistListView(Media::VisualTreeHelper::GetChild(node, i), best, bestCount, depth + 1);
    }
    return best;
}

void RefreshSnapshotFromPage(const Xaml::DependencyObject& page, bool filterEmpty) {
    if (!page) return;
    Controls::ListViewBase lv{nullptr};
    std::uint32_t itemCount = 0;
    FindPlaylistListView(page, lv, itemCount);
    if (!lv) return;

    const auto lvId = reinterpret_cast<std::uintptr_t>(winrt::get_abi(lv));
    const bool needRebuild = (lvId != g_activeListViewId) ||
                             (itemCount > g_tracks.size()) ||
                             (filterEmpty && itemCount != g_tracks.size());
    if (!needRebuild) return;

    g_activeListView = make_weak(lv);
    g_activeListViewId = lvId;
    g_tracks.clear();
    g_tracks.reserve(itemCount);

    std::unordered_map<std::wstring, ambs::LookupJob> jobsByName;
    auto recordArtist = [&](const std::wstring& name, const std::wstring& id) {
        if (!ambs::NeedsCrossRegionLookup(name, g_scriptMode)) return;
        auto it = jobsByName.find(name);
        if (it == jobsByName.end()) {
            jobsByName.emplace(name, ambs::LookupJob{name, id, 1, 0});
        } else {
            ++it->second.frequency;
            if (it->second.optionalArtistId.empty() && !id.empty()) {
                it->second.optionalArtistId = id;
            }
        }
    };
    auto items = lv.Items();
    for (std::uint32_t i = 0; i < itemCount; ++i) {
        TrackEntry entry;
        if (ExtractTrack(items.GetAt(i), entry)) {
            if (g_lookup) {
                for (const auto& ar : entry.artists) {
                    const auto parts = ambs::SplitArtistNames(ar.name);
                    if (parts.size() > 1) {
                        for (const auto& part : parts) {
                            recordArtist(part, L"");
                        }
                    } else {
                        recordArtist(ar.name, ar.id);
                    }
                }
            }
            g_tracks.push_back(std::move(entry));
        }
    }
    std::vector<ambs::LookupJob> jobs;
    jobs.reserve(jobsByName.size());
    for (auto& [_, job] : jobsByName) jobs.push_back(std::move(job));
    if (g_lookup && !jobs.empty()) g_lookup->EnqueueBatch(std::move(jobs));
    const auto queuedCount = jobsByName.size();
    if (!g_loggedZeroTrackDiag || g_tracks.size() > 0 || itemCount != g_lastZeroLogCount) {
        Log(L"snapshot indexed tracks=" + std::to_wstring(g_tracks.size()) +
            L" itemCount=" + std::to_wstring(itemCount) +
            L" artistsQueued=" + std::to_wstring(queuedCount));
        if (g_tracks.empty()) {
            g_lastZeroLogCount = itemCount;
            if (!g_loggedZeroTrackDiag && itemCount > 5) {
                g_loggedZeroTrackDiag = true;
                const std::uint32_t diagN = std::min<std::uint32_t>(2, itemCount);
                for (std::uint32_t i = 0; i < diagN; ++i) {
                    DumpItemDiagnostics(i, items.GetAt(i), page);
                }
            }
        }
    }
    if (!g_loggedSampleTracks && !g_tracks.empty()) {
        g_loggedSampleTracks = true;
        const std::size_t n = std::min<std::size_t>(3, g_tracks.size());
        for (std::size_t i = 0; i < n; ++i) {
            const std::wstring firstId = g_tracks[i].artists.empty() ? L"" : g_tracks[i].artists[0].id;
            Log(L"  sample track[" + std::to_wstring(i) + L"] title=\"" + g_tracks[i].title +
                L"\" artist=\"" + g_tracks[i].artistsJoined + L"\" artistId=\"" + firstId +
                L"\" album=\"" + g_tracks[i].album + L"\"");
        }
    }
}

void RefreshSnapshotIfNeeded(const Controls::TextBox& filterBox) {
    if (!filterBox) return;
    Xaml::DependencyObject page{nullptr};
    auto cur = filterBox.try_as<Xaml::DependencyObject>();
    for (int depth = 0; depth < 40 && cur; ++depth) {
        if (cur.try_as<Controls::Page>()) { page = cur; break; }
        cur = Media::VisualTreeHelper::GetParent(cur);
    }
    RefreshSnapshotFromPage(page, filterBox.Text().empty());
}

void EnsurePopupCreated(const Controls::TextBox& anchor) {
    if (g_popup) return;
    g_popup = Primitives::Popup();
    g_popup.IsLightDismissEnabled(false);

    g_popupHeader = Controls::TextBlock();
    g_popupHeader.FontSize(12.0);
    g_popupHeader.Opacity(0.8);
    g_popupHeader.TextWrapping(Xaml::TextWrapping::Wrap);

    g_rewriteButton = Controls::Button();
    g_rewriteButton.HorizontalAlignment(Xaml::HorizontalAlignment::Stretch);
    g_rewriteButton.HorizontalContentAlignment(Xaml::HorizontalAlignment::Left);
    g_rewriteButton.Visibility(Xaml::Visibility::Collapsed);
    g_rewriteButton.Click([](auto&&, auto&&) noexcept {
        try {
            if (auto box = g_activeFilterBox.get(); box && !g_displayedRewriteText.empty()) {
                const std::wstring target = g_displayedRewriteText;
                HidePopup();
                ApplyNativeFilterText(box, target);
                Log(L"applied native rewrite=\"" + target + L"\"");
            }
        } catch (...) {}
    });

    g_resultsList = Controls::ListView();
    g_resultsList.MaxHeight(260.0);
    g_resultsList.SelectionMode(Controls::ListViewSelectionMode::Single);
    g_resultsList.IsItemClickEnabled(true);
    Controls::ScrollViewer::SetHorizontalScrollMode(g_resultsList, Controls::ScrollMode::Disabled);
    Controls::ScrollViewer::SetHorizontalScrollBarVisibility(g_resultsList, Controls::ScrollBarVisibility::Disabled);
    g_resultsList.ItemClick([](auto&&, const Controls::ItemClickEventArgs& args) noexcept {
        try {
            std::uint32_t idx = 0;
            if (!g_resultsList.Items().IndexOf(args.ClickedItem(), idx) ||
                idx >= g_displayedHits.size()) {
                return;
            }
            const auto& hit = g_displayedHits[idx];
            if (hit.trackIndex >= g_tracks.size()) return;
            const auto& track = g_tracks[hit.trackIndex];
            const std::wstring targetText = track.title;
            HidePopup();
            if (auto box = g_activeFilterBox.get()) {
                ApplyNativeFilterText(box, targetText);
            }
            if (auto lv = g_activeListView.get(); lv && track.rawItem) {
                try {
                    lv.SelectedItem(track.rawItem);
                    lv.ScrollIntoView(track.rawItem);
                } catch (...) {}
            }
            Log(L"selected track=\"" + track.title + L"\" artist=\"" + track.artistsJoined + L"\"");
        } catch (...) {}
    });

    Controls::StackPanel panel;
    panel.Spacing(6.0);
    panel.Children().Append(g_popupHeader);
    panel.Children().Append(g_rewriteButton);
    panel.Children().Append(g_resultsList);

    g_popupBorder = Controls::Border();
    g_popupBorder.Width(380.0);
    g_popupBorder.CornerRadius(Xaml::CornerRadius{8.0, 8.0, 8.0, 8.0});
    g_popupBorder.BorderThickness(Xaml::Thickness{1.0, 1.0, 1.0, 1.0});
    g_popupBorder.Padding(Xaml::Thickness{10.0, 8.0, 10.0, 8.0});
    g_popupBorder.Child(panel);
    g_popup.Child(g_popupBorder);
    g_popup.XamlRoot(anchor.XamlRoot());
}

void PositionAndThemePopup(const Controls::TextBox& anchor) {
    if (!g_popup || !g_popupBorder || !anchor) return;
    g_popup.XamlRoot(anchor.XamlRoot());
    const bool isDark = anchor.ActualTheme() == Xaml::ElementTheme::Dark;
    const auto bg = isDark ? Windows::UI::Color{245, 36, 36, 38} : Windows::UI::Color{248, 252, 252, 252};
    const auto border = isDark ? Windows::UI::Color{255, 70, 70, 74} : Windows::UI::Color{255, 210, 210, 215};
    g_popupBorder.Background(Media::SolidColorBrush(bg));
    g_popupBorder.BorderBrush(Media::SolidColorBrush(border));

    try {
        auto transform = anchor.TransformToVisual(nullptr);
        auto pt = transform.TransformPoint(Windows::Foundation::Point{0.0f, 0.0f});
        double rootWidth = 1200.0;
        if (auto xr = anchor.XamlRoot()) {
            const auto sz = xr.Size();
            if (sz.Width > 100.0f) rootWidth = static_cast<double>(sz.Width);
        }
        const double width = std::min(380.0, std::max(280.0, rootWidth - 32.0));
        g_popupWidth = width;
        g_popupBorder.Width(width);
        g_resultsList.MaxWidth(width - 20.0);
        // Right-align with FilterTextBox so the popup never clips past the right window edge.
        double desiredX = static_cast<double>(pt.X) + static_cast<double>(anchor.ActualWidth()) - width;
        const double maxX = std::max(12.0, rootWidth - width - 16.0);
        desiredX = std::max(12.0, std::min(desiredX, maxX));
        g_popup.HorizontalOffset(desiredX);
        g_popup.VerticalOffset(static_cast<double>(pt.Y) + anchor.ActualHeight() + 4.0);
    } catch (...) {}
}

void ExecuteSearchAndShow(const std::wstring& rawQuery) {
    auto box = g_activeFilterBox.get();
    if (!box || rawQuery.empty()) {
        HidePopup();
        return;
    }
    // Skip unfinished Chinese pinyin IME buffers like "mei'ren'yu".
    if (rawQuery.find(L'\'') != std::wstring::npos) {
        return;
    }

    RefreshSnapshotIfNeeded(box);
    const auto progress = g_lookup ? g_lookup->GetProgress() : ambs::LookupProgress{};
    if (g_tracks.empty()) {
        if (rawQuery.size() >= 2) {
            EnsurePopupCreated(box);
            PositionAndThemePopup(box);
            g_popupHeader.Text(winrt::hstring(g_uiChinese
                ? L"BetterSearch \u00B7 \u6b63\u5728\u7d22\u5f15\u5f53\u524d\u6b4c\u5355\uff0c\u8bf7\u7a0d\u5019\u2026"
                : L"BetterSearch \u00B7 Indexing playlist\u2026"));
            g_rewriteButton.Visibility(Xaml::Visibility::Collapsed);
            g_resultsList.Visibility(Xaml::Visibility::Collapsed);
            g_displayedHits.clear();
            g_displayedRewriteText.clear();
            g_popup.IsOpen(true);
        } else {
            HidePopup();
        }
        return;
    }

    const auto qNorm = ambs::NormalizeForSearch(rawQuery);
    if (qNorm.compact.empty()) {
        HidePopup();
        return;
    }

    const auto cacheSnapshot = g_artistCache.SnapshotMap();
    // Precompute matching JP artist names from cross-region cache.
    std::unordered_map<std::wstring, std::wstring> matchedJpToOrig;
    for (const auto& [jp, orig] : cacheSnapshot) {
        const auto origNorm = ambs::NormalizeForSearch(orig);
        if (!origNorm.compact.empty() && origNorm.compact.find(qNorm.compact) != std::wstring::npos) {
            matchedJpToOrig[ambs::NormalizeForSearch(jp).compact] = orig;
        }
    }

    std::vector<SearchHit> hits;
    std::size_t enhancedCount = 0;
    std::unordered_set<std::wstring> uniqueRewrites;

    const std::wstring normBadge = g_uiChinese ? L"\u7b80\u7e41/\u89c4\u8303\u5339\u914d" : L"Normalized";
    const std::wstring cjkBadge = g_uiChinese ? L"\u7b80\u7e41\u5339\u914d" : L"Script match";
    auto pickBadge = [&](std::wstring_view rawField) -> std::wstring {
        if (ambs::ToSimplifiedChinese(rawField) != rawField) return cjkBadge;
        return normBadge;
    };

    for (std::size_t i = 0; i < g_tracks.size(); ++i) {
        const auto& t = g_tracks[i];
        int score = 0;
        std::wstring badge;
        std::wstring rewrite;

        const bool directRaw = ContainsIgnoreCase(t.title, rawQuery) ||
                               ContainsIgnoreCase(t.artistsJoined, rawQuery) ||
                               ContainsIgnoreCase(t.album, rawQuery);

        if (t.normTitle.compact == qNorm.compact) {
            score = 100;
            if (!directRaw) { badge = pickBadge(t.title); rewrite = t.title; }
        } else if (t.normArtists.compact == qNorm.compact) {
            score = 95;
            if (!directRaw) { badge = pickBadge(t.artistsJoined); rewrite = t.artistsJoined; }
        } else if (t.normTitle.compact.find(qNorm.compact) != std::wstring::npos) {
            score = 80;
            if (!directRaw) { badge = pickBadge(t.title); rewrite = t.title; }
        } else if (t.normArtists.compact.find(qNorm.compact) != std::wstring::npos) {
            score = 75;
            if (!directRaw) {
                badge = pickBadge(t.artistsJoined);
                rewrite = t.artistsJoined;
                for (const auto& ar : t.artists) {
                    if (ambs::NormalizeForSearch(ar.name).compact.find(qNorm.compact) != std::wstring::npos) {
                        rewrite = ar.name;
                        for (const auto& part : ambs::SplitArtistNames(ar.name)) {
                            if (ambs::NormalizeForSearch(part).compact.find(qNorm.compact) != std::wstring::npos) {
                                rewrite = part;
                                break;
                            }
                        }
                        break;
                    }
                }
            }
        } else if (t.normAlbum.compact.find(qNorm.compact) != std::wstring::npos) {
            score = 50;
            if (!directRaw) { badge = pickBadge(t.album); rewrite = t.album; }
        }

        // Check cross-region JP <-> US original artist mapping.
        for (const auto& ar : t.artists) {
            const auto arKey = ambs::NormalizeForSearch(ar.name).compact;
            const auto it = matchedJpToOrig.find(arKey);
            if (it != matchedJpToOrig.end()) {
                if (score < 90) score = 90;
                badge = it->second + L" \u2194 " + ar.name;
                rewrite = ar.name;
                break;
            }
            for (const auto& part : ambs::SplitArtistNames(ar.name)) {
                const auto pIt = matchedJpToOrig.find(ambs::NormalizeForSearch(part).compact);
                if (pIt != matchedJpToOrig.end()) {
                    if (score < 88) score = 88;
                    badge = pIt->second + L" \u2194 " + part;
                    rewrite = part;
                    break;
                }
            }
        }

        if (score <= 0) continue;
        const bool missed = !directRaw;
        if (missed) {
            ++enhancedCount;
            if (!rewrite.empty()) uniqueRewrites.insert(rewrite);
        }
        hits.push_back({i, score, missed, rewrite, badge});
    }

    // Only show results when BetterSearch found tracks the native filter misses.
    // While background artist lookups are still running, show a compact status line
    // so users know the plugin is active and can see lookup progress.
    if (enhancedCount == 0) {
        if (rawQuery.size() >= 2 && progress.enabled && progress.pending > 0) {
            EnsurePopupCreated(box);
            PositionAndThemePopup(box);
            const std::wstring ratio = std::to_wstring(progress.done) + L"/" + std::to_wstring(progress.total);
            std::wstring statusText;
            if (g_uiChinese) {
                statusText = progress.rateLimited
                    ? (L"BetterSearch \u00B7 \u6b63\u5728\u540e\u53f0\u89e3\u6790\u827a\u4eba\u522b\u540d (" + ratio + L"\uff0c\u89e6\u53d1\u63a5\u53e3\u9650\u901f\uff0c\u9000\u907f\u7b49\u5f85\u4e2d)")
                    : (L"BetterSearch \u00B7 \u6b63\u5728\u540e\u53f0\u89e3\u6790\u827a\u4eba\u522b\u540d (" + ratio + L")\u2026");
            } else {
                statusText = progress.rateLimited
                    ? (L"BetterSearch \u00B7 Resolving artists (" + ratio + L", rate-limited, backing off\u2026)")
                    : (L"BetterSearch \u00B7 Resolving artists (" + ratio + L")\u2026");
            }
            g_popupHeader.Text(winrt::hstring(statusText));
            g_rewriteButton.Visibility(Xaml::Visibility::Collapsed);
            g_resultsList.Visibility(Xaml::Visibility::Collapsed);
            g_displayedHits.clear();
            g_displayedRewriteText.clear();
            g_popup.IsOpen(true);
            return;
        }
        HidePopup();
        return;
    }

    std::sort(hits.begin(), hits.end(), [](const SearchHit& a, const SearchHit& b) {
        if (a.missedByNative != b.missedByNative) return a.missedByNative > b.missedByNative;
        if (a.score != b.score) return a.score > b.score;
        return a.trackIndex < b.trackIndex;
    });

    EnsurePopupCreated(box);
    PositionAndThemePopup(box);
    g_resultsList.Visibility(Xaml::Visibility::Visible);

    std::wstring headerText = g_uiChinese
        ? (L"BetterSearch \u547d\u4e2d " + std::to_wstring(hits.size()) +
           L" \u9996\uff08\u539f\u751f\u7b5b\u9009\u4f1a\u6f0f\u6389 " +
           std::to_wstring(enhancedCount) + L" \u9996\uff09")
        : (L"BetterSearch matched " + std::to_wstring(hits.size()) +
           L" (" + std::to_wstring(enhancedCount) + L" missed by native filter)");
    if (progress.enabled && progress.pending > 0) {
        const std::wstring ratio = std::to_wstring(progress.done) + L"/" + std::to_wstring(progress.total);
        if (g_uiChinese) {
            headerText += progress.rateLimited
                ? (L" \u00B7 \u9650\u901f\u7b49\u5f85 " + ratio)
                : (L" \u00B7 \u540e\u53f0\u89e3\u6790 " + ratio);
        } else {
            headerText += progress.rateLimited
                ? (L" \u00B7 rate-limited " + ratio)
                : (L" \u00B7 resolving " + ratio);
        }
    }
    g_popupHeader.Text(winrt::hstring(headerText));

    if (uniqueRewrites.size() == 1) {
        g_displayedRewriteText = *uniqueRewrites.begin();
        std::size_t nativeCount = 0;
        for (const auto& t : g_tracks) {
            if (ContainsIgnoreCase(t.title, g_displayedRewriteText) ||
                ContainsIgnoreCase(t.artistsJoined, g_displayedRewriteText) ||
                ContainsIgnoreCase(t.album, g_displayedRewriteText)) {
                ++nativeCount;
            }
        }
        const auto displayCount = nativeCount > 0 ? nativeCount : hits.size();
        const std::wstring btnText = g_uiChinese
            ? (L"\u6309\u300c" + g_displayedRewriteText + L"\u300d\u7b5b\u9009\u539f\u5217\u8868 (" +
               std::to_wstring(displayCount) + L" \u9996)")
            : (L"Filter native list by \"" + g_displayedRewriteText + L"\" (" +
               std::to_wstring(displayCount) + L")");
        g_rewriteButton.Content(box_value(winrt::hstring(btnText)));
        g_rewriteButton.Visibility(Xaml::Visibility::Visible);
    } else {
        g_displayedRewriteText.clear();
        g_rewriteButton.Visibility(Xaml::Visibility::Collapsed);
    }

    g_displayedHits.clear();
    auto listItems = g_resultsList.Items();
    listItems.Clear();
    const std::size_t shown = std::min<std::size_t>(hits.size(), kMaxDisplayedResults);
    for (std::size_t i = 0; i < shown; ++i) {
        const auto& hit = hits[i];
        const auto& track = g_tracks[hit.trackIndex];
        g_displayedHits.push_back(hit);

        Controls::StackPanel row;
        row.Padding(Xaml::Thickness{4.0, 4.0, 4.0, 4.0});
        row.HorizontalAlignment(Xaml::HorizontalAlignment::Stretch);
        const double textMaxWidth = std::max(180.0, g_popupWidth - 56.0);
        Controls::TextBlock title;
        title.Text(winrt::hstring(track.title));
        title.FontWeight(Microsoft::UI::Text::FontWeights::SemiBold());
        title.TextTrimming(Xaml::TextTrimming::CharacterEllipsis);
        title.MaxWidth(textMaxWidth);
        std::wstring subText = track.artistsJoined;
        if (!track.album.empty()) subText += L" \u00B7 " + track.album;
        if (!hit.badge.empty()) subText += L"  [" + hit.badge + L"]";
        Controls::TextBlock sub;
        sub.Text(winrt::hstring(subText));
        sub.FontSize(12.0);
        sub.Opacity(0.75);
        sub.TextTrimming(Xaml::TextTrimming::CharacterEllipsis);
        sub.MaxWidth(textMaxWidth);
        row.Children().Append(title);
        row.Children().Append(sub);
        listItems.Append(row);
    }
    g_popup.IsOpen(true);
}

void ScheduleDebouncedSearch(const std::wstring& text) {
    g_pendingQuery = text;
    if (!g_dispatcher) return;
    if (!g_debounceTimer) {
        g_debounceTimer = g_dispatcher.CreateTimer();
        g_debounceTimer.Interval(std::chrono::milliseconds(220));
        g_debounceTimer.IsRepeating(false);
        g_debounceTimer.Tick([](auto&&, auto&&) noexcept {
            try { ExecuteSearchAndShow(g_pendingQuery); } catch (...) {}
        });
    }
    g_debounceTimer.Stop();
    g_debounceTimer.Start();
}

void WalkAndHookFilter(const Xaml::DependencyObject& node, bool insidePage = false, int depth = 0) {
    if (!node || depth > 120) return;
    if (!insidePage && node.try_as<Controls::Page>()) {
        const auto cls = std::wstring(winrt::get_class_name(node));
        if (cls.find(L"AMP.UI.Views.ContentPage") != std::wstring::npos) {
            insidePage = true;
            // Pre-index playlist tracks as soon as ContentPage is visible so
            // background artist lookups start before the user clicks Filter.
            bool filterEmpty = true;
            if (auto box = g_activeFilterBox.get()) filterEmpty = box.Text().empty();
            RefreshSnapshotFromPage(node, filterEmpty);
        }
    }
    if (auto tb = node.try_as<Controls::TextBox>()) {
        if (std::wstring(tb.Name()) == L"FilterTextBox") {
            const auto id = reinterpret_cast<std::uintptr_t>(winrt::get_abi(tb));
            g_activeFilterBox = make_weak(tb);
            RefreshSnapshotIfNeeded(tb);
            if (!g_hookedFilterBoxes.contains(id)) {
                g_hookedFilterBoxes.insert(id);
                Log(L"attached to native FilterTextBox");
                tb.TextChanged([weak = make_weak(tb)](auto&&, auto&&) noexcept {
                    try {
                        if (g_suppressFilterWrite.load()) return;
                        if (auto box = weak.get()) {
                            g_activeFilterBox = make_weak(box);
                            ScheduleDebouncedSearch(std::wstring(box.Text()));
                        }
                    } catch (...) {}
                });
                tb.LostFocus([](auto&&, auto&&) noexcept {
                    // Leave popup briefly open so clicks inside the popup register first.
                    if (!g_dispatcher) return;
                    if (!g_hideTimer) {
                        g_hideTimer = g_dispatcher.CreateTimer();
                        g_hideTimer.Interval(std::chrono::milliseconds(180));
                        g_hideTimer.IsRepeating(false);
                        g_hideTimer.Tick([](auto&&, auto&&) noexcept {
                            try {
                                if (auto box = g_activeFilterBox.get()) {
                                    if (box.FocusState() == Xaml::FocusState::Unfocused &&
                                        (!g_resultsList || g_resultsList.FocusState() == Xaml::FocusState::Unfocused) &&
                                        (!g_rewriteButton || g_rewriteButton.FocusState() == Xaml::FocusState::Unfocused)) {
                                        HidePopup();
                                    }
                                }
                            } catch (...) {}
                        });
                    }
                    g_hideTimer.Stop();
                    g_hideTimer.Start();
                });
            }
        }
    }
    const int count = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count; ++i) {
        WalkAndHookFilter(Media::VisualTreeHelper::GetChild(node, i), insidePage, depth + 1);
    }
}

std::wstring ReadIniString(const wchar_t* key, const wchar_t* fallback) {
    wchar_t buf[128]{};
    GetPrivateProfileStringW(L"bettersearch", key, fallback, buf,
                             static_cast<DWORD>(std::size(buf)), g_iniPath.c_str());
    return std::wstring(buf);
}

bool ResolveChineseUiSetting() {
    std::wstring lang = ReadIniString(L"ui_lang", L"auto");
    for (wchar_t& ch : lang) ch = static_cast<wchar_t>(std::towlower(ch));
    if (lang == L"zh" || lang == L"zh-cn" || lang == L"zh-tw" || lang == L"zh-hk") return true;
    if (lang == L"en") return false;
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
}

ambs::LookupConfig ReadLookupConfig() {
    ambs::LookupConfig cfg;
    cfg.enabled = GetPrivateProfileIntW(L"bettersearch", L"auto_lookup", 1, g_iniPath.c_str()) != 0;
    cfg.storefront = ambs::SanitizeStorefront(ReadIniString(L"storefront", L"auto"));
    cfg.scriptMode = ambs::ParseLookupScriptMode(ReadIniString(L"lookup_scripts", L"auto"));
    const int rawInterval = static_cast<int>(
        GetPrivateProfileIntW(L"bettersearch", L"lookup_interval_ms", 6000, g_iniPath.c_str()));
    cfg.intervalMs = std::clamp(rawInterval, 1500, 60000);
    return cfg;
}

DWORD WINAPI InitThread(void*) {
    Log(L"AMBetterSearch UI v0.3.2 loaded (delayed safe init)");
    g_artistCache.Load(g_cachePath);
    g_uiChinese = ResolveChineseUiSetting();
    const auto cfg = ReadLookupConfig();
    g_scriptMode = cfg.scriptMode;
    Log(L"config auto_lookup=" + std::to_wstring(cfg.enabled) +
        L" storefront=" + cfg.storefront +
        L" intervalMs=" + std::to_wstring(cfg.intervalMs) +
        L" uiLang=" + (g_uiChinese ? L"zh" : L"en") +
        L" cachedEntries=" + std::to_wstring(g_artistCache.SnapshotMap().size()));

    g_lookup = std::make_unique<ambs::CrossRegionLookup>(
        g_artistCache, g_cachePath, cfg,
        [](const std::wstring& msg) { Log(msg); },
        [](const std::wstring&, const std::wstring&) {
            if (g_dispatcher) {
                g_dispatcher.TryEnqueue([]() noexcept {
                    try {
                        if (auto box = g_activeFilterBox.get()) {
                            const auto text = std::wstring(box.Text());
                            if (!text.empty()) ScheduleDebouncedSearch(text);
                        }
                    } catch (...) {}
                });
            }
        });

    // Wait until Apple Music finishes opening its library and AMPLibraryAgent handshake
    // before touching AMP.Utils.dll exports (prevents 9039 startup race).
    for (int i = 0; i < 60 && !g_stop.load(); ++i) Sleep(100);
    if (g_stop.load()) return 0;

    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(coHr) && coHr != RPC_E_CHANGED_MODE) {
        Log(L"CoInitializeEx failed hr=" + std::to_wstring(static_cast<std::uint32_t>(coHr)));
        return 0;
    }

    bool attached = false;
    for (int attempt = 0; attempt < 60 && !g_stop.load() && !attached; ++attempt) {
        HWND hwnd = FindWindowW(L"WinUIDesktopWin32WindowClass", L"Apple Music");
        if (hwnd && IsWindowVisible(hwnd)) {
            if (auto window = GetMainWindow()) {
                if (auto dq = window.DispatcherQueue()) {
                    g_dispatcher = dq;
                    auto weakWindow = make_weak(window);
                    dq.TryEnqueue([dq, weakWindow]() noexcept {
                        try {
                            Log(L"attached safely to MainWindow DispatcherQueue");
                            g_scanTimer = dq.CreateTimer();
                            g_scanTimer.Interval(std::chrono::seconds(2));
                            g_scanTimer.IsRepeating(true);
                            g_scanTimer.Tick([weakWindow](auto&&, auto&&) noexcept {
                                try {
                                    if (auto w = weakWindow.get()) {
                                        if (auto root = w.Content().try_as<Xaml::DependencyObject>()) {
                                            WalkAndHookFilter(root);
                                        }
                                    }
                                } catch (...) {}
                            });
                            g_scanTimer.Start();
                        } catch (...) {}
                    });
                    attached = true;
                    break;
                }
            }
        }
        Sleep(500);
    }
    if (!attached) Log(L"failed to attach to MainWindow");
    if (SUCCEEDED(coHr)) CoUninitialize();
    return 0;
}

} // namespace

BOOL WINAPI DllMain(HMODULE module, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
        g_baseDir = std::filesystem::path(path).parent_path();
        g_logPath = g_baseDir / L"bettersearch.log";
        g_cachePath = g_baseDir / L"artist_cache.json";
        g_iniPath = g_baseDir / L"config.ini";
        if (!g_started.exchange(true)) {
            if (HANDLE th = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr)) {
                CloseHandle(th);
            }
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        g_stop.store(true);
    }
    return TRUE;
}
