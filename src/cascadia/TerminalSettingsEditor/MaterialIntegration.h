// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#pragma once

#include "MaterialIntegration.g.h"
#include "LocalVersionHistoryService.h"
#include "Utils.h"

namespace winrt::Microsoft::Terminal::Settings::Editor::implementation
{
    struct MaterialIntegration : public HasScrollViewer<MaterialIntegration>, MaterialIntegrationT<MaterialIntegration>
    {
        MaterialIntegration();

        void OnNavigatedTo(const winrt::Windows::UI::Xaml::Navigation::NavigationEventArgs& e);

        Editor::MaterialIntegrationViewModel ViewModel() const noexcept;
        Windows::Foundation::Collections::IObservableVector<hstring> NotificationHistory() const noexcept;
        Windows::Foundation::Collections::IObservableVector<hstring> ActiveNotifications() const noexcept;
        Windows::Foundation::Collections::IObservableVector<hstring> VersionHistory() const noexcept;

        void AppearanceSettingChanged(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void AppearanceSliderChanged(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventArgs& args);
        void AppearanceTextChanged(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::Controls::TextChangedEventArgs& args);
        void AppearanceSelectionChanged(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::Controls::SelectionChangedEventArgs& args);
        void LanguageModeChanged(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::Controls::SelectionChangedEventArgs& args);
        void ResetAppearance_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void ApplyElementOverride_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void ResetElementOverrides_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        safe_void_coroutine BrowseExternalEditor_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        safe_void_coroutine BrowseGitHubDesktop_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void OpenExternalEditor_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void OpenGitHubDesktop_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        safe_void_coroutine CreateSnapshot_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        safe_void_coroutine RefreshVersions_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        safe_void_coroutine SetVersionLabel_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        safe_void_coroutine DiffVersion_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        safe_void_coroutine RestoreVersion_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        safe_void_coroutine ExportHistory_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        safe_void_coroutine PruneHistory_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void TestNotification_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void ClearNotificationHistory_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void DismissNotification_Click(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void Page_SizeChanged(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::SizeChangedEventArgs& args);
        void NotificationPopupHost_SizeChanged(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::SizeChangedEventArgs& args);

        til::typed_event<Windows::Foundation::IInspectable, hstring> OpenGitHubDesktopRequested;
        til::typed_event<Windows::Foundation::IInspectable, hstring> OpenExternalEditorRequested;

    private:
        Editor::MaterialIntegrationViewModel _viewModel{ nullptr };
        Windows::Foundation::Collections::IObservableVector<hstring> _notificationHistory{ winrt::single_threaded_observable_vector<hstring>() };
        Windows::Foundation::Collections::IObservableVector<hstring> _activeNotifications{ winrt::single_threaded_observable_vector<hstring>() };
        Windows::Foundation::Collections::IObservableVector<hstring> _versionHistory{ winrt::single_threaded_observable_vector<hstring>() };
        std::unique_ptr<::Microsoft::Terminal::Settings::Editor::History::LocalVersionHistoryService> _historyService;
        std::vector<::Microsoft::Terminal::Settings::Editor::History::SnapshotRecord> _historyRecords;
        uint64_t _hostingHwnd{ 0 };
        bool _notificationHistoryLoaded{ false };
        bool _historyBusy{ false };
        Windows::UI::Xaml::Media::Brush _previewDefaultBrush{ nullptr };
        Windows::UI::ViewManagement::AccessibilitySettings _accessibilitySettings;
        Windows::UI::ViewManagement::AccessibilitySettings::HighContrastChanged_revoker _highContrastChangedRevoker;

        void _ApplyLiveAppearance();
        void _AddNotification(const hstring& message, bool persistent = false);
        safe_void_coroutine _ScheduleNotificationDismiss(hstring message);
        void _LoadNotificationHistory();
        void _PersistNotificationHistory(bool mergeStored = true);
        bool _RemoveActiveNotification(const hstring& message);
        void _PositionNotificationPopup();
        void _AnnounceNotification(const hstring& message);
        hstring _LocalizedNotice(std::wstring_view stem, bool plain = false) const;
        void _InitializeHistoryService();
        safe_void_coroutine _RefreshVersionHistory(bool notify);
        void _SetHistoryBusy(bool busy);
        std::optional<size_t> _SelectedHistoryIndex();
        void _ShowHistoryError(const ::Microsoft::Terminal::Settings::Editor::History::HistoryError& error);
        static hstring _FormatSnapshot(const ::Microsoft::Terminal::Settings::Editor::History::SnapshotRecord& snapshot);
    };
}

namespace winrt::Microsoft::Terminal::Settings::Editor::factory_implementation
{
    BASIC_FACTORY(MaterialIntegration);
}
