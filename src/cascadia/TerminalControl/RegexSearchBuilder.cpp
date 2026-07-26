// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "pch.h"
#include "RegexSearchBuilder.h"

#include "RegexBuilderEvaluation.g.cpp"
#include "RegexBuilderAppliedEventArgs.g.cpp"
#include "RegexSearchBuilder.g.cpp"

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Data.Json.h>

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Foundation::Collections;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;

namespace winrt::Microsoft::Terminal::Control::implementation
{
    RegexBuilderEvaluation::RegexBuilderEvaluation(const Control::RegexBuilderValidationStatus status,
                                                   winrt::hstring errorName,
                                                   std::vector<Control::RegexMatchRange>&& ranges) :
        _status{ status },
        _errorName{ std::move(errorName) },
        _ranges{ winrt::single_threaded_vector<Control::RegexMatchRange>(std::move(ranges)) }
    {
    }

    Control::RegexBuilderValidationStatus RegexBuilderEvaluation::Status() const noexcept
    {
        return _status;
    }

    winrt::hstring RegexBuilderEvaluation::ErrorName() const
    {
        return _errorName;
    }

    IVectorView<Control::RegexMatchRange> RegexBuilderEvaluation::MatchRanges() const
    {
        return _ranges.GetView();
    }

    RegexBuilderAppliedEventArgs::RegexBuilderAppliedEventArgs(winrt::hstring pattern,
                                                               winrt::hstring sampleText,
                                                               const Control::RegexBuilderOptions options) :
        _pattern{ std::move(pattern) },
        _sampleText{ std::move(sampleText) },
        _options{ options }
    {
    }

    winrt::hstring RegexBuilderAppliedEventArgs::Pattern() const
    {
        return _pattern;
    }

    winrt::hstring RegexBuilderAppliedEventArgs::SampleText() const
    {
        return _sampleText;
    }

    Control::RegexBuilderOptions RegexBuilderAppliedEventArgs::Options() const noexcept
    {
        return _options;
    }

    RegexSearchBuilder::RegexSearchBuilder()
    {
        InitializeComponent();
        RegexBuilderMatches().ItemsSource(_previewResults);
        _EvaluatePreview();
    }

    winrt::hstring RegexSearchBuilder::Pattern()
    {
        return _externalPatternTooLong ? _externalPattern : RegexBuilderPatternBox().Text();
    }

    void RegexSearchBuilder::Pattern(const winrt::hstring& value)
    {
        if (Pattern() == value)
        {
            return;
        }

        _externalPattern = value;
        _externalPatternTooLong = value.size() > ::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits;
        auto visibleValue = std::wstring{ value };
        if (_externalPatternTooLong)
        {
            visibleValue.resize(::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits);
        }

        _updating = true;
        RegexBuilderPatternBox().Text(visibleValue);
        _updating = false;
        _EvaluatePreview();
    }

    winrt::hstring RegexSearchBuilder::SampleText()
    {
        return _externalSampleTooLong ? _externalSample : RegexBuilderSampleBox().Text();
    }

    void RegexSearchBuilder::SampleText(const winrt::hstring& value)
    {
        if (SampleText() == value)
        {
            return;
        }

        _externalSample = value;
        _externalSampleTooLong = value.size() > ::Microsoft::Terminal::Control::RegexBuilderEngine::MaxSampleCodeUnits;
        auto visibleValue = std::wstring{ value };
        if (_externalSampleTooLong)
        {
            visibleValue.resize(::Microsoft::Terminal::Control::RegexBuilderEngine::MaxSampleCodeUnits);
        }

        _updating = true;
        RegexBuilderSampleBox().Text(visibleValue);
        _updating = false;
        _EvaluatePreview();
    }

    Control::RegexBuilderOptions RegexSearchBuilder::Options() noexcept
    {
        return {
            _IsChecked(RegexBuilderCaseInsensitive()),
            _IsChecked(RegexBuilderMultiline()),
            _IsChecked(RegexBuilderDotAll()),
            _IsChecked(RegexBuilderComments()),
        };
    }

