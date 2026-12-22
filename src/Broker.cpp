#include <windows.h>
#include <appmodel.h>
#include <sddl.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kTargetPackageFamily[] = L"AppleInc.AppleMusicWin_nzyj5cx40ttqa";
std::mutex g_logMutex;
std::filesystem::path g_installDir;
std::filesystem::path g_logPath;

void Log(const std::wstring& line) {
    std::lock_guard lock(g_logMutex);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t prefix[64]{};
    swprintf_s(prefix, L"%04u-%02u-%02uT%02u:%02u:%02u.%03u pid=%lu ",
               st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
               st.wMilliseconds, GetCurrentProcessId());
    std::ofstream out(g_logPath, std::ios::binary | std::ios::app);
    if (!out) return;
    std::wstring full = std::wstring(prefix) + line + L"\r\n";
    const int needed = WideCharToMultiByte(CP_UTF8, 0, full.data(), static_cast<int>(full.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return;
    std::string utf8(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, full.data(), static_cast<int>(full.size()),
                        utf8.data(), needed, nullptr, nullptr);
    out.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
}

std::wstring CurrentUserSid() {
    HANDLE token{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    DWORD bytes{};
    GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
    std::vector<std::byte> buf(bytes);
    if (!bytes || !GetTokenInformation(token, TokenUser, buf.data(), bytes, &bytes)) {
        CloseHandle(token);
        return {};
    }
    CloseHandle(token);
    auto* user = reinterpret_cast<TOKEN_USER*>(buf.data());
    LPWSTR text{};
    if (!ConvertSidToStringSidW(user->User.Sid, &text) || !text) return {};
    std::wstring result(text);
    LocalFree(text);
    return result;
}

bool SameSession(DWORD pid) {
    DWORD targetSession{};
    DWORD mySession{};
    return ProcessIdToSessionId(GetCurrentProcessId(), &mySession) &&
           ProcessIdToSessionId(pid, &targetSession) &&
           targetSession == mySession;
}

std::vector<DWORD> FindProcesses(const wchar_t* exeName) {
    std::vector<DWORD> pids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return pids;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snap, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, exeName) == 0 && SameSession(entry.th32ProcessID)) {
                pids.push_back(entry.th32ProcessID);
            }
        } while (Process32NextW(snap, &entry));
    }
    CloseHandle(snap);
    return pids;
}

bool IsTargetAppleMusicProcess(DWORD pid) {
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return false;
    UINT32 len = 0;
    const LONG rc = GetPackageFamilyName(proc, &len, nullptr);
    if (rc != ERROR_INSUFFICIENT_BUFFER || len == 0) {
        CloseHandle(proc);
        return false;
    }
    std::wstring family(len, L'\0');
    const LONG rc2 = GetPackageFamilyName(proc, &len, family.data());
    CloseHandle(proc);
    if (rc2 != ERROR_SUCCESS) return false;
    while (!family.empty() && family.back() == L'\0') family.pop_back();
    return _wcsicmp(family.c_str(), kTargetPackageFamily) == 0;
}

bool IsModuleLoaded(DWORD pid, const wchar_t* moduleName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W mod{};
    mod.dwSize = sizeof(mod);
    bool found = false;
    if (Module32FirstW(snap, &mod)) {
        do {
            if (_wcsicmp(mod.szModule, moduleName) == 0) {
                found = true;
                break;
            }
        } while (Module32NextW(snap, &mod));
    }
    CloseHandle(snap);
    return found;
}

bool InjectDll(DWORD pid, const std::filesystem::path& dllPath, std::wstring& outError) {
    outError.clear();
    HANDLE proc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                              PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                              FALSE, pid);
    if (!proc) {
        outError = L"OpenProcess err=" + std::to_wstring(GetLastError());
        return false;
    }
    const std::wstring path = dllPath.wstring();
    const SIZE_T bytes = (path.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(proc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) {
        outError = L"VirtualAllocEx err=" + std::to_wstring(GetLastError());
        CloseHandle(proc);
        return false;
    }
    if (!WriteProcessMemory(proc, remote, path.c_str(), bytes, nullptr)) {
        outError = L"WriteProcessMemory err=" + std::to_wstring(GetLastError());
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        CloseHandle(proc);
        return false;
    }
    auto loadLibrary = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
    HANDLE thread = loadLibrary ? CreateRemoteThread(proc, nullptr, 0, loadLibrary, remote, 0, nullptr) : nullptr;
    if (!thread) {
        outError = L"CreateRemoteThread err=" + std::to_wstring(GetLastError());
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        CloseHandle(proc);
        return false;
    }
    const DWORD wait = WaitForSingleObject(thread, 10000);
    DWORD exitCode{};
    const bool gotExit = (wait == WAIT_OBJECT_0) && GetExitCodeThread(thread, &exitCode);
    const bool ok = gotExit && exitCode != 0;
    if (!ok) {
        if (wait != WAIT_OBJECT_0) {
            outError = L"WaitForSingleObject wait=" + std::to_wstring(wait) + L" err=" + std::to_wstring(GetLastError());
        } else {
            outError = L"LoadLibraryW returned 0 (check AV or DLL dependencies)";
        }
    }
    CloseHandle(thread);
    if (wait == WAIT_OBJECT_0) VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
    CloseHandle(proc);
    return ok;
}

