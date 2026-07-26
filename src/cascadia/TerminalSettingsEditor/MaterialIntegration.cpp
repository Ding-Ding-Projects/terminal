// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "pch.h"
#include "MaterialIntegration.h"
#include "MaterialIntegration.g.cpp"

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.UI.Xaml.Automation.Peers.h>

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Storage::Pickers;
using namespace winrt::Windows::UI;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using namespace winrt::Windows::UI::Xaml::Media;
using namespace winrt::Windows::UI::Xaml::Navigation;

namespace winrt::Microsoft::Terminal::Settings::Editor::implementation
{
    namespace
    {
        constexpr size_t NotificationEntryCodeUnitLimit{ 384 };
        constexpr size_t NotificationHistorySerializedCodeUnitLimit{ 3072 };

        hstring _boundNotificationEntry(const std::wstring_view value)
        {
            auto length = std::min(value.size(), NotificationEntryCodeUnitLimit);
            if (length < value.size() && length > 0)
            {
                const auto trailing = value[length - 1];
                if (trailing >= 0xd800 && trailing <= 0xdbff)
                {
                    --length;
                }
            }
            return hstring{ value.substr(0, length) };
        }

        constexpr int _hexNibble(const wchar_t character) noexcept
        {
            if (character >= L'0' && character <= L'9')
            {
                return character - L'0';
            }
            if (character >= L'a' && character <= L'f')
            {
                return character - L'a' + 10;
            }
            if (character >= L'A' && character <= L'F')
            {
                return character - L'A' + 10;
            }
            return -1;
        }

        std::optional<Windows::UI::Color> _parseSrgbColor(const std::wstring_view text) noexcept
        {
            if ((text.size() != 7 && text.size() != 9) || text.front() != L'#')
            {
                return std::nullopt;
            }

            uint32_t value = 0;
            for (const auto character : text.substr(1))
            {
                const auto nibble = _hexNibble(character);
                if (nibble < 0)
                {
                    return std::nullopt;
                }
                value = (value << 4) | gsl::narrow<uint32_t>(nibble);
            }

            if (text.size() == 7)
            {
                value |= 0xff000000;
            }

            return Windows::UI::ColorHelper::FromArgb(
                0xff,
                gsl::narrow<uint8_t>((value >> 16) & 0xff),
                gsl::narrow<uint8_t>((value >> 8) & 0xff),
                gsl::narrow<uint8_t>(value & 0xff));
        }
    }

    MaterialIntegration::MaterialIntegration()
    {
        InitializeComponent();
        _previewDefaultBrush = PreviewCard().Background();
        _highContrastChangedRevoker = _accessibilitySettings.HighContrastChanged(winrt::auto_revoke, [weakThis{ get_weak() }](auto&&, auto&&) {
            if (const auto page = weakThis.get())
            {
                const auto applyAppearance = [weakThis]() {
                    if (const auto page = weakThis.get())
                    {
                        try
                        {
                            page->_ApplyLiveAppearance();
                        }
                        CATCH_LOG()
                    }
                };

                try
                {
                    if (page->Dispatcher().HasThreadAccess())
                    {
                        applyAppearance();
                    }
                    else
                    {
                        page->Dispatcher().RunAsync(Windows::UI::Core::CoreDispatcherPriority::Normal, applyAppearance);
                    }
                }
                CATCH_LOG()
            }
        });
    }

    void MaterialIntegration::OnNavigatedTo(const NavigationEventArgs& e)
    {
        const auto args = e.Parameter().as<Editor::NavigateToPageArgs>();
        _viewModel = args.ViewModel().as<Editor::MaterialIntegrationViewModel>();
        _hostingHwnd = args.WindowRoot().GetHostingWindow();
        NotificationPopup().XamlRoot(XamlRoot());
        _LoadNotificationHistory();
        _ApplyLiveAppearance();
        _InitializeHistoryService();
        _RefreshVersionHistory(false);
        BringIntoViewWhenLoaded(args.ElementToFocus());
    }

    Editor::MaterialIntegrationViewModel MaterialIntegration::ViewModel() const noexcept
    {
        return _viewModel;
    }

    Windows::Foundation::Collections::IObservableVector<hstring> MaterialIntegration::NotificationHistory() const noexcept
    {
        return _notificationHistory;
    }

    Windows::Foundation::Collections::IObservableVector<hstring> MaterialIntegration::ActiveNotifications() const noexcept
    {
        return _activeNotifications;
    }

    Windows::Foundation::Collections::IObservableVector<hstring> MaterialIntegration::VersionHistory() const noexcept
    {
        return _versionHistory;
    }