    void RegexSearchBuilder::Options(const Control::RegexBuilderOptions value)
    {
        _updating = true;
        RegexBuilderCaseInsensitive().IsChecked(value.CaseInsensitive);
        RegexBuilderMultiline().IsChecked(value.Multiline);
        RegexBuilderDotAll().IsChecked(value.DotAll);
        RegexBuilderComments().IsChecked(value.Comments);
        _updating = false;
        _EvaluatePreview();
    }

    bool RegexSearchBuilder::RegexEnabled() noexcept
    {
        const auto value = RegexModeToggle().IsChecked();
        return value && value.Value();
    }

    void RegexSearchBuilder::RegexEnabled(const bool value)
    {
        _updating = true;
        RegexModeToggle().IsChecked(value);
        _updating = false;
    }

    bool RegexSearchBuilder::ShowModeToggle() noexcept
    {
        return RegexModeToggle().Visibility() == Visibility::Visible;
    }

    void RegexSearchBuilder::ShowModeToggle(const bool value)
    {
        RegexModeToggle().Visibility(value ? Visibility::Visible : Visibility::Collapsed);
    }

    Control::RegexBuilderValidationStatus RegexSearchBuilder::ValidationStatus() const noexcept
    {
        return _validationStatus;
    }

    winrt::hstring RegexSearchBuilder::ValidationMessage() const
    {
        return _validationMessage;
    }

    bool RegexSearchBuilder::ContainsFocus()
    {
        const auto root = XamlRoot();
        if (!root)
        {
            return false;
        }

        auto current = Windows::UI::Xaml::Input::FocusManager::GetFocusedElement(root).try_as<DependencyObject>();
        const auto flyoutRoot = RegexBuilderContent();
        while (current)
        {
            if (current == *this || current == flyoutRoot)
            {
                return true;
            }
            current = Windows::UI::Xaml::Media::VisualTreeHelper::GetParent(current);
        }
        return false;
    }

    bool RegexSearchBuilder::FlyoutOpen()
    {
        return RegexBuilderFlyout().IsOpen();
    }

    void RegexSearchBuilder::Open()
    {
        _EvaluatePreview();
        RegexBuilderFlyout().ShowAt(RegexBuilderButton());
    }

    Control::RegexBuilderEvaluation RegexSearchBuilder::Evaluate(const winrt::hstring& sampleText)
    {
        const auto result = ::Microsoft::Terminal::Control::RegexBuilderEngine::Evaluate(
            std::wstring_view{ Pattern() },
            std::wstring_view{ sampleText },
            _EngineFlags());

        std::vector<Control::RegexMatchRange> ranges;
        ranges.reserve(result.Matches.size());
        for (const auto& match : result.Matches)
        {
            ranges.push_back({ gsl::narrow<uint32_t>(match.Range.Start), gsl::narrow<uint32_t>(match.Range.Length) });
        }

        return winrt::make<implementation::RegexBuilderEvaluation>(
            _ProjectStatus(result.Status),
            winrt::to_hstring(result.IcuErrorName),
            std::move(ranges));
    }

    void RegexSearchBuilder::RegexBuilderButtonClicked(const IInspectable&, const RoutedEventArgs&)
    {
        _EvaluatePreview();
    }

    void RegexSearchBuilder::RegexModeToggleClicked(const IInspectable&, const RoutedEventArgs&)
    {
        if (!_updating)
        {
            _RaiseSearchChanged();
        }
    }

    void RegexSearchBuilder::RegexBuilderPatternChanged(const IInspectable&, const TextChangedEventArgs&)
    {
        if (_updating)
        {
            return;
        }

        _externalPattern.clear();
        _externalPatternTooLong = false;
        _EvaluatePreview();
        if (RegexEnabled())
        {
            _RaiseSearchChanged();
        }
    }

