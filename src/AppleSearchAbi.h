#pragma once

#include <windows.h>
#include <inspectable.h>
#include <cstdint>

// Verified WinRT IIDs and method signatures extracted from Apple Music
// 1.7.3.57 (1.1795.14598.0) WinMD metadata.
namespace ambs::abi::v173 {

struct ProbeIid final {
    const wchar_t* name;
    GUID iid;
};

inline constexpr ProbeIid kKnownInterfaces[] = {
    {L"IContentPage",                        {0x881D53C3, 0x6E2A, 0x5F21, {0xB4, 0x15, 0xFB, 0x35, 0xC2, 0x3E, 0xE4, 0xFB}}},
    {L"IContentPageViewModel",               {0xE23CEF91, 0x1308, 0x50A6, {0xA3, 0x89, 0x9E, 0x91, 0x7B, 0x06, 0x33, 0x73}}},
    {L"IFilterAccessoryButton",              {0xD202830E, 0xDA3B, 0x51A9, {0xAD, 0x03, 0x3D, 0xDE, 0x8E, 0xFC, 0x57, 0xAB}}},
    {L"IReplaceSortAndFilterParams",         {0xFCF1FB47, 0x25C5, 0x53C7, {0xBF, 0x91, 0xD8, 0xF3, 0xAD, 0x2F, 0x24, 0x5D}}},
    {L"ITrackLockupBase",                    {0xBDA9F871, 0x68C6, 0x5DB4, {0xA0, 0x64, 0x81, 0x63, 0x00, 0x6F, 0x0F, 0xD0}}},
    {L"ITracklistColumns",                   {0x1CDE52B5, 0x72AB, 0x5D83, {0xA4, 0x58, 0x9A, 0x05, 0x73, 0x58, 0x28, 0xDC}}},
    {L"IPlaylistTrackLockup",                {0x363E6975, 0x6243, 0x598C, {0x85, 0x23, 0xF5, 0x79, 0x93, 0xAF, 0x36, 0x1F}}},
    {L"IPlayActionDriven",                   {0xC09C6D38, 0xF0C9, 0x5415, {0xA6, 0x85, 0x40, 0xD7, 0x5B, 0xA4, 0x2A, 0xA9}}},
    {L"IPlayQueue",                          {0x5DA4729B, 0x8546, 0x5210, {0xB8, 0xA2, 0x06, 0x6B, 0x11, 0xD6, 0x8E, 0x8D}}},
    {L"IPlayQueueViewModel",                 {0xF86806D9, 0x0913, 0x5978, {0x88, 0xC1, 0xDD, 0x34, 0x60, 0x8C, 0x55, 0x6C}}},
    {L"ISearchPage",                         {0xE3E60173, 0x2A1F, 0x50B2, {0x94, 0x73, 0xB5, 0xED, 0x26, 0xA3, 0xA2, 0x19}}},
    {L"ISidebarSearch",                      {0x5F07D0AE, 0x314A, 0x55FB, {0xA5, 0xD6, 0xEF, 0x18, 0xEA, 0xF9, 0xF4, 0xCC}}},
    {L"ILockup",                             {0x9FE979C2, 0x14FE, 0x57AF, {0xAF, 0x3A, 0x5A, 0x23, 0x50, 0x5F, 0x16, 0xFF}}},
    {L"ITracklistLockup",                    {0xF6AE2D20, 0x51FC, 0x5BB4, {0xAB, 0x42, 0x31, 0xD5, 0xAC, 0x27, 0x0A, 0x38}}},
    {L"IPlaylistDetailHeaderLockup",         {0x2C98267A, 0x52F0, 0x5491, {0x98, 0x52, 0x25, 0x88, 0x2F, 0x32, 0xB4, 0x22}}},
    {L"IContainerDetailHeaderLockup",        {0x3A056C43, 0x1A2C, 0x558C, {0xB5, 0x50, 0x89, 0xD6, 0x1D, 0x2A, 0x04, 0xAA}}},
    {L"IComponentModel",                     {0x3CF6E1AE, 0x8043, 0x53F2, {0x97, 0xBB, 0xA7, 0x3F, 0xAE, 0xC1, 0xAC, 0x06}}},
    {L"IComponentModelContainer",            {0xE4D9E42B, 0x143E, 0x55A3, {0xB1, 0x49, 0x34, 0x6A, 0x4A, 0xA1, 0xD6, 0xB4}}},
    {L"IListSection",                        {0xEF0D6E2E, 0x8D70, 0x5D03, {0x9A, 0x7D, 0x9B, 0xFA, 0x6B, 0x3F, 0xEB, 0x87}}},
};

struct __declspec(uuid("881D53C3-6E2A-5F21-B415-FB35C23EE4FB")) IContentPage : ::IInspectable {
    virtual HRESULT __stdcall get_ViewModel(void**) noexcept = 0;
};

struct __declspec(uuid("D202830E-DA3B-51A9-AD03-3DDE8EFC57AB")) IFilterAccessoryButton : ::IInspectable {
    virtual HRESULT __stdcall get_FilterText(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall put_FilterText(HSTRING) noexcept = 0;
    virtual HRESULT __stdcall get_IsExpanded(bool*) noexcept = 0;
    virtual HRESULT __stdcall put_IsExpanded(bool) noexcept = 0;
    virtual HRESULT __stdcall get_FilterAction(void**) noexcept = 0;
};

struct __declspec(uuid("1CDE52B5-72AB-5D83-A458-9A05735828DC")) ITracklistColumns : ::IInspectable {
    virtual HRESULT __stdcall get_Title(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_Subtitle(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_Tertiary(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_HasContributors(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_HasReactions(bool*) noexcept = 0;
};

struct __declspec(uuid("BDA9F871-68C6-5DB4-A064-8163006F0FD0")) ITrackLockupBase : ::IInspectable {
    virtual HRESULT __stdcall get_Duration(std::int64_t*) noexcept = 0;
    virtual HRESULT __stdcall get_HasDuration(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_Columns(void**) noexcept = 0;
    virtual HRESULT __stdcall put_Columns(void*) noexcept = 0;
    virtual HRESULT __stdcall get_HasVideo(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsDisabled(bool*) noexcept = 0;
};

} // namespace ambs::abi::v173
