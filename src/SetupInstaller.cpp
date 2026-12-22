#include <windows.h>
#include <objbase.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "SetupResources.h"

namespace {

namespace fs = std::filesystem;

struct ResourceSpec {
    int id;
    const wchar_t* fileName;
};

constexpr ResourceSpec kResources[] = {
    {AMBS_RESOURCE_BROKER, L"bettersearch-broker.exe"},
    {AMBS_RESOURCE_UI, L"bettersearch-ui.dll"},
    {AMBS_RESOURCE_INI, L"config.ini"},
    {AMBS_RESOURCE_INSTALL, L"Install-Mod.ps1"},
    {AMBS_RESOURCE_UNINSTALL, L"Uninstall-Mod.ps1"},
    {AMBS_RESOURCE_REGISTER, L"Register-Companion.ps1"},
    {AMBS_RESOURCE_UNINSTALL_CMD, L"Uninstall.cmd"},
    {AMBS_RESOURCE_LICENSE, L"LICENSE"},
};

bool CreateTempDir(fs::path& outDir) {
    wchar_t tempBase[MAX_PATH]{};
    if (!GetTempPathW(static_cast<DWORD>(std::size(tempBase)), tempBase)) return false;
    GUID id{};
    if (FAILED(CoCreateGuid(&id))) return false;
    wchar_t guidText[64]{};
    StringFromGUID2(id, guidText, static_cast<int>(std::size(guidText)));
    outDir = fs::path(tempBase) / (std::wstring(L"AMBetterSearch-") + guidText);
    std::error_code ec;
    return fs::create_directories(outDir, ec);
}

bool ExtractAll(const fs::path& dir) {
    HMODULE self = GetModuleHandleW(nullptr);
    for (const auto& spec : kResources) {
        HRSRC res = FindResourceW(self, MAKEINTRESOURCEW(spec.id), RT_RCDATA);
        if (!res) return false;
        const DWORD size = SizeofResource(self, res);
        HGLOBAL loaded = LoadResource(self, res);
        const void* ptr = loaded ? LockResource(loaded) : nullptr;
        if (!ptr || size == 0) return false;
        std::ofstream out(dir / spec.fileName, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(static_cast<const char*>(ptr), static_cast<std::streamsize>(size));
        if (!out.good()) return false;
    }
    return true;
}

void RemoveTempDir(const fs::path& dir) {
    std::error_code ec;
    fs::remove_all(dir, ec);
}

int RunScript(const fs::path& dir, const wchar_t* scriptName, const wchar_t* extraArgs) {
    std::wstring cmd = L"powershell.exe -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" +
                       (dir / scriptName).wstring() + L"\" " + extraArgs;
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        std::wcerr << L"[FAILED] Could not launch powershell.exe (error " << GetLastError() << L").\n";
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

void PrintResultBanner(bool install, int rc) {
    std::wcout << L"\n========================================\n";
    if (rc == 0) {
        if (install) {
            std::wcout << L"[SUCCESS] AMBetterSearch v0.3.2 installed.\n"
                       << L"Folder: C:\\Users\\Public\\AMBetterSearch\n"
                       << L"Logs:   broker.log / bettersearch.log\n"
                       << L"Next:   Open Apple Music and enter a playlist.\n"
                       << L"        Offline CJK/kanji/accent matching works immediately.\n"
                       << L"        Localized artists resolve automatically in the background.\n";
        } else {
            std::wcout << L"[SUCCESS] AMBetterSearch uninstalled.\n";
        }
    } else {
        std::wcout << L"[FAILED] " << (install ? L"Install" : L"Uninstall")
                   << L" failed (exit code " << rc << L").\n"
                   << L"Please review the error messages above.\n";
    }
    std::wcout << L"========================================\n" << std::flush;
}

void WaitForEnter() {
    std::wcout << L"Press Enter to exit..." << std::flush;
    std::wstring dummy;
    std::getline(std::wcin, dummy);
}

int DoOperation(bool install) {
    fs::path dir;
    if (!CreateTempDir(dir)) {
        std::wcerr << L"[FAILED] Failed to create temp directory (error " << GetLastError() << L").\n";
        return 1;
    }
    if (!ExtractAll(dir)) {
        RemoveTempDir(dir);
        std::wcerr << L"[FAILED] Failed to extract embedded resources.\n";
        return 1;
    }
    const std::wstring args = install
        ? (L"-SourceDirectory \"" + dir.wstring() + L"\"")
        : L"";
    const int rc = RunScript(dir, install ? L"Install-Mod.ps1" : L"Uninstall-Mod.ps1", args.c_str());
    RemoveTempDir(dir);
    PrintResultBanner(install, rc);
    return rc;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 2) {
        const std::wstring arg = argv[1];
        if (arg == L"--extract-test") {
            fs::path dir;
            if (!CreateTempDir(dir)) return 1;
            const bool ok = ExtractAll(dir);
            RemoveTempDir(dir);
            if (ok) std::wcout << L"extract-test passed (" << std::size(kResources) << L" resources).\n";
            return ok ? 0 : 1;
        }
        if (arg == L"--install") return DoOperation(true);
        if (arg == L"--uninstall") return DoOperation(false);
        if (arg == L"--help" || arg == L"-h" || arg == L"/?") {
            std::wcout << L"BetterSearch-Setup.exe [--install | --uninstall | --extract-test]\n";
            return 0;
        }
        return 2;
    }
    std::wcout << L"AMBetterSearch v0.3.2 Setup\n"
               << L"1. Install / Upgrade\n"
               << L"2. Uninstall\n"
               << L"0. Exit\n"
               << L"Select: " << std::flush;
    std::wstring choice;
    if (!std::getline(std::wcin, choice)) return 1;
    int rc = 0;
    if (choice == L"1") {
        rc = DoOperation(true);
        WaitForEnter();
    } else if (choice == L"2") {
        rc = DoOperation(false);
        WaitForEnter();
    }
    return rc;
}