    void MaterialIntegration::_ApplyLiveAppearance()
    {
        if (!_viewModel)
        {
            return;
        }

        const auto scale = std::clamp(_viewModel.InterfaceFontSizeScale(), 0.8, 1.5);
        const auto radius = std::clamp(_viewModel.InterfaceCornerRadius(), 0.0, 32.0);
        const auto spacing = std::clamp(_viewModel.InterfaceSpacingScale(), 0.75, 1.5);
        const auto weight = gsl::narrow<uint16_t>(std::clamp(_viewModel.InterfaceFontWeight(), 100, 900));
        const auto densityEntry = _viewModel.CurrentInterfaceDensity().as<Editor::EnumEntry>();
        const auto density = unbox_value<Model::InterfaceDensity>(densityEntry.EnumValue());
        const auto densityScale = density == Model::InterfaceDensity::Compact  ? 0.82 :
                                  density == Model::InterfaceDensity::Spacious ? 1.18 :
                                                                                 1.0;

        PreviewPrimary().FontFamily(winrt::Windows::UI::Xaml::Media::FontFamily{ _viewModel.InterfaceFontFace() });
        PreviewSecondary().FontFamily(winrt::Windows::UI::Xaml::Media::FontFamily{ _viewModel.InterfaceFontFace() });
        PreviewPrimary().FontSize(18.0 * scale);
        PreviewSecondary().FontSize(13.0 * scale);
        PreviewPrimary().FontWeight(Windows::UI::Text::FontWeight{ weight });
        PreviewSecondary().FontWeight(Windows::UI::Text::FontWeight{ weight });
        PreviewCard().Background(_previewDefaultBrush);
        PreviewCard().CornerRadius(CornerRadiusHelper::FromUniformRadius(radius));
        PreviewCard().Padding(ThicknessHelper::FromLengths(24.0 * spacing * densityScale,
                                                           20.0 * spacing * densityScale,
                                                           24.0 * spacing * densityScale,
                                                           20.0 * spacing * densityScale));

        const auto primaryBrushKey = box_value(L"MaterialPrimaryBrush");
        if (_accessibilitySettings.HighContrast())
        {
            AccentColorValidation().Visibility(Visibility::Collapsed);
            if (Resources().HasKey(primaryBrushKey))
            {
                Resources().Remove(primaryBrushKey);
            }
        }
        else if (const auto color = _parseSrgbColor(AccentColorBox().Text()))
        {
            AccentColorValidation().Visibility(Visibility::Collapsed);
            const auto brush = SolidColorBrush{ *color };
            Resources().Insert(primaryBrushKey, brush);
        }
        else
        {
            AccentColorValidation().Visibility(Visibility::Visible);
        }

        // Preview resources stay scoped to this page. The terminal shell applies
        // committed settings during its normal settings reload, so cancelling or
        // resetting this clone cannot leak an unsaved preview into the live app.
        Resources().Insert(box_value(L"MaterialShapeLarge"), box_value(CornerRadiusHelper::FromUniformRadius(radius)));
        Resources().Insert(box_value(L"MaterialCardPadding"), box_value(ThicknessHelper::FromUniformLength(24.0 * spacing * densityScale)));
        Resources().Insert(box_value(L"MaterialMinimumTargetSize"), box_value(44.0 * densityScale));

        // Render the currently selected per-element override in the same card.
        // Runtime application of committed overrides is handled by TerminalPage;
        // this scoped simulation is safe to discard with the settings clone.
        try
        {
            using namespace winrt::Windows::Data::Json;
            const auto selected = ElementTargetSelector().SelectedItem().try_as<ComboBoxItem>();
            const auto target = selected ? unbox_value<hstring>(selected.Tag()) : hstring{};
            const auto overrides = JsonObject::Parse(_viewModel.InterfaceElementOverrides());
            if (!target.empty() && overrides.HasKey(target) && overrides.GetNamedValue(target).ValueType() == JsonValueType::Object)
            {
                const auto values = overrides.GetNamedObject(target);
                const auto overrideFont = values.GetNamedString(L"font", L"");
                const auto overrideColor = values.GetNamedString(L"color", L"");
                const auto overrideSize = std::clamp(values.GetNamedNumber(L"size", 18.0), 8.0, 72.0);
                const auto overrideRadius = std::clamp(values.GetNamedNumber(L"radius", radius), 0.0, 48.0);
                const auto overrideSpacing = std::clamp(values.GetNamedNumber(L"spacing", 12.0), 0.0, 48.0);

                if (!overrideFont.empty())
                {
                    const winrt::Windows::UI::Xaml::Media::FontFamily family{ overrideFont };
                    PreviewPrimary().FontFamily(family);
                    PreviewSecondary().FontFamily(family);
                }
                PreviewPrimary().FontSize(overrideSize);
                PreviewSecondary().FontSize(std::max(8.0, overrideSize * 0.75));
                PreviewCard().CornerRadius(CornerRadiusHelper::FromUniformRadius(overrideRadius));
                PreviewCard().Padding(ThicknessHelper::FromUniformLength(overrideSpacing));
                if (!_accessibilitySettings.HighContrast())
                {
                    if (const auto color = _parseSrgbColor(overrideColor))
                    {
                        PreviewCard().Background(SolidColorBrush{ *color });
                    }
                }
            }
        }
        CATCH_LOG()
    }

