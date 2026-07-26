// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#pragma once

#include "RegexBuilderEvaluation.g.h"
#include "RegexBuilderAppliedEventArgs.g.h"
#include "RegexSearchBuilder.g.h"
#include "RegexBuilderEngine.h"

namespace winrt::Microsoft::Terminal::Control::implementation
{
    struct RegexBuilderEvaluation : RegexBuilderEvaluationT<RegexBuilderEvaluation>
    {
        RegexBuilderEvaluation(Control::RegexBuilderValidationStatus status,
                               winrt::hstring errorName,
                               std::vector<Control::RegexMatchRange>&& ranges);

        Control::RegexBuilderValidationStatus Status() const noexcept;
        winrt::hstring ErrorName() const;
        Windows::Foundation::Collections::IVectorView<Control::RegexMatchRange> MatchRanges() const;

    private:
        Control::RegexBuilderValidationStatus _status;
        winrt::hstring _errorName;
        Windows::Foundation::Collections::IVector<Control::RegexMatchRange> _ranges;
    };

    struct RegexBuilderAppliedEventArgs : RegexBuilderAppliedEventArgsT<RegexBuilderAppliedEventArgs>
    {
        RegexBuilderAppliedEventArgs(winrt::hstring pattern,
                                     winrt::hstring sampleText,
                                     Control::RegexBuilderOptions options);

        winrt::hstring Pattern() const;
        winrt::hstring SampleText() const;
        Control::RegexBuilderOptions Options() const noexcept;

    private:
        winrt::hstring _pattern;
        winrt::hstring _sampleText;
        Control::RegexBuilderOptions _options{};
    };

    struct RegexSearchBuilder : RegexSearchBuilderT<RegexSearchBuilder>
    {
        RegexSearchBuilder();

        winrt::hstring Pattern();
        void Pattern(const winrt::hstring& value);
        winrt::hstring SampleText();
        void SampleText(const winrt::hstring& value);
        Control::RegexBuilderOptions Options() noexcept;
        void Options(Control::RegexBuilderOptions value);
        bool RegexEnabled() noexcept;
        void RegexEnabled(bool value);
        bool ShowModeToggle() noexcept;
        void ShowModeToggle(bool value);

        Control::RegexBuilderValidationStatus ValidationStatus() const noexcept;
        winrt::hstring ValidationMessage() const;

        bool ContainsFocus();
        bool FlyoutOpen();
        void Open();
        Control::RegexBuilderEvaluation Evaluate(const winrt::hstring& sampleText);

        void RegexBuilderButtonClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexModeToggleClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderPatternChanged(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::Controls::TextChangedEventArgs& args);
        void RegexBuilderSampleChanged(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::Controls::TextChangedEventArgs& args);
        void RegexBuilderFlagChanged(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderAddLiteralClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderAddClassClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderAddStartClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderAddEndClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderAddGroupClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderAddAlternationClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderAddOptionalClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderAddZeroOrMoreClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderAddOneOrMoreClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderAddCountedClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderApplyClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderCopyClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);
        void RegexBuilderExportClicked(const Windows::Foundation::IInspectable& sender, const Windows::UI::Xaml::RoutedEventArgs& args);

        til::typed_event<Control::RegexSearchBuilder, Control::RegexBuilderAppliedEventArgs> Applied;
        til::typed_event<Control::RegexSearchBuilder, Windows::Foundation::IInspectable> SearchChanged;

    private:
        Windows::Foundation::Collections::IObservableVector<winrt::hstring> _previewResults{ winrt::single_threaded_observable_vector<winrt::hstring>() };
        Control::RegexBuilderValidationStatus _validationStatus{ Control::RegexBuilderValidationStatus::Success };
        winrt::hstring _validationMessage;
        winrt::hstring _externalPattern;
        winrt::hstring _externalSample;
        bool _externalPatternTooLong{ false };
        bool _externalSampleTooLong{ false };
        bool _updating{ false };

        void _EvaluatePreview();
        void _AppendPattern(std::wstring_view fragment);
        void _RaiseSearchChanged();
        void _SetValidation(Control::RegexBuilderValidationStatus status, const winrt::hstring& message);
        winrt::hstring _PatternWithInlineFlags(bool includeCaseFlag);
        ::Microsoft::Terminal::Control::RegexBuilderFlags _EngineFlags() noexcept;
        static Control::RegexBuilderValidationStatus _ProjectStatus(::Microsoft::Terminal::Control::RegexEvaluationStatus status) noexcept;
        static std::wstring _EscapeLiteral(std::wstring_view value, bool commentsMode);
        static std::wstring _EscapeCharacterClass(std::wstring_view value);
        static bool _IsChecked(const Windows::UI::Xaml::Controls::CheckBox& checkBox) noexcept;
        static void _SetClipboardText(const winrt::hstring& text);
    };
}

namespace winrt::Microsoft::Terminal::Control::factory_implementation
{
    BASIC_FACTORY(RegexSearchBuilder);
}