    void RegexSearchBuilder::RegexBuilderSampleChanged(const IInspectable&, const TextChangedEventArgs&)
    {
        if (!_updating)
        {
            _externalSample.clear();
            _externalSampleTooLong = false;
            _EvaluatePreview();
        }
    }

    void RegexSearchBuilder::RegexBuilderFlagChanged(const IInspectable&, const RoutedEventArgs&)
    {
        if (!_updating)
        {
            _EvaluatePreview();
            if (RegexEnabled())
            {
                _RaiseSearchChanged();
            }
        }
    }

    void RegexSearchBuilder::RegexBuilderAddLiteralClicked(const IInspectable&, const RoutedEventArgs&)
    {
        _AppendPattern(_EscapeLiteral(RegexBuilderGuidedValue().Text(), _IsChecked(RegexBuilderComments())));
    }

    void RegexSearchBuilder::RegexBuilderAddClassClicked(const IInspectable&, const RoutedEventArgs&)
    {
        _AppendPattern(fmt::format(FMT_COMPILE(L"[{}]"), _EscapeCharacterClass(RegexBuilderGuidedValue().Text())));
    }

    void RegexSearchBuilder::RegexBuilderAddStartClicked(const IInspectable&, const RoutedEventArgs&)
    {
        _AppendPattern(L"^");
    }

    void RegexSearchBuilder::RegexBuilderAddEndClicked(const IInspectable&, const RoutedEventArgs&)
    {
        _AppendPattern(L"$");
    }

    void RegexSearchBuilder::RegexBuilderAddGroupClicked(const IInspectable&, const RoutedEventArgs&)
    {
        _AppendPattern(fmt::format(FMT_COMPILE(L"({})"), RegexBuilderGuidedValue().Text()));
    }

    void RegexSearchBuilder::RegexBuilderAddAlternationClicked(const IInspectable&, const RoutedEventArgs&)
    {
        const auto value = _EscapeLiteral(RegexBuilderGuidedValue().Text(), _IsChecked(RegexBuilderComments()));
        _AppendPattern(value.empty() ? L"|" : fmt::format(FMT_COMPILE(L"|{}"), value));
    }

    void RegexSearchBuilder::RegexBuilderAddOptionalClicked(const IInspectable&, const RoutedEventArgs&)
    {
        const auto value = _EscapeLiteral(RegexBuilderGuidedValue().Text(), _IsChecked(RegexBuilderComments()));
        _AppendPattern(value.empty() ? L"?" : fmt::format(FMT_COMPILE(L"(?:{})?"), value));
    }

    void RegexSearchBuilder::RegexBuilderAddZeroOrMoreClicked(const IInspectable&, const RoutedEventArgs&)
    {
        const auto value = _EscapeLiteral(RegexBuilderGuidedValue().Text(), _IsChecked(RegexBuilderComments()));
        _AppendPattern(value.empty() ? L"*" : fmt::format(FMT_COMPILE(L"(?:{})*"), value));
    }

    void RegexSearchBuilder::RegexBuilderAddOneOrMoreClicked(const IInspectable&, const RoutedEventArgs&)
    {
        const auto value = _EscapeLiteral(RegexBuilderGuidedValue().Text(), _IsChecked(RegexBuilderComments()));
        _AppendPattern(value.empty() ? L"+" : fmt::format(FMT_COMPILE(L"(?:{})+"), value));
    }

    void RegexSearchBuilder::RegexBuilderAddCountedClicked(const IInspectable&, const RoutedEventArgs&)
    {
        const auto value = RegexBuilderGuidedValue().Text();
        _AppendPattern(fmt::format(FMT_COMPILE(L"{{{}}}"), value.empty() ? std::wstring_view{ L"1,3" } : std::wstring_view{ value }));
    }

    void RegexSearchBuilder::RegexBuilderApplyClicked(const IInspectable&, const RoutedEventArgs&)
    {
        if (!RegexBuilderApplyButton().IsEnabled())
        {
            return;
        }

        RegexEnabled(true);
        const auto args = winrt::make<implementation::RegexBuilderAppliedEventArgs>(Pattern(), SampleText(), Options());
        Applied.raise(*this, args);
        _RaiseSearchChanged();
        RegexBuilderFlyout().Hide();
    }

