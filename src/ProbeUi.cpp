#include "AppleSearchAbi.h"
#include "Normalizer.h"

#include <windows.h>
#include <unknwn.h>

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
#include <sstream>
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
std::wstring g_lastPageSignature;
std::wstring g_lastListSignature;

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

std::wstring DescribeParentChain(const Xaml::DependencyObject& node) {
    std::wstring chain;
    auto cur = node;
    for (int depth = 0; depth < 6 && cur; ++depth) {
        if (!chain.empty()) chain += L" <- ";
        chain += ClassOf(cur);
        if (auto fe = cur.try_as<Xaml::FrameworkElement>()) {
            const auto name = fe.Name();
            if (!name.empty()) {
                chain += L"[" + std::wstring(name) + L"]";
            }
        }
        cur = Media::VisualTreeHelper::GetParent(cur);
    }
    return chain;
}

void DescribeObject(const std::wstring& tag, const Windows::Foundation::IInspectable& obj) {
    if (!obj) return;
    std::wstring line = tag + L" class=" + ClassOf(obj) + L" qi=" + ProbeKnownInterfaces(obj);
    if (auto fe = obj.try_as<Xaml::FrameworkElement>()) {
        auto name = fe.Name();
        if (!name.empty()) line += L" name=" + std::wstring(name);
        auto aid = Automation::AutomationProperties::GetAutomationId(fe);
        if (!aid.empty()) line += L" aid=" + std::wstring(aid);
        if (auto dc = fe.DataContext()) {
            line += L" dcClass=" + ClassOf(dc) + L" dcQi=" + ProbeKnownInterfaces(dc);
        }
    }
    Log(line);
}

void InspectItemsSource(const std::wstring& label, const Windows::Foundation::IInspectable& source) {
    if (!source) {
        Log(label + L" itemsSource=<null>");
        return;
    }
    std::wstring msg = label + L" itemsSourceClass=" + ClassOf(source) +
                       L" qi=" + ProbeKnownInterfaces(source);
    std::vector<Windows::Foundation::IInspectable> samples;
    std::uint32_t total = 0;
    bool gotCount = false;

    if (auto vec = source.try_as<Collections::IVectorView<Windows::Foundation::IInspectable>>()) {
        total = vec.Size();
        gotCount = true;
        const std::uint32_t limit = std::min<std::uint32_t>(total, 5u);
        for (std::uint32_t i = 0; i < limit; ++i) samples.push_back(vec.GetAt(i));
    } else if (auto cv = source.try_as<Xaml::Data::ICollectionView>()) {
        total = cv.Size();
        gotCount = true;
        const std::uint32_t limit = std::min<std::uint32_t>(total, 5u);
        for (std::uint32_t i = 0; i < limit; ++i) samples.push_back(cv.GetAt(i));
    } else if (auto iter = source.try_as<Collections::IIterable<Windows::Foundation::IInspectable>>()) {
        auto it = iter.First();
        while (it.HasCurrent() && total < 2000u) {
            if (samples.size() < 5) samples.push_back(it.Current());
            ++total;
            it.MoveNext();
        }
        gotCount = true;
    }
    if (gotCount) msg += L" count=" + std::to_wstring(total);
    Log(msg);

    for (std::size_t i = 0; i < samples.size(); ++i) {
        DescribeObject(L"  sample[" + std::to_wstring(i) + L"]", samples[i]);
    }
}

void CollectVisibleText(const Xaml::DependencyObject& node, std::vector<std::wstring>& out, int depth = 0) {
    if (!node || depth > 10 || out.size() >= 10) return;
    if (auto tb = node.try_as<Controls::TextBlock>()) {
        const auto text = tb.Text();
        if (!text.empty()) out.push_back(std::wstring(text));
    }
    const int count = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count && out.size() < 10; ++i) {
        CollectVisibleText(Media::VisualTreeHelper::GetChild(node, i), out, depth + 1);
    }
}