    void MaterialIntegration::AppearanceSettingChanged(const IInspectable&, const RoutedEventArgs&)
    {
        _ApplyLiveAppearance();
    }

    void MaterialIntegration::AppearanceSliderChanged(const IInspectable&, const winrt::Windows::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventArgs&)
    {
        _ApplyLiveAppearance();
    }

    void MaterialIntegration::AppearanceTextChanged(const IInspectable&, const TextChangedEventArgs&)
    {
        if (_viewModel && _parseSrgbColor(AccentColorBox().Text()))
        {
            _viewModel.InterfaceAccentColor(AccentColorBox().Text());
        }
        _ApplyLiveAppearance();
    }

    void MaterialIntegration::AppearanceSelectionChanged(const IInspectable&, const SelectionChangedEventArgs&)
    {
        _ApplyLiveAppearance();
    }

    void MaterialIntegration::LanguageModeChanged(const IInspectable&, const SelectionChangedEventArgs&)
    {
        if (_viewModel)
        {
            _viewModel.SynchronizeLanguageMode();
            Bindings->Update();
        }
    }

    void MaterialIntegration::ResetAppearance_Click(const IInspectable&, const RoutedEventArgs&)
    {
        _viewModel.ResetAppearance();
        Bindings->Update();
        _ApplyLiveAppearance();
        _AddNotification(_LocalizedNotice(L"AppearanceReset"));
    }

    void MaterialIntegration::ApplyElementOverride_Click(const IInspectable&, const RoutedEventArgs&)
    {
        using namespace winrt::Windows::Data::Json;

        JsonObject root;
        try
        {
            if (!_viewModel.InterfaceElementOverrides().empty())
            {
                root = JsonObject::Parse(_viewModel.InterfaceElementOverrides());
            }
        }
        catch (...)
        {
            root = JsonObject{};
        }

        const auto targetItem = ElementTargetSelector().SelectedItem().as<ComboBoxItem>();
        const auto target = unbox_value<hstring>(targetItem.Tag());
        const auto size = ElementSize().Value();
        const auto radius = ElementRadius().Value();
        const auto spacing = ElementSpacing().Value();
        if (!std::isfinite(size) || !std::isfinite(radius) || !std::isfinite(spacing))
        {
            _AddNotification(_LocalizedNotice(L"ElementInvalid", true), true);
            return;
        }

        JsonObject values;
        values.Insert(L"color", JsonValue::CreateStringValue(ElementColor().Text()));
        values.Insert(L"font", JsonValue::CreateStringValue(ElementFont().Text()));
        values.Insert(L"size", JsonValue::CreateNumberValue(std::clamp(size, 8.0, 72.0)));
        values.Insert(L"radius", JsonValue::CreateNumberValue(std::clamp(radius, 0.0, 48.0)));
        values.Insert(L"spacing", JsonValue::CreateNumberValue(std::clamp(spacing, 0.0, 48.0)));
        root.Insert(target, values);

        const auto serialized = root.Stringify();
        if (serialized.size() > 16384)
        {
            _AddNotification(_LocalizedNotice(L"OverridesTooLarge", true), true);
            return;
        }

        _viewModel.InterfaceElementOverrides(serialized);
        Bindings->Update();
        _ApplyLiveAppearance();
        _AddNotification(_LocalizedNotice(L"ElementSaved"));
    }

    void MaterialIntegration::ResetElementOverrides_Click(const IInspectable&, const RoutedEventArgs&)
    {
        _viewModel.ResetElementOverrides();
        Bindings->Update();
        _ApplyLiveAppearance();
        _AddNotification(_LocalizedNotice(L"ElementCleared"));
    }