    void RegexSearchBuilder::RegexBuilderCopyClicked(const IInspectable&, const RoutedEventArgs&)
    {
        if (!RegexBuilderCopyButton().IsEnabled())
        {
            return;
        }
        _SetClipboardText(_PatternWithInlineFlags(true));
        _SetValidation(_validationStatus, RS_(L"RegexBuilder_Copied"));
    }

    void RegexSearchBuilder::RegexBuilderExportClicked(const IInspectable&, const RoutedEventArgs&)
    {
        if (!RegexBuilderExportButton().IsEnabled())
        {
            return;
        }

        using namespace winrt::Windows::Data::Json;
        const auto options = Options();

        JsonObject flags;
        flags.Insert(L"caseInsensitive", JsonValue::CreateBooleanValue(options.CaseInsensitive));
        flags.Insert(L"multiline", JsonValue::CreateBooleanValue(options.Multiline));
        flags.Insert(L"dotAll", JsonValue::CreateBooleanValue(options.DotAll));
        flags.Insert(L"comments", JsonValue::CreateBooleanValue(options.Comments));

        JsonObject document;
        document.Insert(L"engine", JsonValue::CreateStringValue(L"ICU regular expressions (UTF-16)"));
        document.Insert(L"pattern", JsonValue::CreateStringValue(Pattern()));
        document.Insert(L"flags", flags);
        document.Insert(L"maxPatternCodeUnits", JsonValue::CreateNumberValue(static_cast<double>(::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits)));
        document.Insert(L"maxSampleCodeUnits", JsonValue::CreateNumberValue(static_cast<double>(::Microsoft::Terminal::Control::RegexBuilderEngine::MaxSampleCodeUnits)));

        // Sample text may contain terminal or document data, so exports never include it.
        _SetClipboardText(document.Stringify());
        _SetValidation(_validationStatus, RS_(L"RegexBuilder_Exported"));
    }

