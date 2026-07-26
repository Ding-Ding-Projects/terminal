// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#pragma once

#include "MaterialIntegrationViewModel.g.h"
#include "Utils.h"
#include "ViewModelHelpers.h"

namespace winrt::Microsoft::Terminal::Settings::Editor::implementation
{
    struct MaterialIntegrationViewModel : MaterialIntegrationViewModelT<MaterialIntegrationViewModel>, ViewModelHelper<MaterialIntegrationViewModel>
    {
        MaterialIntegrationViewModel(Model::GlobalAppSettings globalSettings);

        using ViewModelHelper<MaterialIntegrationViewModel>::PropertyChanged;

        GETSET_BINDABLE_ENUM_SETTING(InterfaceLanguageMode, Model::InterfaceLanguageMode, _GlobalSettings.InterfaceLanguageMode);
        GETSET_BINDABLE_ENUM_SETTING(InterfaceDensity, Model::InterfaceDensity, _GlobalSettings.InterfaceDensity);

    public:
        int32_t EnglishFunnyLevel() const;
        void EnglishFunnyLevel(int32_t value);
        int32_t CantoneseFunnyLevel() const;
        void CantoneseFunnyLevel(int32_t value);

        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, InterfaceAccentColor);
        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, InterfaceFontFace);
        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, InterfaceFontSizeScale);
        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, InterfaceFontWeight);
        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, InterfaceCornerRadius);
        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, InterfaceSpacingScale);
        Windows::Foundation::Collections::IObservableVector<winrt::hstring> InterfaceFontList() const noexcept;
        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, InterfaceElementOverrides);
        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, ExternalEditorPath);
        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, GitHubDesktopPath);
        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, VersionHistoryRetention);
        PERMANENT_OBSERVABLE_PROJECTED_SETTING(_GlobalSettings, NotificationHistoryLimit);

        winrt::hstring PreviewPrimaryText() const;
        winrt::hstring PreviewSecondaryText() const;
        bool ShowPreviewSecondaryText() const;
        Windows::UI::Xaml::Visibility PreviewSecondaryVisibility() const;

        void ResetAppearance();
        void ResetElementOverrides();
        void SynchronizeLanguageMode();

    private:
        Model::GlobalAppSettings _GlobalSettings;
        Windows::Foundation::Collections::IObservableVector<winrt::hstring> _InterfaceFontList;

        void _NotifyPreviewChanged();
    };
}

namespace winrt::Microsoft::Terminal::Settings::Editor::factory_implementation
{
    BASIC_FACTORY(MaterialIntegrationViewModel);
}
