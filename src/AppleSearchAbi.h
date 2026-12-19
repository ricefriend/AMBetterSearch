#pragma once

#include <windows.h>
#include <inspectable.h>
#include <cstdint>

// Verified WinRT IIDs and vtable layouts for Apple Music 1.7.3.57 (1.1795.14598.0).
// Every IID below was verified directly against AMP.Services.winmd and AMP.Services.dll.
namespace ambs::abi::v173 {

struct __declspec(uuid("D202830E-DA3B-51A9-AD03-3DDE8EFC57AB")) IFilterAccessoryButton : ::IInspectable {
    virtual HRESULT __stdcall get_FilterText(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall put_FilterText(HSTRING) noexcept = 0;
    virtual HRESULT __stdcall get_IsExpanded(bool*) noexcept = 0;
    virtual HRESULT __stdcall put_IsExpanded(bool) noexcept = 0;
    virtual HRESULT __stdcall get_FilterAction(void**) noexcept = 0;
};

struct __declspec(uuid("8F0E929B-813F-580F-A383-5E82EC868C9A")) ILink : ::IInspectable {
    virtual HRESULT __stdcall get_AccessibilityLabel(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_Id(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_Title(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_Segue(void**) noexcept = 0;
    virtual HRESULT __stdcall put_Segue(void*) noexcept = 0;
};

// pinterface({913337e9-11a1-4345-a3a2-4e7f956e222d};rc(AMP.Services.CommonModels.Link;{8f0e929b-813f-580f-a383-5e82ec868c9a}))
struct __declspec(uuid("E6E3CED7-8158-5D1F-A17D-4F9CA9270679")) IVectorLink : ::IInspectable {
    virtual HRESULT __stdcall GetAt(std::uint32_t index, void** value) noexcept = 0;
    virtual HRESULT __stdcall get_Size(std::uint32_t* size) noexcept = 0;
};

// pinterface({bbe1fa4c-b0e3-4583-baef-1f1b2e483e56};rc(AMP.Services.CommonModels.Link;{8f0e929b-813f-580f-a383-5e82ec868c9a}))
struct __declspec(uuid("F20C6BB4-A897-598D-A388-4EA53D053AEC")) IVectorViewLink : ::IInspectable {
    virtual HRESULT __stdcall GetAt(std::uint32_t index, void** value) noexcept = 0;
    virtual HRESULT __stdcall get_Size(std::uint32_t* size) noexcept = 0;
};

struct __declspec(uuid("9FE979C2-14FE-57AF-AF3A-5A23505F16FF")) ILockup : ::IInspectable {
    virtual HRESULT __stdcall get_Artwork(void**) noexcept = 0;
    virtual HRESULT __stdcall put_Artwork(void*) noexcept = 0;
    virtual HRESULT __stdcall get_Headline(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_ExplicitBadge(void**) noexcept = 0;
    virtual HRESULT __stdcall get_SubtitleLinks(void**) noexcept = 0;
};

struct __declspec(uuid("F455522C-6129-530A-8C00-ADB0B031E0F6")) ITrackLockup : ::IInspectable {
    virtual HRESULT __stdcall get_AddedBy(void**) noexcept = 0;
    virtual HRESULT __stdcall get_ContentRatingLabel(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_ExpectedReleaseDate(void*) noexcept = 0;
    virtual HRESULT __stdcall get_HasBadging(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_HasTrackNumber(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsDimmed(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsTitleEditable(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_LayoutStyle(std::int32_t*) noexcept = 0;
    virtual HRESULT __stdcall get_RankingText(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_Reactions(void**) noexcept = 0;
    virtual HRESULT __stdcall get_SecondaryTitle(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_TertiaryLinks(void**) noexcept = 0;
    virtual HRESULT __stdcall get_TrackNumber(std::int32_t*) noexcept = 0;
};

struct __declspec(uuid("659506EB-E228-5A4A-B8A4-0AF7125FB4E5")) IContentDescriptor : ::IInspectable {
    virtual HRESULT __stdcall get_HasCloudCatalogIdentifiers(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_HasCloudIdentifiers(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_HasCloudLibraryIdentifiers(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_HasLocalLibraryIdentifiers(bool*) noexcept = 0;
    virtual HRESULT __stdcall HasMatchingIdentifiers(void*, bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsAlbum(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsArtist(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsComposer(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsGenre(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsPlaylist(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsRadioStation(bool*) noexcept = 0;
    virtual HRESULT __stdcall MakeIdentifier(void**) noexcept = 0;
    virtual HRESULT __stdcall get_IsContainer(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsVideo(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_IsConcert(bool*) noexcept = 0;
    virtual HRESULT __stdcall get_AdamId(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_CanonicalId(HSTRING*) noexcept = 0;
};

struct __declspec(uuid("0DB3EB30-B156-5201-AC4A-1326648C307B")) IContentDescriptorDriven : ::IInspectable {
    virtual HRESULT __stdcall get_ContentDescriptor(void**) noexcept = 0;
    virtual HRESULT __stdcall get_ContainerContentDescriptor(void**) noexcept = 0;
};

struct __declspec(uuid("29691940-53DC-5C20-942F-29EB78F38F1F")) ITitledComponent : ::IInspectable {
    virtual HRESULT __stdcall get_Title(HSTRING*) noexcept = 0;
};

struct __declspec(uuid("24704C7D-CAC7-5D0A-8F07-C0A11A06B40F")) IAccessibility : ::IInspectable {
    virtual HRESULT __stdcall get_AccessibilityLabel(HSTRING*) noexcept = 0;
    virtual HRESULT __stdcall get_AccessKey(HSTRING*) noexcept = 0;
};

struct __declspec(uuid("96369F54-8EB6-48F0-ABCE-C1B211E627C3")) IStringable : ::IInspectable {
    virtual HRESULT __stdcall ToString(HSTRING*) noexcept = 0;
};

} // namespace ambs::abi::v173