    void RegexSearchBuilder::_EvaluatePreview()
    {
        _previewResults.Clear();
        RegexBuilderApplyButton().IsEnabled(false);
        RegexBuilderCopyButton().IsEnabled(false);
        RegexBuilderExportButton().IsEnabled(false);

        const auto patternText = Pattern();
        const auto sampleText = SampleText();
        if (patternText.empty())
        {
            _SetValidation(Control::RegexBuilderValidationStatus::Success, RS_(L"RegexBuilder_EmptyPattern"));
            return;
        }

        const auto result = ::Microsoft::Terminal::Control::RegexBuilderEngine::Evaluate(
            std::wstring_view{ patternText },
            std::wstring_view{ sampleText },
            _EngineFlags());

        const auto projectedStatus = _ProjectStatus(result.Status);
        switch (result.Status)
        {
        case ::Microsoft::Terminal::Control::RegexEvaluationStatus::PatternTooLong:
            _SetValidation(projectedStatus, RS_(L"RegexBuilder_PatternTooLong"));
            return;
        case ::Microsoft::Terminal::Control::RegexEvaluationStatus::SampleTooLong:
            _SetValidation(projectedStatus, RS_(L"RegexBuilder_SampleTooLong"));
            return;
        case ::Microsoft::Terminal::Control::RegexEvaluationStatus::SyntaxError:
            _SetValidation(projectedStatus, til::hstring_format(FMT_COMPILE(L"{} ({})"), RS_(L"RegexBuilder_SyntaxError"), winrt::to_hstring(result.IcuErrorName)));
            return;
        case ::Microsoft::Terminal::Control::RegexEvaluationStatus::RuntimeError:
            _SetValidation(projectedStatus, til::hstring_format(FMT_COMPILE(L"{} ({})"), RS_(L"RegexBuilder_RuntimeError"), winrt::to_hstring(result.IcuErrorName)));
            return;
        case ::Microsoft::Terminal::Control::RegexEvaluationStatus::Success:
        default:
            break;
        }

        RegexBuilderApplyButton().IsEnabled(true);
        RegexBuilderCopyButton().IsEnabled(true);
        RegexBuilderExportButton().IsEnabled(true);
        _SetValidation(Control::RegexBuilderValidationStatus::Success,
                       til::hstring_format(FMT_COMPILE(L"{}: {}"), RS_(L"RegexBuilder_MatchCount"), result.Matches.size()));

        const auto sample = std::wstring_view{ sampleText };
        for (size_t matchIndex = 0; matchIndex < result.Matches.size(); ++matchIndex)
        {
            const auto& match = result.Matches[matchIndex];
            auto preview = std::wstring{ sample.substr(match.Range.Start, match.Range.Length) };
            if (preview.size() > 80)
            {
                preview.resize(80);
                preview.push_back(L'\x2026');
            }
            std::replace(preview.begin(), preview.end(), L'\r', L' ');
            std::replace(preview.begin(), preview.end(), L'\n', L' ');

            _previewResults.Append(til::hstring_format(
                FMT_COMPILE(L"{} #{} [{}..{}): \"{}\""),
                RS_(L"RegexBuilder_MatchLabel"),
                matchIndex + 1,
                match.Range.Start,
                match.Range.End(),
                preview));

            for (const auto& capture : match.Captures)
            {
                if (capture.Matched)
                {
                    _previewResults.Append(til::hstring_format(
                        FMT_COMPILE(L"  \x2514 {} {} [{}..{})"),
                        RS_(L"RegexBuilder_GroupLabel"),
                        capture.Group,
                        capture.Range.Start,
                        capture.Range.End()));
                }
                else
                {
                    _previewResults.Append(til::hstring_format(
                        FMT_COMPILE(L"  \x2514 {} {}: {}"),
                        RS_(L"RegexBuilder_GroupLabel"),
                        capture.Group,
                        RS_(L"RegexBuilder_Unmatched")));
                }
            }
        }

        if (result.MatchesTruncated || result.CapturesTruncated)
        {
            _previewResults.Append(RS_(L"RegexBuilder_Truncated"));
        }
    }

    void RegexSearchBuilder::_AppendPattern(const std::wstring_view fragment)
    {
        auto pattern = std::wstring{ Pattern() };
        if (pattern.size() > ::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits ||
            fragment.size() > ::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits - pattern.size())
        {
            _SetValidation(Control::RegexBuilderValidationStatus::PatternTooLong, RS_(L"RegexBuilder_PatternTooLong"));
            RegexBuilderPatternBox().Focus(FocusState::Programmatic);
            return;
        }

        pattern.append(fragment);
        RegexBuilderPatternBox().Text(pattern);
        RegexBuilderPatternBox().SelectionStart(gsl::narrow<int32_t>(pattern.size()));
        RegexBuilderPatternBox().Focus(FocusState::Programmatic);
    }

    void RegexSearchBuilder::_RaiseSearchChanged()
    {
        SearchChanged.raise(*this, nullptr);
    }

    void RegexSearchBuilder::_SetValidation(const Control::RegexBuilderValidationStatus status, const winrt::hstring& message)
    {
        const auto changed = _validationStatus != status || _validationMessage != message;
        _validationStatus = status;
        _validationMessage = message;
        RegexBuilderStatus().Text(message);
        Windows::UI::Xaml::Automation::AutomationProperties::SetHelpText(RegexModeToggle(), message);
        Windows::UI::Xaml::Automation::AutomationProperties::SetHelpText(RegexBuilderButton(), message);

        if (changed && !message.empty())
        {
            using namespace winrt::Windows::UI::Xaml::Automation::Peers;
            auto peer = FrameworkElementAutomationPeer::FromElement(RegexBuilderStatus());
            if (!peer)
            {
                peer = FrameworkElementAutomationPeer::CreatePeerForElement(RegexBuilderStatus());
            }
            if (peer)
            {
                peer.RaiseAutomationEvent(AutomationEvents::LiveRegionChanged);
            }
        }
    }