DWORD FindNewestAppleMusicHost(DWORD excludePid) {
    DWORD bestPid = 0;
    ULONGLONG bestStart = 0;
    for (DWORD pid : FindProcesses(L"AppleMusic.exe")) {
        if (pid == excludePid || !IsTargetAppleMusicProcess(pid)) continue;
        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!proc) continue;
        FILETIME created{}, exitT{}, kernelT{}, userT{};
        if (GetProcessTimes(proc, &created, &exitT, &kernelT, &userT)) {
            ULARGE_INTEGER li{};
            li.LowPart = created.dwLowDateTime;
            li.HighPart = created.dwHighDateTime;
            if (li.QuadPart >= bestStart) {
                bestStart = li.QuadPart;
                bestPid = pid;
            }
        }
        CloseHandle(proc);
    }
    return bestPid;
}

} // namespace

int wmain() {
    wchar_t exePath[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(std::size(exePath)))) return 1;
    g_installDir = std::filesystem::path(exePath).parent_path();
    g_logPath = g_installDir / L"broker.log";

    const auto sid = CurrentUserSid();
    if (sid.empty()) return 2;
    const auto mutexName = L"Local\\AMBetterSearch.Broker." + sid;
    HANDLE mutex = CreateMutexW(nullptr, TRUE, mutexName.c_str());
    if (!mutex) return 3;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;
    }

    const auto uiDll = g_installDir / L"bettersearch-ui.dll";
    Log(L"AMBetterSearch broker started uiDll=" + uiDll.wstring());

    DWORD boundPid = 0;
    HANDLE boundProc = nullptr;
    int injectFailures = 0;
    const ULONGLONG bindDeadline = GetTickCount64() + 15000;

    for (;;) {
        if (boundProc) {
            const DWORD state = WaitForSingleObject(boundProc, 0);
            if (state == WAIT_OBJECT_0 || state == WAIT_FAILED) {
                const DWORD lostPid = boundPid;
                CloseHandle(boundProc);
                boundProc = nullptr;
                boundPid = 0;
                injectFailures = 0;
                const DWORD replacement = FindNewestAppleMusicHost(lostPid);
                if (replacement) {
                    boundProc = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, replacement);
                    if (boundProc) {
                        boundPid = replacement;
                        Log(L"rebound AppleMusic host pid=" + std::to_wstring(lostPid) +
                            L" -> " + std::to_wstring(boundPid));
                        continue;
                    }
                }
                Log(L"AppleMusic host exited pid=" + std::to_wstring(lostPid) + L"; broker exiting");
                break;
            }
        } else {
            const DWORD candidate = FindNewestAppleMusicHost(0);
            if (candidate) {
                boundProc = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, candidate);
                if (boundProc) {
                    boundPid = candidate;
                    injectFailures = 0;
                    Log(L"bound to AppleMusic host pid=" + std::to_wstring(boundPid));
                }
            } else if (GetTickCount64() >= bindDeadline) {
                Log(L"no AppleMusic host appeared within grace window; exiting");
                break;
            }
        }

        if (boundPid && injectFailures < 3 && std::filesystem::exists(uiDll) &&
            !IsModuleLoaded(boundPid, L"bettersearch-ui.dll")) {
            std::wstring err;
            const bool ok = InjectDll(boundPid, uiDll, err);
            if (ok) {
                injectFailures = 0;
                Log(L"injected bettersearch-ui.dll into pid=" + std::to_wstring(boundPid) + L" ok=1");
            } else {
                ++injectFailures;
                Log(L"injected bettersearch-ui.dll into pid=" + std::to_wstring(boundPid) +
                    L" ok=0 attempt=" + std::to_wstring(injectFailures) + L" " + err);
                Sleep(1500);
            }
        }
        Sleep(250);
    }

    if (boundProc) CloseHandle(boundProc);
    CloseHandle(mutex);
    return 0;
}