void WalkAndProbe(const Xaml::DependencyObject& node,
                  std::vector<std::wstring>& pages,
                  std::vector<std::wstring>& lists,
                  int depth = 0) {
    if (!node || depth > 48) return;

    if (auto page = node.try_as<Controls::Page>()) {
        std::wstring sig = ClassOf(page) + L" qi=" + ProbeKnownInterfaces(page);
        if (auto dc = page.DataContext()) {
            sig += L" dc=" + ClassOf(dc) + L" dcQi=" + ProbeKnownInterfaces(dc);
        }
        pages.push_back(sig);
    }

    if (auto tb = node.try_as<Controls::TextBox>()) {
        const auto id = reinterpret_cast<std::uintptr_t>(winrt::get_abi(tb));
        if (!g_hookedTextBoxes.contains(id)) {
            g_hookedTextBoxes.insert(id);
            std::wstring info = L"TEXTBOX found name=" + std::wstring(tb.Name()) +
                                L" aid=" + std::wstring(Automation::AutomationProperties::GetAutomationId(tb)) +
                                L" placeholder=" + std::wstring(tb.PlaceholderText()) +
                                L" text=" + std::wstring(tb.Text()) +
                                L" chain=[" + DescribeParentChain(tb) + L"]";
            if (auto dc = tb.DataContext()) {
                info += L" dc=" + ClassOf(dc) + L" dcQi=" + ProbeKnownInterfaces(dc);
            }
            Log(info);
            tb.TextChanged([weak = make_weak(tb)](auto&&, auto&&) noexcept {
                try {
                    if (auto box = weak.get()) {
                        const auto text = std::wstring(box.Text());
                        const auto norm = ambs::NormalizeForSearch(text);
                        Log(L"TEXTBOX TextChanged name=" + std::wstring(box.Name()) +
                            L" placeholder=" + std::wstring(box.PlaceholderText()) +
                            L" text=\"" + text + L"\" compact=\"" + norm.compact + L"\"");
                    }
                } catch (...) {}
            });
        }
    }

    if (auto lv = node.try_as<Controls::ListViewBase>()) {
        std::wstring sig = L"ListViewBase:" + ClassOf(lv) + L"[" + std::wstring(lv.Name()) + L"]";
        sig += L" items=" + std::to_wstring(lv.Items().Size());
        lists.push_back(sig);
        if (lists.size() <= 8) {
            const std::wstring key = sig + L"|" + g_lastPageSignature;
            if (g_lastListSignature.find(key) == std::wstring::npos) {
                Log(L"LIST " + sig + L" chain=[" + DescribeParentChain(lv) + L"]");
                InspectItemsSource(L"  LV", lv.ItemsSource());
                if (lv.Items().Size() > 0) {
                    auto first = lv.Items().GetAt(0);
                    DescribeObject(L"  lvItem[0]", first);
                    if (auto container = lv.ContainerFromIndex(0).try_as<Xaml::DependencyObject>()) {
                        std::vector<std::wstring> texts;
                        CollectVisibleText(container, texts);
                        std::wstring joined;
                        for (const auto& t : texts) {
                            if (!joined.empty()) joined += L" | ";
                            joined += t;
                        }
                        Log(L"  lvRow[0] texts=" + joined);
                    }
                }
            }
        }
    } else if (auto rep = node.try_as<Controls::ItemsRepeater>()) {
        std::wstring sig = L"ItemsRepeater:" + ClassOf(rep) + L"[" + std::wstring(rep.Name()) + L"]";
        lists.push_back(sig);
        if (lists.size() <= 8) {
            const std::wstring key = sig + L"|" + g_lastPageSignature;
            if (g_lastListSignature.find(key) == std::wstring::npos) {
                Log(L"REPEATER " + sig + L" chain=[" + DescribeParentChain(rep) + L"]");
                InspectItemsSource(L"  IR", rep.ItemsSource());
            }
        }
    }

    const int count = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count; ++i) {
        WalkAndProbe(Media::VisualTreeHelper::GetChild(node, i), pages, lists, depth + 1);
    }
}

void RunProbeTick() {
    auto window = GetMainWindow();
    if (!window) return;
    auto root = window.Content().try_as<Xaml::DependencyObject>();
    if (!root) return;
    std::vector<std::wstring> pages;
    std::vector<std::wstring> lists;
    WalkAndProbe(root, pages, lists);

    std::wstring pageSig;
    for (const auto& p : pages) pageSig += p + L";";
    if (pageSig != g_lastPageSignature) {
        g_lastPageSignature = pageSig;
        Log(L"=== PAGE SNAPSHOT (" + std::to_wstring(pages.size()) + L" pages) ===");
        for (std::size_t i = 0; i < pages.size(); ++i) {
            Log(L"  page[" + std::to_wstring(i) + L"] " + pages[i]);
        }
    }

    std::wstring listSig;
    for (const auto& l : lists) listSig += l + L"|" + g_lastPageSignature + L";";
    if (listSig != g_lastListSignature) {
        g_lastListSignature = listSig;
    }
}

DWORD WINAPI ProbeInitThread(void*) {
    Log(L"AMBetterSearch Phase 0 probe DLL loaded");
    // Retry briefly until MainWindow and its DispatcherQueue are ready.
    for (int attempt = 0; attempt < 120 && !g_stop.load(); ++attempt) {
        auto window = GetMainWindow();
        if (window) {
            auto dq = window.DispatcherQueue();
            if (dq) {
                g_dispatcher = dq;
                dq.TryEnqueue([dq]() noexcept {
                    try {
                        Log(L"Probe attached to MainWindow DispatcherQueue");
                        RunProbeTick();
                        g_timer = dq.CreateTimer();
                        g_timer.Interval(std::chrono::seconds(2));
                        g_timer.IsRepeating(true);
                        g_timer.Tick([](auto&&, auto&&) noexcept {
                            try { RunProbeTick(); } catch (...) {}
                        });
                        g_timer.Start();
                    } catch (const hresult_error& err) {
                        Log(L"Probe enqueue error hr=" + std::to_wstring(static_cast<std::uint32_t>(err.code())));
                    } catch (...) {
                        Log(L"Probe enqueue unknown error");
                    }
                });
                return 0;
            }
        }
        Sleep(250);
    }
    Log(L"Probe could not find MainWindow DispatcherQueue");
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