    safe_void_coroutine MaterialIntegration::BrowseExternalEditor_Click(const IInspectable&, const RoutedEventArgs&)
    {
        const auto lifetime = get_strong();
        if (_hostingHwnd == 0)
        {
            _AddNotification(_LocalizedNotice(L"PickerUnavailable", true), true);
            co_return;
        }

        FileOpenPicker picker;
        picker.FileTypeFilter().Append(L".exe");
        picker.SuggestedStartLocation(PickerLocationId::ComputerFolder);

        const auto initializeWithWindow{ picker.as<::IInitializeWithWindow>() };
        if (FAILED(initializeWithWindow->Initialize(reinterpret_cast<HWND>(_hostingHwnd))))
        {
            _AddNotification(_LocalizedNotice(L"PickerUnavailable", true), true);
            co_return;
        }

        try
        {
            if (const auto file = co_await picker.PickSingleFileAsync())
            {
                _viewModel.ExternalEditorPath(file.Path());
                Bindings->Update();
                _AddNotification(_LocalizedNotice(L"EditorSelected"));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            _AddNotification(_LocalizedNotice(L"PickerUnavailable", true), true);
        }
    }

    safe_void_coroutine MaterialIntegration::BrowseGitHubDesktop_Click(const IInspectable&, const RoutedEventArgs&)
    {
        const auto lifetime = get_strong();
        if (_hostingHwnd == 0)
        {
            _AddNotification(_LocalizedNotice(L"PickerUnavailable", true), true);
            co_return;
        }

        FileOpenPicker picker;
        picker.FileTypeFilter().Append(L".exe");
        picker.SuggestedStartLocation(PickerLocationId::ComputerFolder);

        const auto initializeWithWindow{ picker.as<::IInitializeWithWindow>() };
        if (FAILED(initializeWithWindow->Initialize(reinterpret_cast<HWND>(_hostingHwnd))))
        {
            _AddNotification(_LocalizedNotice(L"PickerUnavailable", true), true);
            co_return;
        }

        try
        {
            if (const auto file = co_await picker.PickSingleFileAsync())
            {
                _viewModel.GitHubDesktopPath(file.Path());
                Bindings->Update();
                _AddNotification(_LocalizedNotice(L"GitHubDesktopSelected"));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            _AddNotification(_LocalizedNotice(L"PickerUnavailable", true), true);
        }
    }

    void MaterialIntegration::OpenExternalEditor_Click(const IInspectable&, const RoutedEventArgs&)
    {
        OpenExternalEditorRequested.raise(*this, _viewModel.ExternalEditorPath());
    }

    void MaterialIntegration::OpenGitHubDesktop_Click(const IInspectable&, const RoutedEventArgs&)
    {
        OpenGitHubDesktopRequested.raise(*this, _viewModel.GitHubDesktopPath());
    }

    safe_void_coroutine MaterialIntegration::CreateSnapshot_Click(const IInspectable&, const RoutedEventArgs&)
    {
        const auto lifetime = get_strong();
        if (!_historyService || _historyBusy)
        {
            co_return;
        }

        const auto label = std::wstring{ SnapshotLabel().Text() };
        const auto settingsPath = std::filesystem::path{ std::wstring_view{ Model::CascadiaSettings::SettingsPath() } };
        const auto dispatcher = Dispatcher();
        _SetHistoryBusy(true);
        co_await winrt::resume_background();
        const auto result = _historyService->Snapshot(settingsPath, label);
        co_await wil::resume_foreground(dispatcher);
        _SetHistoryBusy(false);

        if (!result)
        {
            _ShowHistoryError(result.Error);
            _RefreshVersionHistory(false);
            co_return;
        }

        SnapshotLabel().Text(L"");
        _AddNotification(_LocalizedNotice(result.Created ? L"SnapshotCreated" : L"SettingsUnchanged"));
        if (result.MaintenanceWarning)
        {
            _ShowHistoryError(*result.MaintenanceWarning);
        }
        _RefreshVersionHistory(false);
    }

    safe_void_coroutine MaterialIntegration::RefreshVersions_Click(const IInspectable&, const RoutedEventArgs&)
    {
        _RefreshVersionHistory(true);
        co_return;
    }

    safe_void_coroutine MaterialIntegration::SetVersionLabel_Click(const IInspectable&, const RoutedEventArgs&)
    {
        const auto lifetime = get_strong();
        const auto selected = _SelectedHistoryIndex();
        const auto label = std::wstring{ SnapshotLabel().Text() };
        if (!_historyService || _historyBusy || !selected || label.empty())
        {
            _AddNotification(_LocalizedNotice(L"SelectVersionAndLabel", true), true);
            co_return;
        }

        const auto revision = _historyRecords[*selected].Revision;
        const auto dispatcher = Dispatcher();
        _SetHistoryBusy(true);
        co_await winrt::resume_background();
        const auto result = _historyService->SetLabel(revision, label);
        co_await wil::resume_foreground(dispatcher);
        _SetHistoryBusy(false);
        if (!result)
        {
            _ShowHistoryError(result.Error);
            co_return;
        }

        SnapshotLabel().Text(L"");
        _AddNotification(_LocalizedNotice(L"LabelSaved"));
        _RefreshVersionHistory(false);
    }

    safe_void_coroutine MaterialIntegration::DiffVersion_Click(const IInspectable&, const RoutedEventArgs&)
    {
        const auto lifetime = get_strong();
        const auto selected = _SelectedHistoryIndex();
        if (!_historyService || _historyBusy || !selected || *selected + 1 >= _historyRecords.size())
        {
            _AddNotification(_LocalizedNotice(L"SelectComparableVersion", true), true);
            co_return;
        }

        const auto newer = _historyRecords[*selected].Revision;
        const auto older = _historyRecords[*selected + 1].Revision;
        const auto dispatcher = Dispatcher();
        _SetHistoryBusy(true);
        co_await winrt::resume_background();
        const auto result = _historyService->Diff(older, newer);
        co_await wil::resume_foreground(dispatcher);
        _SetHistoryBusy(false);
        if (!result)
        {
            _ShowHistoryError(result.Error);
            co_return;
        }

        HistoryDiff().Text(til::u8u16(result.UnifiedDiff));
        HistoryDiff().Visibility(Visibility::Visible);
        _AddNotification(_LocalizedNotice(L"DiffReady"));
    }

    safe_void_coroutine MaterialIntegration::RestoreVersion_Click(const IInspectable&, const RoutedEventArgs&)
    {
        const auto lifetime = get_strong();
        const auto selected = _SelectedHistoryIndex();
        if (!_historyService || _historyBusy || !selected)
        {
            _AddNotification(_LocalizedNotice(L"SelectRestoreVersion", true), true);
            co_return;
        }

        RestoreConfirmationDialog().XamlRoot(XamlRoot());
        if (co_await RestoreConfirmationDialog().ShowAsync() != ContentDialogResult::Primary)
        {
            co_return;
        }

        const auto revision = _historyRecords[*selected].Revision;
        const auto settingsPath = std::filesystem::path{ std::wstring_view{ Model::CascadiaSettings::SettingsPath() } };
        const auto dispatcher = Dispatcher();
        _SetHistoryBusy(true);
        co_await winrt::resume_background();
        const auto result = _historyService->Restore(revision, settingsPath);
        co_await wil::resume_foreground(dispatcher);
        _SetHistoryBusy(false);
        if (!result)
        {
            _ShowHistoryError(result.Error);
            co_return;
        }

        auto message = _LocalizedNotice(L"VersionRestored");
        if (result.BackupPath)
        {
            message = til::hstring_format(FMT_COMPILE(L"{}\n{}: {}"), message, _LocalizedNotice(L"Backup", true), result.BackupPath->wstring());
        }
        _AddNotification(message);
    }

    safe_void_coroutine MaterialIntegration::ExportHistory_Click(const IInspectable&, const RoutedEventArgs&)
    {
        const auto lifetime = get_strong();
        const auto selected = _SelectedHistoryIndex();
        if (!_historyService || _historyBusy || !selected)
        {
            _AddNotification(_LocalizedNotice(L"SelectExportVersion", true), true);
            co_return;
        }

        FileSavePicker picker;
        picker.SuggestedStartLocation(PickerLocationId::DocumentsLibrary);
        picker.FileTypeChoices().Insert(L"JSON", winrt::single_threaded_vector<hstring>({ L".json" }));
        picker.SuggestedFileName(L"terminal-settings-snapshot");
        if (_hostingHwnd == 0)
        {
            _AddNotification(_LocalizedNotice(L"PickerUnavailable", true), true);
            co_return;
        }

        const auto initializeWithWindow{ picker.as<::IInitializeWithWindow>() };
        if (FAILED(initializeWithWindow->Initialize(reinterpret_cast<HWND>(_hostingHwnd))))
        {
            _AddNotification(_LocalizedNotice(L"PickerUnavailable", true), true);
            co_return;
        }

        Windows::Storage::StorageFile file{ nullptr };
        try
        {
            file = co_await picker.PickSaveFileAsync();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            _AddNotification(_LocalizedNotice(L"PickerUnavailable", true), true);
            co_return;
        }
        if (!file)
        {
            co_return;
        }

        const auto revision = _historyRecords[*selected].Revision;
        const auto destination = std::filesystem::path{ std::wstring_view{ file.Path() } };
        const auto dispatcher = Dispatcher();
        _SetHistoryBusy(true);
        co_await winrt::resume_background();
        const auto result = _historyService->Export(revision, destination);
        co_await wil::resume_foreground(dispatcher);
        _SetHistoryBusy(false);
        if (!result)
        {
            _ShowHistoryError(result.Error);
            co_return;
        }

        auto message = til::hstring_format(FMT_COMPILE(L"{}: {}"), _LocalizedNotice(L"Exported"), result.Destination.wstring());
        if (result.BackupPath)
        {
            message = til::hstring_format(FMT_COMPILE(L"{}\n{}: {}"), message, _LocalizedNotice(L"Backup", true), result.BackupPath->wstring());
        }
        _AddNotification(message);
    }

    safe_void_coroutine MaterialIntegration::PruneHistory_Click(const IInspectable&, const RoutedEventArgs&)
    {
        const auto lifetime = get_strong();
        if (!_historyService || _historyBusy)
        {
            co_return;
        }

        const auto retention = gsl::narrow<size_t>(std::clamp(_viewModel.VersionHistoryRetention(), 1, 500));
        const auto dispatcher = Dispatcher();
        _SetHistoryBusy(true);
        co_await winrt::resume_background();
        const auto result = _historyService->Prune(retention);
        co_await wil::resume_foreground(dispatcher);
        _SetHistoryBusy(false);
        if (!result)
        {
            _ShowHistoryError(result.Error);
            _RefreshVersionHistory(false);
            co_return;
        }

        _AddNotification(til::hstring_format(FMT_COMPILE(L"{}: {}"), _LocalizedNotice(L"Pruned"), result.Removed));
        _RefreshVersionHistory(false);
    }

    void MaterialIntegration::TestNotification_Click(const IInspectable&, const RoutedEventArgs&)
    {
        _AddNotification(_LocalizedNotice(L"TestReady"));
    }

    void MaterialIntegration::ClearNotificationHistory_Click(const IInspectable&, const RoutedEventArgs&)
    {
        _notificationHistory.Clear();
        _PersistNotificationHistory(false);
    }

    void MaterialIntegration::DismissNotification_Click(const IInspectable& sender, const RoutedEventArgs&)
    {
        if (const auto button = sender.try_as<Button>())
        {
            if (const auto tag = button.Tag())
            {
                _RemoveActiveNotification(unbox_value<hstring>(tag));
            }
        }
    }

    void MaterialIntegration::Page_SizeChanged(const IInspectable&, const SizeChangedEventArgs&)
    {
        _PositionNotificationPopup();
    }

    void MaterialIntegration::NotificationPopupHost_SizeChanged(const IInspectable&, const SizeChangedEventArgs&)
    {
        _PositionNotificationPopup();
    }

    void MaterialIntegration::_AddNotification(const hstring& message, const bool persistent)
    {
        const auto prefix = persistent ? L"⚠ " : L"✓ ";
        const auto entry = _boundNotificationEntry(til::hstring_format(FMT_COMPILE(L"{}{}"), prefix, message));
        _notificationHistory.InsertAt(0, entry);
        _activeNotifications.InsertAt(0, entry);
        while (_notificationHistory.Size() > gsl::narrow<uint32_t>(std::clamp(_viewModel.NotificationHistoryLimit(), 1, 500)))
        {
            _notificationHistory.RemoveAtEnd();
        }
        while (_activeNotifications.Size() > 5)
        {
            _activeNotifications.RemoveAtEnd();
        }
        _PersistNotificationHistory();
        NotificationPopup().IsOpen(true);
        _PositionNotificationPopup();
        _AnnounceNotification(entry);

        if (!persistent)
        {
            _ScheduleNotificationDismiss(entry);
        }
    }

    safe_void_coroutine MaterialIntegration::_ScheduleNotificationDismiss(hstring message)
    {
        const auto weak = get_weak();
        const auto dispatcher = Dispatcher();
        co_await winrt::resume_after(std::chrono::seconds{ 6 });
        co_await wil::resume_foreground(dispatcher);
        if (const auto page = weak.get())
        {
            page->_RemoveActiveNotification(message);
        }
    }

    void MaterialIntegration::_LoadNotificationHistory()
    {
        if (_notificationHistoryLoaded)
        {
            return;
        }
        _notificationHistoryLoaded = true;

        try
        {
            const auto values = winrt::Windows::Storage::ApplicationData::Current().LocalSettings().Values();
            if (const auto stored = values.TryLookup(L"MaterialNotificationHistory"))
            {
                const auto array = winrt::Windows::Data::Json::JsonArray::Parse(unbox_value<hstring>(stored));
                const auto limit = gsl::narrow<uint32_t>(std::clamp(_viewModel.NotificationHistoryLimit(), 1, 500));
                for (const auto& value : array)
                {
                    if (_notificationHistory.Size() >= limit)
                    {
                        break;
                    }
                    if (value.ValueType() == winrt::Windows::Data::Json::JsonValueType::String)
                    {
                        _notificationHistory.Append(_boundNotificationEntry(value.GetString()));
                    }
                }
            }
        }
        CATCH_LOG()
    }

    void MaterialIntegration::_PersistNotificationHistory(const bool mergeStored)
    {
        try
        {
            const auto values = winrt::Windows::Storage::ApplicationData::Current().LocalSettings().Values();
            const auto limit = gsl::narrow<uint32_t>(std::clamp(_viewModel.NotificationHistoryLimit(), 1, 500));
            if (mergeStored)
            {
                if (const auto stored = values.TryLookup(L"MaterialNotificationHistory"))
                {
                    try
                    {
                        const auto storedArray = winrt::Windows::Data::Json::JsonArray::Parse(unbox_value<hstring>(stored));
                        for (const auto& item : storedArray)
                        {
                            if (item.ValueType() != winrt::Windows::Data::Json::JsonValueType::String || _notificationHistory.Size() >= limit)
                            {
                                continue;
                            }

                            const auto candidate = _boundNotificationEntry(item.GetString());
                            bool alreadyPresent = false;
                            for (const auto& current : _notificationHistory)
                            {
                                if (current == candidate)
                                {
                                    alreadyPresent = true;
                                    break;
                                }
                            }
                            if (!alreadyPresent)
                            {
                                _notificationHistory.Append(candidate);
                            }
                        }
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                    }
                }
            }

            while (_notificationHistory.Size() > limit)
            {
                _notificationHistory.RemoveAtEnd();
            }

            winrt::Windows::Data::Json::JsonArray array;
            for (const auto& value : _notificationHistory)
            {
                array.Append(winrt::Windows::Data::Json::JsonValue::CreateStringValue(_boundNotificationEntry(value)));
            }
            while (array.Size() > 1 && array.Stringify().size() > NotificationHistorySerializedCodeUnitLimit)
            {
                array.RemoveAtEnd();
                _notificationHistory.RemoveAtEnd();
            }

            values.Insert(L"MaterialNotificationHistory", box_value(array.Stringify()));
        }
        CATCH_LOG()
    }

    bool MaterialIntegration::_RemoveActiveNotification(const hstring& message)
    {
        uint32_t index = 0;
        if (_activeNotifications.IndexOf(message, index))
        {
            _activeNotifications.RemoveAt(index);
            if (_activeNotifications.Size() == 0)
            {
                NotificationPopup().IsOpen(false);
            }
            else
            {
                _PositionNotificationPopup();
            }
            return true;
        }
        return false;
    }

    void MaterialIntegration::_PositionNotificationPopup()
    {
        const auto root = XamlRoot();
        if (!root || !NotificationPopup().IsOpen())
        {
            return;
        }

        const auto rootSize = root.Size();
        const auto width = std::max(160.0, std::min(420.0, static_cast<double>(rootSize.Width) - 32.0));
        NotificationPopupHost().Width(width);
        const auto height = std::min(360.0, std::max(56.0, NotificationPopupHost().ActualHeight()));
        NotificationPopup().HorizontalOffset(std::max(16.0, static_cast<double>(rootSize.Width) - width - 16.0));
        NotificationPopup().VerticalOffset(std::max(16.0, static_cast<double>(rootSize.Height) - height - 72.0));
    }

    void MaterialIntegration::_AnnounceNotification(const hstring& message)
    {
        NotificationAnnouncer().Text(message);
        using namespace winrt::Windows::UI::Xaml::Automation::Peers;
        auto peer = FrameworkElementAutomationPeer::FromElement(NotificationAnnouncer());
        if (!peer)
        {
            peer = FrameworkElementAutomationPeer::CreatePeerForElement(NotificationAnnouncer());
        }
        if (peer)
        {
            peer.RaiseAutomationEvent(AutomationEvents::LiveRegionChanged);
        }
    }

    hstring MaterialIntegration::_LocalizedNotice(const std::wstring_view stem, const bool plain) const
    {
        std::wstring englishKey{ L"Material_Notice_" };
        englishKey.append(stem);
        englishKey.append(L"_English");
        std::wstring cantoneseKey{ L"Material_Notice_" };
        cantoneseKey.append(stem);
        cantoneseKey.append(L"_Cantonese");

        auto english = GetLibraryResourceString(englishKey);
        auto cantonese = GetLibraryResourceString(cantoneseKey);
        if (!plain)
        {
            const auto englishLevel = std::clamp(_viewModel.EnglishFunnyLevel(), 1, 5);
            const auto cantoneseLevel = std::clamp(_viewModel.CantoneseFunnyLevel(), 1, 5);
            if (englishLevel > 1)
            {
                const auto englishToneKey = fmt::format(FMT_COMPILE(L"Material_Tone_English_{}"), englishLevel);
                english = til::hstring_format(FMT_COMPILE(L"{}{}"), english, GetLibraryResourceString(englishToneKey));
            }
            if (cantoneseLevel > 1)
            {
                const auto cantoneseToneKey = fmt::format(FMT_COMPILE(L"Material_Tone_Cantonese_{}"), cantoneseLevel);
                cantonese = til::hstring_format(FMT_COMPILE(L"{}{}"), cantonese, GetLibraryResourceString(cantoneseToneKey));
            }
        }

        const auto modeEntry = _viewModel.CurrentInterfaceLanguageMode().as<Editor::EnumEntry>();
        switch (unbox_value<Model::InterfaceLanguageMode>(modeEntry.EnumValue()))
        {
        case Model::InterfaceLanguageMode::Cantonese:
            return cantonese;
        case Model::InterfaceLanguageMode::Bilingual:
            return til::hstring_format(FMT_COMPILE(L"{} · {}"), english, cantonese);
        case Model::InterfaceLanguageMode::English:
        default:
            return english;
        }
    }

    void MaterialIntegration::_InitializeHistoryService()
    {
        ::Microsoft::Terminal::Settings::Editor::History::HistoryConfiguration configuration;
        configuration.AppDataDirectory = std::filesystem::path{ std::wstring_view{ Model::CascadiaSettings::SettingsDirectory() } };
        configuration.Retention = gsl::narrow<size_t>(std::clamp(_viewModel.VersionHistoryRetention(), 1, 500));
        _historyService = std::make_unique<::Microsoft::Terminal::Settings::Editor::History::LocalVersionHistoryService>(std::move(configuration));
    }

    safe_void_coroutine MaterialIntegration::_RefreshVersionHistory(const bool notify)
    {
        const auto lifetime = get_strong();
        if (!_historyService || _historyBusy)
        {
            co_return;
        }

        const auto limit = gsl::narrow<size_t>(std::clamp(_viewModel.VersionHistoryRetention(), 1, 500));
        const auto dispatcher = Dispatcher();
        _SetHistoryBusy(true);
        co_await winrt::resume_background();
        auto result = _historyService->List(limit);
        co_await wil::resume_foreground(dispatcher);
        _SetHistoryBusy(false);
        if (!result)
        {
            _ShowHistoryError(result.Error);
            co_return;
        }

        _historyRecords = std::move(result.Snapshots);
        _versionHistory.Clear();
        for (const auto& snapshot : _historyRecords)
        {
            _versionHistory.Append(_FormatSnapshot(snapshot));
        }
        if (_historyRecords.empty())
        {
            _versionHistory.Append(_LocalizedNotice(L"NoSnapshots", true));
        }
        if (notify)
        {
            _AddNotification(_LocalizedNotice(L"HistoryRefreshed"));
        }
    }

    void MaterialIntegration::_SetHistoryBusy(const bool busy)
    {
        _historyBusy = busy;
        for (const auto& child : HistoryActions().Children())
        {
            if (const auto control = child.try_as<Windows::UI::Xaml::Controls::Control>())
            {
                control.IsEnabled(!busy);
            }
        }
        HistoryActions().IsHitTestVisible(!busy);
        HistoryActions().Opacity(busy ? 0.6 : 1.0);
        VersionList().IsEnabled(!busy);
        HistoryProgress().IsActive(busy);
        HistoryProgress().Visibility(busy ? Visibility::Visible : Visibility::Collapsed);
    }

    std::optional<size_t> MaterialIntegration::_SelectedHistoryIndex()
    {
        const auto selected = VersionList().SelectedIndex();
        if (selected < 0 || gsl::narrow<size_t>(selected) >= _historyRecords.size())
        {
            return std::nullopt;
        }
        return gsl::narrow<size_t>(selected);
    }

    void MaterialIntegration::_ShowHistoryError(const ::Microsoft::Terminal::Settings::Editor::History::HistoryError& error)
    {
        using ::Microsoft::Terminal::Settings::Editor::History::HistoryErrorCode;

        const std::wstring_view detailStem = [&]() noexcept -> std::wstring_view {
            switch (error.Code)
            {
            case HistoryErrorCode::InvalidConfiguration:
                return L"HistoryConfiguration";
            case HistoryErrorCode::UnsafeRepositoryLocation:
            case HistoryErrorCode::RepositoryNotOwned:
                return L"HistorySafety";
            case HistoryErrorCode::SourceNotFound:
                return L"HistorySource";
            case HistoryErrorCode::DestinationInvalid:
                return L"HistoryDestination";
            case HistoryErrorCode::SettingsFileTooLarge:
                return L"HistoryTooLarge";
            case HistoryErrorCode::InvalidLabel:
                return L"HistoryLabel";
            case HistoryErrorCode::InvalidRevision:
            case HistoryErrorCode::RevisionNotFound:
                return L"HistoryRevision";
            case HistoryErrorCode::GitNotAvailable:
                return L"HistoryGitUnavailable";
            case HistoryErrorCode::LockTimedOut:
                return L"HistoryBusy";
            case HistoryErrorCode::IoFailure:
                return L"HistoryStorage";
            case HistoryErrorCode::ProcessLaunchFailed:
            case HistoryErrorCode::ProcessWaitFailed:
            case HistoryErrorCode::ProcessTimedOut:
            case HistoryErrorCode::ProcessOutputLimitExceeded:
            case HistoryErrorCode::GitCommandFailed:
                return L"HistoryGitOperation";
            case HistoryErrorCode::None:
            default:
                return L"HistoryError";
            }
        }();

        auto message = til::hstring_format(FMT_COMPILE(L"{}: {}"), _LocalizedNotice(L"HistoryError", true), _LocalizedNotice(detailStem, true));
        if (error.ProcessExitCode >= 0)
        {
            message = til::hstring_format(FMT_COMPILE(L"{} ({} {})"), message, _LocalizedNotice(L"HistoryGitExit", true), error.ProcessExitCode);
        }
        _AddNotification(message, true);
    }

    hstring MaterialIntegration::_FormatSnapshot(const ::Microsoft::Terminal::Settings::Editor::History::SnapshotRecord& snapshot)
    {
        const auto timestamp = til::u8u16(snapshot.Timestamp);
        auto revision = til::u8u16(snapshot.Revision);
        if (revision.size() > 12)
        {
            revision = revision.substr(0, 12);
        }
        if (snapshot.Label.empty())
        {
            return til::hstring_format(FMT_COMPILE(L"{} · {}"), timestamp, revision);
        }
        return til::hstring_format(FMT_COMPILE(L"{}\n{} · {}"), snapshot.Label, timestamp, revision);
    }
}
