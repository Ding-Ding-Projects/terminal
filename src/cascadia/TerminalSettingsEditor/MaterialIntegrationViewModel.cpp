// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "pch.h"
#include "MaterialIntegrationViewModel.h"
#include "MaterialIntegrationViewModel.g.cpp"
#include "EnumEntry.h"
#include "ProfileViewModel.h"

using namespace winrt::Microsoft::Terminal::Settings::Model;

namespace winrt::Microsoft::Terminal::Settings::Editor::implementation
{
    namespace
    {
        constexpr int32_t minimumFunnyLevel = 1;
        constexpr int32_t maximumFunnyLevel = 5;

        int32_t clampFunnyLevel(const int32_t value) noexcept
        {
            return std::clamp(value, minimumFunnyLevel, maximumFunnyLevel);
        }
    }

    MaterialIntegrationViewModel::MaterialIntegrationViewModel(Model::GlobalAppSettings globalSettings) :
        _GlobalSettings{ std::move(globalSettings) }
    {
        INITIALIZE_BINDABLE_ENUM_SETTING(InterfaceLanguageMode, InterfaceLanguageMode, Model::InterfaceLanguageMode, L"Material_LanguageMode_", L"Content");
        INITIALIZE_BINDABLE_ENUM_SETTING(InterfaceDensity, InterfaceDensity, Model::InterfaceDensity, L"Material_Density_", L"Content");

        if (!ProfileViewModel::CompleteFontList())
        {
            ProfileViewModel::UpdateFontList();
        }
        std::vector<winrt::hstring> fontNames;
        if (const auto installedFonts = ProfileViewModel::CompleteFontList())
        {
            fontNames.reserve(installedFonts.Size() + 5);
            for (const auto& font : installedFonts)
            {
                fontNames.emplace_back(font.Name());
            }
        }

        for (const auto* const bundledOrPlatformFont : { L"Segoe UI Variable", L"Segoe UI", L"Cascadia Code", L"Cascadia Mono", L"Microsoft JhengHei UI" })
        {
            if (std::find(fontNames.cbegin(), fontNames.cend(), bundledOrPlatformFont) == fontNames.cend())
            {
                fontNames.emplace_back(bundledOrPlatformFont);
            }
        }
        _InterfaceFontList = winrt::single_threaded_observable_vector<winrt::hstring>(std::move(fontNames));
    }

    Windows::Foundation::Collections::IObservableVector<winrt::hstring> MaterialIntegrationViewModel::InterfaceFontList() const noexcept
    {
        return _InterfaceFontList;
    }

    int32_t MaterialIntegrationViewModel::EnglishFunnyLevel() const
    {
        return clampFunnyLevel(_GlobalSettings.EnglishFunnyLevel());
    }

    void MaterialIntegrationViewModel::EnglishFunnyLevel(const int32_t value)
    {
        const auto clamped = clampFunnyLevel(value);
        if (_GlobalSettings.EnglishFunnyLevel() != clamped)
        {
            _GlobalSettings.EnglishFunnyLevel(clamped);
            _NotifyChanges(L"EnglishFunnyLevel", L"PreviewPrimaryText", L"PreviewSecondaryText");
        }
    }

    int32_t MaterialIntegrationViewModel::CantoneseFunnyLevel() const
    {
        return clampFunnyLevel(_GlobalSettings.CantoneseFunnyLevel());
    }

    void MaterialIntegrationViewModel::CantoneseFunnyLevel(const int32_t value)
    {
        const auto clamped = clampFunnyLevel(value);
        if (_GlobalSettings.CantoneseFunnyLevel() != clamped)
        {
            _GlobalSettings.CantoneseFunnyLevel(clamped);
            _NotifyChanges(L"CantoneseFunnyLevel", L"PreviewPrimaryText", L"PreviewSecondaryText");
        }
    }

    winrt::hstring MaterialIntegrationViewModel::PreviewPrimaryText() const
    {
        switch (_GlobalSettings.InterfaceLanguageMode())
        {
        case InterfaceLanguageMode::Cantonese:
            return _GlobalSettings.CantoneseFunnyLevel() >= 4 ? RS_(L"Material_Preview_Cantonese_Playful") : RS_(L"Material_Preview_Cantonese_Professional");
        case InterfaceLanguageMode::Bilingual:
        case InterfaceLanguageMode::English:
        default:
            return _GlobalSettings.EnglishFunnyLevel() >= 4 ? RS_(L"Material_Preview_English_Playful") : RS_(L"Material_Preview_English_Professional");
        }
    }

    winrt::hstring MaterialIntegrationViewModel::PreviewSecondaryText() const
    {
        return _GlobalSettings.CantoneseFunnyLevel() >= 4 ? RS_(L"Material_Preview_Cantonese_Playful") : RS_(L"Material_Preview_Cantonese_Professional");
    }

    bool MaterialIntegrationViewModel::ShowPreviewSecondaryText() const
    {
        return _GlobalSettings.InterfaceLanguageMode() == InterfaceLanguageMode::Bilingual;
    }

    Windows::UI::Xaml::Visibility MaterialIntegrationViewModel::PreviewSecondaryVisibility() const
    {
        return ShowPreviewSecondaryText() ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
    }

    void MaterialIntegrationViewModel::ResetAppearance()
    {
        _GlobalSettings.InterfaceDensity(InterfaceDensity::Comfortable);
        _GlobalSettings.InterfaceAccentColor(L"#6750A4");
        _GlobalSettings.InterfaceFontFace(L"Segoe UI Variable");
        _GlobalSettings.InterfaceFontSizeScale(1.0);
        _GlobalSettings.InterfaceFontWeight(400);
        _GlobalSettings.InterfaceCornerRadius(20.0);
        _GlobalSettings.InterfaceSpacingScale(1.0);
        _NotifyChanges(L"CurrentInterfaceDensity",
                       L"InterfaceAccentColor",
                       L"InterfaceFontFace",
                       L"InterfaceFontSizeScale",
                       L"InterfaceFontWeight",
                       L"InterfaceCornerRadius",
                       L"InterfaceSpacingScale");
    }

    void MaterialIntegrationViewModel::ResetElementOverrides()
    {
        InterfaceElementOverrides(L"{}");
    }

    void MaterialIntegrationViewModel::SynchronizeLanguageMode()
    {
        switch (_GlobalSettings.InterfaceLanguageMode())
        {
        case InterfaceLanguageMode::Cantonese:
            _GlobalSettings.Language(L"yue-HK");
            break;
        case InterfaceLanguageMode::Bilingual:
        case InterfaceLanguageMode::English:
        default:
            // Bilingual mode keeps English as the prominent resource language;
            // compact Cantonese secondary labels are supplied by bilingual-aware
            // surfaces such as this page and the notification centre.
            _GlobalSettings.Language(L"en-US");
            break;
        }
        _NotifyPreviewChanged();
    }

    void MaterialIntegrationViewModel::_NotifyPreviewChanged()
    {
        _NotifyChanges(L"PreviewPrimaryText", L"PreviewSecondaryText", L"ShowPreviewSecondaryText", L"PreviewSecondaryVisibility");
    }
}
