#include "AppleSearchAbi.h"
#include "Normalizer.h"

#include <windows.h>
#include <unknwn.h>
#include <winstring.h>

#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

using namespace winrt;
namespace Xaml = winrt::Microsoft::UI::Xaml;
namespace Controls = winrt::Microsoft::UI::Xaml::Controls;
namespace Media = winrt::Microsoft::UI::Xaml::Media;
namespace Automation = winrt::Microsoft::UI::Xaml::Automation;
namespace Collections = winrt::Windows::Foundation::Collections;

HMODULE g_module{};
std::filesystem::path g_logPath;
std::mutex g_logMutex;
std::atomic<bool> g_started{};
std::atomic<bool> g_stop{};
Microsoft::UI::Dispatching::DispatcherQueue g_dispatcher{nullptr};
Microsoft::UI::Dispatching::DispatcherQueueTimer g_timer{nullptr};
std::unordered_set<std::uintptr_t> g_hookedTextBoxes;
std::unordered_set<std::uintptr_t> g_dumpedFilterPages;
std::uint32_t g_lastFilterDumpCount{};

constexpr std::uintmax_t kMaxLogBytes = 2u * 1024u * 1024u;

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
    std::wstring full = std::wstring(prefix) + line + L"\r\n";
    const int needed = WideCharToMultiByte(CP_UTF8, 0, full.data(), static_cast<int>(full.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return;
    std::string utf8(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, full.data(), static_cast<int>(full.size()),
                        utf8.data(), needed, nullptr, nullptr);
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

std::wstring ClassOf(const Windows::Foundation::IInspectable& obj) {
    if (!obj) return L"<null>";
    try {
        return std::wstring(winrt::get_class_name(obj));
    } catch (...) {
        return L"<error>";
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

std::wstring ProbeKnownInterfaces(const Windows::Foundation::IInspectable& obj) {
    if (!obj) return L"";
    auto* raw = static_cast<::IUnknown*>(winrt::get_abi(obj));
    if (!raw) return L"";
    std::wstring hits;
    for (const auto& entry : ambs::abi::v173::kKnownInterfaces) {
        void* out{};
        if (SUCCEEDED(raw->QueryInterface(entry.iid, &out)) && out) {
            static_cast<::IUnknown*>(out)->Release();
            if (!hits.empty()) hits += L",";
            hits += entry.name;
        }
    }
    return hits.empty() ? L"none" : hits;
}

std::wstring TryReadTrackColumns(const Windows::Foundation::IInspectable& item) {
    if (!item) return {};
    auto* raw = static_cast<::IUnknown*>(winrt::get_abi(item));
    if (!raw) return {};
    void* lockupPtr{};
    if (FAILED(raw->QueryInterface(__uuidof(ambs::abi::v173::ITrackLockupBase), &lockupPtr)) || !lockupPtr) {
        return {};
    }
    auto* lockup = static_cast<ambs::abi::v173::ITrackLockupBase*>(lockupPtr);
    void* colsPtr{};
    std::wstring result;
    if (SUCCEEDED(lockup->get_Columns(&colsPtr)) && colsPtr) {
        auto* colsUnk = static_cast<::IUnknown*>(colsPtr);
        void* typedPtr{};
        if (SUCCEEDED(colsUnk->QueryInterface(__uuidof(ambs::abi::v173::ITracklistColumns), &typedPtr)) && typedPtr) {
            auto* cols = static_cast<ambs::abi::v173::ITracklistColumns*>(typedPtr);
            HSTRING t{}, s{}, ter{};
            std::wstring title = SUCCEEDED(cols->get_Title(&t)) ? ReadHStringAndDelete(t) : L"";
            std::wstring sub = SUCCEEDED(cols->get_Subtitle(&s)) ? ReadHStringAndDelete(s) : L"";
            std::wstring tert = SUCCEEDED(cols->get_Tertiary(&ter)) ? ReadHStringAndDelete(ter) : L"";
            result = L"title=\"" + title + L"\" subtitle=\"" + sub + L"\" tertiary=\"" + tert + L"\"";
            cols->Release();
        }
        colsUnk->Release();
    }
    lockup->Release();
    return result;
}

std::wstring DescribeParentChain(const Xaml::DependencyObject& node) {
    std::wstring chain;
    auto cur = node;
    for (int depth = 0; depth < 8 && cur; ++depth) {
        if (!chain.empty()) chain += L" <- ";
        chain += ClassOf(cur);
        if (auto fe = cur.try_as<Xaml::FrameworkElement>()) {
            const auto name = fe.Name();
            if (!name.empty()) chain += L"[" + std::wstring(name) + L"]";
        }
        cur = Media::VisualTreeHelper::GetParent(cur);
    }
    return chain;
}

void InspectItemsSourceDeep(const std::wstring& prefix, const Windows::Foundation::IInspectable& source) {
    if (!source) {
        Log(prefix + L" itemsSource=<null>");
        return;
    }
    std::wstring msg = prefix + L" class=" + ClassOf(source) + L" qi=" + ProbeKnownInterfaces(source);
    std::vector<Windows::Foundation::IInspectable> samples;
    std::uint32_t total = 0;
    bool gotCount = false;

    if (auto vec = source.try_as<Collections::IVector<Windows::Foundation::IInspectable>>()) {
        total = vec.Size();
        gotCount = true;
        const std::uint32_t lim = std::min<std::uint32_t>(total, 3u);
        for (std::uint32_t i = 0; i < lim; ++i) samples.push_back(vec.GetAt(i));
    } else if (auto vv = source.try_as<Collections::IVectorView<Windows::Foundation::IInspectable>>()) {
        total = vv.Size();
        gotCount = true;
        const std::uint32_t lim = std::min<std::uint32_t>(total, 3u);
        for (std::uint32_t i = 0; i < lim; ++i) samples.push_back(vv.GetAt(i));
    } else if (auto cv = source.try_as<Xaml::Data::ICollectionView>()) {
        total = cv.Size();
        gotCount = true;
        const std::uint32_t lim = std::min<std::uint32_t>(total, 3u);
        for (std::uint32_t i = 0; i < lim; ++i) samples.push_back(cv.GetAt(i));
    } else if (auto iter = source.try_as<Collections::IIterable<Windows::Foundation::IInspectable>>()) {
        auto it = iter.First();
        while (it.HasCurrent() && total < 5000u) {
            if (samples.size() < 3) samples.push_back(it.Current());
            ++total;
            it.MoveNext();
        }
        gotCount = true;
    }
    if (gotCount) msg += L" count=" + std::to_wstring(total);
    Log(msg);

    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto& s = samples[i];
        std::wstring line = prefix + L" sample[" + std::to_wstring(i) + L"] class=" + ClassOf(s) +
                            L" qi=" + ProbeKnownInterfaces(s);
        const auto cols = TryReadTrackColumns(s);
        if (!cols.empty()) line += L" " + cols;
        Log(line);
    }
}

void DumpContentPageSubtree(const Xaml::DependencyObject& node, int depth, int& loggedNodes) {
    if (!node || depth > 120 || loggedNodes > 120) return;

    const auto cls = ClassOf(node);
    std::wstring name;
    if (auto fe = node.try_as<Xaml::FrameworkElement>()) name = std::wstring(fe.Name());

    if (auto lv = node.try_as<Controls::ListViewBase>()) {
        ++loggedNodes;
        Log(L"  [CP d=" + std::to_wstring(depth) + L"] ListViewBase class=" + cls +
            L" name=" + name + L" items=" + std::to_wstring(lv.Items().Size()));
        InspectItemsSourceDeep(L"    LV", lv.ItemsSource());
        if (lv.Items().Size() > 0) {
            auto first = lv.Items().GetAt(0);
            Log(L"    LV item[0] class=" + ClassOf(first) + L" qi=" + ProbeKnownInterfaces(first) +
                L" " + TryReadTrackColumns(first));
        }
    } else if (auto rep = node.try_as<Controls::ItemsRepeater>()) {
        ++loggedNodes;
        Log(L"  [CP d=" + std::to_wstring(depth) + L"] ItemsRepeater class=" + cls + L" name=" + name);
        InspectItemsSourceDeep(L"    IR", rep.ItemsSource());
    } else if (auto ic = node.try_as<Controls::ItemsControl>()) {
        ++loggedNodes;
        Log(L"  [CP d=" + std::to_wstring(depth) + L"] ItemsControl class=" + cls +
            L" name=" + name + L" items=" + std::to_wstring(ic.Items().Size()));
        InspectItemsSourceDeep(L"    IC", ic.ItemsSource());
    } else if (cls.find(L"Track") != std::wstring::npos ||
               cls.find(L"Playlist") != std::wstring::npos ||
               cls.find(L"Shelf") != std::wstring::npos ||
               cls.find(L"Filter") != std::wstring::npos) {
        if (loggedNodes < 60) {
            ++loggedNodes;
            std::wstring extra;
            if (auto fe = node.try_as<Xaml::FrameworkElement>()) {
                if (auto dc = fe.DataContext()) {
                    extra = L" dc=" + ClassOf(dc) + L" dcQi=" + ProbeKnownInterfaces(dc);
                    const auto cols = TryReadTrackColumns(dc);
                    if (!cols.empty()) extra += L" " + cols;
                }
            }
            Log(L"  [CP d=" + std::to_wstring(depth) + L"] Node class=" + cls + L" name=" + name + extra);
        }
    }

    const int count = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count && loggedNodes <= 120; ++i) {
        DumpContentPageSubtree(Media::VisualTreeHelper::GetChild(node, i), depth + 1, loggedNodes);
    }
}

void DumpPageForFilterBox(const Xaml::DependencyObject& filterBox) {
    // Walk up to the enclosing ContentPage.
    Xaml::DependencyObject page{nullptr};
    auto cur = filterBox;
    for (int depth = 0; depth < 40 && cur; ++depth) {
        if (cur.try_as<Controls::Page>()) {
            page = cur;
            break;
        }
        cur = Media::VisualTreeHelper::GetParent(cur);
    }
    if (!page) {
        Log(L"FILTER_PAGE: enclosing Page not found!");
        return;
    }
    const auto pageId = reinterpret_cast<std::uintptr_t>(winrt::get_abi(page));
    if (g_dumpedFilterPages.contains(pageId) && g_lastFilterDumpCount >= 2) return;
    g_dumpedFilterPages.insert(pageId);
    ++g_lastFilterDumpCount;

    std::wstring vmInfo;
    auto* rawPage = static_cast<::IUnknown*>(winrt::get_abi(page));
    void* cpPtr{};
    if (rawPage && SUCCEEDED(rawPage->QueryInterface(__uuidof(ambs::abi::v173::IContentPage), &cpPtr)) && cpPtr) {
        auto* cp = static_cast<ambs::abi::v173::IContentPage*>(cpPtr);
        void* vmPtr{};
        if (SUCCEEDED(cp->get_ViewModel(&vmPtr)) && vmPtr) {
            Windows::Foundation::IInspectable vm;
            winrt::copy_from_abi(vm, vmPtr);
            vmInfo = L" vm=" + ClassOf(vm) + L" vmQi=" + ProbeKnownInterfaces(vm);
            static_cast<::IUnknown*>(vmPtr)->Release();
        }
        cp->Release();
    }
    Log(L"=== FILTER_PAGE DUMP class=" + ClassOf(page) + L" qi=" + ProbeKnownInterfaces(page) + vmInfo + L" ===");
    int loggedNodes = 0;
    DumpContentPageSubtree(page, 0, loggedNodes);
    Log(L"=== FILTER_PAGE DUMP END nodes=" + std::to_wstring(loggedNodes) + L" ===");
}

void WalkAndHookFilter(const Xaml::DependencyObject& node, int depth = 0) {
    if (!node || depth > 120) return;

    if (auto tb = node.try_as<Controls::TextBox>()) {
        const auto name = std::wstring(tb.Name());
        if (name == L"FilterTextBox") {
            const auto id = reinterpret_cast<std::uintptr_t>(winrt::get_abi(tb));
            if (!g_hookedTextBoxes.contains(id)) {
                g_hookedTextBoxes.insert(id);
                std::wstring filterText;
                if (auto dc = tb.DataContext()) {
                    auto* rawDc = static_cast<::IUnknown*>(winrt::get_abi(dc));
                    void* fbPtr{};
                    if (rawDc && SUCCEEDED(rawDc->QueryInterface(__uuidof(ambs::abi::v173::IFilterAccessoryButton), &fbPtr)) && fbPtr) {
                        auto* fb = static_cast<ambs::abi::v173::IFilterAccessoryButton*>(fbPtr);
                        HSTRING ft{};
                        if (SUCCEEDED(fb->get_FilterText(&ft))) filterText = ReadHStringAndDelete(ft);
                        fb->Release();
                    }
                }
                Log(L"FOUND FilterTextBox currentFilterText=\"" + filterText + L"\" chain=[" + DescribeParentChain(tb) + L"]");
                DumpPageForFilterBox(tb);
            }
        }
    }

    const int count = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count; ++i) {
        WalkAndHookFilter(Media::VisualTreeHelper::GetChild(node, i), depth + 1);
    }
}

DWORD WINAPI ProbeInitThread(void*) {
    Log(L"AMBetterSearch Phase 0b focused probe loaded (delayed safe init)");
    // Let Apple Music finish opening the library and initializing AMPLibraryAgent
    // before touching any AMP.Utils WinRT exports.
    for (int i = 0; i < 60 && !g_stop.load(); ++i) Sleep(100);
    if (g_stop.load()) return 0;

    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(coHr) && coHr != RPC_E_CHANGED_MODE) {
        Log(L"Probe CoInitializeEx failed hr=" + std::to_wstring(static_cast<std::uint32_t>(coHr)));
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
                            Log(L"Probe attached safely to MainWindow DispatcherQueue");
                            g_timer = dq.CreateTimer();
                            g_timer.Interval(std::chrono::seconds(2));
                            g_timer.IsRepeating(true);
                            g_timer.Tick([weakWindow](auto&&, auto&&) noexcept {
                                try {
                                    if (auto w = weakWindow.get()) {
                                        if (auto root = w.Content().try_as<Xaml::DependencyObject>()) {
                                            WalkAndHookFilter(root);
                                        }
                                    }
                                } catch (...) {}
                            });
                            g_timer.Start();
                        } catch (...) {}
                    });
                    attached = true;
                    break;
                }
            }
        }
        Sleep(500);
    }
    if (!attached) Log(L"Probe did not attach to MainWindow");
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
        g_logPath = std::filesystem::path(path).parent_path() / L"probe.log";
        if (!g_started.exchange(true)) {
            if (HANDLE th = CreateThread(nullptr, 0, ProbeInitThread, nullptr, 0, nullptr)) {
                CloseHandle(th);
            }
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        g_stop.store(true);
    }
    return TRUE;
}