    winrt::hstring RegexSearchBuilder::_PatternWithInlineFlags(const bool includeCaseFlag)
    {
        const auto options = Options();
        std::wstring flags;
        if (includeCaseFlag && options.CaseInsensitive)
        {
            flags.push_back(L'i');
        }
        if (options.Multiline)
        {
            flags.push_back(L'm');
        }
        if (options.DotAll)
        {
            flags.push_back(L's');
        }
        if (options.Comments)
        {
            flags.push_back(L'x');
        }

        return flags.empty() ? Pattern() : til::hstring_format(FMT_COMPILE(L"(?{}){}"), flags, Pattern());
    }

    ::Microsoft::Terminal::Control::RegexBuilderFlags RegexSearchBuilder::_EngineFlags() noexcept
    {
        const auto options = Options();
        return {
            options.CaseInsensitive,
            options.Multiline,
            options.DotAll,
            options.Comments,
        };
    }

    Control::RegexBuilderValidationStatus RegexSearchBuilder::_ProjectStatus(const ::Microsoft::Terminal::Control::RegexEvaluationStatus status) noexcept
    {
        switch (status)
        {
        case ::Microsoft::Terminal::Control::RegexEvaluationStatus::PatternTooLong:
            return Control::RegexBuilderValidationStatus::PatternTooLong;
        case ::Microsoft::Terminal::Control::RegexEvaluationStatus::SampleTooLong:
            return Control::RegexBuilderValidationStatus::SampleTooLong;
        case ::Microsoft::Terminal::Control::RegexEvaluationStatus::SyntaxError:
            return Control::RegexBuilderValidationStatus::SyntaxError;
        case ::Microsoft::Terminal::Control::RegexEvaluationStatus::RuntimeError:
            return Control::RegexBuilderValidationStatus::RuntimeError;
        case ::Microsoft::Terminal::Control::RegexEvaluationStatus::Success:
        default:
            return Control::RegexBuilderValidationStatus::Success;
        }
    }

    std::wstring RegexSearchBuilder::_EscapeLiteral(const std::wstring_view value, const bool commentsMode)
    {
        static constexpr std::wstring_view metacharacters{ LR"(\.^$|()[]{}*+?)" };
        std::wstring escaped;
        escaped.reserve(value.size() * 2);
        for (const auto character : value)
        {
            if (commentsMode && (std::iswspace(character) || character == L'#'))
            {
                escaped.append(fmt::format(FMT_COMPILE(L"\\x{{{:x}}}"), static_cast<uint32_t>(character)));
                continue;
            }
            if (metacharacters.find(character) != std::wstring_view::npos)
            {
                escaped.push_back(L'\\');
            }
            escaped.push_back(character);
        }
        return escaped;
    }

    std::wstring RegexSearchBuilder::_EscapeCharacterClass(const std::wstring_view value)
    {
        static constexpr std::wstring_view metacharacters{ LR"(\-]^)" };
        std::wstring escaped;
        escaped.reserve(value.size() * 2);
        for (const auto character : value)
        {
            if (metacharacters.find(character) != std::wstring_view::npos)
            {
                escaped.push_back(L'\\');
            }
            escaped.push_back(character);
        }
        return escaped;
    }

    bool RegexSearchBuilder::_IsChecked(const CheckBox& checkBox) noexcept
    {
        const auto value = checkBox.IsChecked();
        return value && value.Value();
    }

    void RegexSearchBuilder::_SetClipboardText(const winrt::hstring& text)
    {
        winrt::Windows::ApplicationModel::DataTransfer::DataPackage data;
        data.SetText(text);
        winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(data);
        winrt::Windows::ApplicationModel::DataTransfer::Clipboard::Flush();
    }
}
